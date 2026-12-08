// waves.h - the 46 waves of noctosynthesis: 34 static spectra and 12 tables swept by Scan.
//
// SPDX-License-Identifier: MIT
//
// A wave is a list of up to 512 partials: a frequency ratio (multiple of the played note's
// frequency) for each, and one or more "frames" of amplitudes.
//   * A static wave (0..33) has one frame.
//   * A table (34..45) has 16 frames. Scan moves through them and blends the two nearest frames
//     partial by partial. Frames hold amplitudes only: the ratios are shared by all 16, so the
//     partials' frequencies never change while scanning and the oscillator cost stays the same.
// Vowel waves also carry a formant curve in Hz per frame, so their amplitudes depend on the pitch
// (applied per partial in the engine).
//
// Everything is computed in code, so there is nothing to license and no Content folder. The vowel
// formant frequencies are the classic Peterson & Barney (1952) averages for adult male speakers, a
// published measurement used throughout speech science. The other ratios and levels are textbook
// acoustics (bar, membrane, bell and ring modes), textbook FM (sidebands with Bessel-function
// levels), the Fourier series of simple shapes, or plain formulas chosen by ear. Nothing is sampled
// and nothing imitates an instrument.
//
// WAVE INDICES ARE PERMANENT (projects and presets store them): only ever APPEND after 45.
// Every frame is scaled to the same loudness (RMS 0.3 at 65.4 Hz, vowels at 130.8 Hz), so Scan
// changes the colour and not the level.
//
// The bank is read-only after it is built, and one copy is shared by every NoctoSynth in the MPC
// process (WaveBank::shared(), built the first time a plugin instance is created; not realtime).

#ifndef NOCTO_WAVES_H
#define NOCTO_WAVES_H

#include "engine/simd.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace ncs {

constexpr int kMaxPartials = 512;
constexpr int kGroups = kMaxPartials / 4;      // v4f groups of partials
constexpr int kNumWaves = 46;                  // range of the Wave A / B / C / D parameters
constexpr int kFirstTable = 34;                // waves 34..45 are tables
constexpr int kTableFrames = 16;

struct WaveFrame
{
    v4f amp[kGroups];
    float fFreq[4] = {0, 0, 0, 0};              // formant centre frequencies (Hz)
    float fInvHalfWidth[4] = {1, 1, 1, 1};      // 1 / half-width (Hz)
    float fGain[4] = {0, 0, 0, 0};
    float fFloor = 0.0f;

    float& a(int k) { return reinterpret_cast<float*>(amp)[k]; }
    float a(int k) const { return reinterpret_cast<const float*>(amp)[k]; }

    // Formant gain at frequency f (Hz), 4 partials at a time.
    v4f formantGain(v4f f) const
    {
        v4f g = splat(fFloor);
        for (int i = 0; i < 4; ++i)
        {
            const v4f x = (f - splat(fFreq[i])) * splat(fInvHalfWidth[i]);
            g += splat(fGain[i]) / (splat(1.0f) + x * x);
        }
        return g;
    }
    float formantGain1(float f) const
    {
        float g = fFloor;
        for (int i = 0; i < 4; ++i) { float x = (f - fFreq[i]) * fInvHalfWidth[i]; g += fGain[i] / (1.0f + x * x); }
        return g;
    }
};

struct Wave
{
    char name[16] = "---";
    bool formant = false;                       // frames carry a formant curve (vowels)
    bool indexed = false;                       // partial k is (about) harmonic k + 1: Formant can warp by partial number
    int frames = 1;                             // 1 = static wave, 16 = table
    const WaveFrame* frame = nullptr;           // frames[0..frames)
    float corr[kTableFrames] = {};              // how alike frames i and i + 1 are (0..1), for equal-loudness blends
    v4f ratio[kGroups];

    float& r(int k) { return reinterpret_cast<float*>(ratio)[k]; }
};

// One wave at one Scan position: the two frames around it and their weights. Built once per
// control frame per voice job (a few instructions), used for every group of partials.
struct WaveTap
{
    const Wave* w = nullptr;
    const WaveFrame* f0 = nullptr;
    const WaveFrame* f1 = nullptr;
    float k0 = 1.0f, k1 = 0.0f;                 // frame weights (with the equal-loudness gain)
    bool blend = false;                         // false: f0 alone (a static wave, or Scan exactly on a frame)
};

