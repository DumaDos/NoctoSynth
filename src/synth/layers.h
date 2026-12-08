// layers.h - the signature layers that live in each voice (DESIGN.md 2.4), and the scheduler that
// decides when a voice's spectrum is worked out again. Part of the NoctoSynth class (synth/plugin.h).
//
//   Orbit            moves the Morph / Morph Y point by itself (Circle, Figure 8, Diamond, Spiral, Wander)
//   Stack, Strum     the unison copies tuned to a chord; the copies start one after another
//   Ascend           the copies as octave layers that rise or fall forever
//   Chord Root       the note Chord Lock and the Halo build their chord on
//   scheduleVoice    which control frames get new partial levels, new rotations, or nothing
// Cloud and Chord Lock work on single partials, so they are in partials.h. The Halo is in halo.h.
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_LAYERS_H
#define NOCTO_SYNTH_LAYERS_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// Orbit
// =========================================================================================
// Where an orbit stands (x, y in -1..1) for its shape and phase.
inline void NoctoSynth::orbitPoint(int shape, OrbitState& o)
{
    const float a = 2.0f * kPi * o.ph;
    auto tri = [](float p) { p -= std::floor(p); return p < 0.25f ? 4.0f * p : (p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f); };
    switch (shape)
    {
        case kOrbCircle:  o.x = std::cos(a); o.y = std::sin(a); break;
        case kOrbFigure8: o.x = std::sin(a); o.y = std::sin(2.0f * a); break;
        case kOrbDiamond: o.x = tri(o.ph + 0.25f); o.y = tri(o.ph); break;          // corner to corner
        case kOrbSpiral:                                                            // circles that grow and shrink
        {
            const float r = 0.55f + 0.45f * std::sin(2.0f * kPi * o.slow);
            o.x = r * std::cos(a); o.y = r * std::sin(a);
            break;
        }
        case kOrbWander:                                                            // eases from one random point to the next
        {
            const float k = 0.5f - 0.5f * std::cos(kPi * o.ph);
            o.x = o.prev[0] + (o.held[0] - o.prev[0]) * k;
            o.y = o.prev[1] + (o.held[1] - o.prev[1]) * k;
            break;
        }
        default: o.x = o.y = 0.0f; break;
    }
}

inline void NoctoSynth::orbitAdvance(OrbitState& o, float cycles) const
{
    o.ph += cycles;
    o.slow += cycles * 0.2f;                             // Spiral breathes once in 5 turns
    o.slow -= std::floor(o.slow);
    if (o.ph >= 1.0f)
    {
        o.ph -= std::floor(o.ph);
        for (int k = 0; k < 2; ++k)
        {
            o.prev[k] = o.held[k];
            o.rng = o.rng * 1664525u + 1013904223u;
            o.held[k] = (float)(int32_t)o.rng * 4.656612873e-10f;
        }
    }
}

// The tempo-synced orbit, once per control frame: it follows the song position while the transport
// plays and runs at the tempo otherwise. Every voice reads it.
inline void NoctoSynth::globalOrbit(int f, int flen)
{
    if (orbitShape_ == kOrbOff || !orbitSync_) { fOrbX_[f] = fOrbY_[f] = 0.0f; return; }
    OrbitState& o = gOrb_;
    if (ppqValid_)
    {
        const double ppq = ppq0_ + (double)(blockPos_ + f * kCtrl) / (double)fs_ * (double)bpm_ / 60.0;
        const double c = ppq / (double)orbitBeats_;
        const float ph = (float)(c - std::floor(c));
        orbitAdvance(o, ph >= o.ph ? ph - o.ph : ph + 1.0f - o.ph);
        o.ph = ph;
    }
    else orbitAdvance(o, (float)flen / fs_ * bpm_ / 60.0f / orbitBeats_);
    orbitPoint(orbitShape_, o);
    fOrbX_[f] = o.x;
    fOrbY_[f] = o.y;
}

