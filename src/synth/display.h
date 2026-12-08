// display.h - the display read-outs (CPU, voices, levels, spectrum, trace) and the helper thread.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_DISPLAY_H
#define NOCTO_SYNTH_DISPLAY_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// Display parameters (meters, traces, CPU readouts)
// =========================================================================================
inline void NoctoSynth::setDisplay(int index, float plain) { tOwnDisplayWrite = true; set(index, plain); tOwnDisplayWrite = false; }

inline void NoctoSynth::updateDisplays(int n, uint64_t elapsedNs)
{
    const float blockSec = (float)n / fs_;
    const double busy = (double)elapsedNs * 1e-9;
    winTime_ += blockSec;
    winBusy_ += busy;
    const double load = busy / (double)blockSec;
    if (load > winPeak_) winPeak_ = load;
    if (winTime_ >= 0.25)
    {
        const uint64_t wb = workerBusyNs_.load(std::memory_order_relaxed);
        const double workerSec = (double)(wb - lastWorkerBusy_) * 1e-9;
        lastWorkerBusy_ = wb;
        loadShown_ = (float)(100.0 * winBusy_ / winTime_);
        peakShown_ = (float)(100.0 * winPeak_);
        cpuShown_ = (float)(100.0 * (winBusy_ + workerSec) / winTime_);
        partialsShown_ = partialSamples_ > 0 ? (float)(partialAccum_ / (double)partialSamples_) : 0.0f;
        winTime_ = winBusy_ = winPeak_ = 0.0;
        partialAccum_ = 0.0;
        partialSamples_ = 0;
    }

    // LFO displays: the newest voice's LFOs; the instance's own LFOs while no note sounds.
    const float l1 = 0.5f + 0.5f * (lfoShowValid_ ? lfoShow_[0] : gLfoOut_[0]);
    const float l2 = 0.5f + 0.5f * (lfoShowValid_ ? lfoShow_[1] : gLfoOut_[1]);

    const float decay = std::exp(-blockSec / 0.3f);
    meterLevel_ = blockPeak_ > meterLevel_ * decay ? blockPeak_ : meterLevel_ * decay;
    haloMeter_ = haloPeak_ > haloMeter_ * decay ? haloPeak_ : haloMeter_ * decay;
    delayMeter_ = delayPeak_ > delayMeter_ * decay ? delayPeak_ : delayMeter_ * decay;
    revMeter_ = revPeak_ > revMeter_ * decay ? revPeak_ : revMeter_ * decay;
    haloPeak_ = delayPeak_ = revPeak_ = 0.0f;
    // Cloud Now flickers: a new random height once per grain, so the display moves with the grains.
    cloudClock_ += blockSec;
    if (cloudClock_ >= grainSec_)
    {
        cloudClock_ = cloudClock_ >= 2.0f * grainSec_ ? 0.0f : cloudClock_ - grainSec_;
        cloudRng_ = cloudRng_ * 1664525u + 1013904223u;
        cloudFlicker_ = 0.55f + 0.45f * (float)(cloudRng_ >> 8) * (1.0f / 16777216.0f);
    }
    // ... and eases toward it (about 90 ms), so the picture swells and thins instead of jumping.
    cloudEase_ += (cloudFlicker_ - cloudEase_) * (1.0f - std::exp(-blockSec / 0.09f));

    // Output trace: the loudest sample since the helper thread last took a step.
    float tp = traceTaken_.exchange(false, std::memory_order_relaxed) ? 0.0f : tracePeak_.load(std::memory_order_relaxed);
    if (blockPeak_ > tp) tp = blockPeak_;
    tracePeak_.store(tp, std::memory_order_relaxed);

    if (displayHold_ > 0) { displayHold_ -= n; return; }

    int voices = 0;
    for (const Voice& v : voices_) voices += v.active ? 1 : 0;
    const float db = 20.0f * std::log10(meterLevel_ + 1e-9f);
    setDisplay(kDOut, clampf((db + 60.0f) / 60.0f, 0.0f, 1.0f));
    setDisplay(kDLfo1, l1);
    setDisplay(kDLfo2, l2);
    // Morph Now / Bright Now: the newest voice's values with modulation (matrix, mod wheel,
    // velocity), so the screen breathes; the knob values while no note sounds.
    setDisplay(kDMorph, lfoShowValid_ ? morphShow_ : smooth_[smMorph]);
    setDisplay(kDBright, ((lfoShowValid_ ? brightShow_ : smooth_[smBright]) + 1.0f) * 0.5f);
    setDisplay(kDVoices, (float)voices);
    // Step Now: the pattern step that is playing (1..16), 0 while no pattern runs.
    const bool stepping = patMode_ > kPmOff && (patLocked_ || patRunning_) && (patMode_ == kPmGate || patActive_);
    setDisplay(kDStep, stepping ? (float)(patIdx_ + 1) : 0.0f);
    // Step Glow: the same step with how far into it the pattern is, as a film-strip frame number.
    {
        int frame = 0;
        if (stepping)
        {
            const int len = patStepLen_ > 0 ? patStepLen_ : 1;
            int sub = (int)((int64_t)patSince_ * kStepGlowSub / len);
            sub = sub < 0 ? 0 : (sub >= kStepGlowSub ? kStepGlowSub - 1 : sub);
            frame = 1 + patIdx_ * kStepGlowSub + sub;
        }
        setDisplay(kDStepGlow, (float)frame / (float)(kStepGlowFrames - 1));
    }
    // The signature layers and the envelopes: the newest voice's values; the knob values (or rest)
    // while no note sounds.
    const bool live = lfoShowValid_;
    setDisplay(kDMorphY, live ? morphYShow_ : smooth_[smMorphY]);
    setDisplay(kDScan, live ? scanShow_ : smooth_[smScan]);
    setDisplay(kDCloud, live ? cloudShow_ * cloudEase_ : 0.0f);
    // Ascend Now: frame 0 of its picture is "off", so a running Ascend stays in frames 1..99 and
    // never flashes the off picture when its cycle wraps.
    {
        float a = 0.0f;
        if (live && ascend_ != kAscOff)
        {
            int f = (int)(clampf(ascShow_, 0.0f, 1.0f) * (float)(kAscendFrames - 1));
            f = f >= kAscendFrames - 1 ? 0 : f;
            a = (float)(1 + f) / (float)(kAscendFrames - 1);
        }
        setDisplay(kDAscend, a);
    }
    setDisplay(kDAmpEnv, live ? clampf(lastSrc_[kMsAmpEnv], 0.0f, 1.0f) : 0.0f);
    setDisplay(kDEnv2, live ? clampf(lastSrc_[kMsEnv2], 0.0f, 1.0f) : 0.0f);
    auto level = [](float peak) { return clampf((20.0f * std::log10(peak + 1e-9f) + 60.0f) / 60.0f, 0.0f, 1.0f); };
    setDisplay(kDHalo, level(haloMeter_));
    setDisplay(kDDelay, level(delayMeter_));
    setDisplay(kDReverb, level(revMeter_));
    // Mod 1..8 Now: source x via x amount of each MOD slot, for the newest voice (the instance's own
    // sources while no note sounds). 0.5 = nothing, 0 / 1 = full down / up.
    float src[kNumModSrc] = {};
    if (live) std::memcpy(src, lastSrc_, sizeof(src));
    else instanceSources(src, smooth_);
    for (int s = 0; s < kMatrixSlots; ++s)
    {
        float m = 0.0f;
        if (mOn_[s]) m = src[mSrc_[s]] * (mVia_[s] == kMsOff ? 1.0f : src[mVia_[s]]) * mAmt_[s];
        setDisplay(kDMod1 + s, 0.5f + 0.5f * clampf(m, -1.0f, 1.0f));
    }
    setDisplay(kDSwirl, swirlPh_);
    setDisplay(kDLoad, loadShown_);
    setDisplay(kDPeak, peakShown_);
    setDisplay(kDCpu, cpuShown_);
    setDisplay(kDPartials, partialsShown_);
}

