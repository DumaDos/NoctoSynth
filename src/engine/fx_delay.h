// fx_delay.h - NoctoSynth's Delay stage: a tempo-synced stereo echo with four modes.
//
// SPDX-License-Identifier: MIT
//
// Written for this project (no third-party code).
//
//   Ping-pong  the input (left + right) goes into the left line, the left line feeds the right
//              one and the right one feeds the left: echoes at 1, 3, 5 x the time on the left and
//              at 2, 4, 6 x on the right.
//   Stereo     left and right each have their own line and feed themselves.
//   Tape       as Stereo, with wow and flutter on the echo time, a narrower band and a softer
//              saturation in the loop: every repeat is a little duller, rounder and less steady.
//   Diffuse    as Stereo, with three all-pass diffusers in each loop: every repeat is smeared a
//              little more, so the echoes melt into a wash.
//
//   Feedback   how much of each echo is fed back (0..95 %), through the Tone filter and a soft limiter.
//   Tone       the band of the echoes. 0: 80 Hz .. 7 kHz. Towards -100 the top comes down to about
//              760 Hz (dark, each repeat darker); towards +100 the top opens to 17 kHz and the
//              bottom rises to about 790 Hz (thin and bright).
//   Mod        a slow sine moves the echo time (up to +-3 ms; left and right a quarter turn
//              apart), so the repeats shimmer in pitch. In Tape it deepens the wow and flutter.
//   Spread     Ping-pong: how far the echoes go to each side (0 = both in the middle, 100 % =
//              hard left and right). The other modes: the right echo is up to 25 ms later than
//              the left one.
//   Duck       turns the echoes down while you play: the louder the input, the lower the echoes
//              (at 100 % they are silent under a loud note), and they come back about a quarter
//              of a second after the input stops. The echoes keep going round inside; only what
//              is heard of them is turned down.
//   Mix        the level of the echoes added to the dry signal.
//
// A change of the echo time glides (about 80 ms), like a tape machine changing speed.

#ifndef NOCTO_FX_DELAY_H
#define NOCTO_FX_DELAY_H

#include "engine/fx.h"

namespace ncs {

class Delay
{
public:
    enum { kPingPong = 0, kStereo, kTape, kDiffuse, kNumModes };
    static constexpr float kMaxSeconds = 6.0f;
    static constexpr float kSpreadSec = 0.025f;          // Spread 100 %: the right echo is this much later

    struct Settings
    {
        int mode = kPingPong;
        float seconds = 0.375f, feedback = 0.3f, tone = 0.0f, mix = 0.0f, mod = 0.0f, spread = 0.5f, duck = 0.0f;
    };

    void prepare(float fs)
    {
        fs_ = fs;
        size_ = fxd::nextPow2((uint32_t)(kMaxSeconds * fs) + 8);
        for (int c = 0; c < 2; ++c) buf_[c].assign(size_, 0.0f);
        mask_ = size_ - 1;
        timeA_ = 1.0f - std::exp(-1.0f / (0.08f * fs));
        modA_ = 1.0f - std::exp(-1.0f / (0.05f * fs));
        duckAtt_ = 1.0f - std::exp(-1.0f / (0.004f * fs));
        duckRel_ = 1.0f - std::exp(-1.0f / (0.25f * fs));
        static const float hz[3] = {0.31f, 0.47f, 6.1f};  // Mod sine, tape wow, tape flutter
        for (int k = 0; k < 3; ++k)
        {
            const float w = 2.0f * fxd::kPi * hz[k] / fs;
            rc_[k] = std::cos(w); rs_[k] = std::sin(w);
        }
        for (int c = 0; c < 2; ++c)
        {
            apSum_[c] = 0.0f;
            for (int k = 0; k < kAps; ++k)
            {
                const uint32_t len = (uint32_t)(kApLen[c][k] * fs / 44100.0f);
                apLen_[c][k] = len < 1 ? 1 : len;
                ap_[c][k].assign(fxd::nextPow2(apLen_[c][k] + 2), 0.0f);
                apSum_[c] += (float)apLen_[c][k];
            }
        }
        inFade_.prepare(fs);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c)
        {
            std::fill(buf_[c].begin(), buf_[c].end(), 0.0f);
            lp_[c] = hp_[c] = 0.0f; time_[c] = -1.0f;
            for (int k = 0; k < kAps; ++k) { std::fill(ap_[c][k].begin(), ap_[c][k].end(), 0.0f); apW_[c][k] = 0; }
        }
        for (int k = 0; k < 3; ++k) { zr_[k] = 1.0f; zi_[k] = 0.0f; }
        w_ = 0; first_ = true; inFade_.g = 1.0f; env_ = 0.0f; toneKey_ = -9.0f; modeKey_ = -1;
    }
    void startFadeIn() { inFade_.start(); }
    // The loudest echo sample since the last call (the Delay Now read-out).
    float takePeak() { const float p = wetPeak_; wetPeak_ = 0.0f; return p; }