// One voice's orbit for this frame (v.orb.x / .y). A free orbit is the voice's own and started at a
// random point when the note began, so the notes of a chord travel apart.
inline void NoctoSynth::voiceOrbit(Voice& v, int f, float dt)
{
    if (orbitShape_ == kOrbOff) { v.orb.x = v.orb.y = 0.0f; return; }
    if (orbitSync_) { v.orb.x = fOrbX_[f]; v.orb.y = fOrbY_[f]; return; }
    const float m = v.mod[kMdOrbitRate];
    orbitAdvance(v.orb, orbitRate_ * (m != 0.0f ? std::exp2(4.0f * clampf(m, -1.0f, 1.0f)) : 1.0f) * dt);
    orbitPoint(orbitShape_, v.orb);
}

// =========================================================================================
// The copies: Unison with Detune and Stack, Strum, or Ascend's octave layers
// =========================================================================================
// One control frame: each copy's pitch (into the Spec) and its gain (into the VoiceCtrl).
inline void NoctoSynth::copyFrame(int vi, int f, Spec& s, const float* sm, const float* M, int flen)
{
    Voice& v = voices_[vi];
    VoiceCtrl& c = ctrl_[vi];
    const int nu = copies_;
    float target[kMaxUnison] = {1.0f, 1.0f, 1.0f, 1.0f};
    if (ascend_ != kAscOff)
    {
        // Ascend: W layers, an octave apart, moving through a window W octaves wide. A layer's place
        // in the window is x (0..1); its level is a half sine over the window, so it is silent where
        // it wraps round and the layers' power always adds up to one copy's.
        const float W = (float)nu;
        float ph;
        if (ascendSync_ && ppqValid_ && ascendRate_ > 0.0f)
        {
            const double ppq = ppq0_ + (double)(blockPos_ + f * kCtrl) / (double)fs_ * (double)bpm_ / 60.0;
            const double cyc = ppq / ((double)ascendBeats_ * (double)W);
            ph = (float)(cyc - std::floor(cyc));
            if (ascend_ == kAscDown) ph = 1.0f - ph;
            ph += 0.5f / W;
            ph -= std::floor(ph);
        }
        else
        {
            float rate = ascendRate_ <= 0.0f ? 0.0f : (ascendSync_ ? bpm_ / 60.0f / ascendBeats_ : ascendRate_);
            if (M[kMdAscendRate] != 0.0f) rate *= std::exp2(4.0f * clampf(M[kMdAscendRate], -1.0f, 1.0f));
            v.ascPh += (ascend_ == kAscUp ? rate : -rate) * (float)flen / fs_ / W;
            v.ascPh -= std::floor(v.ascPh);
            ph = v.ascPh;
        }
        const float even = (nu & 1) ? 0.0f : 0.5f;       // an even number of layers: the note and the octave above
        const float norm = std::sqrt(2.0f / W);
        for (int u = 0; u < kMaxUnison; ++u)
        {
            float x = ph + (float)u / W;
            x -= std::floor(x);
            const float oct = u < nu ? (x - 0.5f) * W + even : 0.0f;
            s.detOct[u] = oct;
            s.detMul[u] = std::exp2(oct);
            if (u < nu) target[u] = norm * std::sin(kPi * x);
        }
        s.uniGain = 1.0f;
        s.wide = 1;
    }
    else
    {
        // Unison: the copies a few cents apart (Detune). Stack moves them to the notes of a chord.
        const float det = clampf(sm[smDetune] + M[kMdDetune] * 100.0f, 0.0f, 200.0f);
        static const float kOff[kMaxUnison + 1][kMaxUnison] = {
            {0, 0, 0, 0}, {0, 0, 0, 0}, {-0.5f, 0.5f, 0, 0}, {-0.5f, 0.0f, 0.5f, 0}, {-0.5f, -0.1667f, 0.1667f, 0.5f}};
        const int n = c.copies > nu ? c.copies : nu;
        for (int u = 0; u < kMaxUnison; ++u)
        {
            float oct = 0.0f;
            if (u < c.copies) oct = kOff[n][u] * det * (1.0f / 1200.0f) + kStackSemis[stackType_][u] * (1.0f / 12.0f);
            s.detOct[u] = oct;
            s.detMul[u] = oct != 0.0f ? std::exp2(oct) : 1.0f;
        }
        s.uniGain = 1.0f / std::sqrt((float)nu);
        s.wide = (stackType_ != 0 && n > 1) ? 1 : 0;
    }
    s.maxDet = s.minDet = s.detMul[0];
    for (int u = 1; u < c.copies; ++u)
    {
        if (s.detMul[u] > s.maxDet) s.maxDet = s.detMul[u];
        if (s.detMul[u] < s.minDet) s.minDet = s.detMul[u];
    }

    // Copy gains. Strum: each copy has its own amp envelope, which starts when the copy is due.
    // Otherwise the gains glide (about 3 ms), so switching Ascend on or off never steps.
    for (int u = 0; u < kMaxUnison; ++u)
    {
        float g;
        if (v.strum)
        {
            if (!v.copyStarted[u] && v.tRel < 0.0 && (float)v.tOn + (float)flen / fs_ > v.strumAt[u])
            {
                v.envU[u].noteOn();
                v.copyStarted[u] = true;
            }
            float e = 0.0f;
            for (int i = 0; i < flen; ++i) e = v.envU[u].process();
            g = target[u] * e;
        }
        else if (v.cgSnap) g = target[u];
        else
        {
            g = v.cgPrev[u] + (target[u] - v.cgPrev[u]) * 0.2f;
            if (std::fabs(target[u] - g) < 1e-4f) g = target[u];
        }
        c.cg[f][u] = g;
        v.cgPrev[u] = g;
    }
    if (v.cgSnap && f == 0) for (int u = 0; u < kMaxUnison; ++u) c.cg0[u] = v.strum ? 0.0f : c.cg[0][u];
    v.cgSnap = false;
}