// ---- Live spectrum, helper thread ------------------------------------------------------
// 16 log-spaced bands from 40 Hz to 16 kHz, made from what the oscillator bank already holds: each
// partial's target amplitude and its rotation per sample (cos w, sin w). No FFT and nothing in
// process(): the band of a partial is found from sin w / cos w against precomputed edges (no
// transcendental per partial), weighted by its voice's envelope x gain. Unison copies share copy
// 0's spectrum (its power x the number of copies). The noise layer is not included.
inline void NoctoSynth::initSpectrumBands()
{
    const double ratio = (double)kSpecHiHz / (double)kSpecLoHz;
    for (int b = 0; b <= kSpecBands; ++b)
    {   // edge in "x" units: sin w for w <= pi/2, 2 - sin w above (x grows with frequency on 0..pi)
        const double w = 2.0 * 3.141592653589793 * (double)kSpecLoHz * std::pow(ratio, (double)b / kSpecBands) / (double)fs_;
        specEdge_[b] = w >= 3.141592653589793 ? 2.0f : (float)(w <= 1.5707963267948966 ? std::sin(w) : 2.0 - std::sin(w));
    }
    for (int b = 0; b < kSpecBands; ++b)
    {
        const double fc = (double)kSpecLoHz * std::pow(ratio, ((double)b + 0.5) / kSpecBands);
        specTilt_[b] = kSpecTiltDb * (float)std::log2(fc / 1000.0);
    }
}

