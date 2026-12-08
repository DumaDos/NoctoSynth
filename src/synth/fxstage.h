// fxstage.h - the FX chain after the voices. Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_FXSTAGE_H
#define NOCTO_SYNTH_FXSTAGE_H

#include "synth/plugin.h"

namespace ncs {

// -----------------------------------------------------------------------------------------
// FX stage: once per instance, in place, on the audio thread after the voice mix, the pattern
// gate and the Halo, before Volume. Order:
//
//   Drive -> Lo-fi -> Ensemble -> Delay -> Reverb -> Low Cut -> High Cut -> Width (+ Mono Bass)
//
// A stage whose amount / mix is 0 (or whose knob stands on Off) is skipped, after a 6 ms
// crossfade to its input; a stage that comes back on starts from cleared state (no stale tail).
// Drive Type, Ens Mode and Delay Mode cannot be changed inside a running stage without a jump,
// so a change fades the stage out, switches, and fades it back in (about 12 ms in all; the
// delay's echoes start again).
// Every stage is prepared for the host's sample rate (prepareFx, from prepare()).
// -----------------------------------------------------------------------------------------
inline void NoctoSynth::prepareFx()
{
    drive_.prepare(fs_); lofi_.prepare(fs_); ens_.prepare(fs_); delay_.prepare(fs_); reverb_.prepare(fs_);
    lowCut_.prepare(fs_); highCut_.prepare(fs_); width_.prepare(fs_);
}

inline void NoctoSynth::fxStage(float* l, float* r, int len)
{
    // FX destinations are per instance: renderSub worked the matrix out for them (instMod_).
    const float* m = instMod_;
    const FxParams& p = fxp_;

    // Drive
    const float drive = clampf(p.drive + m[kMdDrive], 0.0f, 1.0f);
    const bool driveOn = drive > 0.0f && p.driveMix > 0.0f;
    if (fxSnap_ || !fxOn_[kFxDrive]) driveTypeNow_ = p.driveType;
    if (driveOn) { fxLast_[kFxDrive] = drive; fxLastMix_ = p.driveMix; }
    runStage(kFxDrive, driveOn && p.driveType == driveTypeNow_, l, r, len, [&](float* a, float* b, int n) {
        drive_.process(a, b, n, fxLast_[kFxDrive], driveTypeNow_, p.driveTone, fxLastMix_); });

    // Lo-fi
    const float crush = clampf(m[kMdLofi], -1.0f, 1.0f);
    const float bits = clampf(p.bits - 12.0f * crush, 2.0f, 24.0f);
    const float rate = clampf(p.rate * std::exp2(-4.0f * crush), 500.0f, fs_);
    runStage(kFxLofi, bits < 23.99f || rate < fs_ * 0.999f || p.wow > 0.0f || p.lnoise > 0.0f, l, r, len,
             [&](float* a, float* b, int n) { lofi_.process(a, b, n, bits, rate, p.wow, p.lnoise); });

    // Ensemble
    const float eMix = clampf(p.ensMix + m[kMdEnsMix], 0.0f, 1.0f);
    if (fxSnap_ || !fxOn_[kFxEns]) ensModeNow_ = p.ensMode;
    if (eMix > 0.0f) fxLast_[kFxEns] = eMix;         // a stage fading out keeps its last mix
    runStage(kFxEns, eMix > 0.0f && p.ensMode == ensModeNow_, l, r, len, [&](float* a, float* b, int n) {
        ens_.process(a, b, n, ensModeNow_, p.ensRate, p.ensDepth, fxLast_[kFxEns]); });

    // Delay
    const float dMix = clampf(p.delayMix + m[kMdDelayMix], 0.0f, 1.0f);
    if (fxSnap_ || !fxOn_[kFxDelay]) delayModeNow_ = p.delayMode;
    if (dMix > 0.0f) fxLast_[kFxDelay] = dMix;
    runStage(kFxDelay, dMix > 0.0f && p.delayMode == delayModeNow_, l, r, len, [&](float* a, float* b, int n) {
        Delay::Settings d;
        d.mode = delayModeNow_;
        d.seconds = p.delayBeats * 60.0f / bpm_;
        d.feedback = clampf(p.delayFb + 0.95f * m[kMdDelayFb], 0.0f, 0.95f);
        d.tone = p.delayTone; d.mix = fxLast_[kFxDelay];
        d.mod = p.delayMod; d.spread = p.delaySpread; d.duck = p.delayDuck;
        delay_.process(a, b, n, d); });

    // Reverb
    const float rMix = clampf(p.revMix + m[kMdRevMix], 0.0f, 1.0f);
    if (rMix > 0.0f) fxLast_[kFxReverb] = rMix;
    runStage(kFxReverb, rMix > 0.0f, l, r, len, [&](float* a, float* b, int n) {
        Reverb::Settings s;
        // Rev Decay as a matrix destination: +-100 % is the whole knob (0.3 .. 30 s), as a factor on
        // the knob's time. Freeze is the knob's own top position only.
        const float mDec = clampf(m[kMdRevDecay], -1.0f, 1.0f);
        s.decay = mDec == 0.0f ? p.revDecay : clampf(p.revDecay * std::exp2(6.644f * mDec), 0.3f, 30.0f);
        s.freeze = p.revFreeze;
        s.size = p.revSize; s.damp = p.revDamp; s.mix = fxLast_[kFxReverb];
        s.predelay = p.revPre; s.mod = p.revMod; s.shimmer = p.revShimmer; s.lowCut = p.revLowCut;
        reverb_.process(a, b, n, s); });

    // Low Cut and High Cut (each off at the end of its knob)
    const bool lowOn = p.lowCut > 20.5f, highOn = p.highCut < 19990.0f;
    if (lowOn) fxLast_[kFxLowCut] = p.lowCut;        // a filter fading out keeps its last cutoff
    if (highOn) fxLast_[kFxHighCut] = p.highCut;
    runStage(kFxLowCut, lowOn, l, r, len, [&](float* a, float* b, int n) { lowCut_.process(a, b, n, fxLast_[kFxLowCut], true); });
    runStage(kFxHighCut, highOn, l, r, len, [&](float* a, float* b, int n) { highCut_.process(a, b, n, fxLast_[kFxHighCut], false); });

    // Width and Mono Bass
    runStage(kFxWidth, std::fabs(p.width - 1.0f) > 1e-4f || p.monoBass >= 40.0f, l, r, len,
             [&](float* a, float* b, int n) { width_.process(a, b, n, p.width, p.monoBass); });
    fxSnap_ = false;
    // Delay Now / Reverb Now (display.h): the loudest wet sample of this sub-block.
    const float dp = delay_.takePeak(), rp = reverb_.takePeak();
    if (dp > delayPeak_) delayPeak_ = dp;
    if (rp > revPeak_) revPeak_ = rp;
}

// One FX stage, in place. A stage that turns on or off crossfades between its input and its
// output over kFxXfadeSec (it keeps running with its last settings while it fades out), so a mix
// or amount jumping to or from 0 does not click. Right after a hard reset (fxSnap_) the input is
// silent and stages switch at once. A stage that comes back on after it has fully faded out starts
// from cleared state (no stale tail).
template <typename F> inline void NoctoSynth::runStage(int i, bool want, float* l, float* r, int len, F&& proc)
{
    if (fxSnap_) fxX_[i] = want ? 1.0f : 0.0f;
    if (!want && fxX_[i] <= 0.0f) { fxOn_[i] = false; return; }
    if (!fxOn_[i])
    {
        switch (i)                                    // switched on while sound plays: the delay lines'
        {                                             // input fades in too (no step in the wet path)
            case kFxDrive: drive_.reset(); break;
            case kFxLofi: lofi_.reset(); break;
            case kFxEns: ens_.reset(); if (!fxSnap_) ens_.startFadeIn(); break;
            case kFxDelay: delay_.reset(); if (!fxSnap_) delay_.startFadeIn(); break;
            case kFxReverb: reverb_.reset(); if (!fxSnap_) reverb_.startFadeIn(); break;
            case kFxLowCut: lowCut_.reset(); break;
            case kFxHighCut: highCut_.reset(); break;
            default: width_.reset(); break;
        }
        fxOn_[i] = true;
    }
    if (want && fxX_[i] >= 1.0f) { proc(l, r, len); return; }   // fully on: no crossfade
    std::memcpy(fxDryL_, l, sizeof(float) * (size_t)len);
    if (r) std::memcpy(fxDryR_, r, sizeof(float) * (size_t)len);
    proc(l, r, len);
    const float step = (want ? 1.0f : -1.0f) / (kFxXfadeSec * fs_);
    float x = fxX_[i];
    for (int k = 0; k < len; ++k)
    {
        x = clampf(x + step, 0.0f, 1.0f);
        l[k] = fxDryL_[k] + (l[k] - fxDryL_[k]) * x;
        if (r) r[k] = fxDryR_[k] + (r[k] - fxDryR_[k]) * x;
    }
    fxX_[i] = x;
    if (!want && x <= 0.0f) fxOn_[i] = false;
}

} // namespace ncs

#endif // NOCTO_SYNTH_FXSTAGE_H