// A new note on this voice: Strum's start times. The copies are ordered by pitch; a positive Strum
// starts the lowest first, a negative one the highest. levelBefore is the amp envelope's level just
// before the note (0 for a voice that was free).
inline void NoctoSynth::startCopies(Voice& v, float levelBefore)
{
    const bool want = !v.bench && strumMs_ != 0.0f && copies_ > 1 && ascend_ == kAscOff;
    if (!want && !v.strum) return;                       // a plain note: the voice's amp envelope does it all
    if (!v.strum)
    {
        // The copies take over from the voice's amp envelope, at the level it had.
        v.strum = true;
        for (int u = 0; u < kMaxUnison; ++u) { v.envU[u].reset(); v.cgPrev[u] *= levelBefore; }
    }
    const int n = copies_;
    const float gap = want ? std::fabs(strumMs_) * 0.001f * v.strumScale : 0.0f;
    for (int u = 0; u < kMaxUnison; ++u)
    {
        int rank = 0;                                    // copies below this one (by pitch, then by number)
        for (int k = 0; k < n; ++k)
        {
            const float a = kStackSemis[stackType_][k], b = kStackSemis[stackType_][u];
            if (k != u && (a < b || (a == b && k < u))) ++rank;
        }
        if (strumMs_ < 0.0f) rank = n - 1 - rank;
        v.strumAt[u] = u < n ? (float)rank * gap : 0.0f;
        v.copyStarted[u] = false;
        if (v.envU[u].isActive()) v.envU[u].noteOff();   // still ringing from the last note: it starts again when due
    }
    setAmpEnv(v);
}

inline bool NoctoSynth::copiesAlive(const Voice& v)
{
    if (!v.strum) return false;
    for (int u = 0; u < kMaxUnison; ++u) if (v.envU[u].isActive()) return true;
    return false;
}

// The amp envelope's times with this note's scalers (matrix destinations Attack / Decay / Release).
inline void NoctoSynth::setAmpEnv(Voice& v)
{
    if (lastEnv_[0] < 0.0f) return;
    const float a = lastEnv_[0] * v.envScale[0], d = lastEnv_[1] * v.envScale[1], r = lastEnv_[3] * v.envScale[2];
    v.env.set(a, d, lastEnv_[2], r);
    if (v.strum) for (int u = 0; u < kMaxUnison; ++u) v.envU[u].set(a, d, lastEnv_[2], r);
}