inline void NoctoSynth::updateSpectrum(float dt)
{
    float pw[kSpecBands] = {};
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        const Voice& v = voices_[vi];
        if (!racyLoad(v.active)) continue;
        const float lv = racyLoad(v.level);
        if (!(lv > 1e-6f)) continue;
        int n = racyLoad(v.count);
        n = n < 0 ? 0 : (n > kMaxPartials ? kMaxPartials : n);
        const int copies = racyLoad(v.copies);
        const float w = lv * lv * (float)(copies < 1 ? 1 : copies);
        const PartialBank& pb = banks_[vi * kMaxUnison];
        const float* amp = reinterpret_cast<const float*>(pb.tgt);
        const float* cr = reinterpret_cast<const float*>(pb.cr);
        const float* ci = reinterpret_cast<const float*>(pb.ci);
        for (int k = 0; k < n; ++k)
        {
            const float a = racyLoad(amp[k]);
            const float p = a * a;
            if (!(p > 1e-14f)) continue;
            const float s = std::fabs(racyLoad(ci[k]));
            const float x = racyLoad(cr[k]) >= 0.0f ? s : 2.0f - s;
            int b = 0;
            for (int step = 8; step > 0; step >>= 1)
                if (b + step < kSpecBands && x >= specEdge_[b + step]) b += step;
            pw[b] += p * w;
        }
    }
    const float g = racyLoad(gain_) * kHeadroom;
    const float fall = dt * 1.6f;                    // a bar falls full scale in about 0.6 s
    for (int b = 0; b < kSpecBands; ++b)
    {
        const float db = 10.0f * std::log10(pw[b] * g * g + 1e-12f) + specTilt_[b] + kSpecBoostDb;
        const float t = clampf((db + kSpecRangeDb) / kSpecRangeDb, 0.0f, 1.0f);
        specShown_[b] = t >= specShown_[b] - fall ? t : specShown_[b] - fall;
        if (!displayHeld()) setDisplay(kDBand1 + b, specShown_[b]);
    }
}

// ---- Output trace, helper thread: a 32-step history of the output peak, newest last ------
inline void NoctoSynth::updateTrace(float dt)
{
    traceClock_ += dt;
    if (traceClock_ < kTraceStepSec) return;
    traceClock_ = traceClock_ >= 2.0f * kTraceStepSec ? 0.0f : traceClock_ - kTraceStepSec;
    const float p = tracePeak_.load(std::memory_order_relaxed);
    traceTaken_.store(true, std::memory_order_relaxed);
    for (int i = 0; i + 1 < kTracePoints; ++i) trace_[i] = trace_[i + 1];
    trace_[kTracePoints - 1] = clampf((20.0f * std::log10(p + 1e-9f) + kTraceRangeDb) / kTraceRangeDb, 0.0f, 1.0f);
    for (int i = 0; i < kTracePoints; ++i)
        if (!displayHeld()) setDisplay(kDTrace1 + i, trace_[i]);
}

// Helper thread (not the audio thread): computes the spectrum and trace, tells the MPC which
// display parameters changed, and loads the patch chosen on the BROWSE page (browseTick).
inline void NoctoSynth::notifierMain(void* self) { static_cast<NoctoSynth*>(self)->notifierLoop(); }
// After a project / preset load the host has just written the saved display values (spectrum
// and trace too). The audio thread already leaves its display values alone for 0.5 s (displayHold_);
// the helper thread now does the same, so a host reading them back right after the load gets what
// it wrote. Checked before every write, so a load during a helper frame is not overwritten.
inline bool NoctoSynth::displayHeld() const
{
    const uint64_t t = hostDisplayNs_.load(std::memory_order_acquire);
    return t != 0 && ncs::nowNs() - t < 500000000ull;
}

inline void NoctoSynth::notifierLoop()
{
    while (!notifierQuit_.load(std::memory_order_acquire))
    {
        const int r = getInt(kAnimRate);
        const int hz = r == 1 ? 15 : r == 2 ? 30 : r == 3 ? 60 : 0;
        ncs::sleepMs(hz ? 1000 / hz : 20);
        if (notifierQuit_.load(std::memory_order_acquire)) break;
        browseTick();
        macroNamesTick();
        helperNotifyTick();
#if NCS_PROFILE
        profileTick();                               // the Phase 15 test build only (synth/profile.h)
#endif
        if (hz == 0) continue;
        updateSpectrum(1.0f / (float)hz);
        updateTrace(1.0f / (float)hz);
        for (int i = 0; i < kNumDisplay; ++i)
        {
            const float v = getNormalised(kFirstDisplay + i);
            if (v != lastNotified_[i]) { lastNotified_[i] = v; notifyHostParameterChanged(kFirstDisplay + i); }
        }
        for (int i = 0; i < kNumDisplay2; ++i)
        {
            const float v = getNormalised(kFirstDisplay2 + i);
            if (v != lastNotified2_[i]) { lastNotified2_[i] = v; notifyHostParameterChanged(kFirstDisplay2 + i); }
        }
    }
}

} // namespace ncs

#endif // NOCTO_SYNTH_DISPLAY_H
