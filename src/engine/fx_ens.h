// fx_ens.h - NoctoSynth's Ensemble stage: four kinds of modulated short delay, one at a time.
//
// SPDX-License-Identifier: MIT
//
// Written for this project (no third-party code); the four are the textbook circuits.
//
//   Chorus     2 taps per side, 7..19 ms, moved by two sine LFOs a quarter turn apart. At the
//              default Ens Rate (0.5 Hz) this is exactly the chorus of the earlier phases.
//   Ensemble   3 voices, each moved by a slow and a fast LFO at once, the three a third of a turn
//              apart (the string-machine circuit). Voice 1 is on the left, 2 in the middle, 3 on
//              the right.
//   Flanger    a very short delay (0.25..6 ms) swept by the LFO, with feedback; left and right a
//              quarter turn apart.
//   Dimension  two lines moved in opposite directions by one slow LFO, each also sent inverted
//              to the other side: wide, with almost no audible pitch wobble.
//
// Ens Rate sets the LFO speed, Ens Depth how far the delays move, Ens Mix blends dry to wet.
// Above 0.5 Hz the travel shrinks as the rate grows, so the pitch wobble stays about the same
// and a fast rate does not turn into a siren.

#ifndef NOCTO_FX_ENS_H
#define NOCTO_FX_ENS_H

#include "engine/fx.h"

namespace ncs {

class Ensemble
{
public:
    enum { kChorus = 0, kEnsemble, kFlanger, kDimension, kNumModes };

    void prepare(float fs)
    {
        fs_ = fs;
        size_ = fxd::nextPow2((uint32_t)(0.030f * fs) + 8);
        for (int c = 0; c < 2; ++c) buf_[c].assign(size_, 0.0f);
        mask_ = size_ - 1;
        depA_ = 1.0f - std::exp(-1.0f / (0.05f * fs));
        inFade_.prepare(fs);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) std::fill(buf_[c].begin(), buf_[c].end(), 0.0f);
        w_ = 0; z1r_ = 1.0f; z1i_ = 0.0f; z2r_ = 0.0f; z2i_ = 1.0f; first_ = true; inFade_.g = 1.0f;
        rate_ = -1.0f; mode_ = -1;
    }
    void startFadeIn() { inFade_.start(); }