// =========================================================================================
// Chord Root: Follow (the newest note), Low (the lowest held note) or a fixed key
// =========================================================================================
inline void NoctoSynth::trackChordRoot()
{
    float note = -1.0f;
    if (chordRootMode_ >= kRootC) note = 48.0f + (float)(chordRootMode_ - kRootC);   // C3 .. B3
    else
    {
        uint32_t newest = 0;
        for (const Voice& v : voices_)
        {
            if (!v.active) continue;
            const float n = v.targetNote + (v.bench ? 0.0f : transpose_);
            if (chordRootMode_ == kRootLow)
            {
                if ((v.held || v.sustained) && (note < 0.0f || n < note)) note = n;
            }
            else if (note < 0.0f || v.order >= newest) { note = n; newest = v.order; }
        }
    }
    if (note < 0.0f) return;                             // nothing played: keep the last root
    rootNote_ = note;
    rootOct_ = std::log2(440.0f) + (note - 69.0f) * (1.0f / 12.0f);
    rootValid_ = true;
}

// =========================================================================================
// When a voice's spectrum is refreshed
// =========================================================================================
// What costs CPU in this engine is working out the partials' levels (updateTargets); the sines
// themselves are cheap. So a spectrum that keeps moving is worked out only on every kRefresh-th
// control frame (about every 3 ms; voices take turns), and the levels glide to the new values over
// those frames. Faster where it would be heard: at once for a new note or a jump in pitch, every
// second frame or every frame while the partials' tuning moves quickly or Cloud's grains are very
// short. A change of pitch alone (vibrato, bend, glide, Ascend) only turns the rotations, which is
// cheap; the levels follow once the pitch has moved 10 cents.
inline bool NoctoSynth::needsLr(const Spec& s)
{
    return s.bright != 0.0f || s.oddG != 1.0f || s.evenG != 1.0f || s.warp || s.filter >= kFiltComb ||
           s.stretch != 0.0f || s.drift > 0.0f || s.lock > 0.0f || s.cloud > 0.0f ||
           s.tiltG != 0.0f || s.atkK != 0.0f || s.sweepD > 0.0f || s.shimmer > 0.0f;
}