inline WaveTap tapWave(const Wave& w, float scan)
{
    WaveTap t;
    t.w = &w;
    t.f0 = t.f1 = w.frame;
    if (w.frames <= 1) return t;
    const float pos = (scan < 0.0f ? 0.0f : (scan > 1.0f ? 1.0f : scan)) * (float)(w.frames - 1);
    int i = (int)pos;
    if (i > w.frames - 2) i = w.frames - 2;
    const float fr = pos - (float)i;
    t.f0 = w.frame + i;
    t.f1 = w.frame + i + 1;
    if (fr <= 0.0f) return t;
    if (fr >= 1.0f) { t.f0 = t.f1; return t; }
    // Two frames with different partials would dip in level half-way: gain = 1 / blended RMS.
    const float c = w.corr[i];
    const float p = (1.0f - fr) * (1.0f - fr) + fr * fr + 2.0f * fr * (1.0f - fr) * c;
    const float g = 1.0f / std::sqrt(p > 0.5f ? p : 0.5f);
    t.k0 = (1.0f - fr) * g;
    t.k1 = fr * g;
    t.blend = true;
    return t;
}

// Amplitudes of one group of 4 partials at frequencies fk (Hz; only vowels use them).
inline v4f tapAmp(const WaveTap& t, int g, v4f fk)
{
    v4f a = t.f0->amp[g];
    if (t.w->formant) a = a * t.f0->formantGain(fk);
    if (!t.blend) return a;
    v4f b = t.f1->amp[g];
    if (t.w->formant) b = b * t.f1->formantGain(fk);
    return a * splat(t.k0) + b * splat(t.k1);
}

// Formant warp of a frame whose partials are numbered harmonics: partial k takes the (interpolated)
// amplitude the frame has at partial number k x fac.
inline v4f warpFrame(const WaveFrame& F, int g, float fac)
{
    const float* amp = reinterpret_cast<const float*>(F.amp);
    v4f out;
    for (int k = 0; k < 4; ++k)
    {
        const float vk = (float)(g * 4 + k + 1) * fac;
        const int lo = (int)vk;
        const float fr = vk - (float)lo;
        float a = 0.0f;
        if (lo >= 1 && lo <= kMaxPartials) a += (1.0f - fr) * amp[lo - 1];
        if (lo >= 0 && lo < kMaxPartials) a += fr * amp[lo];
        out[k] = a;
    }
    return out;
}

// The same group with the Formant warp applied: vowels move their formant curve (fmtInv = 1 /
// formant shift ratio), numbered-harmonic waves are read at partial number k x fac, and waves whose
// partials are not numbered harmonics (bells, bars, chords...) are left alone.
inline v4f tapAmpWarped(const WaveTap& t, int g, v4f fk, float fmtInv, float fac)
{
    const Wave& w = *t.w;
    if (w.formant) return tapAmp(t, g, fk * splat(fmtInv));
    if (!w.indexed) return tapAmp(t, g, fk);
    const v4f a = warpFrame(*t.f0, g, fac);
    if (!t.blend) return a;
    return a * splat(t.k0) + warpFrame(*t.f1, g, fac) * splat(t.k1);
}

class WaveBank
{
public:
    // The one bank of this process. The first call builds it (allocates: never call it first from
    // the audio thread; the plugin's constructor does).
    static const WaveBank& shared()
    {
        static const WaveBank bank;
        return bank;
    }

    const Wave& get(int index) const
    {
        if (index < 0 || index >= kNumWaves) index = 0;
        return waves_[(size_t)index];
    }
    const char* name(int index) const { return get(index).name; }

private:
    static constexpr float kTargetRms = 0.3f;   // every frame is scaled to this RMS (see normalise)
    static constexpr double kPiD = 3.14159265358979323846;

    WaveBank()
    {
        waves_.reserve(kNumWaves);
        frames_.reserve((size_t)(kFirstTable + (kNumWaves - kFirstTable) * kTableFrames));
        buildStatic();
        buildTables();
        // Frame pointers and blend correlations, now that nothing moves any more.
        size_t first = 0;
        for (Wave& w : waves_)
        {
            w.frame = &frames_[first];
            for (int i = 0; i + 1 < w.frames; ++i) w.corr[i] = correlation(w, frames_[first + (size_t)i], frames_[first + (size_t)i + 1]);
            first += (size_t)w.frames;
        }
    }

