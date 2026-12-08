// chords.h - the Chord list shared by Chord Lock and the Resonant Halo (DESIGN.md 2.4, items 15, 16).
//
// SPDX-License-Identifier: MIT
//
// Chord 0..11 are chord shapes: a few notes that repeat in every octave. Chord 12..17 are sets of
// modes: the overtones of an abstract physical shape, counted from the root upwards.
// Everything here is a table built once (the plugin's constructor asks for it first), read-only after.

#ifndef NOCTO_SYNTH_CHORDS_H
#define NOCTO_SYNTH_CHORDS_H

#include "synth/defs.h"

namespace ncs {

struct ChordSet
{
    bool periodic = true;                                // chord shape (repeats every octave) / set of modes
    int n = 1;                                           // tones per octave, or modes
    // Chord shape: the tones in octaves above the root (0 <= x < 1), ascending, then 1.0 (the root
    // an octave up). Mode set: log2 of each mode's ratio to the root, ascending (the first is 0).
    float oct[kHaloRes + 1] = {};
};

class ChordTables
{
public:
    static const ChordTables& shared()
    {
        static const ChordTables t;
        return t;
    }
    const ChordSet& get(int i) const { return set_[i < 0 || i >= kNumChords ? 0 : i]; }

private:
    ChordTables()
    {
        // Pitch classes (semitones above the root). Min9 / Maj9 / Quartal fold their wide notes
        // into the octave: 14 -> 2, 15 -> 3.
        static const int kShape[kFirstModeSet][6] = {
            {0, -1}, {0, 7, -1}, {0, 3, 7, -1}, {0, 4, 7, -1}, {0, 2, 7, -1}, {0, 5, 7, -1},
            {0, 3, 7, 10, -1}, {0, 4, 7, 11, -1}, {0, 2, 3, 7, 10, -1}, {0, 2, 4, 7, 11, -1},
            {0, 3, 5, 10, -1}, {0, 1, 2, 3, -1}};
        for (int c = 0; c < kFirstModeSet; ++c)
        {
            ChordSet& s = set_[c];
            s.periodic = true;
            s.n = 0;
            for (int i = 0; i < 6 && kShape[c][i] >= 0; ++i) s.oct[s.n++] = (float)kShape[c][i] / 12.0f;
            s.oct[s.n] = 1.0f;
        }
        // Mode sets: ratios to the root.
        //   Harmonic  1, 2, 3 ...            Odd  1, 3, 5 ...
        //   Bell      the partials of a tuned bell, from its prime upwards
        //   Bar       a free bar: ((2 n + 1) / 3.011)^2
        //   Plate     a square plate: (m^2 + n^2) / 2
        //   Glass     a glass bowl: close to (n / 2)^2 from n = 2, slightly stretched
        static const float kBell[] = {1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f,
                                      9.701f, 11.25f, 12.86f, 14.52f, 16.24f};
        static const float kPlate[] = {1.0f, 2.5f, 4.0f, 5.0f, 6.5f, 8.5f, 9.0f, 10.0f, 12.5f, 13.0f, 14.5f, 16.0f, 17.0f,
                                       18.5f, 20.0f, 20.5f, 22.5f, 25.0f};
        static const float kGlass[] = {1.0f, 2.32f, 4.25f, 6.63f, 9.38f, 12.5f, 15.9f, 19.7f, 23.8f, 28.2f, 32.9f, 37.9f};
        auto modes = [this](int c, const float* r, int n) {
            ChordSet& s = set_[c];
            s.periodic = false;
            s.n = n < kHaloRes ? n : kHaloRes;
            for (int i = 0; i < s.n; ++i) s.oct[i] = std::log2(r[i]);
        };
        float r[kHaloRes];
        for (int i = 0; i < kHaloRes; ++i) r[i] = (float)(i + 1);
        modes(12, r, kHaloRes);
        for (int i = 0; i < kHaloRes; ++i) r[i] = (float)(2 * i + 1);
        modes(13, r, kHaloRes);
        modes(14, kBell, (int)(sizeof(kBell) / sizeof(kBell[0])));
        for (int i = 0; i < 14; ++i) { const float x = (float)(2 * i + 3) / 3.011f; r[i] = i == 0 ? 1.0f : x * x; }
        modes(15, r, 14);
        modes(16, kPlate, (int)(sizeof(kPlate) / sizeof(kPlate[0])));
        modes(17, kGlass, (int)(sizeof(kGlass) / sizeof(kGlass[0])));
    }
    ChordSet set_[kNumChords];
};

// Chord Lock: how far (in octaves) each of 4 partials is from the nearest tone of the chord.
//   d: the partials' place in octaves above the chord root.
// Chord shapes repeat every octave. A set of modes pulls only within its own range.
inline v4f chordPull(const ChordSet& cs, v4f d)
{
    if (cs.periodic)
    {
        const v4f fr = d - ncs::vfloor(d);
        v4f best = splat(cs.oct[0]) - fr;
        for (int i = 1; i <= cs.n; ++i)
        {
            const v4f e = splat(cs.oct[i]) - fr;
            best = ncs::vselect(ncs::vabs(e) < ncs::vabs(best), e, best);
        }
        return best;
    }
    v4f best = splat(cs.oct[0]) - d;
    for (int i = 1; i < cs.n; ++i)
    {
        const v4f e = splat(cs.oct[i]) - d;
        best = ncs::vselect(ncs::vabs(e) < ncs::vabs(best), e, best);
    }
    // outside the modes' range (more than a third of an octave below the root or above the top mode): no pull
    return ncs::vselect(ncs::vabs(best) < splat(0.34f), best, vzero());
}

} // namespace ncs

#endif // NOCTO_SYNTH_CHORDS_H
