// fx.h - NoctoSynth's per-instance FX building blocks, part 1: the shared helpers, Drive and Lo-fi.
//
// The chain is Drive -> Lo-fi -> Ensemble -> Delay -> Reverb -> Low Cut -> High Cut -> Width
// (synth/fxstage.h runs it). The other stages are in engine/fx_ens.h (Ensemble), engine/fx_delay.h
// (Delay), engine/fx_reverb.h (Reverb) and engine/fx_out.h (Low Cut, High Cut, Width, Mono Bass).
// Drive and Lo-fi were copied from SynthSike (DumaDos); Fold is new. Every time, length and
// coefficient is computed from the sample rate given to prepare().
//
// SPDX-License-Identifier: MIT
//
// All written for this project (no third-party code). Every stage:
//   * allocates its buffers in prepare() (never on the audio thread) and clears them in reset();
//   * processes a stereo block in place;
//   * is skipped by the caller when its amount / mix is 0, so a preset without FX costs nothing.
//     The time-based stages (ensemble, delay, reverb) clear themselves when they are switched back
//     on, so an old tail never comes back;
//   * moves its settings smoothly across each block (no zipper noise when a knob turns).
//
//   Drive   pre-gain up to +30 dB (Fold: +24 dB) into one of four waveshapers (Tape: soft algebraic
//           sigmoid, Tube: the same sigmoid biased for even harmonics + DC blocker, Hard: clipper,
//           Fold: a wavefolder that turns the signal back on itself every time it passes full
//           level; its curve is a parabola-shaped sine, which needs no sine function), with
//           first-order antiderivative anti-aliasing (ADAA), level compensation, a tilt Tone
//           (-100 dark .. +100 bright) and a dry/wet Mix (the dry path gets the same half-sample delay).
//   Lo-fi   wow & flutter (modulated delay, up to about +-25 cents), sample-rate reduction (sample
//           and hold, no anti-alias filter: the point is the aliasing), bit depth (4..24 bits), and
//           a noise layer (hiss + vinyl crackle) that follows the playing: it fades in with the
//           sound and out about 2 s after it stops.

