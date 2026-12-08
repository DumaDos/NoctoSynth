// fx_out.h - the end of NoctoSynth's FX chain: Low Cut, High Cut, Width and Mono Bass.
//
// SPDX-License-Identifier: MIT
//
// Written for this project (no third-party code). The filter is the trapezoidal state-variable
// filter (Zavalishin's "topology-preserving" form, in Simper's arrangement), written from its
// published description: it stays stable and click-free while its cutoff moves.
//
//   Low Cut    a 12 dB/octave high-pass, 20..1000 Hz (the caller skips it at 20 Hz).
//   High Cut   a 12 dB/octave low-pass, 1..20 kHz (the caller skips it at 20 kHz).
//   Width      the difference between left and right (the "side") times 0..2: 0 % is mono,
//              100 % leaves the sound as it is, 200 % doubles the side.
//   Mono Bass  the side signal loses everything below the chosen frequency (12 dB/octave), so
//              the lows sit in the middle whatever the highs do.

#ifndef NOCTO_FX_OUT_H
#define NOCTO_FX_OUT_H

#include "engine/fx.h"

namespace ncs {

// One 12 dB/octave filter (Q 0.707), stereo, high-pass or low-pass.
struct Svf2
{
    float a1 = 0, a2 = 0, a3 = 0, ic1[2] = {0, 0}, ic2[2] = {0, 0};
    static constexpr float k = 1.41421356f;              // 1 / Q
    void clear() { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
    void set(float fc, float fs)                         // not per sample: one tan()
    {
        const float g = std::tan(fxd::kPi * fxd::clampf(fc, 5.0f, 0.45f * fs) / fs);
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    float low(float x, int c)
    {
        const float v3 = x - ic2[c], v1 = a1 * ic1[c] + a2 * v3, v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c]; ic2[c] = 2.0f * v2 - ic2[c];
        return v2;
    }
    float high(float x, int c)
    {
        const float v3 = x - ic2[c], v1 = a1 * ic1[c] + a2 * v3, v2 = ic2[c] + a2 * ic1[c] + a3 * v3;
        ic1[c] = 2.0f * v1 - ic1[c]; ic2[c] = 2.0f * v2 - ic2[c];
        return x - k * v1 - v2;
    }
};

// Low Cut or High Cut. The cutoff glides (about 20 ms) when the knob moves.
class CutFilter
{
public:
    void prepare(float fs) { fs_ = fs; reset(); }
    void reset() { f_.clear(); now_ = -1.0f; coef_ = -1.0f; }

    void process(float* l, float* r, int n, float fc, bool highpass)
    {
        if (now_ < 0.0f) now_ = fc;
        if (now_ != fc)
        {
            now_ *= std::exp2(std::log2(fc / now_) * (1.0f - std::exp(-(float)n / (0.02f * fs_))));
            if (std::fabs(fc - now_) < 0.001f * fc) now_ = fc;
        }
        if (now_ != coef_) { coef_ = now_; f_.set(now_, fs_); }
        if (highpass)
        {
            for (int i = 0; i < n; ++i) l[i] = f_.high(l[i], 0);
            if (r) for (int i = 0; i < n; ++i) r[i] = f_.high(r[i], 1);
        }
        else
        {
            for (int i = 0; i < n; ++i) l[i] = f_.low(l[i], 0);
            if (r) for (int i = 0; i < n; ++i) r[i] = f_.low(r[i], 1);
        }
    }

private:
    float fs_ = 44100.0f, now_ = -1.0f, coef_ = -1.0f;
    Svf2 f_;
};

// Width and Mono Bass, on the side signal.
class Width
{
public:
    void prepare(float fs) { fs_ = fs; step_ = 1.0f / (0.010f * fs); reset(); }
    void reset() { hp_.clear(); first_ = true; mono_ = 0.0f; coef_ = -1.0f; }

    // width 0..2 (1 = unchanged); monoHz: below 40 = Mono Bass off.
    void process(float* l, float* r, int n, float width, float monoHz)
    {
        if (!r) return;
        const bool want = monoHz >= 40.0f;
        if (first_) { w_ = width; mono_ = want ? 1.0f : 0.0f; first_ = false; }
        if (want)
        {
            if (mono_ <= 0.0f) hp_.clear();               // just switched on: start from rest, blended in over 10 ms
            if (monoHz != coef_) { coef_ = monoHz; hp_.set(monoHz, fs_); }
        }
        const float target = want ? 1.0f : 0.0f;
        float w = w_;
        const bool run = want || mono_ > 0.0f;
        for (int i = 0; i < n; ++i)
        {
            if (w != width) w = w < width ? (w + step_ < width ? w + step_ : width) : (w - step_ > width ? w - step_ : width);
            const float mid = 0.5f * (l[i] + r[i]);
            float side = 0.5f * (l[i] - r[i]) * w;
            if (run)
            {
                const float hi = hp_.high(side, 0);
                if (mono_ != target) mono_ = mono_ < target ? (mono_ + step_ < 1.0f ? mono_ + step_ : 1.0f) : (mono_ - step_ > 0.0f ? mono_ - step_ : 0.0f);
                side += (hi - side) * mono_;
            }
            l[i] = mid + side;
            r[i] = mid - side;
        }
        w_ = w;
    }

private:
    float fs_ = 44100.0f, step_ = 0.002f, w_ = 1.0f, mono_ = 0.0f, coef_ = -1.0f;
    bool first_ = true;
    Svf2 hp_;
};

} // namespace ncs

#endif // NOCTO_FX_OUT_H