inline void NoctoSynth::scheduleVoice(int vi, bool force)
{
    Voice& v = voices_[vi];
    VoiceCtrl& c = ctrl_[vi];
    Spec& full = lastSpec_[vi];                          // the settings of the last full refresh
    const size_t shapeSize = sizeof(Spec) - kSpecShapeOffset;
    for (int f = 0; f < nFrames_; ++f)
    {
        const Spec& s = c.spec[f];
        ++v.auxAge;
        // How fast the partials' tuning is moving decides how often it is refreshed.
        const float mk[5] = {s.morphF, s.morphY, s.stretch, s.shift, s.lock};
        float move = std::fabs(mk[2] - v.moveKey[2]) * 3.0f + std::fabs(mk[3] - v.moveKey[3]) * 0.01f +
                     std::fabs(mk[4] - v.moveKey[4]);
        if (!ratiosSameAll_) move += std::fabs(mk[0] - v.moveKey[0]) + std::fabs(mk[1] - v.moveKey[1]);
        std::memcpy(v.moveKey, mk, sizeof(mk));
        int period = move > 0.02f ? 1 : (move > 0.004f ? 2 : kRefresh);
        if (s.cloud > 0.0f)
        {
            if (grainSec_ < 0.016f) period = 1;
            else if (grainSec_ < 0.04f && period > 2) period = 2;
        }
        const bool slot = period == 1 || ((ctrlFrame_ + (uint32_t)f + (uint32_t)vi) % (uint32_t)period) == 0;
        const bool first = f == 0 && (force || waveDirty_);

        float cur[kMaxUnison], dNow = 0.0f, dFull = 0.0f;
        for (int u = 0; u < kMaxUnison; ++u)
        {
            cur[u] = s.lf0 + s.detOct[u];
            if (u >= c.copies) continue;
            const float a = std::fabs(cur[u] - v.pitchNow[u]), b = std::fabs(cur[u] - (full.lf0 + full.detOct[u]));
            if (a > dNow) dNow = a;
            if (b > dFull) dFull = b;
        }
        const bool shape = std::memcmp((const char*)&s + kSpecShapeOffset, (const char*)&full + kSpecShapeOffset, shapeSize) != 0;
        const bool slow = s.blurK > 0.0f || s.shimmer > 0.0f || s.drift > 0.0f || s.cloud > 0.0f;

        uint8_t d = VoiceCtrl::kKeep;
        int span = 1;
        if (first || s.init || dNow > kPitchJumpOct) d = VoiceCtrl::kFull;
        else if (slot && (shape || slow || dFull > kPitchFullOct)) { d = VoiceCtrl::kFull; span = period; }
        else if (dNow > kPitchNowOct || (slot && dNow > 0.0f)) d = VoiceCtrl::kFreq;

        if (d == VoiceCtrl::kFull)
        {
            // The slow modulators (Blur, Shimmer, Drift) and Cloud's grain clocks catch up on the
            // frames since the last refresh.
            const int n = v.auxAge;
            v.auxAge = 0;
            c.auxScale[f] = n == 1 ? 1.0f : 1.0f / std::sqrt((float)n);
            c.kShim[f] = s.shimmer > 0.0f ? catchUp(shimK_, n) : 0.0f;
            c.kDrift[f] = s.drift > 0.0f ? catchUp(driftK_, n) : 0.0f;
            c.kBlur[f] = s.blurK > 0.0f ? catchUp(s.blurK, n) : 0.0f;
            c.cloudStep[f] = s.cloud > 0.0f ? (float)n * frameSec_ / grainSec_ : 0.0f;
            c.cloudInit[f] = (uint8_t)(s.cloud > 0.0f && !v.cloudWas);
            v.cloudWas = s.cloud > 0.0f;
            // Rotations can stay where the partials' frequencies are the same as last time.
            const float key[8] = {s.morphF, s.morphY, s.stretch, s.shift, s.lock, s.lockRoot, (float)s.chord, (float)c.copies};
            c.freqSame[f] = (uint8_t)(!first && s.drift <= 0.0f && s.blurK <= 0.0f && !(s.cloud > 0.0f && s.scatter > 0.0f) &&
                                      dNow == 0.0f && std::memcmp(key, v.shapeKey, sizeof(key)) == 0);
            std::memcpy(v.shapeKey, key, sizeof(key));
            // The partials' places above the fundamental (log2 of their ratios) are kept while the
            // blend of the waves' tunings stays the same.
            const bool xDep = !(ratiosSameAB_ && (s.morphY <= 0.0f || ratiosSameAll_));
            const bool yDep = s.morphY > 0.0f && !ratiosSameAll_;
            const float lk[2] = {xDep ? s.morphF : 0.0f, yDep ? s.morphY : 0.0f};
            const bool keep = needsLr(s) && s.blurK <= 0.0f;
            c.lrSame[f] = (uint8_t)(keep && !first && lk[0] == v.lrKey[0] && lk[1] == v.lrKey[1]);
            v.lrKey[0] = keep ? lk[0] : -9.0f;
            v.lrKey[1] = keep ? lk[1] : -9.0f;
            c.span[f] = (uint8_t)span;
            v.rampLeft = span;
            full = s;
        }
        if (d != VoiceCtrl::kKeep) std::memcpy(v.pitchNow, cur, sizeof(cur));
        c.dirty[f] = d;
        // The level ramp this frame is part of
        if (v.rampLeft > 0)
        {
            c.rampInv[f] = 1.0f / (float)(frameLen(f) + (v.rampLeft - 1) * kCtrl);
            c.rampEnd[f] = (uint8_t)(v.rampLeft == 1);
            --v.rampLeft;
        }
        else { c.rampInv[f] = 0.0f; c.rampEnd[f] = 1; }
    }
}

} // namespace ncs

#endif // NOCTO_SYNTH_LAYERS_H
