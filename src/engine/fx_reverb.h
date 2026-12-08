// fx_reverb.h - NoctoSynth's Reverb stage: a modulated feedback delay network with stereo input,
// Freeze and Shimmer.
//
// SPDX-License-Identifier: MIT
//
// Written for this project (no third-party code), from the published descriptions of the feedback
// delay network (Stautner and Puckette 1982; Jot and Chaigne 1991 for the decay and damping
// filters), the Schroeder all-pass diffuser and the two-grain delay-line pitch shifter.
//
//   in (left, right)
//     -> Pre-delay (0..500 ms) -> Rev Low Cut (a 6 dB/octave high-pass, 20..1000 Hz)
//     + Shimmer (the tail, one octave up, fed back in)
//     -> 4 all-pass diffusers per side (left and right have their own lengths)
//     -> 8 delay lines mixed by a Hadamard matrix: the left input feeds lines 0, 2, 4, 6, the right
//        input lines 1, 3, 5, 7; the left output is taken from the even lines, the right output from
//        the odd ones. So a sound on the left starts on the left and spreads to both sides as the
//        lines mix (true stereo), and the two outputs never share a line (a wide tail).
//
//   Size     the line lengths (0.3 .. 1.6 x 23..49 ms).
//   Decay    the time the tail takes to fall by 60 dB, 0.3 .. 30 s: each line loses exactly what its
//            length asks for, so the time is the same at every Size and every sample rate.
//   Damp     how much sooner the highs die than the lows: 0 = all frequencies ring equally long,
//            50 % = the very top rings a tenth as long as the bottom, 100 % = a hundredth. It is
//            a share of the Decay, so a long tail keeps its highs for a long time too.
//   Mod      two slow sines (0.37 and 0.61 Hz) move the lengths of four of the lines (two on each
//            side, each at its own phase) by up to +-0.36 ms: the tail gets a slow chorus instead of
//            ringing metallic. The matrix spreads the movement over all eight lines.
//   Freeze   (Decay turned past 30 s) the input closes, the lines stop losing level, the damping
//            and the modulation stop: what is in the reverb goes round for ever, unchanged, until
//            Freeze is switched off; then it dies away at the Decay set.
//   Shimmer  the tail is played one octave up (two overlapping grains read at double speed) and
//            fed back into the reverb's input, so octaves bloom above the sound, each one slower
//            and softer than the one below. Its feed is scaled by the Decay, so a long tail blooms
//            about as far as a short one. Only 100 Hz .. 4.5 kHz of the tail is shifted, and the
//            feed passes a soft ceiling, so the bloom cannot run away at any setting.
//   Mix      the level of the tail added to the dry signal.

#ifndef NOCTO_FX_REVERB_H
#define NOCTO_FX_REVERB_H

#include "engine/fx.h"

namespace ncs {

class Reverb
{
public:
    static constexpr float kMaxPredelay = 0.5f;          // seconds

    struct Settings
    {
        float size = 0.5f, decay = 2.5f, damp = 0.5f, mix = 0.0f;
        float predelay = 0.0f;                           // seconds
        float mod = 0.3f, shimmer = 0.0f;
        float lowCut = 20.0f;                            // Hz
        bool freeze = false;
    };