    // mode: see the enum; rate in Hz (0.05..5); depth 0..1; mix 0..1 (dry to wet).
    void process(float* l, float* r, int n, int mode, float rate, float depth, float mix)
    {
        if (rate != rate_ || mode != mode_) setRates(mode, rate);
        const float dep = depth * travel_;
        if (first_) { depth_ = dep; mix_ = mix; first_ = false; }
        // The travel glides (about 50 ms): a jump of Ens Depth or Ens Rate bends the pitch for a
        // moment instead of ticking.
        const float inv = 1.0f / (float)n, dM = (mix - mix_) * inv;
        float d = depth_, m = mix_;
        // Make-up gain (Chorus, Ensemble): the wet signal (taps that drift apart) loses up to 3 dB of
        // its highs, the crossfade loses more where dry and wet no longer add up in phase. Half of
        // that loss (in dB) is given back, so the highs stay within ~2 dB and the bass gains at most ~2 dB.
        auto makeup = [mode](float x) {
            return mode >= kFlanger ? 1.0f : 1.0f / std::sqrt(std::sqrt((1.0f - x) * (1.0f - x) + 0.5f * x * x)); };
        float g = makeup(mix_);
        const float dG = (makeup(mix) - g) * inv;
        float* bl = buf_[0].data();
        float* br = buf_[1].data();
        const float ms = 0.001f * fs_;
        for (int i = 0; i < n; ++i)
        {
            d += (dep - d) * depA_; m += dM; g += dG;
            // rotate the two LFO phasors (z = cos + i sin)
            const float a = z1r_ * rc1_ - z1i_ * rs1_; z1i_ = z1r_ * rs1_ + z1i_ * rc1_; z1r_ = a;
            const float b = z2r_ * rc2_ - z2i_ * rs2_; z2i_ = z2r_ * rs2_ + z2i_ * rc2_; z2r_ = b;
            const float inL = l[i], inR = r ? r[i] : inL;
            const float fi = inFade_.g >= 1.0f ? 1.0f : inFade_.next();
            float wl, wr;
            switch (mode)
            {
                case kEnsemble:
                {
                    bl[w_] = inL * fi; br[w_] = inR * fi;
                    // three phases of each LFO: sin(t), sin(t + 120 deg), sin(t - 120 deg)
                    const float s0 = z1i_, s1 = -0.5f * z1i_ + 0.8660254f * z1r_, s2 = -0.5f * z1i_ - 0.8660254f * z1r_;
                    const float f0 = z2i_, f1 = -0.5f * z2i_ + 0.8660254f * z2r_, f2 = -0.5f * z2i_ - 0.8660254f * z2r_;
                    const float slow = 3.0f * ms * d, fast = fastAmt_ * ms * d, base = 4.0f * ms;
                    const float d0 = base + slow * (1.0f + s0) + fast * f0;
                    const float d1 = base + slow * (1.0f + s1) + fast * f1;
                    const float d2 = base + slow * (1.0f + s2) + fast * f2;
                    const float v1 = fxd::hermite(bl, mask_, w_, d0), v3 = fxd::hermite(br, mask_, w_, d2);
                    const float v2 = 0.5f * (fxd::hermite(bl, mask_, w_, d1) + fxd::hermite(br, mask_, w_, d1));
                    wl = 0.70710678f * (v1 + v2);
                    wr = 0.70710678f * (v3 + v2);
                    break;
                }
                case kFlanger:
                {
                    const float ul = 0.5f + 0.5f * z1r_, ur = 0.5f + 0.5f * z1i_;
                    const float dl = (0.25f + 5.75f * d * ul * ul) * ms + 2.0f, dr = (0.25f + 5.75f * d * ur * ur) * ms + 2.0f;
                    const float yl = fxd::hermite(bl, mask_, w_, dl), yr = fxd::hermite(br, mask_, w_, dr);
                    bl[w_] = inL * fi + kFlangeFb * yl;      // read first, then write: the feedback loop
                    br[w_] = inR * fi + kFlangeFb * yr;
                    wl = 0.8f * yl;                           // 0.8 = sqrt(1 - feedback^2): the loop's own gain taken back
                    wr = 0.8f * yr;
                    break;
                }
                case kDimension:
                {
                    bl[w_] = inL * fi; br[w_] = inR * fi;
                    const float k = 2.5f * ms * d, base = 9.0f * ms;
                    const float ya = fxd::hermite(bl, mask_, w_, base + k * z1r_), yb = fxd::hermite(br, mask_, w_, base - k * z1r_);
                    wl = 0.9439f * (ya - 0.35f * yb);        // each side also gets the other line, inverted
                    wr = 0.9439f * (yb - 0.35f * ya);
                    break;
                }
                default:
                {
                    bl[w_] = inL * fi; br[w_] = inR * fi;
                    const float base = 7.0f * ms, k = 6.0f * ms * d;
                    const float tl1 = base + k * (1.0f + z1r_), tl2 = base + k * (1.0f - z2r_);
                    const float tr1 = base + k * (1.0f + z1i_), tr2 = base + k * (1.0f - z2i_);
                    wl = 0.5f * (fxd::hermite(bl, mask_, w_, tl1) + fxd::hermite(bl, mask_, w_, tl2));
                    wr = 0.5f * (fxd::hermite(br, mask_, w_, tr1) + fxd::hermite(br, mask_, w_, tr2));
                    break;
                }
            }
            w_ = (w_ + 1) & mask_;
            l[i] = (inL + (wl - inL) * m) * g;
            if (r) r[i] = (inR + (wr - inR) * m) * g;
        }
        depth_ = std::fabs(dep - d) < 1e-6f ? dep : d; mix_ = mix;
        const float n1 = 1.5f - 0.5f * (z1r_ * z1r_ + z1i_ * z1i_), n2 = 1.5f - 0.5f * (z2r_ * z2r_ + z2i_ * z2i_);
        z1r_ *= n1; z1i_ *= n1; z2r_ *= n2; z2i_ *= n2;
    }

private:
    static constexpr float kFlangeFb = 0.6f;

    // The two LFO speeds of a mode, and how far the delays may travel at this rate (travel_).
    void setRates(int mode, float rate)
    {
        rate_ = rate; mode_ = mode;
        float f1 = rate, f2 = rate;
        switch (mode)
        {
            case kEnsemble:                               // slow chorus LFO + a fast vibrato LFO (3..8 Hz)
                f2 = fxd::clampf(12.0f * rate, 3.0f, 8.0f);
                fastAmt_ = 0.3f * 6.0f / f2;
                break;
            case kFlanger: break;
            case kDimension: f1 = 0.5f * rate; break;
            default: f1 = 0.62f * rate; f2 = 1.06f * rate; break;   // 0.31 and 0.53 Hz at the default rate
        }
        const float ref = mode == kChorus ? 0.31f : (mode == kDimension ? 0.25f : 0.5f);
        travel_ = mode == kFlanger ? 1.0f : (f1 > ref ? ref / f1 : 1.0f);
        const float w1 = 2.0f * fxd::kPi * f1 / fs_, w2 = 2.0f * fxd::kPi * f2 / fs_;
        rc1_ = std::cos(w1); rs1_ = std::sin(w1);
        rc2_ = std::cos(w2); rs2_ = std::sin(w2);
    }

    float fs_ = 44100.0f;
    std::vector<float> buf_[2];
    uint32_t size_ = 0, mask_ = 0, w_ = 0;
    float rc1_ = 1, rs1_ = 0, rc2_ = 1, rs2_ = 0;
    float z1r_ = 1, z1i_ = 0, z2r_ = 0, z2i_ = 1;
    float depth_ = 0, mix_ = 0, rate_ = -1.0f, travel_ = 1.0f, fastAmt_ = 0.3f, depA_ = 0.001f;
    int mode_ = -1;
    bool first_ = true;
    fxd::InFade inFade_;
};

} // namespace ncs

#endif // NOCTO_FX_ENS_H