    void process(float* l, float* r, int n, const Settings& s)
    {
        const int mode = s.mode;
        // where the two lines are read (samples behind the write position)
        const float modAmt = mode == kTape ? 0.0f : s.mod * s.mod * 0.003f * fs_;
        const float wowAmt = mode == kTape ? (0.0005f + 0.0025f * s.mod) * fs_ : 0.0f;
        const float flutAmt = mode == kTape ? (0.00002f + 0.00006f * s.mod) * fs_ : 0.0f;
        const float lo = modAmt + wowAmt + flutAmt + 4.0f, hi = (float)size_ - lo - 4.0f;
        float tgt[2] = {s.seconds * fs_, s.seconds * fs_};
        if (mode != kPingPong) tgt[1] += s.spread * kSpreadSec * fs_;
        if (mode == kDiffuse) { tgt[0] -= apSum_[0]; tgt[1] -= apSum_[1]; }   // the diffusers take their own time
        for (int c = 0; c < 2; ++c)
        {
            tgt[c] = fxd::clampf(tgt[c], lo, hi);
            if (time_[c] < 0.0f) time_[c] = tgt[c];
        }
        // Tone: the band of the echoes (low-pass, then high-pass)
        if (s.tone != toneKey_ || mode != modeKey_)
        {
            toneKey_ = s.tone; modeKey_ = mode;
            float top = 7000.0f * std::exp2(s.tone < 0.0f ? 3.2f * s.tone : 1.3f * s.tone);
            float bottom = 80.0f * std::exp2(s.tone > 0.0f ? 3.3f * s.tone : 0.0f);
            if (mode == kTape) { top *= 0.65f; bottom *= 1.5f; }
            lpA_ = 1.0f - std::exp(-2.0f * fxd::kPi * fxd::clampf(top, 200.0f, 0.45f * fs_) / fs_);
            hpA_ = 1.0f - std::exp(-2.0f * fxd::kPi * bottom / fs_);
        }
        const float sideA = mode == kPingPong ? 0.5f + 0.5f * s.spread : 1.0f;   // own side / other side of the wet signal
        if (first_) { fb_ = s.feedback; mix_ = s.mix; duck_ = s.duck; side_ = sideA; mod_ = modAmt; wow_ = wowAmt; flut_ = flutAmt; first_ = false; }
        const float inv = 1.0f / (float)n;
        const float dF = (s.feedback - fb_) * inv, dM = (s.mix - mix_) * inv, dDk = (s.duck - duck_) * inv;
        const float dS = (sideA - side_) * inv;
        float f = fb_, m = mix_, dk = duck_, sa = side_;
        // How far Mod, wow and flutter move the echo time glides (about 50 ms), so a jump of
        // Delay Mod bends the echoes' pitch for a moment instead of ticking.
        float md = mod_, wow = wow_, flut = flut_;
        float* b0 = buf_[0].data();
        float* b1 = buf_[1].data();
        const bool lfo = mode != kTape && (modAmt > 0.0f || mod_ > 1e-4f);
        float pk = wetPeak_;
        for (int i = 0; i < n; ++i)
        {
            f += dF; m += dM; dk += dDk; sa += dS;
            md += (modAmt - md) * modA_;
            time_[0] += (tgt[0] - time_[0]) * timeA_;
            time_[1] += (tgt[1] - time_[1]) * timeA_;
            float dl = time_[0], dr = time_[1];
            if (lfo)
            {
                rotate(0);
                dl += md * zr_[0]; dr += md * zi_[0];
            }
            else if (mode == kTape)
            {
                rotate(1); rotate(2);
                wow += (wowAmt - wow) * modA_; flut += (flutAmt - flut) * modA_;
                dl += wow * zr_[1] + flut * zr_[2];
                dr += wow * zi_[1] + flut * zi_[2];
            }
            if (dl < 2.0f) dl = 2.0f;                         // never read ahead of the write position
            if (dr < 2.0f) dr = 2.0f;
            const float inL = l[i], inR = r ? r[i] : inL;
            const float fl = band(fxd::hermite(b0, mask_, w_, dl), 0);
            const float fr = band(fxd::hermite(b1, mask_, w_, dr), 1);
            const float fi = inFade_.g >= 1.0f ? 1.0f : inFade_.next();
            switch (mode)
            {
                case kStereo:
                    b0[w_] = soft(inL * fi + f * fl);
                    b1[w_] = soft(inR * fi + f * fr);
                    break;
                case kTape:
                    b0[w_] = tape(inL * fi + f * fl);
                    b1[w_] = tape(inR * fi + f * fr);
                    break;
                case kDiffuse:
                    b0[w_] = soft(diffuse(inL * fi + f * fl, 0));
                    b1[w_] = soft(diffuse(inR * fi + f * fr, 1));
                    break;
                default:
                    b0[w_] = soft(0.5f * (inL + inR) * fi + f * fr);   // left line: input + right's echo
                    b1[w_] = soft(f * fl);                             // right line: left's echo
                    break;
            }
            w_ = (w_ + 1) & mask_;
            // Duck: follow the input's level, turn the echoes down by it
            const float lev = std::fabs(inL) > std::fabs(inR) ? std::fabs(inL) : std::fabs(inR);
            env_ += (lev - env_) * (lev > env_ ? duckAtt_ : duckRel_);
            const float e = env_ * kDuckSense;
            const float g = m * (1.0f - dk * (e < 1.0f ? e : 1.0f));
            l[i] = inL + (sa * fl + (1.0f - sa) * fr) * g;
            if (r) r[i] = inR + (sa * fr + (1.0f - sa) * fl) * g;
            const float aw = (std::fabs(fl) > std::fabs(fr) ? std::fabs(fl) : std::fabs(fr)) * g;   // display only
            if (aw > pk) pk = aw;
        }
        wetPeak_ = pk;
        fb_ = s.feedback; mix_ = s.mix; duck_ = s.duck; side_ = sideA;
        mod_ = md; wow_ = wow; flut_ = flut;
        for (int k = 0; k < 3; ++k)
        {
            const float nrm = 1.5f - 0.5f * (zr_[k] * zr_[k] + zi_[k] * zi_[k]);
            zr_[k] *= nrm; zi_[k] *= nrm;
        }
    }

private:
    static constexpr int kAps = 3;
    static constexpr float kApLen[2][kAps] = {{211.0f, 419.0f, 733.0f}, {239.0f, 461.0f, 797.0f}};   // samples at 44.1 kHz
    static constexpr float kDuckSense = 4.0f;            // an input peak of 0.25 or more ducks fully

