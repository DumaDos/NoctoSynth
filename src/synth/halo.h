// halo.h - the Resonant Halo (DESIGN.md 2.4, item 15): 24 tuned resonators per instance, after the
// voices and the noise layer, before the FX. Part of the NoctoSynth class (see synth/plugin.h).
//
//   feed (the voices in mono, the noise layer's centre, or both)
//     -> soft limiter, stage 1: the feed is turned down while the ring is loud
//     -> 24 band-pass resonators, each tuned to a tone of the Chord built on the Chord Root, each
//        with its own decay (the high ones ring shorter), level (Halo Tone) and pan (Halo Width)
//     -> soft limiter, stage 2: the ring is held under a ceiling
//   out = the fed sound x cos(Halo Mix) + ring x sin(Halo Mix); what is not fed passes unchanged.
//
// A change of Chord or root glides every resonator to its new pitch over the Glide time (at least
// 20 ms), a control frame at a time, so the ring bends instead of clicking. With Halo Mix at 0 and
// the ring faded out, the stage is skipped.
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_HALO_H
#define NOCTO_SYNTH_HALO_H

#include "synth/plugin.h"

namespace ncs {

inline void NoctoSynth::resetHalo()
{
    for (int g = 0; g < kHaloGroups; ++g)
    {
        hz1_[g] = hz2_[g] = vzero();
        hb0_[g] = ha1_[g] = ha2_[g] = vzero();
        hPanL_[g] = hPanR_[g] = splat(1.0f);
    }
    for (int i = 0; i < kHaloRes; ++i) haloLevel_[i] = 0.0f;
    haloEnv_ = 0.0f;
    haloFeedGain_ = haloOutGain_ = 1.0f;
    haloMixNow_ = 0.0f;
    haloGlideLeft_ = 0;
    haloChordWas_ = -1;
    haloRootWas_ = -1.0f;
    haloKey_[0] = -1.0f;
    haloFresh_ = true;
    haloOn_ = false;
}

// The pitches the resonators should have for the current Chord and root.
//   Chord shapes: the chord's notes upwards from a low root (between about G1 and G3), 24 of them
//   (four to six octaves). When the root moves, the low root goes to the nearest octave of the new
//   one, so every resonator moves by the same small interval.
//   Mode sets: the modes upwards from the root itself.
inline void NoctoSynth::haloRetune()
{
    const ChordSet& cs = chords_.get(chord_);
    int n = 0;
    if (cs.periodic)
    {
        float base = rootNote_;
        if (haloFresh_ || haloChordWas_ < 0) { while (base >= 45.0f) base -= 12.0f; while (base < 33.0f) base += 12.0f; }
        else
        {
            base += 12.0f * std::round((haloBase_ - base) / 12.0f);
            while (base >= 55.0f) base -= 12.0f;
            while (base < 31.0f) base += 12.0f;
        }
        haloBase_ = base;
        const float baseOct = std::log2(440.0f) + (base - 69.0f) * (1.0f / 12.0f);
        const int octaves = cs.n == 1 ? 7 : 6;
        for (int o = 0; o < octaves && n < kHaloRes; ++o)
            for (int i = 0; i < cs.n && n < kHaloRes; ++i) haloTgtOct_[n++] = baseOct + (float)o + cs.oct[i];
    }
    else
        for (int i = 0; i < cs.n; ++i) haloTgtOct_[n++] = rootOct_ + cs.oct[i];
    const float lowest = haloTgtOct_[0];
    for (int i = 0; i < kHaloRes; ++i)
    {
        if (i >= n) haloTgtOct_[i] = haloTgtOct_[n - 1];
        haloRel_[i] = haloTgtOct_[i] - lowest;
        // A resonator that was not ringing starts at its pitch; the others glide there.
        if (haloFresh_ || haloLevel_[i] <= 0.0f) haloOct_[i] = haloTgtOct_[i];
        haloLevel_[i] = i < n ? 1.0f : 0.0f;
    }
    haloTones_ = n;
    haloChordWas_ = chord_;
    haloRootWas_ = rootNote_;
    const float glide = glideMs_ * 0.001f > kHaloMinGlideSec ? glideMs_ * 0.001f : kHaloMinGlideSec;
    haloGlideLeft_ = haloFresh_ ? 0 : (int)(glide / frameSec_) + 1;
    haloFresh_ = false;
    haloKey_[0] = -1.0f;                                 // new coefficients
}

// Coefficients of every resonator: y = b0 (x - x[-2]) - a1 y[-1] - a2 y[-2], poles at radius r
// (from the decay time) and angle 2 pi f / fs. The input gain is kHaloGain x sqrt(1 - r), which
// makes noise and plucks ring equally loud whatever the decay.
inline void NoctoSynth::haloCoefs(float decay, float tone, float width)
{
    for (int i = 0; i < kHaloRes; ++i)
    {
        const int g = i / 4, k = i % 4;
        const float hz = std::exp2(haloOct_[i]);
        const float rel = haloRel_[i];
        // The high resonators ring shorter (as in anything real); a bright Halo Tone less so.
        const float t60 = clampf(decay * std::exp2(-rel * (0.2f - 0.15f * tone)), 0.05f, 30.0f);
        float r = std::exp(-6.9078f / (t60 * fs_));
        float w = twoPiOverFs_ * hz;
        float level = haloLevel_[i] * std::exp2(tone * (rel - 2.5f) * 0.9f - 0.25f * rel);
        if (hz > 0.45f * fs_ || hz < 20.0f) level = 0.0f;
        // A resonator whose pitch has moved above the range gets no more input, but it may still be
        // ringing (a mode set on a high root: the root moved up while it rang). Left alone, its two
        // poles would meet at fs / 2 and the leftover ring would grow into a burst there. So it stays
        // at the top of the range and dies away in 50 ms. (Fixed in 0.11.0; resonators inside the
        // range are computed exactly as before.)
        if (hz > 0.45f * fs_)
        {
            w = 2.0f * kPi * 0.45f;
            r = std::exp(-6.9078f / (0.05f * fs_));
        }
        hb0_[g][k] = kHaloGain * level * std::sqrt(1.0f - r);
        ha1_[g][k] = -2.0f * r * std::cos(w < kPi ? w : kPi);
        ha2_[g][k] = r * r;
        // Halo Width: the lowest tone stays in the centre, the tones above it go left and right in
        // turn (the second one part of the way, the rest all the way).
        const float out = i == 0 ? 0.0f : (i == 1 ? 0.6f : 1.0f);
        const float p = width * ((i & 1) ? out : -out);
        hPanL_[g][k] = std::sqrt(1.0f - p);
        hPanR_[g][k] = std::sqrt(1.0f + p);
    }
}

// The Halo for one sub-block, in place on the voice bus (l, r). Adds the noise layer too, so it
// can treat it as fed or as passing by.
inline void NoctoSynth::renderHalo(float* l, float* r, int len)
{
    const float* sm = fsm_[nFrames_ - 1];
    const float mix = clampf(sm[smHaloMix] + instMod_[kMdHaloMix], 0.0f, 1.0f);
    if (mix <= 0.0f && haloMixNow_ <= 0.0f)
    {
        if (haloOn_) resetHalo();
        addNoise(l, r, len, 1.0f, 1.0f);
        return;
    }
    haloOn_ = true;
    if (rootValid_ && (chord_ != haloChordWas_ || rootNote_ != haloRootWas_)) haloRetune();
    else if (haloChordWas_ < 0) { rootValid_ = true; haloRetune(); }
    const float mDec = clampf(instMod_[kMdHaloDecay], -1.0f, 1.0f);
    const float decay = mDec == 0.0f ? haloDecay_ : clampf(haloDecay_ * std::exp2(6.644f * mDec), 0.2f, 20.0f);
    const float tone = clampf(sm[smHaloTone] + instMod_[kMdHaloTone], -1.0f, 1.0f);
    const float width = clampf(sm[smHaloWidth], 0.0f, 1.0f);

    // The feed, in mono
    const bool feedV = haloFeed_ != kFeedNoise, feedN = haloFeed_ != kFeedVoices;
    float inPeak = 0.0f;
    for (int i = 0; i < len; ++i)
    {
        float x = feedV ? 0.5f * (l[i] + r[i]) : 0.0f;
        if (feedN && noiseBusOn_[0]) x += noiseBus_[0][i];
        haloIn_[i] = x;
        const float a = std::fabs(x);
        if (a > inPeak) inPeak = a;
    }
    // Nothing fed and nothing ringing: clear the resonators and rest.
    const bool rest = inPeak < 1e-9f && haloEnv_ < 1e-7f;
    if (rest)
    {
        for (int g = 0; g < kHaloGroups; ++g) hz1_[g] = hz2_[g] = vzero();
        haloEnv_ = 0.0f;
        haloFeedGain_ = haloOutGain_ = 1.0f;
    }

    for (int f = 0, i0 = 0; f < nFrames_; ++f)
    {
        const int flen = len - i0 < kCtrl ? len - i0 : kCtrl;
        // Retune glide and settings: new coefficients only when something moved.
        if (haloGlideLeft_ > 0)
        {
            const float k = 1.0f / (float)haloGlideLeft_;
            for (int i = 0; i < kHaloRes; ++i) haloOct_[i] += (haloTgtOct_[i] - haloOct_[i]) * k;
            --haloGlideLeft_;
            haloKey_[0] = -1.0f;
        }
        if (decay != haloKey_[0] || tone != haloKey_[1] || width != haloKey_[2] || fs_ != haloKey_[3])
        {
            haloCoefs(decay, tone, width);
            haloKey_[0] = decay; haloKey_[1] = tone; haloKey_[2] = width; haloKey_[3] = fs_;
        }
        if (rest)
        {
            for (int i = 0; i < flen; ++i) haloWetL_[i0 + i] = haloWetR_[i0 + i] = 0.0f;
            i0 += flen;
            continue;
        }
        // Stage 1: the feed gain follows the ring's level from the frame before.
        const float feedTarget = haloEnv_ > kHaloDuck ? (kHaloDuck / haloEnv_) * (kHaloDuck / haloEnv_) : 1.0f;
        const float feed0 = haloFeedGain_;
        haloFeedGain_ += (feedTarget - haloFeedGain_) * (feedTarget < haloFeedGain_ ? 0.5f : 0.05f);
        const float feedStep = (haloFeedGain_ - feed0) / (float)flen;
        float x[kCtrl];
        {
            float fg = feed0;
            for (int i = 0; i < flen; ++i) { fg += feedStep; x[i] = haloIn_[i0 + i] * fg; }
        }
        v4f accL[kCtrl], accR[kCtrl];
        for (int i = 0; i < flen; ++i) accL[i] = accR[i] = vzero();
        for (int g = 0; g < kHaloGroups; ++g)
        {
            const v4f b0 = hb0_[g], a1 = ha1_[g], a2 = ha2_[g], pl = hPanL_[g], pr = hPanR_[g];
            v4f z1 = hz1_[g], z2 = hz2_[g];
            for (int i = 0; i < flen; ++i)
            {
                const v4f bx = b0 * splat(x[i]);
                const v4f y = bx + z1;                   // transposed direct form II, b1 = 0, b2 = -b0
                z1 = z2 - a1 * y;
                z2 = -bx - a2 * y;
                accL[i] += y * pl;
                accR[i] += y * pr;
            }
            hz1_[g] = z1; hz2_[g] = z2;
        }
        float peak = 0.0f;
        for (int i = 0; i < flen; ++i)
        {
            const float wl = ncs::vhsum(accL[i]), wr = ncs::vhsum(accR[i]);
            haloWetL_[i0 + i] = wl;
            haloWetR_[i0 + i] = wr;
            const float a = std::fabs(wl) > std::fabs(wr) ? std::fabs(wl) : std::fabs(wr);
            if (a > peak) peak = a;
        }
        haloEnv_ = peak > haloEnv_ ? peak : haloEnv_ + (peak - haloEnv_) * 0.02f;
        // Stage 2: hold the ring under the ceiling (this frame's own level decides).
        const float outTarget = haloEnv_ > kHaloCeil ? kHaloCeil / haloEnv_ : 1.0f;
        const float out0 = haloOutGain_;
        haloOutGain_ = outTarget < out0 ? outTarget : out0 + (outTarget - out0) * 0.05f;
        const float outStep = (haloOutGain_ - out0) / (float)flen;
        float og = out0;
        for (int i = 0; i < flen; ++i)
        {
            og += outStep;
            haloWetL_[i0 + i] *= og;
            haloWetR_[i0 + i] *= og;
        }
        i0 += flen;
    }

    // Dry / wet at equal power, ramped across the sub-block. Only what is fed gets the dry gain.
    const float d0 = std::cos(haloMixNow_ * 0.5f * kPi), w0 = std::sin(haloMixNow_ * 0.5f * kPi);
    const float d1 = std::cos(mix * 0.5f * kPi), w1 = std::sin(mix * 0.5f * kPi);
    haloMixNow_ = mix;
    const float inv = 1.0f / (float)len;
    if (feedV)
    {
        const float dStep = (d1 - d0) * inv;
        float d = d0;
        for (int i = 0; i < len; ++i) { d += dStep; l[i] *= d; r[i] *= d; }
    }
    if (feedN) addNoise(l, r, len, d0, d1);
    else addNoise(l, r, len, 1.0f, 1.0f);
    const float wStep = (w1 - w0) * inv;
    float w = w0, pk = haloPeak_;
    for (int i = 0; i < len; ++i)
    {
        w += wStep;
        const float wl = haloWetL_[i] * w, wr = haloWetR_[i] * w;
        l[i] += wl;
        r[i] += wr;
        const float aw = std::fabs(wl) > std::fabs(wr) ? std::fabs(wl) : std::fabs(wr);   // Halo Now (display)
        if (aw > pk) pk = aw;
    }
    haloPeak_ = pk;
}

} // namespace ncs

#endif // NOCTO_SYNTH_HALO_H
