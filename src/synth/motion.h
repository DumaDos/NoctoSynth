// motion.h - modulation: the LFO shapes (Chaos and Turing with Mutate too), the instance's own two
// LFOs, the mod matrix with the macro routes, and the note-start scalers.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_MOTION_H
#define NOCTO_SYNTH_MOTION_H

#include "synth/plugin.h"

namespace ncs {

// Bipolar LFO value (-1..1) from an LFO's state.
inline float NoctoSynth::lfoValue(int shape, const LfoState& s)
{
    const float ph = s.ph;
    switch (shape)
    {
        case kLfoSine:    return std::sin(2.0f * kPi * ph);
        case kLfoTri:     return ph < 0.25f ? 4.0f * ph : (ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f);
        case kLfoSawUp:   return 2.0f * ph - 1.0f;
        case kLfoSawDown: return 1.0f - 2.0f * ph;
        case kLfoSquare:  return ph < 0.5f ? 1.0f : -1.0f;
        case kLfoSH:
        case kLfoTuring:  return s.held;
        case kLfoChaos:   return clampf(s.cx * (1.0f / 20.0f), -1.0f, 1.0f);
        default:          return s.prev + (s.held - s.prev) * (0.5f - 0.5f * std::cos(kPi * ph));   // Smooth
    }
}

// Chaos: the Lorenz attractor (sigma 10, rho 28, beta 8/3), the textbook chaotic system. Its x
// coordinate swings smoothly from side to side and never repeats. One trip round a lobe takes about
// 0.75 of its own time units; that is one LFO cycle here, so it moves at about the LFO rate.
// Integrated in steps of at most 0.01 (plain Euler is stable there); the point is put back if it
// ever leaves the attractor's box.
inline void NoctoSynth::chaosAdvance(LfoState& s, float cycles)
{
    const float tau = cycles * 0.75f;
    int n = (int)(tau * 100.0f) + 1;
    if (n > 8) n = 8;
    float h = tau / (float)n;
    if (h > 0.01f) h = 0.01f;
    float x = s.cx, y = s.cy, z = s.cz;
    for (int i = 0; i < n; ++i)
    {
        const float dx = 10.0f * (y - x), dy = x * (28.0f - z) - y, dz = x * y - 2.6666667f * z;
        x += h * dx; y += h * dy; z += h * dz;
    }
    if (!(std::fabs(x) < 40.0f && std::fabs(y) < 60.0f && z > -10.0f && z < 90.0f)) { x = 1.0f; y = 1.0f; z = 20.0f; }
    s.cx = x; s.cy = y; s.cz = z;
}

// A start point near the attractor, different for every note (r1, r2 in -1..1), never on the axis
// x = y = 0 (a point there would fall straight to the centre and stay).
inline void NoctoSynth::chaosSeed(LfoState& s, float r1, float r2)
{
    s.cx = (r1 < 0.0f ? -1.0f : 1.0f) * (2.0f + 6.0f * std::fabs(r1));
    s.cy = s.cx * 1.2f;
    s.cz = 15.0f + 10.0f * std::fabs(r2);
}

// Turing: two loops of 16 random steps, one per LFO. They start from fixed values, so with Mutate
// at 0 a sound always plays the same figure.
inline void NoctoSynth::initTuring()
{
    uint32_t r = 0x7F4A7C15u;
    for (int l = 0; l < 2; ++l)
        for (int i = 0; i < kTuringSteps; ++i)
        {
            r = r * 1664525u + 1013904223u;
            turing_[l][i] = (float)(int32_t)r * 4.656612873e-10f;
        }
    for (int l = 0; l < 2; ++l)
    {
        gLfo_[l] = LfoState();
        gLfo_[l].held = gLfo_[l].prev = turing_[l][0];
        chaosSeed(gLfo_[l], 0.4f + 0.3f * (float)l, 0.5f);
    }
}

// The instance's own LFOs, once per control frame. A synced LFO follows the song position while
// the transport plays; otherwise it runs free (at the tempo, or at the Rate in Hz).
// Each step of a Turing LFO may rewrite the loop step it lands on: Mutate is the chance.
inline void NoctoSynth::globalLfos(int f, int flen)
{
    for (int l = 0; l < 2; ++l)
    {
        LfoState& g = gLfo_[l];
        const int shape = lfoShape_[l];
        const float cycles = lfoSync_[l] ? (float)flen / fs_ * bpm_ / 60.0f / lfoBeats_[l] : lfoRate_[l] * (float)flen / fs_;
        float ph;
        int step = g.step;
        bool wrapped;
        if (lfoSync_[l] && ppqValid_)
        {
            const double ppq = ppq0_ + (double)(blockPos_ + f * kCtrl) / (double)fs_ * (double)bpm_ / 60.0;
            const double c = ppq / (double)lfoBeats_[l], fl = std::floor(c);
            ph = (float)(c - fl);
            step = (int)((long long)fl & (kTuringSteps - 1));
            wrapped = ph < g.ph || step != g.step;
        }
        else
        {
            ph = g.ph + cycles;
            wrapped = ph >= 1.0f;
            if (wrapped) { ph -= std::floor(ph); step = (step + 1) & (kTuringSteps - 1); }
        }
        if (wrapped)
        {
            g.prev = g.held;
            g.step = step;
            if (shape == kLfoTuring)
            {
                if (mutate_ > 0.0f && 0.5f + 0.5f * globalRand() < mutate_) turing_[l][step] = globalRand();
                g.held = turing_[l][step];
            }
            else g.held = globalRand();
        }
        g.ph = ph;
        if (shape == kLfoChaos) chaosAdvance(g, cycles);
        fLfoG_[f][l] = lfoValue(shape, g);
    }
}

// One voice's free-running LFO: advance by `cycles` and return its value.
inline float NoctoSynth::voiceLfo(Voice& v, int l, float cycles)
{
    LfoState& s = v.lfo[l];
    const int shape = lfoShape_[l];
    s.ph += cycles;
    if (s.ph >= 1.0f)
    {
        s.ph -= std::floor(s.ph);
        s.prev = s.held;
        if (shape == kLfoTuring) { s.step = (s.step + 1) & (kTuringSteps - 1); s.held = turing_[l][s.step]; }
        else s.held = voiceRand(v);
    }
    if (shape == kLfoChaos) chaosAdvance(s, cycles);
    return lfoValue(shape, s);
}

// Free LFOs restart with every note: phase 0, the Turing loop at step 1, Chaos from a new point.
inline void NoctoSynth::lfoRestart(Voice& v)
{
    for (int l = 0; l < 2; ++l)
    {
        LfoState& s = v.lfo[l];
        s.ph = 0.0f;
        s.step = 0;
        s.prev = s.held;
        s.held = lfoShape_[l] == kLfoTuring ? turing_[l][0] : voiceRand(v);
        const float r1 = voiceRand(v), r2 = voiceRand(v);
        chaosSeed(s, r1, r2);
    }
}

// Sources that are the same for every voice: wheel, aftertouch, bend, CC74 and the macros.
// Step is the level of the pattern step that is playing, smoothed by Pat Smooth (a note the pattern
// started reads its own step's level instead, see prepareVoice). Orbit X and Orbit Y are per voice.
inline void NoctoSynth::instanceSources(float* src, const float* sm) const
{
    src[kMsStep] = patStepSm_;
    src[kMsAT] = sm[smAT];
    src[kMsMW] = sm[smMW];
    src[kMsBend] = bendRaw_;
    src[kMsCC74] = sm[smCC74];
    for (int i = 0; i < kMacros; ++i) src[kMsMacro1 + i] = sm[smMacro1 + i];
}

// Mod matrix: sums each route's source x via x amount into the destinations. Routes 0..7 are the
// MOD slots; 8..15 are the macro routes (Macro n to its Dest A and Dest B).
inline void NoctoSynth::matrix(const float* src, float* dst) const
{
    for (int s = 0; s < kMatrixRoutes; ++s)
    {
        if (!mOn_[s]) continue;
        const float via = mVia_[s] == kMsOff ? 1.0f : src[mVia_[s]];
        dst[mDst_[s]] += src[mSrc_[s]] * via * mAmt_[s];
    }
}

// Note-start scalers. The destinations Attack, Decay, Release (the amp envelope's times), Bloom,
// Glide and Pitch Env scale those settings, and are read once here, when a note starts (Glide on
// every new note, legato slides included). Sources that have not moved yet (the envelopes and the
// LFOs) count as 0. Times: x 1/16 .. x 16; Bloom, Glide and Pitch Env: x 0 .. x 2.
inline void NoctoSynth::noteStartMods(Voice& v, bool newNote)
{
    float M[kNumModDst] = {};
    if (anyMatrix_ && !v.bench)
    {
        float S[kNumModSrc] = {};
        S[kMsVel] = v.vel01;
        S[kMsKey] = (v.targetNote + transpose_ - 60.0f) * (1.0f / 64.0f);
        S[kMsRand] = v.rnd;
        S[kMsPolyAT] = v.polyAT;
        instanceSources(S, smooth_);
        if (v.patVoice) S[kMsStep] = v.stepLvl;
        matrix(S, M);
    }
    // Glide, or Pat Smooth's glide when a pattern step starts the note (the longer of the two).
    const float gm = v.bench ? 0.0f : glideNowMs() * clampf(1.0f + M[kMdGlide], 0.0f, 2.0f);
    v.glideCoef = gm <= 0.5f ? 1.0f : 1.0f - std::exp(-(float)kCtrl / (gm * 0.001f * fs_ * 0.25f));
    if (!newNote) return;
    v.envScale[0] = std::exp2(4.0f * clampf(M[kMdAttack], -1.0f, 1.0f));
    v.envScale[1] = std::exp2(4.0f * clampf(M[kMdDecay], -1.0f, 1.0f));
    v.envScale[2] = std::exp2(4.0f * clampf(M[kMdRelease], -1.0f, 1.0f));
    v.bloomScale = clampf(1.0f + M[kMdBloom], 0.0f, 2.0f);
    v.strumScale = clampf(1.0f + M[kMdStrum], 0.0f, 2.0f);
    v.pitchEnvScale = clampf(1.0f + M[kMdPitchEnv], 0.0f, 2.0f);
    setAmpEnv(v);
}

} // namespace ncs

#endif // NOCTO_SYNTH_MOTION_H