    void prepare(float fs)
    {
        fs_ = fs;
        const float sc = fs / 44100.0f;
        modMax_ = kModMax * sc;
        const uint32_t lineMax = fxd::nextPow2((uint32_t)(kLine[7] * kMaxScale * sc + modMax_) + 16);
        for (int i = 0; i < 8; ++i) line_[i].assign(lineMax, 0.0f);
        lineMask_ = lineMax - 1;
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k)
            {
                const uint32_t len = (uint32_t)(kDiff[c][k] * sc);
                diffLen_[c][k] = len < 1 ? 1 : len;
                diff_[c][k].assign(fxd::nextPow2(diffLen_[c][k] + 2), 0.0f);
            }
        const uint32_t preSize = fxd::nextPow2((uint32_t)(kMaxPredelay * fs) + 16);
        for (int c = 0; c < 2; ++c) pre_[c].assign(preSize, 0.0f);
        preMask_ = preSize - 1;
        grain_ = 2 * (int)(0.045f * fs);                  // 90 ms grains, an even number of samples
        sh_.assign(fxd::nextPow2((uint32_t)grain_ + 8), 0.0f);
        shMask_ = (uint32_t)sh_.size() - 1;
        shLpA_ = 1.0f - std::exp(-2.0f * fxd::kPi * 4500.0f / fs);
        shHpA_ = 1.0f - std::exp(-2.0f * fxd::kPi * 100.0f / fs);
        lenA_ = 1.0f - std::exp(-1.0f / (0.15f * fs));
        preA_ = 1.0f - std::exp(-1.0f / (0.05f * fs));
        inStep_ = 1.0f / (0.010f * fs);
        mdStep_ = modMax_ / (0.060f * fs);
        sgStep_ = kShimmerGain / (0.030f * fs);
        static const float hz[2] = {0.37f, 0.61f};
        for (int k = 0; k < 2; ++k)
        {
            const float w = 2.0f * fxd::kPi * hz[k] / fs;
            rc_[k] = std::cos(w); rs_[k] = std::sin(w);
        }
        inFade_.prepare(fs);
        reset();
    }
    void reset()
    {
        for (int i = 0; i < 8; ++i) { std::fill(line_[i].begin(), line_[i].end(), 0.0f); damp_[i] = 0.0f; len_[i] = -1.0f; }
        for (int c = 0; c < 2; ++c)
        {
            for (int k = 0; k < 4; ++k) { std::fill(diff_[c][k].begin(), diff_[c][k].end(), 0.0f); dw_[c][k] = 0; }
            std::fill(pre_[c].begin(), pre_[c].end(), 0.0f);
            hp_[c] = 0.0f;
        }
        std::fill(sh_.begin(), sh_.end(), 0.0f);
        shLp_[0] = shLp_[1] = shHp_[0] = shHp_[1] = 0.0f; shW_ = 0; shPh_ = 0;
        zr_[0] = 1.0f; zi_[0] = 0.0f; zr_[1] = 0.0f; zi_[1] = 1.0f;
        w_ = 0; pw_ = 0; pd_ = -1.0f; first_ = true; settled_ = false; inFade_.g = 1.0f;
        key_[0] = key_[1] = key_[2] = -1.0f; lowCutKey_ = -1.0f; frozenKey_ = false;
    }
    void startFadeIn() { inFade_.start(); }
    // The loudest tail sample since the last call (the Reverb Now read-out).
    float takePeak() { const float p = wetPeak_; wetPeak_ = 0.0f; return p; }