    // ---------------------------------------------------------------------------------------
    // Static waves 0..33
    // ---------------------------------------------------------------------------------------
    void buildStatic()
    {
        harmonic("Saw",      [](int k) { return 1.0f / (float)k; });
        harmonic("Soft Saw", [](int k) { return std::pow((float)k, -1.6f); });
        harmonic("Square",   [](int k) { return (k & 1) ? 1.0f / (float)k : 0.0f; });
        harmonic("Triangle", [](int k) { return (k & 1) ? 1.0f / (float)(k * k) : 0.0f; });
        harmonic("Pulse 25", [](int k) { return std::fabs(std::sin(3.14159265f * (float)k * 0.25f)) / (float)k; });
        harmonic("Pulse 10", [](int k) { return std::fabs(std::sin(3.14159265f * (float)k * 0.10f)) / (float)k; });
        harmonic("Sine",     [](int k) { return k == 1 ? 1.0f : 0.0f; });
        // Ladder 1..4: nine partials at 0.5, 1, 1.5, 2, 3, 4, 5, 6 and 8 x the note, each at one of 9
        // levels (0 = off, 8 = full, 3 dB per step). The digits are in the order 0.5, 1.5, 1, 2, 3, 4, 5, 6, 8.
        stack("Ladder 1", "888000000");
        stack("Ladder 2", "688600000");
        stack("Ladder 3", "888888888");
        stack("Ladder 4", "800000008");
        // Vowels: F1 F2 F3 (Peterson & Barney 1952, adult male averages) + a shared F4.
        for (int v = 0; v < 5; ++v)
        {
            static const char* const names[5] = {"Vowel A", "Vowel E", "Vowel I", "Vowel O", "Vowel U"};
            Wave& w = begin(names[v], 1);
            w.formant = true;
            vowelFrame(w, 0, kVowelF[v][0], kVowelF[v][1], kVowelF[v][2]);
        }
        {   // Bell: partials of a cast bell relative to its strike note ("nominal" = 1).
            static const float r[] = {0.25f, 0.5f, 0.6f, 0.75f, 1.0f, 1.25f, 1.335f, 1.5f, 2.0f, 2.5f, 2.67f, 3.0f, 3.36f, 4.0f};
            static const float a[] = {0.5f, 0.45f, 0.55f, 0.25f, 0.7f, 0.35f, 0.25f, 0.2f, 0.25f, 0.12f, 0.1f, 0.08f, 0.06f, 0.05f};
            explicitList("Bell", r, a, 14);
        }
        {   // Bar: bending modes of a free-free bar.
            static const float r[] = {1.0f, 2.756f, 5.404f, 8.933f, 13.344f, 18.638f};
            static const float a[] = {1.0f, 0.35f, 0.15f, 0.07f, 0.035f, 0.02f};
            explicitList("Bar", r, a, 6);
        }
        {   // Membrane: circular membrane modes (zeros of Bessel functions, relative to the (0,1) mode).
            static const float r[] = {1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f,
                                      3.600f, 3.652f, 4.060f, 4.154f, 4.601f, 4.832f, 4.903f, 5.131f};
            float a[16];
            for (int k = 0; k < 16; ++k) a[k] = 1.0f / (1.0f + 0.6f * (float)k);
            explicitList("Membrane", r, a, 16);
        }
        {   // Metal: partial k at k^1.35 times the fundamental.
            Wave& w = begin("Metal", 1);
            for (int k = 0; k < kMaxPartials; ++k)
            {
                w.r(k) = std::pow((float)(k + 1), 1.35f);
                fr(w, 0).a(k) = std::pow((float)(k + 1), -1.1f);
            }
            normalise(w, 0, 65.4f);
        }
        {   // Warp: the inharmonicity of a stiff string, B = 0.0004.
            Wave& w = begin("Warp", 1);
            w.indexed = true;
            const float B = 0.0004f;
            for (int k = 0; k < kMaxPartials; ++k)
            {
                const float n = (float)(k + 1);
                w.r(k) = n * std::sqrt(1.0f + B * n * n) / std::sqrt(1.0f + B);
                fr(w, 0).a(k) = std::pow(n, -1.1f);
            }
            normalise(w, 0, 65.4f);
        }
        {   // FM Bell: carrier : modulator 1 : 3.5, modulation index 1.8. Sidebands at |1 +- 3.5 n| with
            // Bessel-function levels J0..J4(1.8) = .34 .58 .31 .10 .03 (the carrier raised a little).
            static const float r[] = {1.0f, 2.5f, 4.5f, 6.0f, 8.0f, 9.5f, 11.5f, 13.0f, 15.0f};
            static const float a[] = {0.6f, 0.58f, 0.58f, 0.31f, 0.31f, 0.1f, 0.1f, 0.03f, 0.03f};
            explicitList("FM Bell", r, a, 9);
        }
        {   // Clank: two square waves a fifth-and-a-bit apart (ratio 1.4815), odd harmonics 1/k, through a
            // band-pass around 4.8 x the note. The played note is the lower square, so it plays in tune.
            float r[16], a[16];
            int n = 0;
            for (int sq = 0; sq < 2; ++sq)
                for (int h = 1; h <= 15; h += 2)
                {
                    const float ratio = (float)h * (sq ? 1.4815f : 1.0f);
                    const float o = std::log2(ratio / 4.8f);
                    r[n] = ratio;
                    a[n] = (sq ? 0.9f : 1.0f) / (float)h * (0.25f + 1.0f / (1.0f + o * o));
                    ++n;
                }
            sortByRatio(r, a, n);
            explicitList("Clank", r, a, n);
        }
        // Pluck: a string plucked at about 1/5 of its length (|sin(k pi p)| / k^1.4). Presets add Decay Tilt.
        harmonic("Pluck",    [](int k) { return std::fabs(std::sin(3.14159265f * (float)k / 5.3f)) * std::pow((float)k, -1.4f); });
        {   // Supersaw: three saws detuned -12, 0 and +9 cents, as three partials per harmonic (k = 1..170),
            // so the beating comes free, without Unison. Partials are interleaved (harmonic 1's three, then
            // harmonic 2's...), so Quality 256 gives 85 harmonics: fine from C3 up, use 512 for low notes.
            Wave& w = begin("Supersaw", 1);
            const float det[3] = {std::pow(2.0f, -12.0f / 1200.0f), 1.0f, std::pow(2.0f, 9.0f / 1200.0f)};
            const float lvl[3] = {0.8f, 1.0f, 0.8f};
            for (int k = 0; k < kMaxPartials; ++k)
            {
                const int h = k / 3 + 1, c = k % 3;
                w.r(k) = (float)h * det[c];
                fr(w, 0).a(k) = h <= 170 ? lvl[c] / (float)h : 0.0f;
            }
            normalise(w, 0, 65.4f);
        }
        {   // Noise: 512 partials at pseudo-random frequencies from 0.3 to 150 x the note (log-uniform, so
            // about equal energy per octave: pink-like), with random levels. Their order follows a
            // golden-ratio sequence, so any Quality (the first 64 / 128 / 256 / 512) still spans the whole
            // range. Pitched noise: breath, air, risers, sweeps with the filter or Formant.
            Wave& w = begin("Noise", 1);
            uint32_t seed = 0x5EED1234u;
            auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1.0f / 16777216.0f); };
            for (int k = 0; k < kMaxPartials; ++k)
            {
                const float x = std::fmod(0.5f + 0.6180339887f * (float)k, 1.0f);
                const float jitter = (rnd() - 0.5f) * (1.0f / (float)kMaxPartials);
                w.r(k) = 0.3f * std::pow(500.0f, clampUnit(x + jitter));
                fr(w, 0).a(k) = 0.5f + 0.5f * rnd();
            }
            normalise(w, 0, 65.4f);
        }
        // --- new in NoctoSynth: 26..33 ---------------------------------------------------------------
        {   // Octaves: 1, 2, 4, 8, 16 x the note, 3 dB quieter each.
            static const float r[] = {1.0f, 2.0f, 4.0f, 8.0f, 16.0f};
            static const float a[] = {1.0f, 0.708f, 0.5f, 0.354f, 0.25f};
            explicitList("Octaves", r, a, 5);
        }
        {   // Fifths: a stack of pure 3:2 fifths above the note (1, 1.5, 2.25, 3.375...), 3 dB quieter each.
            float r[8], a[8];
            for (int k = 0; k < 8; ++k) { r[k] = std::pow(1.5f, (float)k); a[k] = std::pow(0.708f, (float)k); }
            explicitList("Fifths", r, a, 8);
        }
        // Minor / Sus: one key plays a whole triad. Each chord tone (equal-tempered) gets its own harmonic
        // series, interleaved (harmonic 1 of the three tones, then harmonic 2 of the three...).
        chord("Minor", 3.0f, 7.0f);
        chord("Sus", 5.0f, 7.0f);
        // Hollow: odd harmonics with the 3rd left out.
        harmonic("Hollow",   [](int k) { return ((k & 1) && k != 3) ? 1.0f / (float)k : 0.0f; });
        {   // Glass: a few sparse, high partials at the ring modes of a thin shell,
            // sqrt(n^2 (n^2 - 1)^2 / (n^2 + 1)) for n = 2..8, relative to the first.
            float r[7], a[7];
            for (int n = 2; n <= 8; ++n)
            {
                const double n2 = (double)(n * n);
                r[n - 2] = (float)(std::sqrt(n2 * (n2 - 1.0) * (n2 - 1.0) / (n2 + 1.0)) / std::sqrt(4.0 * 9.0 / 5.0));
                a[n - 2] = std::pow(0.68f, (float)(n - 2));
            }
            explicitList("Glass", r, a, 7);
        }
        // Air: upper harmonics only (a soft band around the 20th), no fundamental.
        harmonic("Air",      [](int k) {
            if (k < 6) return 0.0f;
            const float o = std::log2((float)k / 20.0f) / 0.9f;
            return std::exp(-0.5f * o * o) / std::sqrt((float)k);
        });
        // Shade: every harmonic, with a steep roll-off (k^-2.5): dark and round.
        harmonic("Shade",    [](int k) { return std::pow((float)k, -2.5f); });
    }

    // ---------------------------------------------------------------------------------------
    // Tables 34..45, 16 frames each
    // ---------------------------------------------------------------------------------------
    void buildTables()
    {
        const int N = kTableFrames;
        {   // Build: adds harmonics one by one, from a sine up to a full saw.
            static const int count[kTableFrames] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 256, 512};
            Wave& w = beginHarmonicTable("Build");
            for (int j = 0; j < N; ++j)
            {
                for (int k = 1; k <= kMaxPartials; ++k) fr(w, j).a(k - 1) = k <= count[j] ? 1.0f / (float)k : 0.0f;
                normalise(w, j, 65.4f);
            }
        }
        {   // Shape: sine -> triangle -> saw -> square (anchors at frames 0, 5, 10, 15).
            Wave& w = beginHarmonicTable("Shape");
            std::vector<float> anchor[4];
            for (int s = 0; s < 4; ++s)
            {
                anchor[s].assign(kMaxPartials, 0.0f);
                double sum = 0.0;
                for (int k = 1; k <= kMaxPartials; ++k)
                {
                    float a;
                    switch (s)
                    {
                        case 0: a = k == 1 ? 1.0f : 0.0f; break;
                        case 1: a = (k & 1) ? 1.0f / (float)(k * k) : 0.0f; break;
                        case 2: a = 1.0f / (float)k; break;
                        default: a = (k & 1) ? 1.0f / (float)k : 0.0f; break;
                    }
                    anchor[s][(size_t)(k - 1)] = a;
                    if ((float)k * 65.4f < 20000.0f) sum += (double)a * (double)a;
                }
                const float sc = (float)(1.0 / std::sqrt(sum));
                for (float& a : anchor[s]) a *= sc;
            }
            for (int j = 0; j < N; ++j)
            {
                const float pos = (float)j / 5.0f;
                const int s = j >= 15 ? 2 : (int)pos;
                const float f = pos - (float)s;
                for (int k = 0; k < kMaxPartials; ++k)
                    fr(w, j).a(k) = anchor[s][(size_t)k] + (anchor[s + 1][(size_t)k] - anchor[s][(size_t)k]) * f;
                normalise(w, j, 65.4f);
            }
        }
        {   // PWM: a pulse whose width goes from 50 % to 5 %.
            Wave& w = beginHarmonicTable("PWM");
            for (int j = 0; j < N; ++j)
            {
                const double d = 0.5 - 0.45 * (double)j / (double)(N - 1);
                for (int k = 1; k <= kMaxPartials; ++k) fr(w, j).a(k - 1) = (float)(std::fabs(std::sin(kPiD * (double)k * d)) / (double)k);
                normalise(w, j, 65.4f);
            }
        }
        {   // Sync: a saw restarted by a master oscillator at the note's pitch (hard sync), the saw's own
            // frequency going from 1 to 8 x the note. The level of harmonic k comes from the jumps of the
            // waveform (a piecewise-linear wave's Fourier series is the sum over its jumps / (pi k)).
            Wave& w = beginHarmonicTable("Sync");
            for (int j = 0; j < N; ++j)
            {
                const double r = 1.0 + 7.0 * (double)j / (double)(N - 1);
                const double whole = std::floor(r + 1e-9);
                const bool integer = std::fabs(r - whole) < 1e-9;
                const int inner = integer ? (int)whole - 1 : (int)whole;           // restarts of the saw inside the period
                const double last = integer ? -2.0 : -2.0 * (r - whole);           // the jump at the master's restart
                for (int k = 1; k <= kMaxPartials; ++k)
                {
                    double re = last, im = 0.0;
                    for (int m = 1; m <= inner; ++m)
                    {
                        const double ph = 2.0 * kPiD * (double)k * (double)m / r;
                        re += -2.0 * std::cos(ph);
                        im -= -2.0 * std::sin(ph);
                    }
                    fr(w, j).a(k - 1) = (float)(std::sqrt(re * re + im * im) / (kPiD * (double)k));
                }
                normalise(w, j, 65.4f);
            }
        }
        // FM 1:1 and 1:2: carrier and modulator in whole-number ratios, so the sidebands land on
        // harmonics. sin(wc t + I sin(wm t)) = sum over n of Jn(I) sin((wc + n wm) t); sidebands below
        // zero fold back with their sign flipped. Amplitudes keep their signs, so the partials pass
        // through silence at the Bessel zeros as the index moves, as in real FM.
        {
            Wave& w = beginHarmonicTable("FM 1:1");
            for (int j = 0; j < N; ++j)
            {
                const double I = 8.0 * (double)j / (double)(N - 1);
                for (int k = 1; k <= 48; ++k)
                    fr(w, j).a(k - 1) = (float)(besselJ(k - 1, I) + ((k & 1) ? -1.0 : 1.0) * besselJ(k + 1, I));
                normalise(w, j, 65.4f);
            }
        }
        {
            Wave& w = beginHarmonicTable("FM 1:2");
            for (int j = 0; j < N; ++j)
            {
                const double I = 8.0 * (double)j / (double)(N - 1);
                for (int h = 0; h < 32; ++h)                                       // harmonic 2 h + 1
                    fr(w, j).a(2 * h) = (float)(besselJ(h, I) + ((h & 1) ? -1.0 : 1.0) * besselJ(h + 1, I));
                normalise(w, j, 65.4f);
            }
        }
        {   // FM 1:3.5: sidebands at |1 + 3.5 n| x the note: inharmonic, metallic.
            Wave& w = begin("FM 1:3.5", N);
            const int kSide = 16;
            float r[2 * kSide + 1];
            int order[2 * kSide + 1];
            for (int i = 0; i <= 2 * kSide; ++i) { order[i] = i - kSide; r[i] = std::fabs(1.0f + 3.5f * (float)(i - kSide)); }
            for (int x = 1; x <= 2 * kSide; ++x)                                   // sort by frequency
                for (int y = x; y > 0 && r[y] < r[y - 1]; --y) { std::swap(r[y], r[y - 1]); std::swap(order[y], order[y - 1]); }
            const int n = 2 * kSide + 1;
            for (int k = 0; k < kMaxPartials; ++k) w.r(k) = k < n ? r[k] : r[n - 1] + (float)(k - n + 1);   // silent placeholders
            for (int j = 0; j < N; ++j)
            {
                const double I = 8.0 * (double)j / (double)(N - 1);
                for (int k = 0; k < n; ++k)
                {
                    const int s = order[k], m = s < 0 ? -s : s;
                    // n < 0: J-m = (-1)^m Jm, and the folded sine flips the sign once more.
                    fr(w, j).a(k) = (float)(s >= 0 ? besselJ(m, I) : ((m & 1) ? 1.0 : -1.0) * besselJ(m, I));
                }
                normalise(w, j, 65.4f);
            }
        }
        {   // Vowels: A -> E -> I -> O -> U. The formants glide from one vowel to the next.
            Wave& w = beginHarmonicTable("Vowels");
            w.formant = true;
            w.indexed = false;
            for (int j = 0; j < N; ++j)
            {
                const float pos = 4.0f * (float)j / (float)(N - 1);
                const int v = pos >= 4.0f ? 3 : (int)pos;
                const float f = pos - (float)v;
                vowelFrame(w, j, kVowelF[v][0] + (kVowelF[v + 1][0] - kVowelF[v][0]) * f,
                                 kVowelF[v][1] + (kVowelF[v + 1][1] - kVowelF[v][1]) * f,
                                 kVowelF[v][2] + (kVowelF[v + 1][2] - kVowelF[v][2]) * f);
            }
        }
        {   // Darken: every harmonic at k^-p, p from 0.8 (bright) to 4 (very dark).
            Wave& w = beginHarmonicTable("Darken");
            for (int j = 0; j < N; ++j)
            {
                const float p = 0.8f + 3.2f * (float)j / (float)(N - 1);
                for (int k = 1; k <= kMaxPartials; ++k) fr(w, j).a(k - 1) = std::pow((float)k, -p);
                normalise(w, j, 65.4f);
            }
        }
        {   // Spectra: 16 seeded random colours: a 1/k slope under 5 random bumps (in octaves above the note).
            Wave& w = beginHarmonicTable("Spectra");
            uint32_t seed = 0x0C0FFEE1u;
            auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1.0f / 16777216.0f); };
            for (int j = 0; j < N; ++j)
            {
                float c[5], g[5], wd[5];
                for (int b = 0; b < 5; ++b) { c[b] = 0.3f + 6.2f * rnd(); g[b] = 0.4f + 1.6f * rnd(); wd[b] = 0.25f + 0.5f * rnd(); }
                for (int k = 1; k <= kMaxPartials; ++k)
                {
                    const float o = std::log2((float)k);
                    float e = 0.12f;
                    for (int b = 0; b < 5; ++b) { const float x = (o - c[b]) / wd[b]; e += g[b] * std::exp(-0.5f * x * x); }
                    fr(w, j).a(k - 1) = (k == 1 ? 1.0f : e) / (float)k;
                }
                normalise(w, j, 65.4f);
            }
        }
        {   // Glitter: a quiet fundamental under 10 sparse high harmonics (8..96) that sit somewhere else in
            // every frame.
            Wave& w = beginHarmonicTable("Glitter");
            uint32_t seed = 0x61177E12u;
            auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return (float)(seed >> 8) * (1.0f / 16777216.0f); };
            for (int j = 0; j < N; ++j)
            {
                for (int k = 0; k < kMaxPartials; ++k) fr(w, j).a(k) = 0.0f;
                fr(w, j).a(0) = 0.35f;
                for (int b = 0; b < 10; ++b)
                {
                    const int h = (int)(8.0f * std::pow(12.0f, rnd()));           // 8..96, log-uniform
                    fr(w, j).a(h - 1) += (0.4f + 0.6f * rnd()) * 3.0f / std::sqrt((float)h);
                }
                normalise(w, j, 65.4f);
            }
        }
        {   // Combs: a saw through a comb whose teeth widen, so its notches walk up the spectrum. The
            // fundamental is always on a tooth.
            Wave& w = beginHarmonicTable("Combs");
            for (int j = 0; j < N; ++j)
            {
                const double c = 3.0 * std::pow(8.0, (double)j / (double)(N - 1));   // harmonics per tooth: 3..24
                for (int k = 1; k <= kMaxPartials; ++k)
                {
                    const double t = std::fabs(std::cos(kPiD * (double)(k - 1) / c));
                    fr(w, j).a(k - 1) = (float)((0.03 + 0.97 * t * t) / (double)k);
                }
                normalise(w, j, 65.4f);
            }
        }
    }

    // ---------------------------------------------------------------------------------------
    // Helpers
    // ---------------------------------------------------------------------------------------
    static constexpr float kVowelF[5][3] = {{730.0f, 1090.0f, 2440.0f}, {530.0f, 1840.0f, 2480.0f}, {270.0f, 2290.0f, 3010.0f},
                                            {570.0f, 840.0f, 2410.0f}, {300.0f, 870.0f, 2240.0f}};

    static float clampUnit(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

    // Bessel function of the first kind, Jn(x), from its integral (1 / pi) * integral over 0..pi of
    // cos(n t - x sin t) dt. The midpoint rule converges very fast on this periodic integrand.
    static double besselJ(int n, double x)
    {
        const int steps = 256;
        double s = 0.0;
        for (int i = 0; i < steps; ++i)
        {
            const double t = ((double)i + 0.5) * kPiD / steps;
            s += std::cos((double)n * t - x * std::sin(t));
        }
        return s / steps;
    }

    static void sortByRatio(float* r, float* a, int n)
    {
        for (int x = 1; x < n; ++x)
            for (int y = x; y > 0 && r[y] < r[y - 1]; --y) { std::swap(r[y], r[y - 1]); std::swap(a[y], a[y - 1]); }
    }

    // Appends a wave with `frames` silent frames and harmonic ratios (1, 2, 3...).
    Wave& begin(const char* name, int frames)
    {
        waves_.emplace_back();
        Wave& w = waves_.back();
        std::strncpy(w.name, name, sizeof(w.name) - 1);
        w.name[sizeof(w.name) - 1] = '\0';
        w.frames = frames;
        firstFrame_.push_back(frames_.size());
        for (int k = 0; k < kMaxPartials; ++k) w.r(k) = (float)(k + 1);
        for (int j = 0; j < frames; ++j)
        {
            frames_.emplace_back();
            for (int k = 0; k < kMaxPartials; ++k) frames_.back().a(k) = 0.0f;
        }
        return w;
    }
    Wave& beginHarmonicTable(const char* name)
    {
        Wave& w = begin(name, kTableFrames);
        w.indexed = true;
        return w;
    }
    WaveFrame& fr(const Wave& w, int j) { return frames_[firstFrame_[(size_t)(&w - waves_.data())] + (size_t)j]; }

    template <typename F>
    void harmonic(const char* name, F ampOf)
    {
        Wave& w = begin(name, 1);
        for (int k = 0; k < kMaxPartials; ++k) fr(w, 0).a(k) = ampOf(k + 1);
        w.indexed = true;
        normalise(w, 0, 65.4f);
    }

    void stack(const char* name, const char* levels)
    {
        static const float ratioOf[9] = {0.5f, 1.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f};
        static const int order[9] = {0, 2, 1, 3, 4, 5, 6, 7, 8};                  // sorted by frequency
        float r[9], a[9];
        for (int j = 0; j < 9; ++j)
        {
            const int bar = order[j];
            const int level = levels[bar] - '0';
            r[j] = ratioOf[bar];
            a[j] = level <= 0 ? 0.0f : std::pow(10.0f, -3.0f * (float)(8 - level) / 20.0f);   // 3 dB per step
        }
        explicitList(name, r, a, 9);
    }

    // A triad as one wave: the note, and tones `st1` and `st2` semitones above it.
    void chord(const char* name, float st1, float st2)
    {
        Wave& w = begin(name, 1);
        const float tone[3] = {1.0f, std::pow(2.0f, st1 / 12.0f), std::pow(2.0f, st2 / 12.0f)};
        const float lvl[3] = {1.0f, 0.85f, 0.85f};
        for (int k = 0; k < kMaxPartials; ++k)
        {
            const int h = k / 3 + 1, c = k % 3;
            w.r(k) = (float)h * tone[c];
            fr(w, 0).a(k) = h <= 64 ? lvl[c] * std::pow((float)h, -1.3f) : 0.0f;
        }
        normalise(w, 0, 65.4f);
    }

    void vowelFrame(Wave& w, int j, float f1, float f2, float f3)
    {
        WaveFrame& F = fr(w, j);
        const float freq[4] = {f1, f2, f3, 3300.0f};
        const float halfWidth[4] = {90.0f, 110.0f, 150.0f, 200.0f};
        const float gain[4] = {1.0f, 0.6f, 0.3f, 0.15f};
        for (int i = 0; i < 4; ++i) { F.fFreq[i] = freq[i]; F.fInvHalfWidth[i] = 1.0f / halfWidth[i]; F.fGain[i] = gain[i]; }
        F.fFloor = 0.03f;
        for (int k = 0; k < kMaxPartials; ++k) F.a(k) = 1.0f / (float)(k + 1);
        normalise(w, j, 130.8f);   // level set at C3; the formants make it vary with pitch, like a voice
    }

    void explicitList(const char* name, const float* r, const float* a, int n)
    {
        Wave& w = begin(name, 1);
        float last = 0.0f;
        for (int k = 0; k < kMaxPartials; ++k)
        {
            if (k < n) { w.r(k) = r[k]; fr(w, 0).a(k) = a[k]; last = r[k]; }
            else       { w.r(k) = last + (float)(k - n + 1); fr(w, 0).a(k) = 0.0f; }   // silent placeholders
        }
        normalise(w, 0, 65.4f);
    }

    // Scales a frame so that the wave played at refHz has RMS kTargetRms
    // (counting only partials below 20 kHz, with formants applied).
    void normalise(Wave& w, int j, float refHz)
    {
        WaveFrame& F = fr(w, j);
        double sum = 0.0;
        for (int k = 0; k < kMaxPartials; ++k)
        {
            const float f = w.r(k) * refHz;
            if (f >= 20000.0f) continue;
            float a = F.a(k);
            if (w.formant) a *= F.formantGain1(f);
            sum += 0.5 * (double)a * (double)a;
        }
        if (sum <= 0.0) return;
        const float scale = kTargetRms / (float)std::sqrt(sum);
        for (int k = 0; k < kMaxPartials; ++k) F.a(k) *= scale;
    }

    // How alike two neighbouring frames are: sum(a b) / sqrt(sum(a^2) sum(b^2)), clamped to 0..1.
    static float correlation(Wave& w, const WaveFrame& A, const WaveFrame& B)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (int k = 0; k < kMaxPartials; ++k)
        {
            const float f = w.r(k) * (w.formant ? 130.8f : 65.4f);
            if (f >= 20000.0f) continue;
            double a = A.a(k), b = B.a(k);
            if (w.formant) { a *= A.formantGain1(f); b *= B.formantGain1(f); }
            ab += a * b; aa += a * a; bb += b * b;
        }
        if (aa <= 0.0 || bb <= 0.0) return 1.0f;
        return clampUnit((float)(ab / std::sqrt(aa * bb)));
    }

    std::vector<Wave> waves_;
    std::vector<WaveFrame> frames_;
    std::vector<size_t> firstFrame_;
};

} // namespace ncs

#endif // NOCTO_WAVES_H
