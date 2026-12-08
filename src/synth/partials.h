// partials.h - the worker jobs: partial targets (the spectral shaping) and the oscillator bank.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// Per voice, on the control frames the scheduler picks (layers.h, scheduleVoice):
//   Waves A, B, C, D (each read at the Scan position if it is a table) -> Morph and Morph Y
//   (frequencies and amplitudes), A/B Balance -> Formant warp -> Blur -> Cloud's grains ->
//   Stretch, Chord Lock, Drift, Scatter, Shift -> Brightness, Odd/Even, Comb / Vowel / Phaser
//   (loudness kept) -> Decay / Release Tilt, Shimmer, Sweep, LP / HP / BP + resonance, Bloom ->
//   each copy's target amplitude and rotation (the copies: Unison, Stack or Ascend's layers).
// A change of pitch alone only turns the rotations (updateRotations).
// The 8 classes of partials (partial number mod 8) are summed first and panned after (Spread, Swirl).
// Then the hot loop (oscFrame) runs the sines: one rotation and one multiply-add per partial and
// sample, 8 partials per pass, no transcendental functions.
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_PARTIALS_H
#define NOCTO_SYNTH_PARTIALS_H

#include "synth/plugin.h"

namespace ncs {

// A job run by a worker thread is timed, so CPU Total counts the workers' time on this instance.
inline void NoctoSynth::jobEntry(void* self, int job)
{
    NoctoSynth* p = static_cast<NoctoSynth*>(self);
    if (tAudioThread) { p->runJob(job); return; }
    const uint64_t t0 = ncs::nowNs();
    p->runJob(job);
    p->workerBusyNs_.fetch_add(ncs::nowNs() - t0, std::memory_order_relaxed);
}

// Runs on any thread: renders base partials [g0, g1) of one voice, every unison copy, for the
// whole sub-block, into a stereo pair of buffers.
inline void NoctoSynth::runJob(int job)
{
    const Job& j = jobs_[job];
    const VoiceCtrl& c = ctrl_[j.voice];
    float* outL = &jobOut_[(size_t)job * kMaxSub * 2];
    float* outR = outL + kMaxSub;
    int pos = 0, active = 0;
    for (int f = 0; f < nFrames_; ++f)
    {
        const int len = frameLen(f);
        if (c.dirty[f] == VoiceCtrl::kFull) updateTargets(j.voice, job, j.g0, j.g1, f);
        else if (c.dirty[f] == VoiceCtrl::kFreq) updateRotations(j.voice, j.g0, j.g1, f);
        for (int i = 0; i < len; ++i) { outL[pos + i] = 0.0f; outR[pos + i] = 0.0f; }
        // Pan gains: fixed, or (Spread, Swirl or Uni Spread moving, or copies with gains of their
        // own: Ascend, Strum) ramped sample by sample from the frame's start to its end, so a
        // turning picture or a fading copy makes no zipper noise.
        const v4f K0 = splat((float)f / (float)nFrames_), K1 = splat((float)(f + 1) / (float)nFrames_);
        const float rampInv = c.rampInv[f];
        const bool rampEnd = c.rampEnd[f] != 0;
        for (int u = 0; u < c.copies; ++u)
        {
            const PanW& a = c.pan0[u];
            const PanW& b = c.pan1[u];
            PartialBank& pb = banks_[j.voice * kMaxUnison + u];
            if (!c.panMoving && !c.copyGains)
            {
                active += oscFrame(pb, j.g0, j.g1, len, rampInv, rampEnd, b, nullptr, outL + pos, outR + pos);
                continue;
            }
            PanW w0, w1;
            w0.lE = a.lE + (b.lE - a.lE) * K0; w0.lO = a.lO + (b.lO - a.lO) * K0;
            w0.rE = a.rE + (b.rE - a.rE) * K0; w0.rO = a.rO + (b.rO - a.rO) * K0;
            w1.lE = a.lE + (b.lE - a.lE) * K1; w1.lO = a.lO + (b.lO - a.lO) * K1;
            w1.rE = a.rE + (b.rE - a.rE) * K1; w1.rO = a.rO + (b.rO - a.rO) * K1;
            if (c.copyGains)
            {
                const v4f q0 = splat(f == 0 ? c.cg0[u] : c.cg[f - 1][u]), q1 = splat(c.cg[f][u]);
                w0.lE = w0.lE * q0; w0.lO = w0.lO * q0; w0.rE = w0.rE * q0; w0.rO = w0.rO * q0;
                w1.lE = w1.lE * q1; w1.lO = w1.lO * q1; w1.rE = w1.rE * q1; w1.rO = w1.rO * q1;
            }
            active += oscFrame(pb, j.g0, j.g1, len, rampInv, rampEnd, w0, &w1, outL + pos, outR + pos);
        }
        pos += len;
    }
    jobActive_[job] = (float)active / (float)nFrames_;
}

inline v4f NoctoSynth::harmonicRatio(int g)
{
    const float k = (float)(g * 4);
    v4f r = {k + 1.0f, k + 2.0f, k + 3.0f, k + 4.0f};
    return r;
}

// A full refresh (only on the frames scheduleVoice picked): each partial's target amplitude and
// the rotation of each copy. The spectral shaping lives here (see the file header).
inline void NoctoSynth::updateTargets(int vi, int job, int g0, int g1, int f)
{
    const VoiceCtrl& c = ctrl_[vi];
    const Spec& s = c.spec[f];
    PartialAux& ax = aux_[vi];
    // The four waves: A and B along the bottom, C and D along the top. A wave whose share is 0
    // is not read at all (at Morph Y 0 that is both C and D).
    const float ma = s.morphA, my = s.morphY;
    const float share[4] = {(1.0f - ma) * (1.0f - my), ma * (1.0f - my), (1.0f - ma) * my, ma * my};
    WaveTap tap[4];
    for (int i = 0; i < 4; ++i) if (share[i] > 0.0f) tap[i] = tapWave(*wave_[i], s.scan);   // tables: the two frames around Scan
    const bool useY = my > 0.0f;
    const v4f F0 = splat(s.f0), MF = splat(s.morphF), MY = splat(my), W = splat(twoPiOverFs_), PI = splat(kPi);
    const bool wide = s.wide != 0;
    // Partials fade out towards Nyquist and below 20 Hz. Copies close together (Detune) share one
    // limit; copies far apart (Stack, Ascend) each have their own.
    const v4f topHz = splat(0.49f * fs_), topInv = splat(1.0f / (0.04f * fs_));
    const v4f hiEdge = splat(0.49f * fs_ / s.maxDet), hiInv = splat(s.maxDet / (0.04f * fs_));
    const v4f hiAny = splat(0.49f * fs_ / s.minDet), loAny = splat(8.0f / s.maxDet);
    const v4f loEdge = splat(8.0f), loInv = splat(1.0f / 12.0f), nyquist = splat(0.5f * fs_), one = splat(1.0f);
    const bool oddEven = s.oddG != 1.0f || s.evenG != 1.0f;
    const bool freqSame = c.freqSame[f] != 0;
    const bool shapeOn = s.bright != 0.0f || oddEven || s.warp || s.filter >= kFiltComb;
    const bool blur = s.blurK > 0.0f;
    const bool cloud = s.cloud > 0.0f;
    const bool scatter = cloud && s.scatter > 0.0f;
    const ChordSet* lock = s.lock > 0.0f ? &chords_.get(s.chord) : nullptr;
    const bool freqLog = s.stretch != 0.0f || s.drift > 0.0f || lock || scatter;
    const bool needLr = needsLr(s);
    const bool lrSame = c.lrSame[f] != 0;
    const v4f parity = {s.oddG, s.evenG, s.oddG, s.evenG}, parity0 = {1.0f, s.evenG, s.oddG, s.evenG};
    const v4f uni = splat(s.uniGain);
    float sumB = 0.0f, sumA = 0.0f;
    for (int g = g0; g < g1; ++g)
    {
        // --- the four waves, morphed: tuning first ---
        const v4f rA = wave_[0]->ratio[g], rB = wave_[1]->ratio[g];
        v4f ratio = rA + (rB - rA) * MF;
        if (useY)
        {
            const v4f rC = wave_[2]->ratio[g], rD = wave_[3]->ratio[g];
            ratio += (rC + (rD - rC) * MF - ratio) * MY;
        }
        const v4f fk0 = F0 * ratio;
        v4f amp = vzero();                                // loudness reference
        for (int i = 0; i < 4; ++i) if (share[i] > 0.0f) amp += tapAmp(tap[i], g, fk0) * splat(share[i]);
        v4f ampW = amp;
        if (s.warp)
        {   // Waves whose partials are not numbered harmonics (bells, bars, chords...) are not warped.
            ampW = vzero();
            for (int i = 0; i < 4; ++i)
                if (share[i] > 0.0f) ampW += tapAmpWarped(tap[i], g, fk0, s.fmtInv, s.fmtFac) * splat(share[i]);
        }
        // --- Blur: smooth the amplitude and frequency of every partial over time ---
        v4f ampR = ampW;
        if (blur)
        {
            if (s.init) { ax.bAmp[g] = ampW; ax.bRat[g] = ratio; }
            else
            {
                const v4f K = splat(c.kBlur[f]);
                ax.bAmp[g] += (ampW - ax.bAmp[g]) * K;
                ax.bRat[g] += (ratio - ax.bRat[g]) * K;
            }
            ampR = ax.bAmp[g];
            ratio = ax.bRat[g];
        }
        v4f lr = vzero();                                 // octaves above the fundamental
        if (needLr)
        {
            if (lrSame) lr = ax.lr[g];
            else { lr = ncs::vlog2(ratio); ax.lr[g] = lr; }
        }
        // Silent now and silent after (most of a sine, the top of a dark wave): nothing to do.
        bool silent = true;
        for (int u = 0; u < c.copies; ++u) silent = silent && !ncs::vany(banks_[vi * kMaxUnison + u].amp[g] != vzero());
        if (silent && !blur && !ncs::vany(ampW != vzero()))
        {
            for (int u = 0; u < c.copies; ++u) banks_[vi * kMaxUnison + u].tgt[g] = vzero();
            continue;
        }
        // --- the slow random movers: Shimmer, Drift ---
        if (s.drift > 0.0f || s.shimmer > 0.0f)
        {
            v4u st = ax.rng[g];
            if (s.shimmer > 0.0f)
            {
                st = st * 1664525u + 1013904223u;
                const v4f nz = __builtin_convertvector((v4i)st, v4f) * splat(4.656612873e-10f);
                ax.shim[g] += (nz * splat(c.auxScale[f]) - ax.shim[g]) * splat(c.kShim[f]);
            }
            if (s.drift > 0.0f)
            {
                st = st * 1664525u + 1013904223u;
                const v4f nz = __builtin_convertvector((v4i)st, v4f) * splat(4.656612873e-10f);
                const v4f kd = splat(c.kDrift[f]);
                ax.d1[g] += (nz * splat(c.auxScale[f]) - ax.d1[g]) * kd;
                ax.d2[g] += (ax.d1[g] - ax.d2[g]) * kd;
            }
            ax.rng[g] = st;
        }
        // --- Cloud: every partial fades in and out on its own grain clock. A new grain picks a new
        // length and (Scatter) a new pitch offset, at the moment its level is zero. Cloud Tilt
        // chooses which partials break up most. ---
        v4f cloudGain = one, cloudDepth = vzero();
        if (cloud)
        {
            const v4f r31 = splat(4.656612873e-10f);
            v4u st = ax.rng[g];
            v4f ph = ax.gph[g];
            if (c.cloudInit[f])
            {
                st = st * 1664525u + 1013904223u;
                ph = splat(0.5f) + splat(0.4999f) * __builtin_convertvector((v4i)st, v4f) * r31;
                st = st * 1664525u + 1013904223u;
                ax.glen[g] = splat(1.1f) + splat(0.5f) * __builtin_convertvector((v4i)st, v4f) * r31;
                st = st * 1664525u + 1013904223u;
                ax.gsc[g] = __builtin_convertvector((v4i)st, v4f) * r31;
            }
            else ph += splat(c.cloudStep[f]) * ax.glen[g];
            const v4i wrap = ph >= one;
            if (ncs::vany(wrap))
            {
                ph = ph - ncs::vfloor(ph);
                st = st * 1664525u + 1013904223u;
                ax.glen[g] = ncs::vselect(wrap, splat(1.1f) + splat(0.5f) * __builtin_convertvector((v4i)st, v4f) * r31, ax.glen[g]);
                st = st * 1664525u + 1013904223u;
                ax.gsc[g] = ncs::vselect(wrap, __builtin_convertvector((v4i)st, v4f) * r31, ax.gsc[g]);
            }
            ax.gph[g] = ph;
            ax.rng[g] = st;
            const v4f x = ncs::vclamp01(lr * splat(1.0f / 6.0f));        // 0 at the fundamental .. 1 six octaves up
            const v4f tw = s.cloudTilt >= 0.0f ? one - splat(s.cloudTilt) * (one - x) : one + splat(s.cloudTilt) * x;
            cloudDepth = splat(s.cloud) * tw;
            const v4f q = ph * (one - ph);
            cloudGain = (one - cloudDepth) + cloudDepth * splat(kCloudNorm * 16.0f) * q * q;
        }
        // --- frequency: Stretch, Chord Lock, Drift, Scatter, then Shift ---
        v4f rE = ratio, lfk = vzero();
        bool haveLfk = false;
        if (freqLog)
        {
            v4f lf = lr * splat(1.0f + s.stretch);
            if (lock)
            {   // Each overtone moves towards the nearest chord tone. The fundamental never moves.
                const v4f d = s.lockRoot < 0.0f ? lf : lf + splat(s.lf0 - s.lockRoot);
                const v4f w = ncs::vclamp01((ncs::vabs(lr) - splat(0.2f)) * splat(5.0f)) * splat(s.lock);
                lf += w * chordPull(*lock, d);
            }
            if (s.drift > 0.0f) lf += splat(s.drift * driftNorm_) * ax.d2[g];
            if (scatter) lf += splat(s.scatter) * cloudDepth * ax.gsc[g];
            rE = ncs::vexp2(lf);
            lfk = splat(s.lf0) + lf;
            haveLfk = true;
        }
        else if (needLr) { lfk = splat(s.lf0) + lr; haveLfk = true; }
        ax.rEff[g] = rE;
        v4f fk = F0 * rE;
        if (s.shift != 0.0f) { fk = ncs::vabs(fk + splat(s.shift)); haveLfk = false; }
        // Above every copy's Nyquist limit (or below 8 Hz) and silent: nothing to do either.
        const v4f cullAny = ncs::vclamp01((hiAny - fk) * hiInv) * ncs::vclamp01((fk - loAny) * loInv);
        if (silent && !ncs::vany(cullAny != vzero()))
        {
            for (int u = 0; u < c.copies; ++u) banks_[vi * kMaxUnison + u].tgt[g] = vzero();
            continue;
        }
        const v4f cull = wide ? ncs::vclamp01((topHz - fk) * topInv) * ncs::vclamp01((fk - loEdge) * loInv)
                              : ncs::vclamp01((hiEdge - fk) * hiInv) * ncs::vclamp01((fk - loEdge) * loInv);
        // --- Brightness, Odd/Even, Comb / Vowel / Phaser (+ the formant warp above): loudness kept ---
        v4f shape = one;
        if (s.bright != 0.0f) shape = ncs::vexp2(splat(s.bright) * lr);
        if (oddEven) shape = shape * (g == 0 ? parity0 : parity);
        // --- everything else, in log2 gain (G) and linear gain (lin) ---
        v4f G = vzero(), lin = one;
        bool anyG = false;
        const v4f lrc = ncs::vmax(lr, vzero());
        if (s.tiltG != 0.0f) { G = ncs::vmin(ncs::vmax(splat(s.tiltG) * lrc, splat(-20.0f)), splat(2.0f)); anyG = true; }
        if (s.shimmer > 0.0f)                               // flicker; the fundamental is spared
        {
            const v4f d = splat(s.shimmer) * ncs::vclamp01(lrc);
            G += d * (splat(shimNorm_) * ax.shim[g] - d * splat(0.6931472f));   // - d^2 ln 2: same mean power
            anyG = true;
        }
        if (s.sweepD > 0.0f)
        {
            const v4f u = (lr - splat(s.sweepPos)) * splat(1.0f / 0.6f);
            G += splat(s.sweepD) * (splat(1.5f) / (one + u * u) - splat(0.5f));
            anyG = true;
        }
        if (s.filter != kFiltOff)
        {
            if (!haveLfk) lfk = ncs::vlog2(fk);
            const v4f u = lfk - splat(s.lfc);
            const float reso = s.reso;
            switch (s.filter)
            {
                case kFiltLP: G -= splat(0.5f) * ncs::vsoftplus2(splat(8.0f) * u); anyG = true; break;
                case kFiltHP: G -= splat(0.5f) * ncs::vsoftplus2(splat(-8.0f) * u); anyG = true; break;
                case kFiltBP:
                {
                    const v4f hw = splat(1.0f - 0.8f * reso);
                    G -= splat(0.5f) * (ncs::vsoftplus2(splat(8.0f) * (u - hw)) + ncs::vsoftplus2(splat(-8.0f) * (u + hw)));
                    anyG = true;
                    break;
                }
                case kFiltComb:
                {
                    const v4f x = fk * splat(s.combInv);
                    const v4f fr = x - ncs::vfloor(x);
                    v4f sn, cs;
                    ncs::vsincos0pi(splat(2.0f * kPi) * ncs::vabs(fr - splat(0.5f)), sn, cs);
                    const v4f cc = (one - cs) * splat(0.5f);     // (1 + cos(2 pi f / cutoff)) / 2
                    const v4f c4 = cc * cc * cc * cc;
                    const v4f sharp = cc + (c4 - cc) * splat(reso);
                    const float depth = 0.75f + 0.25f * reso;
                    shape = shape * (splat(1.0f - depth) + splat(depth) * sharp);
                    break;
                }
                case kFiltVowel:
                {
                    v4f vg = splat(0.04f);
                    static const float kG[3] = {1.0f, 0.6f, 0.3f};
                    for (int k = 0; k < 3; ++k)
                    {
                        const v4f x = (fk - splat(s.vf[k])) * splat(s.vw[k]);
                        vg += splat(kG[k]) / (one + x * x);
                    }
                    shape = shape * vg;
                    break;
                }
                default:                                    // Phaser: 4 notches, 0.6 octave apart
                {
                    const v4f wInv = splat(1.0f / (0.15f - 0.1f * reso));
                    const v4f d = splat(0.6f + 0.35f * reso);
                    for (int k = 0; k < 4; ++k)
                    {
                        const v4f x = (u - splat(0.6f * (float)k)) * wInv;
                        shape = shape * (one - d / (one + x * x));
                    }
                    break;
                }
            }
            if (reso > 0.0f && s.filter <= kFiltBP)         // resonance: a peak at the cutoff
            {
                const v4f x = u * splat(1.0f / (0.3f - 0.2f * reso));
                G += splat(3.0f * reso) / (one + x * x);
            }
        }
        if (shapeOn)
        {
            const v4f o = amp * cull, h = ampW * shape * cull;
            sumB += ncs::vhsum(o * o);
            sumA += ncs::vhsum(h * h);
        }
        if (s.atkK != 0.0f)                                 // Bloom: partials come in one after another
        {
            const v4f octs = s.atkK > 0.0f ? ncs::vmin(lrc, splat(8.0f)) : ncs::vmax(splat(4.0f) - lrc, vzero());
            const v4f T = splat(std::fabs(s.atkK)) * octs;
            const v4f x = ncs::vclamp01(splat(s.tOn) / ncs::vmax(T, splat(1e-4f)));
            lin = lin * x * x * (splat(3.0f) - splat(2.0f) * x);   // eases in and out: a late partial really is late
        }
        const v4f gain = anyG ? ncs::vexp2(ncs::vmax(ncs::vmin(G, splat(3.0f)), splat(-40.0f))) * lin : lin;
        v4f base = ampR * shape * gain * uni * cloudGain;  // before the Nyquist fade
        if (g * 4 >= c.countTarget) base = vzero();
        const v4f out = base * cull;

        // --- every copy: target amplitude and rotation ---
        for (int u = 0; u < c.copies; ++u)
        {
            PartialBank& pb = banks_[vi * kMaxUnison + u];
            const v4f fu = s.detMul[u] == 1.0f ? fk : fk * splat(s.detMul[u]);
            v4f t = out;
            if (u >= c.copiesTarget) t = vzero();
            else if (wide) t = base * ncs::vclamp01((topHz - fu) * topInv) * ncs::vclamp01((fu - loEdge) * loInv);
            pb.tgt[g] = t;
            const bool silentNow = !ncs::vany(pb.amp[g] != vzero());
            if (silentNow && !ncs::vany(t != vzero())) continue;                  // silent before and after
            if (ncs::vall(fu >= nyquist) && silentNow) continue;                 // silent, above Nyquist
            if (freqSame && !silentNow) continue;                                // sounding: rotation still right
            v4f sn, co;
            ncs::vsincos0pi(ncs::vmin(fu * W, PI), sn, co);
            pb.cr[g] = co;
            pb.ci[g] = sn;
        }
    }
    jobNorm_[job][f][0] = sumB;
    jobNorm_[job][f][1] = sumA;
}

// A pitch-only refresh: the partials keep their levels and their places above the fundamental
// (PartialAux::rEff, from the last full refresh); only the rotations follow the new pitch.
inline void NoctoSynth::updateRotations(int vi, int g0, int g1, int f)
{
    const VoiceCtrl& c = ctrl_[vi];
    const Spec& s = c.spec[f];
    const PartialAux& ax = aux_[vi];
    const v4f F0 = splat(s.f0), W = splat(twoPiOverFs_), PI = splat(kPi);
    for (int g = g0; g < g1; ++g)
    {
        v4f fk = F0 * ax.rEff[g];
        if (s.shift != 0.0f) fk = ncs::vabs(fk + splat(s.shift));
        for (int u = 0; u < c.copies; ++u)
        {
            PartialBank& pb = banks_[vi * kMaxUnison + u];
            if (!ncs::vany(pb.amp[g] != vzero()) && !ncs::vany(pb.tgt[g] != vzero())) continue;
            const v4f fu = s.detMul[u] == 1.0f ? fk : fk * splat(s.detMul[u]);
            v4f sn, co;
            ncs::vsincos0pi(ncs::vmin(fu * W, PI), sn, co);
            pb.cr[g] = co;
            pb.ci[g] = sn;
        }
    }
}

// The hot loop: 8 partials per pass, one control frame, one unison copy. Even groups go to one
// accumulator, odd groups to another, so each lane holds one class of partials (k mod 8); the
// pan gains of the classes then make the stereo output. Returns how many partials were rendered.
// w: the pan gains (wEnd null), or the gains at the start of the frame with wEnd those at its end.
// The levels move towards their targets at (target - level) x rampInv per sample; rampEnd says
// they arrive at the end of this frame (a refresh's ramp may span several frames).
inline int NoctoSynth::oscFrame(PartialBank& pb, int g0, int g1, int len, float rampInv, bool rampEnd, const PanW& w,
                                const PanW* wEnd, float* outL, float* outR)
{
    v4f accE[kCtrl], accO[kCtrl];
    for (int i = 0; i < len; ++i) { accE[i] = vzero(); accO[i] = vzero(); }
    const v4f invLen = splat(1.0f / (float)len), ramp = splat(rampInv);
    const v4f thr = splat(kAmpThreshold);
    int active = 0;
    for (int g = g0; g < g1; g += 2)
    {
        v4f a0 = pb.amp[g], a1 = pb.amp[g + 1];
        const v4f t0 = pb.tgt[g], t1 = pb.tgt[g + 1];
        const v4f loud = ncs::vmax(ncs::vmax(ncs::vabs(a0), ncs::vabs(t0)), ncs::vmax(ncs::vabs(a1), ncs::vabs(t1)));
        if (!ncs::vany(loud > thr)) { pb.amp[g] = t0; pb.amp[g + 1] = t1; continue; }
        active += 8;
        v4f re0 = pb.re[g], im0 = pb.im[g], re1 = pb.re[g + 1], im1 = pb.im[g + 1];
        const v4f c0 = pb.cr[g], s0 = pb.ci[g], c1 = pb.cr[g + 1], s1 = pb.ci[g + 1];
        const v4f d0 = (t0 - a0) * ramp, d1 = (t1 - a1) * ramp;
        for (int i = 0; i < len; ++i)
        {
            const v4f r0 = re0 * c0 - im0 * s0;
            im0 = re0 * s0 + im0 * c0;
            re0 = r0;
            const v4f r1 = re1 * c1 - im1 * s1;
            im1 = re1 * s1 + im1 * c1;
            re1 = r1;
            a0 += d0;
            a1 += d1;
            accE[i] += a0 * im0;
            accO[i] += a1 * im1;
        }
        // Renormalise the phasors (one Newton step towards |z| = 1) so rounding never drifts.
        const v4f n0 = splat(1.5f) - splat(0.5f) * (re0 * re0 + im0 * im0);
        const v4f n1 = splat(1.5f) - splat(0.5f) * (re1 * re1 + im1 * im1);
        pb.re[g] = re0 * n0; pb.im[g] = im0 * n0;
        pb.re[g + 1] = re1 * n1; pb.im[g + 1] = im1 * n1;
        if (rampEnd) { pb.amp[g] = t0; pb.amp[g + 1] = t1; }
        else { pb.amp[g] = a0; pb.amp[g + 1] = a1; }
    }
    if (active && !wEnd)
        for (int i = 0; i < len; ++i)
        {
            outL[i] += ncs::vhsum(accE[i] * w.lE + accO[i] * w.lO);
            outR[i] += ncs::vhsum(accE[i] * w.rE + accO[i] * w.rO);
        }
    else if (active)
    {
        v4f lE = w.lE, lO = w.lO, rE = w.rE, rO = w.rO;
        const v4f dlE = (wEnd->lE - lE) * invLen, dlO = (wEnd->lO - lO) * invLen;
        const v4f drE = (wEnd->rE - rE) * invLen, drO = (wEnd->rO - rO) * invLen;
        for (int i = 0; i < len; ++i)
        {
            lE += dlE; lO += dlO; rE += drE; rO += drO;
            outL[i] += ncs::vhsum(accE[i] * lE + accO[i] * lO);
            outR[i] += ncs::vhsum(accE[i] * rE + accO[i] * rO);
        }
    }
    return active;
}

} // namespace ncs

#endif // NOCTO_SYNTH_PARTIALS_H
