// noise.h - the noise layer. Part of the NoctoSynth class (see synth/plugin.h).
//
// Every voice says, per control frame, how much noise power it wants in each of 24 bands
// (noiseFrame): Noise is the level, Noise Tone tilts it from dark to bright, Noise Focus narrows it
// to one band about a third of an octave wide (placed by Noise Tone, following the key by Key
// Track), the voice's filter curve applies to it too, and Noise Env chooses what shapes it over
// time: the amp envelope, Env 2, Clap, Rain, Dust or LFO 2.
// One 24-band filter bank per instance then makes the sound for all voices together (renderNoise).
// It runs twice with different noise, as mid and side: left = mid + side, right = mid - side. A
// voice's Spread sets how much of its noise goes to the side, so Spread widens the noise too.
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_NOISE_H
#define NOCTO_SYNTH_NOISE_H

#include "synth/plugin.h"

namespace ncs {

// -----------------------------------------------------------------------------------------
// The bank, designed for the host's sample rate. Per band: uniform white noise -> 2 identical RBJ
// band-pass biquads (width 1.6 x the band) -> gain sqrt(power / (noise variance x filter power
// gain)). The 24 bands run 4 at a time in SIMD lanes. Gains ramp linearly across each control frame.
// -----------------------------------------------------------------------------------------
inline void NoctoSynth::designNoiseBank()
{
    const double fs = (double)fs_;
    const double edgeRatio = std::pow((double)kNoiseBandHi / (double)kNoiseBandLo, 1.0 / kBands);
    float top = (float)std::log2((double)kNoiseBandLo);
    for (int b = 0; b < kBands; ++b)
    {
        const double lo = (double)kNoiseBandLo * std::pow(edgeRatio, (double)b), hi = lo * edgeRatio;
        const double fc = std::sqrt(lo * hi), bw = std::log2(hi / lo) * (double)kNoiseBwFactor;
        float b0 = 0.0f, a1 = 0.0f, a2 = 0.0f, norm = 0.0f;
        if (fc < 0.45 * fs)
        {
            const double w0 = 2.0 * 3.14159265358979 * fc / fs;
            const double alpha = std::sin(w0) * std::sinh(std::log(2.0) / 2.0 * bw * w0 / std::sin(w0));
            const double A0 = 1.0 + alpha;
            const double B0 = alpha / A0, A1 = -2.0 * std::cos(w0) / A0, A2 = (1.0 - alpha) / A0;
            double G = 0.0;                              // mean |H|^4 over 0..pi: output / input variance
            const int n = 4096;
            for (int k = 0; k < n; ++k)
            {
                const double w = ((double)k + 0.5) * 3.14159265358979 / n;
                const std::complex<double> z1 = std::polar(1.0, -w), z2 = z1 * z1;
                const std::complex<double> h = (B0 - B0 * z2) / (1.0 + A1 * z1 + A2 * z2);
                const double m = std::norm(h);
                G += m * m;
            }
            G /= n;
            b0 = (float)B0; a1 = (float)A1; a2 = (float)A2;
            norm = G > 0.0 ? (float)(1.0 / std::sqrt((double)kNoiseVar * G)) : 0.0f;
            top = (float)std::log2(fc);
        }
        nb0_[b / 4][b % 4] = b0;
        na1_[b / 4][b % 4] = a1;
        na2_[b / 4][b % 4] = a2;
        nbOct_[b / 4][b % 4] = (float)std::log2(fc);
        nbHz_[b / 4][b % 4] = (float)fc;
        nbOn_[b / 4][b % 4] = norm > 0.0f ? 1.0f : 0.0f;
        noiseNorm_[b] = norm;
        for (int ch = 0; ch < 2; ++ch)
            nrng_[ch][b / 4][b % 4] = 0x9E3779B9u * (uint32_t)(b + 1 + ch * 131) + 12345u + (uint32_t)ch * 0x51ED270Bu;
    }
    noiseOctLo_ = (float)std::log2((double)kNoiseBandLo * std::sqrt(edgeRatio));
    noiseOctHi_ = top;
    rainK_ = std::exp(-frameSec_ / kRainDecay);
    dustK_ = std::exp(-frameSec_ / kDustDecay);
}

// -----------------------------------------------------------------------------------------
// One voice, one control frame (audio thread, from prepareVoice): the band powers it wants, its
// Noise Env factor and its side share. Returns false when the voice makes no noise in this frame.
//   keyOct: octaves above C4;  tEnd: seconds since note on at the end of the frame.
// -----------------------------------------------------------------------------------------
inline bool NoctoSynth::noiseFrame(int vi, int f, const Spec& s, const float* M, float keyOct, float dt, float tEnd)
{
    Voice& v = voices_[vi];
    VoiceCtrl& c = ctrl_[vi];
    const float* sm = fsm_[f];
    const float lvl = clampf(sm[smNoise] + M[kMdNoise], 0.0f, 1.0f);
    if (lvl <= 0.0f) { v.drop = 0.0f; return false; }

    // --- Noise Env ---
    float env = 1.0f, shift = 0.0f;
    switch (noiseEnv_)
    {
        case kNeEnv2: env = v.src[kMsEnv2]; break;
        case kNeClap:                                    // three 10 ms bursts, then Env 2 carries on
            if (tEnd < 0.03f)
            {
                const float x = 1.0f - std::fmod(tEnd, 0.01f) * 100.0f;
                env = x * x * x * ((1.0f - env2Vel_) + env2Vel_ * v.vel01);
            }
            else env = v.src[kMsEnv2];
            break;
        case kNeRain:
        case kNeDust:
        {   // droplets at random times: each one a short burst with its own level and a slightly
            // different place in the band. More voices share the rain (rate / sqrt(voices)).
            const bool rain = noiseEnv_ == kNeRain;
            const float k = rain ? rainK_ : dustK_;
            v.drop *= dt >= frameSec_ ? k : 1.0f - (1.0f - k) * dt / frameSec_;
            const float rate = (rain ? kRainRate : kDustRate) / std::sqrt((float)(noiseVoices_ > 1 ? noiseVoices_ : 1));
            if (0.5f + 0.5f * voiceRand(v) < rate * dt)
            {
                const float r = 0.5f + 0.5f * voiceRand(v);
                const float a = rain ? 0.35f + 0.65f * r : 0.2f + 0.8f * r * r;
                if (a > v.drop) { v.drop = a; v.dropShift = 0.6f * voiceRand(v); }
            }
            if (v.drop < 1e-4f) v.drop = 0.0f;
            env = 2.0f * v.drop;                         // droplets are sparse: 6 dB up, so they carry
            shift = v.dropShift;
            break;
        }
        case kNeLfo2: env = 0.5f + 0.5f * v.lfoOut[1]; break;
        default: break;                                  // Amp: the amp envelope alone
    }

    // --- band powers: recomputed only when tone, focus, the band's place or the filter changed ---
    const float tone = clampf(sm[smNoiseTone] + M[kMdNoiseTone], -1.0f, 1.0f);
    const float focus = clampf(sm[smNoiseFocus], 0.0f, 1.0f);
    const float centre = clampf(kNoiseCentreOct + tone * kNoiseToneOct + sm[smKeyTrack] * keyOct + shift, noiseOctLo_, noiseOctHi_);
    const float key[12] = {tone, focus, centre, (float)s.filter, s.lfc, s.reso, s.vf[0], s.vf[1], s.vf[2], s.vw[0], fs_, 0.0f};
    if (std::memcmp(key, v.nkey, sizeof(key)) != 0)
    {
        noiseWeights(v, s, tone, focus, centre);
        std::memcpy(v.nkey, key, sizeof(key));
    }
    const float a = kNoiseAmp * lvl * lvl;               // the knob is squared: fine control at low levels
    const v4f P = splat(a * a);
    for (int g = 0; g < kBandGroups; ++g)
    {
        const v4f p = v.nw[g] * P;
        std::memcpy(&c.noiseP[f][g * 4], &p, sizeof(p));
    }
    c.noiseEnv[f] = env;
    const float sp = clampf(sm[smSpread] + M[kMdSpread], 0.0f, 1.0f);
    c.noiseSide[f] = sp * sp / (1.0f + sp * sp);         // Spread 100 %: left and right fully apart
    return true;
}

// The share of the noise power in each band (they sum to 1), then the voice's filter curve.
//   No Focus: a tilt of up to +-6 dB per octave around pink noise (equal power per band).
//   Focus: a bell around `centre` that narrows to about a third of an octave, and the tilt fades.
// The filter formulas are the ones the partials use (partials.h), at each band's centre; Comb,
// Vowel and Phaser keep the loudness, as they do for the partials.
inline void NoctoSynth::noiseWeights(Voice& v, const Spec& s, float tone, float focus, float centre)
{
    const v4f one = splat(1.0f);
    const float tilt = (1.0f - focus) * tone * kNoiseTiltLog2;
    const float narrow = focus * focus * (0.5f * 1.442695f / (kNoiseFocusSigma * kNoiseFocusSigma));
    v4f w[kBandGroups];
    float sum = 0.0f;
    for (int g = 0; g < kBandGroups; ++g)
    {
        const v4f d = nbOct_[g] - splat(centre);
        const v4f L = splat(tilt) * (nbOct_[g] - splat(kNoiseCentreOct)) - splat(narrow) * d * d;
        w[g] = ncs::vexp2(ncs::vmax(L, splat(-60.0f))) * nbOn_[g];
        sum += ncs::vhsum(w[g]);
    }
    const v4f inv = splat(1.0f / (sum > 1e-30f ? sum : 1e-30f));
    for (int g = 0; g < kBandGroups; ++g) w[g] = w[g] * inv;

    if (s.filter != kFiltOff)
    {
        float after = 0.0f;
        const float reso = s.reso;
        for (int g = 0; g < kBandGroups; ++g)
        {
            const v4f u = nbOct_[g] - splat(s.lfc), fk = nbHz_[g];
            v4f G = vzero(), shape = one;                // log2 gain, linear gain
            switch (s.filter)
            {
                case kFiltLP: G -= splat(0.5f) * ncs::vsoftplus2(splat(8.0f) * u); break;
                case kFiltHP: G -= splat(0.5f) * ncs::vsoftplus2(splat(-8.0f) * u); break;
                case kFiltBP:
                {
                    const v4f hw = splat(1.0f - 0.8f * reso);
                    G -= splat(0.5f) * (ncs::vsoftplus2(splat(8.0f) * (u - hw)) + ncs::vsoftplus2(splat(-8.0f) * (u + hw)));
                    break;
                }
                case kFiltComb:
                {
                    const v4f x = fk * splat(s.combInv);
                    const v4f fr = x - ncs::vfloor(x);
                    v4f sn, cs;
                    ncs::vsincos0pi(splat(2.0f * kPi) * ncs::vabs(fr - splat(0.5f)), sn, cs);
                    const v4f cc = (one - cs) * splat(0.5f);
                    const v4f c4 = cc * cc * cc * cc;
                    const float depth = 0.75f + 0.25f * reso;
                    shape = splat(1.0f - depth) + splat(depth) * (cc + (c4 - cc) * splat(reso));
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
                    shape = vg;
                    break;
                }
                default:                                 // Phaser
                {
                    const v4f wInv = splat(1.0f / (0.15f - 0.1f * reso));
                    const v4f dd = splat(0.6f + 0.35f * reso);
                    for (int k = 0; k < 4; ++k)
                    {
                        const v4f x = (u - splat(0.6f * (float)k)) * wInv;
                        shape = shape * (one - dd / (one + x * x));
                    }
                    break;
                }
            }
            if (reso > 0.0f && s.filter <= kFiltBP)
            {
                const v4f x = u * splat(1.0f / (0.3f - 0.2f * reso));
                G += splat(3.0f * reso) / (one + x * x);
            }
            w[g] = w[g] * ncs::vexp2(ncs::vmax(ncs::vmin(splat(2.0f) * G, splat(6.0f)), splat(-60.0f))) * shape * shape;
            after += ncs::vhsum(w[g]);
        }
        if (s.filter >= kFiltComb && after > 1e-12f)
        {
            const v4f k = splat(1.0f / after);
            for (int g = 0; g < kBandGroups; ++g) w[g] = w[g] * k;
        }
    }
    for (int g = 0; g < kBandGroups; ++g) v.nw[g] = w[g];
}

// -----------------------------------------------------------------------------------------
// The two banks (mid, side) for one sub-block, into noiseBus_ (the Halo taps the mid bus). A bank whose gains are
// and stay zero is skipped, so the layer costs nothing while Noise is 0, and the side bank costs
// nothing while Spread is 0.
// -----------------------------------------------------------------------------------------
inline void NoctoSynth::renderNoise(int len, bool anyNoise)
{
    noiseBusOn_[0] = noiseBusOn_[1] = false;
    if (!anyNoise && !noiseOn_) return;
    for (int ch = 0; ch < 2; ++ch)
    {
        float* out = noiseBus_[ch];
        bool on = false;
        for (int f = 0, i0 = 0; f < nFrames_; ++f)
        {
            const int flen = len - i0 < kCtrl ? len - i0 : kCtrl;
            v4f sum[kCtrl];
            for (int i = 0; i < flen; ++i) sum[i] = vzero();
            const v4f inv = splat(1.0f / (float)flen), scale = splat(4.656612873e-10f);   // 2^-31
            bool any = false;
            for (int g = 0; g < kBandGroups; ++g)
            {
                v4f tgt;
                for (int k = 0; k < 4; ++k) tgt[k] = std::sqrt(noiseAcc_[ch][f][g * 4 + k]) * noiseNorm_[g * 4 + k];
                v4f gc = noiseG_[ch][g];
                if (!ncs::vany(gc != vzero()) && !ncs::vany(tgt != vzero())) continue;
                any = true;
                const v4f dg = (tgt - gc) * inv;
                const v4f b0 = nb0_[g], a1 = na1_[g], a2 = na2_[g];
                v4f z1a = nz1a_[ch][g], z2a = nz2a_[ch][g], z1b = nz1b_[ch][g], z2b = nz2b_[ch][g];
                v4u st = nrng_[ch][g];
                for (int i = 0; i < flen; ++i)
                {
                    st = st * 1664525u + 1013904223u;
                    const v4f x = __builtin_convertvector((v4i)st, v4f) * scale;   // uniform in [-1, 1)
                    const v4f y1 = b0 * x + z1a;                 // transposed direct form II, b1 = 0, b2 = -b0
                    z1a = z2a - a1 * y1;
                    z2a = -(b0 * x) - a2 * y1;
                    const v4f y2 = b0 * y1 + z1b;
                    z1b = z2b - a1 * y2;
                    z2b = -(b0 * y1) - a2 * y2;
                    gc += dg;
                    sum[i] += y2 * gc;
                }
                nz1a_[ch][g] = z1a; nz2a_[ch][g] = z2a; nz1b_[ch][g] = z1b; nz2b_[ch][g] = z2b;
                nrng_[ch][g] = st;
                noiseG_[ch][g] = tgt;
            }
            if (any)
            {
                if (!on) { for (int i = 0; i < i0; ++i) out[i] = 0.0f; on = true; }
                for (int i = 0; i < flen; ++i) out[i0 + i] = ncs::vhsum(sum[i]);
            }
            else if (on) for (int i = 0; i < flen; ++i) out[i0 + i] = 0.0f;
            i0 += flen;
        }
        noiseBusOn_[ch] = on;
    }
    noiseOn_ = noiseBusOn_[0] || noiseBusOn_[1];
}

// Adds this sub-block's noise to the voice bus, with a gain that moves from gain0 to gain1 (the
// Halo's dry gain when the noise feeds it).
inline void NoctoSynth::addNoise(float* l, float* r, int len, float gain0, float gain1) const
{
    if (!noiseBusOn_[0] && !noiseBusOn_[1]) return;
    const float step = (gain1 - gain0) / (float)len;
    float g = gain0;
    for (int i = 0; i < len; ++i)
    {
        g += step;
        const float m = noiseBusOn_[0] ? noiseBus_[0][i] * g : 0.0f, sd = noiseBusOn_[1] ? noiseBus_[1][i] * g : 0.0f;
        l[i] += m + sd;
        r[i] += m - sd;
    }
}

} // namespace ncs

#endif // NOCTO_SYNTH_NOISE_H