    void rotate(int k)
    {
        const float a = zr_[k] * rc_[k] - zi_[k] * rs_[k];
        zi_[k] = zr_[k] * rs_[k] + zi_[k] * rc_[k];
        zr_[k] = a;
    }
    float band(float x, int c)
    {
        lp_[c] += (x - lp_[c]) * lpA_;
        hp_[c] += (lp_[c] - hp_[c]) * hpA_;
        return lp_[c] - hp_[c];
    }
    // Three all-pass diffusers in a row: the level stays, the timing of the parts is smeared.
    float diffuse(float x, int c)
    {
        for (int k = 0; k < kAps; ++k)
        {
            std::vector<float>& d = ap_[c][k];
            const uint32_t mk = (uint32_t)d.size() - 1;
            const float delayed = d[(apW_[c][k] - apLen_[c][k]) & mk];
            const float v = x + 0.6f * delayed;
            d[apW_[c][k]] = v;
            apW_[c][k] = (apW_[c][k] + 1) & mk;
            x = delayed - 0.6f * v;
        }
        return x;
    }
    static float soft(float x) { return x / std::sqrt(1.0f + 0.25f * x * x); }   // ~unity below 0.5, limits near 2
    static float tape(float x) { return x / std::sqrt(1.0f + 0.5f * x * x); }    // rounder: limits near 1.4

    float fs_ = 44100.0f;
    std::vector<float> buf_[2];
    uint32_t size_ = 0, mask_ = 0, w_ = 0;
    float lp_[2] = {0, 0}, hp_[2] = {0, 0}, lpA_ = 0.5f, hpA_ = 0.01f, timeA_ = 0.001f;
    float time_[2] = {-1.0f, -1.0f};
    float fb_ = 0, mix_ = 0, duck_ = 0, side_ = 1, mod_ = 0, wow_ = 0, flut_ = 0, modA_ = 0.001f;
    float wetPeak_ = 0.0f;
    float toneKey_ = -9.0f;
    int modeKey_ = -1;
    float rc_[3] = {1, 1, 1}, rs_[3] = {0, 0, 0}, zr_[3] = {1, 1, 1}, zi_[3] = {0, 0, 0};
    float env_ = 0, duckAtt_ = 0.01f, duckRel_ = 0.0001f;
    std::vector<float> ap_[2][kAps];
    uint32_t apLen_[2][kAps] = {{1, 1, 1}, {1, 1, 1}}, apW_[2][kAps] = {{0, 0, 0}, {0, 0, 0}};
    float apSum_[2] = {0, 0};
    bool first_ = true;
    fxd::InFade inFade_;
};

} // namespace ncs

#endif // NOCTO_FX_DELAY_H