    // Once the lines stand on whole samples with no modulation (always the case a moment after
    // Freeze), what goes round is copied exactly, so a frozen tail holds its level.
    void process(float* l, float* r, int n, const Settings& s)
    {
        const float scale = (0.3f + 1.3f * s.size) * (fs_ / 44100.0f);
        float tgt[8];
        for (int i = 0; i < 8; ++i)
        {
            tgt[i] = std::floor(kLine[i] * scale + 0.5f); // whole samples: no interpolation loss at rest
            if (len_[i] < 0.0f) len_[i] = tgt[i];
        }
        // Decay and Damp: each line's gain per pass, and the pole of its damping filter
        // (Jot's absorbent filter: gain g at the bottom, g^(1/alpha) at the top of the spectrum).
        if (s.decay != key_[0] || s.size != key_[1] || s.damp != key_[2] || s.freeze != frozenKey_)
        {
            key_[0] = s.decay; key_[1] = s.size; key_[2] = s.damp; frozenKey_ = s.freeze;
            const float extra = std::pow(100.0f, s.damp) - 1.0f;          // 1 / alpha - 1
            for (int i = 0; i < 8; ++i)
            {
                if (s.freeze) { gT_[i] = 1.0f; aT_[i] = 1.0f; continue; }
                const float loss = 6.9078f * tgt[i] / (fs_ * s.decay);     // -ln(gain)
                gT_[i] = std::exp(-loss);
                const float e = std::exp(fxd::clampf(extra * loss, 0.0f, 1.38f));   // at most 12 dB more per pass at the top
                aT_[i] = 2.0f / (1.0f + e);                                // 1 - pole
            }
            const float gm = gT_[3];
            shNorm_ = s.freeze ? 0.0f : kShimmerGain * std::sqrt(gm < 1.0f ? 1.0f - gm * gm : 0.0f);
        }
        if (s.lowCut != lowCutKey_)
        {
            lowCutKey_ = s.lowCut;
            hpA_ = 1.0f - std::exp(-2.0f * fxd::kPi * fxd::clampf(s.lowCut, 20.0f, 2000.0f) / fs_);
        }
        const float mdT = s.freeze ? 0.0f : s.mod * modMax_;
        const float sgT = s.shimmer * shNorm_;
        const float inT = s.freeze ? 0.0f : 1.0f;
        const float pdT = fxd::clampf(s.predelay, 0.0f, kMaxPredelay) * fs_;
        if (first_)
        {
            for (int i = 0; i < 8; ++i) { g_[i] = gT_[i]; a_[i] = aT_[i]; }
            mix_ = s.mix; md_ = mdT; sg_ = sgT; inG_ = inT; pd_ = pdT; first_ = false;
        }
        const float inv = 1.0f / (float)n;
        float dG[8], dA[8];
        for (int i = 0; i < 8; ++i) { dG[i] = (gT_[i] - g_[i]) * inv; dA[i] = (aT_[i] - a_[i]) * inv; }
        const float dM = (s.mix - mix_) * inv;
        float m = mix_, md = md_, sg = sg_;
        bool moving = false;
        for (int i = 0; i < 8; ++i) moving = moving || len_[i] != tgt[i];
        const bool modOn = md_ > 0.0f || mdT > 0.0f;
        const bool shimOn = sg_ > 0.0f || sgT > 0.0f;
        const float h = 0.35355339f;                          // 1 / sqrt(8)
        const int half = grain_ / 2;
        const float winStep = 2.0f / (float)grain_;
        float* pl = pre_[0].data();
        float* pr = pre_[1].data();
        float pk = wetPeak_;
        for (int sIdx = 0; sIdx < n; ++sIdx)
        {
            m += dM;
            // the modulation depth and the Shimmer feed move slowly (60 and 30 ms for their whole
            // range), so Freeze, which stops both, cannot tick
            if (md != mdT) md = md < mdT ? (md + mdStep_ < mdT ? md + mdStep_ : mdT) : (md - mdStep_ > mdT ? md - mdStep_ : mdT);
            if (sg != sgT) sg = sg < sgT ? (sg + sgStep_ < sgT ? sg + sgStep_ : sgT) : (sg - sgStep_ > sgT ? sg - sgStep_ : sgT);
            const float inL = l[sIdx], inR = r ? r[sIdx] : inL;
            // Pre-delay (a change glides over about 50 ms), then the low cut
            const float fi = inFade_.g >= 1.0f ? 1.0f : inFade_.next();
            pl[pw_] = inL * fi; pr[pw_] = inR * fi;
            if (pd_ != pdT)
            {
                pd_ += (pdT - pd_) * preA_;
                if (std::fabs(pdT - pd_) < 0.01f) pd_ = pdT;
            }
            const uint32_t ip = (uint32_t)pd_;
            const float pf = pd_ - (float)ip;
            float xl = pl[(pw_ - ip) & preMask_], xr = pr[(pw_ - ip) & preMask_];
            if (pf > 0.0f)
            {
                xl += (pl[(pw_ - ip - 1) & preMask_] - xl) * pf;
                xr += (pr[(pw_ - ip - 1) & preMask_] - xr) * pf;
            }
            pw_ = (pw_ + 1) & preMask_;
            hp_[0] += (xl - hp_[0]) * hpA_; xl -= hp_[0];
            hp_[1] += (xr - hp_[1]) * hpA_; xr -= hp_[1];
            if (inG_ != inT) inG_ = inG_ < inT ? (inG_ + inStep_ < inT ? inG_ + inStep_ : inT) : (inG_ - inStep_ > inT ? inG_ - inStep_ : inT);
            xl *= inG_; xr *= inG_;
            // Shimmer: two grains read the tail at double speed (one octave up), half a grain apart,
            // each under a triangle window; their sum goes back into both inputs.
            if (shimOn)
            {
                const int pb = shPh_ + half < grain_ ? shPh_ + half : shPh_ + half - grain_;
                const float wa = shPh_ < half ? (float)shPh_ * winStep : 2.0f - (float)shPh_ * winStep;
                const float up = wa * sh_[(shW_ - (uint32_t)(grain_ - shPh_)) & shMask_]
                               + (1.0f - wa) * sh_[(shW_ - (uint32_t)(grain_ - pb)) & shMask_];
                const float fed = up * sg;
                const float lim = fed / std::sqrt(1.0f + fed * fed);      // a ceiling: the feed can never run away
                xl += lim; xr += lim;
            }
            if (++shPh_ >= grain_) shPh_ = 0;
            for (int k = 0; k < 4; ++k)                       // series all-pass diffusion, each side its own
            {
                xl = allpass(xl, 0, k);
                xr = allpass(xr, 1, k);
            }
            if (moving)
            {
                moving = false;
                for (int i = 0; i < 8; ++i)
                {
                    if (len_[i] == tgt[i]) continue;
                    len_[i] += (tgt[i] - len_[i]) * lenA_;
                    if (std::fabs(tgt[i] - len_[i]) < 0.002f) len_[i] = tgt[i]; else moving = true;
                }
            }
            // Read the 8 lines. At rest: whole-sample reads, nothing is lost. Rev Mod moves four of
            // them (two on each side; the matrix spreads their movement over the whole tail), and a
            // Size change moves all eight: those are read between the samples.
            float v[8], y[8];
            if (moving)
                for (int i = 0; i < 8; ++i) v[i] = fxd::hermite(line_[i].data(), lineMask_, w_, len_[i]);
            else
                for (int i = 0; i < 8; ++i) v[i] = line_[i][(w_ - (uint32_t)len_[i]) & lineMask_];
            if (modOn)
            {
                for (int k = 0; k < 2; ++k)
                {
                    const float a = zr_[k] * rc_[k] - zi_[k] * rs_[k];
                    zi_[k] = zr_[k] * rs_[k] + zi_[k] * rc_[k];
                    zr_[k] = a;
                }
                v[2] = fxd::hermite(line_[2].data(), lineMask_, w_, len_[2] + md * zr_[0]);
                v[3] = fxd::hermite(line_[3].data(), lineMask_, w_, len_[3] + md * zi_[0]);
                v[6] = fxd::hermite(line_[6].data(), lineMask_, w_, len_[6] + md * zr_[1]);
                v[7] = fxd::hermite(line_[7].data(), lineMask_, w_, len_[7] + md * zi_[1]);
            }
            for (int i = 0; i < 8; ++i)
            {
                g_[i] += dG[i]; a_[i] += dA[i];
                damp_[i] += (v[i] - damp_[i]) * a_[i];
                y[i] = damp_[i] * g_[i];
            }
            const float wl = (damp_[0] - damp_[2] + damp_[4] - damp_[6]) * 0.70710678f;
            const float wr = (damp_[1] - damp_[3] + damp_[5] - damp_[7]) * 0.70710678f;
            // fast Walsh-Hadamard (8 x 8), normalised
            for (int span = 1; span < 8; span <<= 1)
                for (int i = 0; i < 8; i += span << 1)
                    for (int j = i; j < i + span; ++j) { const float a = y[j], b = y[j + span]; y[j] = a + b; y[j + span] = a - b; }
            for (int i = 0; i < 8; i += 2)
            {
                line_[i][w_] = y[i] * h + xl * kIn[i];
                line_[i + 1][w_] = y[i + 1] * h + xr * kIn[i + 1];
            }
            w_ = (w_ + 1) & lineMask_;
            // what the Shimmer will read: the tail's middle, below 4.5 kHz (two poles), so that one
            // octave up it stays below half the sample rate, and above 100 Hz (two poles): "an octave
            // up" of the very lowest frequencies is still the same frequencies, which would feed
            // themselves and grow
            shLp_[0] += (0.5f * (wl + wr) - shLp_[0]) * shLpA_;
            shLp_[1] += (shLp_[0] - shLp_[1]) * shLpA_;
            shHp_[0] += (shLp_[1] - shHp_[0]) * shHpA_;
            const float s1 = shLp_[1] - shHp_[0];
            shHp_[1] += (s1 - shHp_[1]) * shHpA_;
            sh_[shW_] = s1 - shHp_[1];
            shW_ = (shW_ + 1) & shMask_;
            l[sIdx] = inL + wl * m;
            if (r) r[sIdx] = inR + wr * m;
            const float aw = (std::fabs(wl) > std::fabs(wr) ? std::fabs(wl) : std::fabs(wr)) * m;   // display only
            if (aw > pk) pk = aw;
        }
        wetPeak_ = pk;
        for (int i = 0; i < 8; ++i) { g_[i] = gT_[i]; a_[i] = aT_[i]; }
        mix_ = s.mix; md_ = md; sg_ = sg;
        settled_ = !moving;
        for (int k = 0; k < 2; ++k)
        {
            const float nrm = 1.5f - 0.5f * (zr_[k] * zr_[k] + zi_[k] * zi_[k]);
            zr_[k] *= nrm; zi_[k] *= nrm;
        }
    }

private:
    static constexpr float kMaxScale = 1.6f;
    static constexpr float kModMax = 16.0f;              // samples at 44.1 kHz: Rev Mod 100 %
    static constexpr float kShimmerGain = 1.6f;          // the feed at Rev Shimmer 100 %, before the Decay scaling
    static constexpr float kLine[8] = {1031.0f, 1229.0f, 1381.0f, 1543.0f, 1693.0f, 1867.0f, 2003.0f, 2179.0f};
    static constexpr float kDiff[2][4] = {{113.0f, 162.0f, 241.0f, 399.0f}, {127.0f, 179.0f, 257.0f, 421.0f}};
    // Input signs. Two paths through the network that use the same two lines in the other order
    // arrive together; with these signs (against the output signs + - + -) half of those pairs add
    // and half cancel, on both sides alike, so a sound on one side gets a tail as loud on its own
    // side as on the other.
    static constexpr float kIn[8] = {0.5f, 0.5f, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 0.5f};