#ifndef NOCTO_FX_H
#define NOCTO_FX_H

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace ncs {

namespace fxd {
constexpr float kPi = 3.14159265358979f;
inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float hermite(const float* buf, uint32_t mask, uint32_t w, float delay)
{
    // 4-point Hermite read `delay` samples behind write position w (delay >= 1).
    const float fi = std::floor(delay);
    const uint32_t i = (uint32_t)fi;
    const float t = delay - fi;
    const float xm1 = buf[(w - i + 1) & mask], x0 = buf[(w - i) & mask];
    const float x1 = buf[(w - i - 1) & mask], x2 = buf[(w - i - 2) & mask];
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}
inline uint32_t nextPow2(uint32_t n) { uint32_t p = 1; while (p < n) p <<= 1; return p; }

// A delay-based stage switched on while a note sounds would start its wet path with a step (the
// tap reaching the first sample written after the cleared buffer). startFadeIn() makes the input
// written into the buffers fade in over 5 ms instead. 1 = full input (the normal state).
struct InFade
{
    float g = 1.0f, step = 1.0f / 220.0f;
    void prepare(float fs) { step = 1.0f / (0.005f * fs); }
    void start() { g = 0.0f; }
    float next() { if (g >= 1.0f) return 1.0f; const float v = g; g = g + step < 1.0f ? g + step : 1.0f; return v; }
};
} // namespace fxd

// ---------------------------------------------------------------------------------------------
class Drive
{
public:
    void prepare(float fs)
    {
        fs_ = fs;
        toneA_ = 1.0f - std::exp(-2.0f * fxd::kPi * 800.0f / fs);
        dcA_ = 1.0f - std::exp(-2.0f * fxd::kPi * 12.0f / fs);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { x1_[c] = 0.0; dry1_[c] = 0.0f; lp_[c] = 0.0f; dc_[c] = 0.0f; }
        first_ = true;
    }

    // amount 0..1, type 0 Tape / 1 Tube / 2 Hard / 3 Fold, tone -1..1, mix 0..1.
    void process(float* l, float* r, int n, float amount, int type, float tone, float mix)
    {
        const float pre = std::pow(10.0f, amount * (type == 3 ? 24.0f : 30.0f) / 20.0f);
        float post = 1.0f;
        {   // level compensation: a sine of peak 0.5 comes out with about the same peak
            // (Fold: once the peak folds, the output's peak is the fold's own top, 1)
            const double x = type == 3 && 0.5 * (double)pre > 1.0 ? 1.0 : 0.5 * (double)pre;
            const double y = shape(type, x) - shape(type, 0.0);
            post = y > 1e-9 ? (float)(0.5 / y) : 1.0f;
        }
        float gl = 1.0f, gh = 1.0f;
        if (tone < 0.0f) gh = 1.0f + 0.85f * tone;
        else { gl = 1.0f - 0.3f * tone; gh = 1.0f + tone; }
        if (first_) { pre_ = pre; post_ = post; gl_ = gl; gh_ = gh; mix_ = mix; first_ = false; }
        const float inv = 1.0f / (float)n;
        const float dPre = (pre - pre_) * inv, dPost = (post - post_) * inv;
        const float dGl = (gl - gl_) * inv, dGh = (gh - gh_) * inv, dMix = (mix - mix_) * inv;
        const double bias = type == 1 ? kTubeBias : 0.0;
        const double sb = sig(bias);
        float* ch[2] = {l, r};
        for (int c = 0; c < 2; ++c)
        {
            if (!ch[c]) continue;
            float* x = ch[c];
            float p = pre_, q = post_, a = gl_, b = gh_, m = mix_;
            double x1 = x1_[c];
            float d1 = dry1_[c], lp = lp_[c], dc = dc_[c];
            for (int i = 0; i < n; ++i)
            {
                p += dPre; q += dPost; a += dGl; b += dGh; m += dMix;
                const float in = x[i];
                const double u = (double)(in * p);
                double y;
                const double du = u - x1;
                if (du > 1e-5 || du < -1e-5) y = (anti(type, u, bias, sb) - anti(type, x1, bias, sb)) / du;
                else y = shape(type, 0.5 * (u + x1)) - (type == 1 ? sb : 0.0);
                x1 = u;
                float w = (float)y * q;
                if (type == 1) { dc += (w - dc) * dcA_; w -= dc; }          // tube asymmetry makes DC
                lp += (w - lp) * toneA_;
                w = lp * a + (w - lp) * b;
                const float dry = 0.5f * (in + d1);                       // same half-sample delay as ADAA
                d1 = in;
                x[i] = dry + (w - dry) * m;
            }
            x1_[c] = x1; dry1_[c] = d1; lp_[c] = lp; dc_[c] = dc;
        }
        pre_ = pre; post_ = post; gl_ = gl; gh_ = gh; mix_ = mix;
    }

private:
    static constexpr double kTubeBias = 0.35;
    static double sig(double x) { return x / std::sqrt(1.0 + x * x); }
    // Fold: x brought into one period [-2, 2) of the folding curve t (2 - |t|): it rises to 1 at
    // t = 1, falls back through 0 at t = 2, goes to -1 at t = 3 (= -1) and so on.
    static double wrap4(double x) { return x - 4.0 * std::floor((x + 2.0) * 0.25); }
    // The waveshaper f(x) (tube includes its bias; the static offset is removed by the caller).
    static double shape(int type, double x)
    {
        switch (type)
        {
            case 3: { const double t = wrap4(x); return t * (2.0 - std::fabs(t)); }
            case 2: return x < -1.0 ? -1.0 : (x > 1.0 ? 1.0 : x);
            case 1: return sig(x + kTubeBias);
            default: return sig(x);
        }
    }
    // Antiderivative of f(x) - offset.
    static double anti(int type, double x, double bias, double sb)
    {
        switch (type)
        {
            case 3: { const double t = wrap4(x), a = std::fabs(t); return t * t - a * a * a * (1.0 / 3.0); }
            case 2: { const double a = std::fabs(x); return a <= 1.0 ? 0.5 * x * x : a - 0.5; }
            case 1: { const double z = x + bias; return std::sqrt(1.0 + z * z) - sb * x; }
            default: return std::sqrt(1.0 + x * x);
        }
    }

    float fs_ = 44100.0f, toneA_ = 0.1f, dcA_ = 0.002f;
    double x1_[2] = {0.0, 0.0};
    float dry1_[2] = {0, 0}, lp_[2] = {0, 0}, dc_[2] = {0, 0};
    float pre_ = 1, post_ = 1, gl_ = 1, gh_ = 1, mix_ = 1;
    bool first_ = true;
};

// ---------------------------------------------------------------------------------------------
class Lofi
{
public:
    void prepare(float fs)
    {
        fs_ = fs;
        size_ = fxd::nextPow2((uint32_t)(0.030f * fs) + 8);
        for (int c = 0; c < 2; ++c) buf_[c].assign(size_, 0.0f);
        mask_ = size_ - 1;
        hissA_ = 1.0f - std::exp(-2.0f * fxd::kPi * 5500.0f / fs);
        envAtt_ = 1.0f - std::exp(-1.0f / (0.005f * fs));
        envRel_ = 1.0f - std::exp(-1.0f / (0.7f * fs));
        clickDecay_ = std::exp(-1.0f / (0.00035f * fs));
        depthA_ = 1.0f - std::exp(-1.0f / (0.05f * fs));
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { std::fill(buf_[c].begin(), buf_[c].end(), 0.0f); hold_[c] = 0.0f; hiss_[c] = 0.0f; click_[c] = 0.0f; }
        w_ = 0; ph_ = 1.0f; wowPh_ = flutPh_ = 0.0f; depth_ = 0.0f; env_ = 0.0f; rnd_ = 0.0f; rndT_ = 0.0f;
        first_ = true;
    }

    // bits 2..24 (24 = off), rate Hz (>= fs = off), wow 0..1, noise 0..1.
    // Wow: the delay line is written all the time, and switching wow on or off crossfades between
    // the direct and the delayed signal over ~5 ms (wowMix_), so it no longer clicks. Fully on, the
    // output is exactly the delayed signal, as before.
    void process(float* l, float* r, int n, float bits, float rate, float wow, float noise)
    {
        if (first_) { wowMix_ = wow > 0.0f ? 1.0f : 0.0f; first_ = false; }
        const bool doWow = wow > 0.0f || depth_ > 1e-6f || wowMix_ > 0.0f;
        const float wowStep = 1.0f / (0.005f * fs_);
        const bool doRate = rate < fs_ * 0.999f;
        const bool doBits = bits < 23.99f;
        const float q = std::exp2(bits - 1.0f), invQ = 1.0f / q;
        const float step = rate / fs_;
        const float wInc = 0.55f / fs_, fInc = 6.3f / fs_;
        const float noiseGain = noise * noise;
        for (int i = 0; i < n; ++i)
        {
            float x[2] = {l[i], r ? r[i] : l[i]};
            // input level, for the noise layer (follows the playing)
            const float lev = std::fabs(x[0]) + std::fabs(x[1]);
            env_ += (lev - env_) * (lev > env_ ? envAtt_ : envRel_);
            if (doWow)
            {
                depth_ += (wow - depth_) * depthA_;
                wowPh_ += wInc; if (wowPh_ >= 1.0f) wowPh_ -= 1.0f;
                flutPh_ += fInc; if (flutPh_ >= 1.0f) flutPh_ -= 1.0f;
                if (--rndCount_ <= 0) { rndCount_ = (int)(0.08f * fs_); rndT_ = randBi() ; }
                rnd_ += (rndT_ - rnd_) * 0.0005f;
                // delay (s): 4 ms wow, 0.06 ms flutter, plus a slow random wander
                const float mod = 0.004f * fastSin(wowPh_) + 0.00006f * fastSin(flutPh_) + 0.0012f * rnd_;
                const float d = (0.0055f * depth_ + mod * depth_) * fs_ + 2.0f;
                const float wt = wow > 0.0f || depth_ > 1e-4f ? 1.0f : 0.0f;
                wowMix_ = wowMix_ < wt ? (wowMix_ + wowStep < wt ? wowMix_ + wowStep : wt)
                                       : (wowMix_ - wowStep > wt ? wowMix_ - wowStep : wt);
                for (int c = 0; c < 2; ++c)
                {
                    buf_[c][w_] = x[c];
                    const float y = fxd::hermite(buf_[c].data(), mask_, w_, d);
                    x[c] = wowMix_ >= 1.0f ? y : x[c] + (y - x[c]) * wowMix_;
                }
                w_ = (w_ + 1) & mask_;
            }
            else
            {
                buf_[0][w_] = x[0];                       // keep the line current for when wow comes on
                buf_[1][w_] = x[1];
                w_ = (w_ + 1) & mask_;
            }
            if (doRate)
            {
                ph_ += step;
                if (ph_ >= 1.0f) { ph_ -= 1.0f; hold_[0] = x[0]; hold_[1] = x[1]; }
                x[0] = hold_[0]; x[1] = hold_[1];
            }
            if (doBits)
                for (int c = 0; c < 2; ++c) x[c] = std::nearbyint(x[c] * q) * invQ;
            if (noiseGain > 0.0f)
            {
                const float gate = fxd::clampf(env_ * 6.0f, 0.0f, 1.0f);
                for (int c = 0; c < 2; ++c)
                {
                    hiss_[c] += (randBi() - hiss_[c]) * hissA_;
                    if (rand01() < 4.0f * noise / fs_) click_[c] = randBi() * (0.15f + 0.35f * rand01());
                    click_[c] *= clickDecay_;
                    x[c] += (hiss_[c] * 0.05f + click_[c]) * noiseGain * gate;
                }
            }
            l[i] = x[0];
            if (r) r[i] = x[1];
        }
    }

private:
    float randBi() { rng_ = rng_ * 1664525u + 1013904223u; return (float)(int32_t)rng_ * 4.656612873e-10f; }
    float rand01() { rng_ = rng_ * 1664525u + 1013904223u; return (float)(rng_ >> 8) * (1.0f / 16777216.0f); }
    static float fastSin(float ph)                       // smooth sine-like LFO in [-1, 1], ph in [0, 1)
    {
        const float x = ph < 0.5f ? ph * 4.0f - 1.0f : 3.0f - ph * 4.0f;   // triangle -1..1..-1
        return x * (1.5f - 0.5f * x * x);                                   // rounded peaks
    }

    float fs_ = 44100.0f;
    std::vector<float> buf_[2];
    uint32_t size_ = 0, mask_ = 0, w_ = 0;
    float ph_ = 1.0f, hold_[2] = {0, 0};
    float wowPh_ = 0, flutPh_ = 0, depth_ = 0, depthA_ = 0.001f, rnd_ = 0, rndT_ = 0;
    float wowMix_ = 0;
    bool first_ = true;
    int rndCount_ = 0;
    float hiss_[2] = {0, 0}, click_[2] = {0, 0}, hissA_ = 0.5f, clickDecay_ = 0.9f;
    float env_ = 0, envAtt_ = 0.01f, envRel_ = 0.0001f;
    uint32_t rng_ = 0x2545F491u;
};

} // namespace ncs

#endif // NOCTO_FX_H