    float allpass(float x, int c, int k)
    {
        std::vector<float>& d = diff_[c][k];
        const uint32_t mk = (uint32_t)d.size() - 1;
        const float g = k < 2 ? 0.7f : 0.6f;
        const float delayed = d[(dw_[c][k] - diffLen_[c][k]) & mk];
        const float v = x + g * delayed;
        d[dw_[c][k]] = v;
        dw_[c][k] = (dw_[c][k] + 1) & mk;
        return delayed - g * v;
    }

    float fs_ = 44100.0f, modMax_ = 16.0f;
    std::vector<float> line_[8];
    uint32_t lineMask_ = 0, w_ = 0;
    float len_[8] = {}, damp_[8] = {}, lenA_ = 0.001f;
    float g_[8] = {}, a_[8] = {}, gT_[8] = {}, aT_[8] = {};
    float key_[3] = {-1.0f, -1.0f, -1.0f}, lowCutKey_ = -1.0f;
    bool frozenKey_ = false, settled_ = false;
    std::vector<float> diff_[2][4];
    uint32_t diffLen_[2][4] = {{1, 1, 1, 1}, {1, 1, 1, 1}}, dw_[2][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}};
    std::vector<float> pre_[2];                          // pre-delay
    uint32_t preMask_ = 0, pw_ = 0;
    float pd_ = -1.0f, preA_ = 0.001f;
    float hp_[2] = {0, 0}, hpA_ = 0.003f;                // Rev Low Cut
    float inG_ = 1.0f, inStep_ = 0.002f;                 // the input gate (Freeze closes it)
    std::vector<float> sh_;                              // Shimmer: the tail, for the octave-up grains
    uint32_t shMask_ = 0, shW_ = 0;
    int grain_ = 3968, shPh_ = 0;
    float shLp_[2] = {0, 0}, shHp_[2] = {0, 0}, shLpA_ = 0.5f, shHpA_ = 0.01f, shNorm_ = 0.0f;
    float rc_[2] = {1, 1}, rs_[2] = {0, 0}, zr_[2] = {1, 0}, zi_[2] = {0, 1};
    float mix_ = 0, md_ = 0, sg_ = 0, mdStep_ = 0.01f, sgStep_ = 0.001f;
    float wetPeak_ = 0.0f;
    bool first_ = true;
    fxd::InFade inFade_;
};

} // namespace ncs

#endif // NOCTO_FX_REVERB_H
