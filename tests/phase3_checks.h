// NoctoSynth engine checks, Phase 3 (the signature layers: four waves and the Orbit, Stack and
// Strum, Cloud, Ascend, the Resonant Halo, Chord Lock). Included by engine_check.cpp, inside its
// unnamed namespace, after phase2_checks.h and cpu_bench.h. The demo renders and the CPU table of
// this phase are in phase3_demos.h.

int waveNamed(const char* name)
{
    for (int i = 0; i < ncs::kNumWaves; ++i)
        if (std::string(ncs::WaveBank::shared().name(i)) == name) return i;
    check(false, "wave '%s' exists", name);
    return 0;
}
const float kSine = 6.0f, kSaw = 0.0f, kSquare = 2.0f, kTri = 3.0f;
const Set kHeld = {{ncs::kAmpS, 100.0f}, {ncs::kAmpA, 1.0f}, {ncs::kAmpR, 30.0f}};
double hzOf(double key) { return 440.0 * std::pow(2.0, (key - 69.0) / 12.0); }
// One held note (key, from 0.1 s) with the given settings.
Stereo held(const Set& p, double len = 1.5, int key = 60, std::vector<Auto> au = {}, std::vector<Ev> more = {})
{
    std::vector<Ev> ev = more;
    ev.push_back(on(0.1, key, 127));
    return run(plus(kHeld, p), len, ev, au);
}
// Level of one component over time (one value per `step` seconds).
std::vector<double> levelTrace(const std::vector<float>& x, double hz, double t0, double t1, double win = 0.03, double step = 0.01)
{
    std::vector<double> v;
    for (double t = t0; t + win <= t1; t += step) v.push_back(tone(x, hz, t, t + win));
    return v;
}
double vmin(const std::vector<double>& v) { double m = 1e9; for (double x : v) m = std::min(m, x); return m; }
double vmax(const std::vector<double>& v) { double m = -1e9; for (double x : v) m = std::max(m, x); return m; }
double vmean(const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s / (double)std::max<size_t>(1, v.size()); }
// Times a trace crosses its own middle going up.
int risings(const std::vector<double>& v)
{
    const double lo = vmin(v) + 0.35 * (vmax(v) - vmin(v)), hi = vmin(v) + 0.65 * (vmax(v) - vmin(v));
    int n = 0;
    bool below = v.empty() || v[0] < lo;
    for (double x : v)
    {
        if (below && x >= hi) { ++n; below = false; }
        else if (x < lo) below = true;
    }
    return n;
}
// Pitch over time (Hz, one value per 20 ms) of a clean tone.
std::vector<double> pitchTrace(const std::vector<float>& x, double t0, double t1, double win = 0.04, double step = 0.02)
{
    std::vector<double> v;
    for (double t = t0; t + win <= t1; t += step) v.push_back(zeroCrossHz(x, t, t + win));
    return v;
}
double kinkOf(const Stereo& o, double t0, double t1) { return std::max(maxKink(o.L, t0, t1), maxKink(o.R, t0, t1)); }
// A switch thrown under a held note: the largest kink with the switch against the same note without.
void noClick(const char* what, const Set& base, const std::vector<Auto>& au, double factor = 2.5, int key = 48)
{
    const Stereo a = held(base, 1.6, key, au), b = held(base, 1.6, key), c = held(plus(base, {{au[0].index, au[0].value}}), 1.6, key);
    const double ka = kinkOf(a, 0.3, 1.5), kb = std::max(kinkOf(b, 0.3, 1.5), kinkOf(c, 0.3, 1.5));
    check(!a.bad && ka < factor * kb + 0.004, "%s under a held note: largest kink %.5f (the same note in either state, left alone: %.5f)", what, ka, kb);
}
int at3(double t) { return (int)(t * gSr); }

// -------------------------------------------------------------------------------------------
void fourWaves()
{
    std::printf("\n== Four waves, Morph Y ==\n");
    const double f = hzOf(60);
    const Set corners = {{ncs::kWaveA, kSine}, {ncs::kWaveB, kSquare}, {ncs::kWaveC, kSaw}, {ncs::kWaveD, kTri}};
    auto h = [&](float x, float y, int k) {
        const Stereo o = held(plus(corners, {{ncs::kMorph, x}, {ncs::kMorphY, y}}));
        return tone(o.L, f * k, 0.6, 1.2) / tone(o.L, f, 0.6, 1.2);
    };
    const double a2 = h(0, 0, 2), b3 = h(100, 0, 3), c2 = h(0, 100, 2), d3 = h(100, 100, 3), d2 = h(100, 100, 2), m2 = h(0, 50, 2);
    check(a2 < 0.002 && std::fabs(b3 - 1.0 / 3.0) < 0.01 && std::fabs(c2 - 0.5) < 0.01 && std::fabs(d3 - 1.0 / 9.0) < 0.005 && d2 < 0.002,
          "the four corners are the four waves: A (Sine) partial 2 = %.3f, B (Square) partial 3 = %.3f (1/3), C (Saw) partial 2 = %.3f (1/2), D (Triangle) partial 3 = %.3f (1/9)",
          a2, b3, c2, d3);
    check(m2 > 0.1 && m2 < 0.45, "Morph Y 50 is between the bottom and the top wave: partial 2 = %.3f of the fundamental (0 at the bottom, 0.5 at the top)", m2);
    const Stereo p = held({{ncs::kWaveC, 5.0f}, {ncs::kWaveD, 12.0f}}), q = held({{ncs::kWaveC, 20.0f}, {ncs::kWaveD, 40.0f}});
    check(maxDiff(p, q) == 0.0, "at Morph Y 0, Waves C and D are silent: any two give the same output (difference %g)", maxDiff(p, q));
    // Tuning is blended too: a harmonic wave below, an inharmonic one on top
    const float bell = (float)waveNamed("Bell");
    const Stereo t0 = held({{ncs::kWaveA, kSaw}, {ncs::kWaveC, bell}, {ncs::kMorphY, 0.0f}});
    const Stereo t1 = held({{ncs::kWaveA, kSaw}, {ncs::kWaveC, bell}, {ncs::kMorphY, 50.0f}});
    check(tone(t1.L, 2 * f, 0.6, 1.2) < 0.25 * tone(t0.L, 2 * f, 0.6, 1.2),
          "the partials' tuning is blended too: half way from Saw to Bell, partial 2 has left 2 x the note (%.4f -> %.4f there)",
          tone(t0.L, 2 * f, 0.6, 1.2), tone(t1.L, 2 * f, 0.6, 1.2));
    const Set mw = plus(slot(1, ncs::kMsMW, ncs::kMdMorphY, 100.0f), {{ncs::kWaveA, kSine}, {ncs::kWaveC, kSaw}});
    const Stereo w0 = held(mw), w1 = held(mw, 1.5, 60, {}, {cc(0.0, 1, 127)});
    check(tone(w0.L, 2 * f, 0.6, 1.2) < 0.001 && tone(w1.L, 2 * f, 0.6, 1.2) > 0.02,
          "matrix destination Morph Y: the wheel brings Wave C in (partial 2: %.4f -> %.4f)", tone(w0.L, 2 * f, 0.6, 1.2), tone(w1.L, 2 * f, 0.6, 1.2));
    noClick("Morph Y jumped 0 -> 100 -> 0 %", corners, {{at3(0.6), ncs::kMorphY, 100.0f}, {at3(1.0), ncs::kMorphY, 0.0f}});
}

// The orbit's x or y over time, read as pitch: Orbit X / Y -> Pitch, 12 semitones at full swing.
std::vector<double> orbitTrace(const Set& p, int src, double len, double bpm = 0.0)
{
    gBpm = bpm;
    const Stereo o = run(plus(plus(kHeld, {{ncs::kWaveA, kSine}, {ncs::kOrbitSize, 0.0f}}), plus(p, slot(1, src, ncs::kMdPitch, 100.0f))), len, {on(0.05, 69, 127)});
    gBpm = 0.0;
    std::vector<double> v = pitchTrace(o.L, 0.1, len - 0.05);
    for (double& x : v) x = std::log2(std::max(1.0, x) / 440.0);
    return v;
}

void orbit()
{
    std::printf("\n== Orbit ==\n");
    const float bar = 0.3162f;                           // Orbit Rate in the middle of its range: "1 Bar" when synced
    auto synced = [&](int shape, int src) {
        return orbitTrace({{ncs::kOrbitShape, (float)shape}, {ncs::kOrbitSync, 1.0f}, {ncs::kOrbitRate, bar}}, src, 4.2, 120.0);
    };
    {
        const std::vector<double> x = synced(ncs::kOrbCircle, ncs::kMsOrbitX), y = synced(ncs::kOrbCircle, ncs::kMsOrbitY);
        double rmin = 9, rmax = 0;
        for (size_t i = 0; i < x.size(); ++i) { const double r = std::sqrt(x[i] * x[i] + y[i] * y[i]); rmin = std::min(rmin, r); rmax = std::max(rmax, r); }
        check(rmin > 0.93 && rmax < 1.07 && risings(x) == 2 && vmin(x) < -0.95 && vmax(y) > 0.95,
              "Circle, synced at 1 Bar (120 bpm): Orbit X and Y stay on a circle (radius %.2f .. %.2f) and go round once in 2 s (%d turns in 4 s)", rmin, rmax, risings(x));
        const std::vector<double> x8 = synced(ncs::kOrbFigure8, ncs::kMsOrbitX), y8 = synced(ncs::kOrbFigure8, ncs::kMsOrbitY);
        check(risings(x8) == 2 && risings(y8) == 4, "Figure 8: Y swings twice for each swing of X (%d and %d in 4 s)", risings(y8), risings(x8));
        const std::vector<double> xd = synced(ncs::kOrbDiamond, ncs::kMsOrbitX), yd = synced(ncs::kOrbDiamond, ncs::kMsOrbitY);
        double dmin = 9, dmax = 0;
        for (size_t i = 0; i < xd.size(); ++i) { const double r = std::fabs(xd[i]) + std::fabs(yd[i]); dmin = std::min(dmin, r); dmax = std::max(dmax, r); }
        check(dmin > 0.9 && dmax < 1.1 && vmax(xd) > 0.93 && vmin(yd) < -0.93, "Diamond: straight lines from corner to corner (|x| + |y| = %.2f .. %.2f)", dmin, dmax);
    }
    {
        const std::vector<double> x = orbitTrace({{ncs::kOrbitShape, (float)ncs::kOrbSpiral}, {ncs::kOrbitRate, 2.0f}}, ncs::kMsOrbitX, 6.0);
        double small = 9, big = 0;                       // the swing of x over each turn (0.5 s = 25 points)
        for (size_t i = 0; i + 25 <= x.size(); i += 25)
        {
            double m = 0;
            for (size_t k = i; k < i + 25; ++k) m = std::max(m, std::fabs(x[k]));
            small = std::min(small, m); big = std::max(big, m);
        }
        check(small < 0.45 && big > 0.9, "Spiral: the circles grow and shrink (radius %.2f .. %.2f over 6 s at 2 Hz)", small, big);
        const std::vector<double> w = orbitTrace({{ncs::kOrbitShape, (float)ncs::kOrbWander}, {ncs::kOrbitRate, 2.0f}}, ncs::kMsOrbitX, 8.0);
        double step = 0;
        for (size_t i = 1; i < w.size(); ++i) step = std::max(step, std::fabs(w[i] - w[i - 1]));
        check(vmin(w) >= -1.02 && vmax(w) <= 1.02 && vmax(w) - vmin(w) > 0.8 && step < 0.25,
              "Wander: a smooth random drift inside the square (X %.2f .. %.2f, largest step in 20 ms %.3f)", vmin(w), vmax(w), step);
        const std::vector<double> off = orbitTrace({{ncs::kOrbitShape, 0.0f}}, ncs::kMsOrbitX, 1.0);
        check(std::fabs(vmax(off)) < 0.002 && std::fabs(vmin(off)) < 0.002, "Orbit Shape Off: Orbit X stays 0");
    }
    {   // A free orbit starts every note somewhere else.
        const Set fr = {{ncs::kOrbitShape, (float)ncs::kOrbCircle}, {ncs::kOrbitRate, 0.05f}, {ncs::kAmpR, 5.0f}, {ncs::kOrbitSize, 0.0f}};
        std::vector<Ev> ev;
        for (int i = 0; i < 6; ++i) { ev.push_back(on(0.05 + 0.4 * i, 69, 127)); ev.push_back(off(0.35 + 0.4 * i, 69)); }
        const Stereo o = run(plus(plus(kHeld, {{ncs::kWaveA, kSine}}), plus(fr, slot(1, ncs::kMsOrbitX, ncs::kMdPitch, 100.0f))), 2.6, ev);
        double lo = 9, hi = -9;
        for (int i = 0; i < 6; ++i) { const double x = std::log2(zeroCrossHz(o.L, 0.15 + 0.4 * i, 0.3 + 0.4 * i) / 440.0); lo = std::min(lo, x); hi = std::max(hi, x); }
        check(hi - lo > 0.3, "a free orbit starts each note at a random point: six notes start between X = %.2f and %.2f", lo, hi);
    }
    {   // The Orbit moves the Morph point; Orbit Size and Orbit Rate as destinations
        const double f = hzOf(60);
        const Set base = {{ncs::kWaveA, kSine}, {ncs::kWaveB, kSaw}, {ncs::kMorph, 50.0f}, {ncs::kOrbitShape, (float)ncs::kOrbCircle}, {ncs::kOrbitRate, 2.0f}};
        const Stereo o = held(plus(base, {{ncs::kOrbitSize, 100.0f}}), 3.2);
        const std::vector<double> p2 = levelTrace(o.L, 2 * f, 0.2, 3.1);
        const Stereo o0 = held(plus(base, {{ncs::kOrbitSize, 0.0f}}), 3.2);
        const std::vector<double> q2 = levelTrace(o0.L, 2 * f, 0.2, 3.1);
        check(vmin(p2) < 0.1 * vmax(p2) && (risings(p2) == 5 || risings(p2) == 6) && vmin(q2) > 0.9 * vmax(q2),
              "Orbit Circle at 2 Hz, Size 100, between Sine and Saw: partial 2 comes and goes %d times in 2.9 s (%.4f .. %.4f); Size 0: it stays (%.4f .. %.4f)",
              risings(p2), vmin(p2), vmax(p2), vmin(q2), vmax(q2));
        const Stereo os = held(plus(plus(base, {{ncs::kOrbitSize, 0.0f}}), slot(1, ncs::kMsMW, ncs::kMdOrbitSize, 100.0f)), 3.2, 60, {}, {cc(0.0, 1, 127)});
        const std::vector<double> s2 = levelTrace(os.L, 2 * f, 0.2, 3.1);
        const Stereo orr = held(plus(plus(base, {{ncs::kOrbitSize, 100.0f}, {ncs::kOrbitRate, 0.5f}}), slot(1, ncs::kMsMW, ncs::kMdOrbitRate, 50.0f)), 3.2, 60, {}, {cc(0.0, 1, 127)});
        const std::vector<double> r2 = levelTrace(orr.L, 2 * f, 0.2, 3.1);
        check(vmin(s2) < 0.1 * vmax(s2) && risings(r2) >= 5 && risings(r2) <= 7,
              "matrix destinations: Orbit Size (wheel up: partial 2 swings %.4f .. %.4f) and Orbit Rate (+50 %% = 4 x: 0.5 Hz turns %d times in 2.9 s)",
              vmin(s2), vmax(s2), risings(r2));
        noClick("Orbit Shape switched Off -> Circle -> Off", plus(base, {{ncs::kOrbitShape, 0.0f}, {ncs::kOrbitSize, 100.0f}}),
                {{at3(0.6), ncs::kOrbitShape, 1.0f}, {at3(1.1), ncs::kOrbitShape, 0.0f}});
    }
}

void stackAndStrum()
{
    std::printf("\n== Stack and Strum ==\n");
    const double f = hzOf(60), third = f * std::pow(2.0, 4.0 / 12.0), fifth = f * std::pow(2.0, 7.0 / 12.0);
    const Set major = {{ncs::kWaveA, kSine}, {ncs::kStack, 4.0f}, {ncs::kUnison, 3.0f}, {ncs::kDetune, 0.0f}, {ncs::kUnisonSpread, 0.0f}};
    const Stereo one = held({{ncs::kWaveA, kSine}});
    const double ref = tone(one.L, f, 0.6, 1.2);
    {
        const Stereo o = held(major);
        const double a = tone(o.L, f, 0.6, 1.2), b = tone(o.L, third, 0.6, 1.2), c = tone(o.L, fifth, 0.6, 1.2);
        check(std::fabs(a / ref - 0.577) < 0.02 && std::fabs(b / ref - 0.577) < 0.02 && std::fabs(c / ref - 0.577) < 0.02,
              "Stack Major, Unison 3: a sine sounds at the note, +4 and +7 semitones, each at %.3f / %.3f / %.3f of one copy's level (1 / sqrt 3 = 0.577)",
              a / ref, b / ref, c / ref);
        const Stereo oc = held(plus(major, {{ncs::kStack, 1.0f}, {ncs::kUnison, 4.0f}}));
        check(tone(oc.L, f / 2, 0.6, 1.2) > 0.4 * ref && tone(oc.L, 2 * f, 0.6, 1.2) > 0.4 * ref && tone(oc.L, 4 * f, 0.6, 1.2) > 0.4 * ref && tone(oc.L, third, 0.6, 1.2) < 0.002,
              "Stack Octaves, Unison 4: the note, an octave below, one and two above (%.3f %.3f %.3f %.3f of one copy)",
              tone(oc.L, f / 2, 0.6, 1.2) / ref, tone(oc.L, f, 0.6, 1.2) / ref, tone(oc.L, 2 * f, 0.6, 1.2) / ref, tone(oc.L, 4 * f, 0.6, 1.2) / ref);
        const Stereo u1 = held(plus(major, {{ncs::kUnison, 1.0f}}));
        check(tone(u1.L, third, 0.6, 1.2) < 0.001 && std::fabs(tone(u1.L, f, 0.6, 1.2) / ref - 1.0) < 0.01, "with Unison 1 there is nothing to stack: one copy at the note");
        // Each copy has its own Nyquist limit: a high saw keeps its top partials although a copy sits two octaves up.
        const double hf = hzOf(93);                      // A6, 1760 Hz
        const Stereo hs = held({{ncs::kWaveA, kSaw}, {ncs::kStack, 1.0f}, {ncs::kUnison, 4.0f}, {ncs::kDetune, 0.0f}}, 1.5, 93);
        const Stereo h1 = held({{ncs::kWaveA, kSaw}}, 1.5, 93);
        check(tone(hs.L, hf * 9, 0.6, 1.2) > 0.4 * tone(h1.L, hf * 9, 0.6, 1.2) && tone(h1.L, hf * 9, 0.6, 1.2) > 0.001,
              "copies far apart have their own Nyquist limit: under a copy two octaves up, the note's partial 9 (15.8 kHz) is still there (%.4f; one copy alone %.4f)",
              tone(hs.L, hf * 9, 0.6, 1.2), tone(h1.L, hf * 9, 0.6, 1.2));
    }
    {
        auto lv = [&](const Stereo& s, double hz, double t) { return tone(s.L, hz, 0.1 + t, 0.1 + t + 0.04); };
        const Stereo o = held(plus(major, {{ncs::kStrum, 100.0f}}), 1.5, 60);
        const double full = lv(o, f, 0.4);
        check(lv(o, f, 0.03) > 0.8 * full && lv(o, third, 0.03) < 0.05 * full && lv(o, third, 0.14) > 0.8 * full && lv(o, fifth, 0.14) < 0.05 * full && lv(o, fifth, 0.25) > 0.8 * full,
              "Strum +100 ms: the note at once, +4 st after 100 ms, +7 st after 200 ms (levels 30 / 140 / 250 ms in: %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f)",
              lv(o, f, 0.03) / full, lv(o, third, 0.03) / full, lv(o, fifth, 0.03) / full, lv(o, f, 0.14) / full, lv(o, third, 0.14) / full, lv(o, fifth, 0.14) / full,
              lv(o, f, 0.25) / full, lv(o, third, 0.25) / full, lv(o, fifth, 0.25) / full);
        const Stereo n = held(plus(major, {{ncs::kStrum, -100.0f}}), 1.5, 60);
        check(lv(n, fifth, 0.03) > 0.8 * full && lv(n, f, 0.03) < 0.05 * full && lv(n, f, 0.25) > 0.8 * full,
              "Strum -100 ms starts from the top: +7 st at once (%.2f), the note itself last (%.2f at 30 ms, %.2f at 250 ms)",
              lv(n, fifth, 0.03) / full, lv(n, f, 0.03) / full, lv(n, f, 0.25) / full);
        const Stereo m = held(plus(plus(major, {{ncs::kStrum, 100.0f}}), slot(1, ncs::kMsMW, ncs::kMdStrum, -100.0f)), 1.5, 60, {}, {cc(0.0, 1, 127)});
        check(lv(m, fifth, 0.03) > 0.8 * full, "matrix destination Strum: the wheel at -100 %% takes the strum away (+7 st at %.2f after 30 ms)", lv(m, fifth, 0.03) / full);
        // Let go before the last copy is due: it never starts, and the voice ends.
        const Stereo e = run(plus(kHeld, plus(major, {{ncs::kStrum, 200.0f}})), 1.5, {on(0.1, 60, 127), off(0.4, 60)});
        check(tone(e.L, third, 0.33, 0.39) > 0.5 * full && tone(e.L, fifth, 0.1, 1.4) < 0.01 * full && rms(e.L, 1.0, 1.4) < 1e-6,
              "a key let go before its last copy is due: that copy never starts (%.4f), and the voice ends (%.0f dBFS)", tone(e.L, fifth, 0.1, 1.4) / full, db(rms(e.L, 1.0, 1.4)));
        // The same key again while it still rings: the copies start again without a click
        const Set ring = plus(plus(major, {{ncs::kStrum, 60.0f}}), {{ncs::kAmpR, 400.0f}});
        const std::vector<Ev> twice = {on(0.1, 48, 127), off(0.5, 48), on(0.6, 48, 127)};
        const Stereo r2 = run(plus(kHeld, ring), 1.6, twice), r1 = run(plus(kHeld, plus(ring, {{ncs::kStrum, 0.0f}})), 1.6, twice);
        check(kinkOf(r2, 0.3, 1.5) < 3.0 * kinkOf(r1, 0.3, 1.5) + 0.004,
              "a strummed key played again while it rings: largest kink %.5f (without Strum: %.5f)", kinkOf(r2, 0.3, 1.5), kinkOf(r1, 0.3, 1.5));
    }
    noClick("Stack switched Unison -> Major -> Unison", plus(major, {{ncs::kStack, 0.0f}, {ncs::kWaveA, kSaw}}),
            {{at3(0.6), ncs::kStack, 4.0f}, {at3(1.1), ncs::kStack, 0.0f}}, 4.0);
}

void cloudLayer()
{
    std::printf("\n== Cloud ==\n");
    const double f = hzOf(48);
    const Set saw = {{ncs::kWaveA, kSaw}};
    auto swing = [&](const Set& p, int k, double len = 4.0) {
        const Stereo o = held(plus(saw, p), len, 48);
        const std::vector<double> v = levelTrace(o.L, f * k, 0.3, len - 0.1, 0.02, 0.01);
        return std::pair<double, double>(vmin(v) / (vmean(v) + 1e-12), vmax(v) / (vmean(v) + 1e-12));
    };
    const auto c0 = swing({}, 8), c1 = swing({{ncs::kCloud, 100.0f}, {ncs::kGrainSize, 100.0f}}, 8);
    check(c0.first > 0.93 && c1.first < 0.1 && c1.second > 1.5,
          "Cloud 100 %%, 100 ms grains: partial 8 fades in and out (%.2f .. %.2f of its mean level; Cloud 0: %.2f .. %.2f)", c1.first, c1.second, c0.first, c0.second);
    const Stereo plain = held(saw, 4.0, 48), cl = held(plus(saw, {{ncs::kCloud, 100.0f}}), 4.0, 48), half = held(plus(saw, {{ncs::kCloud, 50.0f}}), 4.0, 48);
    check(std::fabs(db(rms(cl.L, 0.5, 3.9)) - db(rms(plain.L, 0.5, 3.9))) < 1.5 && std::fabs(db(rms(half.L, 0.5, 3.9)) - db(rms(plain.L, 0.5, 3.9))) < 1.5,
          "the cloud is as loud as the sound it is made of: %.1f dBFS at Cloud 100, %.1f at 50, %.1f at 0", db(rms(cl.L, 0.5, 3.9)), db(rms(half.L, 0.5, 3.9)), db(rms(plain.L, 0.5, 3.9)));
    const auto tHiF = swing({{ncs::kCloud, 100.0f}, {ncs::kCloudTilt, 100.0f}}, 1), tHiT = swing({{ncs::kCloud, 100.0f}, {ncs::kCloudTilt, 100.0f}}, 64);
    const auto tLoF = swing({{ncs::kCloud, 100.0f}, {ncs::kCloudTilt, -100.0f}}, 1), tLoT = swing({{ncs::kCloud, 100.0f}, {ncs::kCloudTilt, -100.0f}}, 64);
    check(tHiF.first > 0.97 && tHiT.first < 0.15 && tLoF.first < 0.15 && tLoT.first > 0.9,
          "Cloud Tilt +100: the fundamental stays whole (lowest %.2f) while partial 64 breaks up (%.2f); -100: the other way round (%.2f and %.2f)",
          tHiF.first, tHiT.first, tLoF.first, tLoT.first);
    {
        auto grains = [&](float ms) {
            const Stereo o = held({{ncs::kWaveA, kSine}, {ncs::kCloud, 100.0f}, {ncs::kGrainSize, ms}}, 6.0, 69);
            return risings(levelTrace(o.L, 440.0, 0.3, 5.9, 0.012, 0.004)) / 5.6;
        };
        const double g50 = grains(50.0f), g400 = grains(400.0f);
        check(g50 > 10.0 && g50 < 30.0 && g400 > 1.2 && g400 < 4.0, "Grain Size: %.1f grains a second at 50 ms (about 20), %.1f at 400 ms (about 2.5)", g50, g400);
    }
    {
        const Set sine = {{ncs::kWaveA, kSine}, {ncs::kCloud, 100.0f}, {ncs::kGrainSize, 80.0f}};
        const Stereo s0 = held(sine, 4.0, 69), s1 = held(plus(sine, {{ncs::kScatter, 100.0f}}), 4.0, 69), s2 = held(plus(sine, {{ncs::kScatter, 30.0f}}), 4.0, 69);
        auto range = [&](const Stereo& o) {
            double lo = 1e9, hi = 0;
            for (double t = 0.3; t < 3.9; t += 0.02)
            {
                if (rms(o.L, t, t + 0.02) < 0.05) continue;     // between grains
                const double hz = zeroCrossHz(o.L, t, t + 0.02);
                lo = std::min(lo, hz); hi = std::max(hi, hz);
            }
            return std::pair<double, double>(lo, hi);
        };
        const auto r0 = range(s0), r1 = range(s1), r2 = range(s2);
        check(r0.second - r0.first < 12.0 && r1.first < 300.0 && r1.second > 640.0 && r1.first > 200.0 && r1.second < 900.0 && r2.second < 480.0 && r2.second - r2.first > 15.0,
              "Scatter gives each grain its own pitch: a 440 Hz sine stays at %.0f .. %.0f Hz without, spreads over %.0f .. %.0f Hz at 100 %% (an octave either way) and %.0f .. %.0f Hz at 30 %%",
              r0.first, r0.second, r1.first, r1.second, r2.first, r2.second);
    }
    {
        const Set mw = plus(saw, plus(slot(1, ncs::kMsMW, ncs::kMdCloud, 100.0f), slot(2, ncs::kMsMW, ncs::kMdScatter, 100.0f)));
        const Stereo d = held(mw, 3.0, 48), u = held(mw, 3.0, 48, {}, {cc(0.0, 1, 127)});
        const std::vector<double> a = levelTrace(d.L, f * 8, 0.3, 2.9), b = levelTrace(u.L, f * 8, 0.3, 2.9);
        check(vmin(a) > 0.97 * vmax(a) && vmin(b) < 0.3 * vmax(b), "matrix destinations Cloud and Scatter: the wheel breaks the sound up (partial 8: %.4f .. %.4f, was %.4f .. %.4f)", vmin(b), vmax(b), vmin(a), vmax(a));
        const Stereo n0 = held({{ncs::kWaveA, kSine}, {ncs::kNoise, 100.0f}}, 3.0, 48), n1 = held({{ncs::kWaveA, kSine}, {ncs::kNoise, 100.0f}, {ncs::kCloud, 100.0f}}, 3.0, 48);
        check(std::fabs(db(bandRms(n0.L, 2000, 8000, 0.5, 2.9)) - db(bandRms(n1.L, 2000, 8000, 0.5, 2.9))) < 0.5,
              "Cloud leaves the noise layer alone (2-8 kHz: %.1f dBFS with, %.1f without)", db(bandRms(n1.L, 2000, 8000, 0.5, 2.9)), db(bandRms(n0.L, 2000, 8000, 0.5, 2.9)));
    }
    noClick("Cloud jumped 0 -> 100 -> 0 % (Scatter 50)", plus(saw, {{ncs::kScatter, 50.0f}}), {{at3(0.6), ncs::kCloud, 100.0f}, {at3(1.1), ncs::kCloud, 0.0f}});
}

struct Followed { double later, stay, best, lo, hi; };

void ascendLayer()
{
    std::printf("\n== Ascend ==\n");
    const double f = hzOf(60);
    const Set sine = {{ncs::kWaveA, kSine}, {ncs::kUnisonSpread, 0.0f}};
    const Stereo one = held(sine);
    const double ref = tone(one.L, f, 0.6, 1.2);
    auto holdLv = [&](int w, double mul) {
        const Stereo o = held(plus(sine, {{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 0.9375f}, {ncs::kAscendWidth, (float)w}}));
        return tone(o.L, f * mul, 0.6, 1.2) / ref;
    };
    check(std::fabs(holdLv(3, 0.5) - 0.408) < 0.02 && std::fabs(holdLv(3, 1) - 0.816) < 0.02 && std::fabs(holdLv(3, 2) - 0.408) < 0.02,
          "Ascend on Hold, 3 layers: an octave stack round the note, levels %.3f / %.3f / %.3f (wanted 0.408 / 0.816 / 0.408: together one copy's power)",
          holdLv(3, 0.5), holdLv(3, 1), holdLv(3, 2));
    check(std::fabs(holdLv(2, 1) - 0.707) < 0.02 && std::fabs(holdLv(2, 2) - 0.707) < 0.02 && std::fabs(holdLv(4, 0.5) - 0.271) < 0.02 && std::fabs(holdLv(4, 4) - 0.271) < 0.02 && std::fabs(holdLv(4, 2) - 0.653) < 0.02,
          "Ascend Width: 2 layers = the note and the octave above (%.3f, %.3f); 4 layers = from an octave below to two above (%.3f %.3f %.3f %.3f)",
          holdLv(2, 1), holdLv(2, 2), holdLv(4, 0.5), holdLv(4, 1), holdLv(4, 2), holdLv(4, 4));
    // Rising: follow one layer from near the note, and see that the whole stays where it is.
    auto follow = [&](const Set& p, double secPerOct, double dir, double bpm = 0.0, std::vector<Ev> more = {}) {
        gBpm = bpm;
        const Stereo o = held(plus(sine, p), 6.0, 60, {}, more);
        gBpm = 0.0;
        double best = 0, bestHz = f;                     // the loudest layer near the note at 1 s
        for (double c = -0.5; c < 0.5; c += 0.01) { const double hz = f * std::pow(2.0, c), a = tone(o.L, hz, 1.0, 1.05); if (a > best) { best = a; bestHz = hz; } }
        const double dt = 0.4 * secPerOct;               // the same layer 0.4 octave on
        Followed r;
        r.best = best;
        r.later = tone(o.L, bestHz * std::pow(2.0, dir * 0.4), 1.0 + dt, 1.05 + dt);
        r.stay = tone(o.L, bestHz, 1.0 + dt, 1.05 + dt);
        r.lo = 1e9; r.hi = 0;
        for (double t = 0.5; t < 5.8; t += 0.1) { const double x = rms(o.L, t, t + 0.1); r.lo = std::min(r.lo, x); r.hi = std::max(r.hi, x); }
        return r;
    };
    {
        const Followed u = follow({{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 60.0f}}, 1.0, 1.0);
        const Followed d = follow({{ncs::kAscend, 2.0f}, {ncs::kAscendRate, 60.0f}}, 1.0, -1.0);
        check(u.later > 0.5 * u.best && u.stay < 0.3 * u.best && db(u.hi) - db(u.lo) < 1.5,
              "Ascend Up at 1 s per octave: a layer has risen 0.4 octave after 0.4 s (level %.2f of what it was; %.2f left where it started) while the whole stays level (%.1f .. %.1f dBFS over 5 s)",
              u.later / u.best, u.stay / u.best, db(u.lo), db(u.hi));
        check(d.later > 0.5 * d.best && d.stay < 0.3 * d.best && db(d.hi) - db(d.lo) < 1.5, "Ascend Down: the layers fall instead (%.2f, %.2f left behind)", d.later / d.best, d.stay / d.best);
        // 6 s at 1 s per octave is 6 octaves of rise: the sound is no higher than at the start.
        const Stereo o = held(plus(sine, {{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 60.0f}}), 6.5, 60);
        const double hi0 = bandRms(o.L, f * 3.0, 20000, 0.4, 1.4), hi1 = bandRms(o.L, f * 3.0, 20000, 5.4, 6.4), all1 = rms(o.L, 5.4, 6.4);
        check(std::fabs(db(hi1) - db(hi0)) < 1.5 && bandRms(o.L, f / 3.0, f * 3.0, 5.4, 6.4) > 0.9 * all1,
              "it rises forever without getting higher: after 6 octaves of rise, %.0f %% of the level is still within the window round the note, and there is as much above it as in the first second (%.1f and %.1f dBFS)",
              100.0 * bandRms(o.L, f / 3.0, f * 3.0, 5.4, 6.4) / all1, db(hi0), db(hi1));
        const Followed s = follow({{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 240.0f}, {ncs::kAscendSync, 1.0f}}, 0.5, 1.0, 120.0);
        check(s.later > 0.5 * s.best && s.stay < 0.3 * s.best, "Ascend Sync at 1/4 (120 bpm): an octave every 0.5 s (%.2f, %.2f left behind)", s.later / s.best, s.stay / s.best);
        const Followed m = follow(plus({{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 15.0f}}, slot(1, ncs::kMsMW, ncs::kMdAscendRate, 50.0f)), 1.0, 1.0, 0.0, {cc(0.0, 1, 127)});
        check(m.later > 0.5 * m.best && m.stay < 0.3 * m.best, "matrix destination Ascend Rate: +50 %% makes 4 s per octave 1 s (%.2f, %.2f left behind)", m.later / m.best, m.stay / m.best);
    }
    {
        const Stereo o = held(plus(sine, {{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 0.9375f}, {ncs::kUnison, 4.0f}, {ncs::kStack, 4.0f}, {ncs::kDetune, 50.0f}}));
        check(tone(o.L, f * std::pow(2.0, 4.0 / 12.0), 0.6, 1.2) < 0.002 && std::fabs(tone(o.L, f, 0.6, 1.2) / ref - 0.816) < 0.02,
              "while Ascend is on, Unison, Detune and Stack rest (no +4 st copy: %.4f; the note at %.3f)", tone(o.L, f * std::pow(2.0, 4.0 / 12.0), 0.6, 1.2), tone(o.L, f, 0.6, 1.2) / ref);
        const Stereo w = held(plus(sine, {{ncs::kAscend, 1.0f}, {ncs::kAscendRate, 0.9375f}, {ncs::kUnisonSpread, 100.0f}}));
        check(tone(w.L, f / 2, 0.6, 1.2) > 5.0 * tone(w.R, f / 2, 0.6, 1.2) && tone(w.R, 2 * f, 0.6, 1.2) > 5.0 * tone(w.L, 2 * f, 0.6, 1.2),
              "Uni Spread pans the layers (the low one left, the high one right)");
    }
    noClick("Ascend switched Off -> Up -> Off", {{ncs::kWaveA, kSaw}, {ncs::kAscendRate, 60.0f}}, {{at3(0.6), ncs::kAscend, 1.0f}, {at3(1.1), ncs::kAscend, 0.0f}}, 4.0);
    {   // a layer wrapping round (once a second here) makes no click either
        const Stereo o = held({{ncs::kWaveA, kSaw}, {ncs::kAscend, 1.0f}, {ncs::kAscendRate, 60.0f}}, 5.0, 48), b = held({{ncs::kWaveA, kSaw}}, 5.0, 48);
        check(kinkOf(o, 0.3, 4.9) < 2.5 * kinkOf(b, 0.3, 4.9), "5 s of Ascend (the layers wrap round): largest kink %.5f (a plain saw: %.5f)", kinkOf(o, 0.3, 4.9), kinkOf(b, 0.3, 4.9));
    }
}

void halo()
{
    std::printf("\n== Resonant Halo ==\n");
    // A short pluck into the Halo: what rings afterwards.
    const Set pluck = {{ncs::kWaveA, kSaw}, {ncs::kAmpA, 1.0f}, {ncs::kAmpD, 30.0f}, {ncs::kAmpS, 0.0f}, {ncs::kAmpR, 30.0f}};
    auto ring = [&](const Set& p, int key = 57, double len = 3.0, std::vector<Ev> more = {}) {
        std::vector<Ev> ev = more;
        ev.push_back(on(0.1, key, 127)); ev.push_back(off(0.3, key));
        return run(plus(pluck, plus({{ncs::kHaloMix, 100.0f}, {ncs::kChord, 0.0f}}, p)), len, ev);
    };
    const double a = hzOf(57);                          // A3, 220 Hz
    {
        const Stereo dry = ring({{ncs::kHaloMix, 0.0f}}), wet = ring({});
        check(rms(dry.L, 1.0, 1.5) < 1e-6 && rms(wet.L, 1.0, 1.5) > 0.001 && tone(wet.L, a, 1.0, 1.5) > 10.0 * tone(wet.L, a * 1.26, 1.0, 1.5) && tone(wet.L, 2 * a, 1.0, 1.5) > 10.0 * tone(wet.L, 3 * a, 1.0, 1.5),
              "a 30 ms pluck (A3) into an Octaves Halo, Root Follow: 0.7 s later the dry sound is gone (%.0f dBFS) and the Halo rings at %.0f dBFS, on A only (220 Hz %.4f, 440 Hz %.4f; 660 Hz %.4f, 277 Hz %.4f)",
              db(rms(dry.L, 1.0, 1.5)), db(rms(wet.L, 1.0, 1.5)), tone(wet.L, a, 1.0, 1.5), tone(wet.L, 2 * a, 1.0, 1.5), tone(wet.L, 3 * a, 1.0, 1.5), tone(wet.L, a * 1.26, 1.0, 1.5));
        const Stereo s = ring({{ncs::kHaloDecay, 0.2f}}), l = ring({{ncs::kHaloDecay, 20.0f}}, 57, 6.0), m = ring({{ncs::kHaloDecay, 3.0f}}, 57, 6.0);
        const double dm = db(tone(m.L, a / 4, 1.0, 1.4)) - db(tone(m.L, a / 4, 2.5, 2.9));
        check(rms(s.L, 1.0, 1.5) < 3e-5 && rms(l.L, 5.0, 5.9) > 0.12 * rms(l.L, 1.0, 1.9) && dm > 22.0 && dm < 38.0,
              "Halo Decay: 0.2 s is gone after 0.7 s (%.0f dBFS), 20 s still rings after 5 s (%.0f dBFS), at 3 s the lowest A falls %.0f dB in 1.5 s (60 dB in 3 s = 30)",
              db(rms(s.L, 1.0, 1.5)), db(rms(l.L, 5.0, 5.9)), dm);
    }
    auto mono = [](const Stereo& o) { std::vector<float> m(o.L.size()); for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (o.L[i] + o.R[i]); return m; };
    {   // The chord and its root. A low pluck makes every resonator ring; what rings afterwards is the chord.
        auto note = [&](const std::vector<float>& m, double key) { return tone(m, hzOf(key), 0.6, 1.6); };
        const Set six = {{ncs::kHaloDecay, 6.0f}};
        const std::vector<float> mn = mono(ring(plus(six, {{ncs::kChord, 2.0f}, {ncs::kChordRoot, 2.0f}}), 38));       // Minor on C, a D played
        const double c = note(mn, 60), eb = note(mn, 63), g = note(mn, 67), e = note(mn, 64), d = note(mn, 62);
        check(std::min(c, std::min(eb, g)) > 4.0 * std::max(e, d),
              "Chord Minor, Chord Root C: after a pluck C, Eb and G ring (%.5f %.5f %.5f), E and D do not (%.5f %.5f), although a D was played", c, eb, g, e, d);
        const std::vector<float> fo = mono(ring(plus(six, {{ncs::kChord, 1.0f}}), 38));                                 // Fifths, Follow, D played
        const std::vector<float> lo = mono(ring(plus(six, {{ncs::kChord, 1.0f}, {ncs::kChordRoot, 1.0f}}), 38, 3.0, {on(0.05, 29, 127), off(0.3, 29)}));   // Low: F below
        check(std::min(note(fo, 62), note(fo, 69)) > 4.0 * std::max(note(fo, 65), note(fo, 60)) && std::min(note(lo, 65), note(lo, 72)) > 4.0 * std::max(note(lo, 62), note(lo, 69)),
              "Chord Root Follow builds the chord on the newest note (Fifths on D: D %.5f, A %.5f; F %.5f, C %.5f), Low on the lowest held one (F held below: F %.5f, C %.5f; D %.5f, A %.5f)",
              note(fo, 62), note(fo, 69), note(fo, 65), note(fo, 60), note(lo, 65), note(lo, 72), note(lo, 62), note(lo, 69));
        const std::vector<float> bl = mono(ring(plus(six, {{ncs::kChord, 14.0f}}), 57));                                // Bell modes from A3
        check(std::min(tone(bl, a * 1.506, 0.6, 1.6), tone(bl, a * 2.514, 0.6, 1.6)) > 4.0 * std::max(tone(bl, a * 1.8, 0.6, 1.6), tone(bl, a * 3.5, 0.6, 1.6)),
              "the mode sets start at the root: Bell rings at 1.506 and 2.514 x the note (%.5f %.5f), not between its modes (%.5f %.5f)",
              tone(bl, a * 1.506, 0.6, 1.6), tone(bl, a * 2.514, 0.6, 1.6), tone(bl, a * 1.8, 0.6, 1.6), tone(bl, a * 3.5, 0.6, 1.6));
        // Halo Feed: what is not fed passes unchanged.
        const Set both = {{ncs::kWaveA, kSine}, {ncs::kNoise, 60.0f}, {ncs::kNoiseTone, 80.0f}, {ncs::kChord, 0.0f}, {ncs::kChordRoot, 2.0f}, {ncs::kAmpS, 100.0f}};
        const double fs1 = hzOf(66);                     // F#4: a sine no C resonator answers to
        auto parts = [&](float feed, float mix) {
            const Stereo o = run(plus(both, {{ncs::kHaloFeed, feed}, {ncs::kHaloMix, mix}}), 2.0, {on(0.1, 66, 127)});
            return std::pair<double, double>(tone(o.L, fs1, 1.0, 1.9), bandRms(o.L, 6000, 12000, 1.0, 1.9));
        };
        const auto off = parts(0, 0), fv = parts(0, 100), fn = parts(1, 100), fb = parts(2, 100);
        check(fv.first < 0.4 * off.first && std::fabs(db(fv.second) - db(off.second)) < 0.5 && std::fabs(fn.first / off.first - 1.0) < 0.03 && fn.second < 0.3 * off.second && fb.first < 0.4 * off.first && fb.second < 0.3 * off.second,
              "Halo Feed at Mix 100: Voices takes the dry note away (an F# against resonators on C: %.3f of it comes through them) and lets the noise pass (%+.1f dB); Noise does the opposite (note %.2f, hiss %.2f); Both takes both (%.3f, %.2f)",
              fv.first / off.first, db(fv.second) - db(off.second), fn.first / off.first, fn.second / off.second, fb.first / off.first, fb.second / off.second);
        // Halo Tone and Halo Width
        auto with = [&](int index, float value) { return ring({{ncs::kHaloDecay, 6.0f}, {ncs::kChord, 2.0f}, {ncs::kChordRoot, 2.0f}, {index, value}}, 38); };
        const Stereo dk = with(ncs::kHaloTone, -100.0f), br = with(ncs::kHaloTone, 100.0f), w0 = with(ncs::kHaloWidth, 0.0f), w1 = with(ncs::kHaloWidth, 100.0f);
        check(brightness(br.L, 0.6, 1.6) > 2.0 * brightness(dk.L, 0.6, 1.6) && correlation(w0, 0.6, 1.6) > 0.999 && correlation(w1, 0.6, 1.6) < 0.8,
              "Halo Tone goes from dark to bright (brightness %.3f -> %.3f); Halo Width spreads the resonators (left/right correlation %.2f at 0, %.2f at 100)",
              brightness(dk.L, 0.6, 1.6), brightness(br.L, 0.6, 1.6), correlation(w0, 0.6, 1.6), correlation(w1, 0.6, 1.6));
    }
    {   // The three matrix destinations
        const Set mw = plus(slot(1, ncs::kMsMW, ncs::kMdHaloMix, 100.0f), {{ncs::kHaloMix, 0.0f}});
        const Stereo d = ring(mw), u = ring(mw, 57, 3.0, {cc(0.0, 1, 127)});
        const Set md = plus(slot(1, ncs::kMsMW, ncs::kMdHaloDecay, -100.0f), {{ncs::kHaloDecay, 6.0f}});
        const Stereo d1 = ring(md), d2 = ring(md, 57, 3.0, {cc(0.0, 1, 127)});
        const Set mt = plus(slot(1, ncs::kMsMW, ncs::kMdHaloTone, 100.0f), {{ncs::kHaloTone, -100.0f}, {ncs::kChord, 3.0f}});
        const Stereo t1 = ring(mt), t2 = ring(mt, 57, 3.0, {cc(0.0, 1, 127)});
        check(rms(d.L, 1.0, 1.5) < 1e-6 && rms(u.L, 1.0, 1.5) > 0.001 && rms(d2.L, 1.0, 1.5) < 0.02 * rms(d1.L, 1.0, 1.5) && brightness(t2.L, 0.5, 1.5) > 1.5 * brightness(t1.L, 0.5, 1.5),
              "matrix destinations: Halo Mix (the ring 0.7 s on: %.0f -> %.0f dBFS), Halo Decay (-100 %%: %.0f -> %.0f dBFS), Halo Tone (brightness %.3f -> %.3f)",
              db(rms(d.L, 1.0, 1.5)), db(rms(u.L, 1.0, 1.5)), db(rms(d1.L, 1.0, 1.5)), db(rms(d2.L, 1.0, 1.5)), brightness(t1.L, 0.5, 1.5), brightness(t2.L, 0.5, 1.5));
    }
    {   // Long decay, loud chord in the Halo's own key: the limiter holds it
        std::vector<Ev> ev;
        static const int keys[10] = {36, 48, 55, 60, 64, 67, 72, 76, 79, 84};
        for (int k = 0; k < 10; ++k) ev.push_back(on(0.1, keys[k], 127));
        const Set big = {{ncs::kWaveA, kSaw}, {ncs::kAmpS, 100.0f}, {ncs::kVolume, -12.0f}, {ncs::kHaloMix, 100.0f}, {ncs::kHaloDecay, 20.0f}, {ncs::kChord, 3.0f}, {ncs::kChordRoot, 2.0f}};
        const Stereo o = run(big, 8.0, ev), dry = run(plus(big, {{ncs::kHaloMix, 0.0f}}), 8.0, ev);
        check(!o.bad && db(peak(o)) < db(peak(dry)) + 3.0 && db(rms(o.L, 6.0, 7.9)) < db(rms(dry.L, 6.0, 7.9)) + 3.0 && db(rms(o.L, 6.0, 7.9)) > db(rms(dry.L, 6.0, 7.9)) - 15.0,
              "ten held saws in the chord's own key into a 20 s Halo at Mix 100: the limiter holds the ring (peak %.1f dBFS, level %.1f dBFS; the dry chord: peak %.1f, level %.1f dBFS)",
              db(peak(o)), db(rms(o.L, 6.0, 7.9)), db(peak(dry)), db(rms(dry.L, 6.0, 7.9)));
    }
    {   // Retuning under a ringing Halo: it glides, no click
        const Set pad = {{ncs::kWaveA, kSaw}, {ncs::kAmpS, 100.0f}, {ncs::kAmpA, 5.0f}, {ncs::kHaloMix, 70.0f}, {ncs::kHaloDecay, 6.0f}, {ncs::kChord, 3.0f}, {ncs::kChordRoot, 2.0f}};
        const std::vector<Auto> au = {{at3(0.7), ncs::kChordRoot, 8.0f}, {at3(1.0), ncs::kChord, 8.0f}, {at3(1.3), ncs::kChordRoot, 0.0f}};
        const std::vector<Ev> two = {on(0.1, 48, 127), on(0.1, 55, 127)};
        const Stereo a1 = run(pad, 1.8, two, au), b1 = run(pad, 1.8, two);
        check(!a1.bad && kinkOf(a1, 0.4, 1.7) < 2.0 * kinkOf(b1, 0.4, 1.7) + 0.004,
              "the Halo retuned while it rings (root C -> F#, Major -> Min9, root -> Follow): largest kink %.5f (left alone: %.5f)", kinkOf(a1, 0.4, 1.7), kinkOf(b1, 0.4, 1.7));
        // ... and it really is at the new root afterwards
        const Set nz = {{ncs::kWaveA, kSine}, {ncs::kNoise, 100.0f}, {ncs::kHaloMix, 100.0f}, {ncs::kHaloFeed, 1.0f}, {ncs::kHaloDecay, 2.0f}, {ncs::kAmpS, 100.0f}, {ncs::kChord, 0.0f}, {ncs::kChordRoot, 2.0f}};
        const std::vector<float> rt = mono(run(nz, 5.0, {on(0.1, 62, 127)}, {{at3(1.5), ncs::kChordRoot, 8.0f}}));
        auto band = [&](double key, double t0, double t1) { return bandRms(rt, hzOf(key - 0.4), hzOf(key + 0.4), t0, t1); };
        check(band(60, 0.6, 1.4) > 3.0 * band(66, 0.6, 1.4) && band(66, 3.5, 4.9) > 3.0 * band(60, 3.5, 4.9),
              "Chord Root moved from C to F# under noise: the ring moves with it (round C4 %.4f -> %.4f, round F#4 %.4f -> %.4f)",
              band(60, 0.6, 1.4), band(60, 3.5, 4.9), band(66, 0.6, 1.4), band(66, 3.5, 4.9));
        noClick("Halo Mix jumped 0 -> 100 -> 0 %", {{ncs::kWaveA, kSaw}, {ncs::kChord, 3.0f}}, {{at3(0.6), ncs::kHaloMix, 100.0f}, {at3(1.1), ncs::kHaloMix, 0.0f}});
    }
}

void chordLock()
{
    std::printf("\n== Chord Lock ==\n");
    const double f = hzOf(48);                           // C3
    const Set saw = {{ncs::kWaveA, kSaw}, {ncs::kChord, 0.0f}};
    auto lv = [&](const Stereo& o, double hz) { return tone(o.L, hz, 0.5, 1.4); };
    const Stereo o0 = held(saw, 1.5, 48);
    {
        const Stereo o1 = held(plus(saw, {{ncs::kChordLock, 100.0f}}), 1.5, 48), oh = held(plus(saw, {{ncs::kChordLock, 50.0f}}), 1.5, 48);
        const double mid = f * std::pow(2.0, 0.5 * (std::log2(3.0) + 2.0));
        check(lv(o0, 3 * f) > 0.03 && lv(o1, 3 * f) < 0.1 * lv(o0, 3 * f) && lv(o1, 4 * f) > 0.3 * lv(o0, 4 * f) && std::fabs(db(rms(o1.L, 0.5, 1.4)) - db(rms(o0.L, 0.5, 1.4))) < 4.0 && std::fabs(lv(o1, f) / lv(o0, f) - 1.0) < 0.01 && lv(oh, mid) > 0.6 * lv(o0, 3 * f),
              "Chord Lock 100 %% (Octaves, Root Follow): partial 3 leaves the fifth (%.4f -> %.4f) for the octave (%.4f -> %.4f at 4 x); the fundamental does not move (level x %.3f); at 50 %% partial 3 is half way (%.4f at %.0f Hz)",
              lv(o0, 3 * f), lv(o1, 3 * f), lv(o0, 4 * f), lv(o1, 4 * f), lv(o1, f) / lv(o0, f), lv(oh, mid), mid);
        const double hz = zeroCrossHz(held(plus(saw, {{ncs::kChordLock, 100.0f}, {ncs::kFilterMode, 1.0f}, {ncs::kCutoff, 150.0f}}), 1.5, 48).L, 0.5, 1.4);
        check(std::fabs(hz - f) < 0.05, "the note stays in tune under Chord Lock (%.2f Hz, wanted %.2f)", hz, f);
        const Stereo o5 = held(plus(saw, {{ncs::kChordLock, 100.0f}, {ncs::kChord, 1.0f}}), 1.5, 48);
        check(lv(o5, 5 * f) < 0.15 * lv(o0, 5 * f) && lv(o5, 3 * f) > 0.9 * lv(o0, 3 * f) && lv(o5, 6 * f) > 0.3 * lv(o0, 6 * f) && std::fabs(db(rms(o5.L, 0.5, 1.4)) - db(rms(o0.L, 0.5, 1.4))) < 4.0,
              "Chord Fifths: partial 3 is a fifth already and stays (%.4f); partial 5 (a third) moves to the fifth above (%.4f -> %.4f at 5 x)", lv(o5, 3 * f), lv(o0, 5 * f), lv(o5, 5 * f));
    }
    {
        const double d = hzOf(50), c4 = hzOf(60);       // D3 played, chord on C
        const Stereo d0 = held(plus(saw, {{ncs::kChordRoot, 2.0f}}), 1.5, 50), d1 = held(plus(saw, {{ncs::kChordLock, 100.0f}, {ncs::kChordRoot, 2.0f}}), 1.5, 50);
        check(lv(d1, c4) > 10.0 * lv(d0, c4) && lv(d1, 2 * d) < 0.1 * lv(d0, 2 * d) && std::fabs(lv(d1, d) / lv(d0, d) - 1.0) < 0.01,
              "Chord Root C with a D played: the overtones go to C's octaves (C4 %.4f -> %.4f, D4 %.4f -> %.4f) while the note itself stays a D", lv(d0, c4), lv(d1, c4), lv(d0, 2 * d), lv(d1, 2 * d));
        const Stereo b1 = held(plus(saw, {{ncs::kChordLock, 100.0f}, {ncs::kChord, 14.0f}}), 1.5, 48);
        check(lv(b1, 5.433 * f) > 0.02 && lv(b1, 5 * f) < 0.2 * lv(o0, 5 * f),
              "the mode sets work too: Bell pulls partial 5 to a bell's 5.433 x (%.4f there, %.4f left at 5 x)", lv(b1, 5.433 * f), lv(b1, 5 * f));
        const Set mw = plus(saw, slot(1, ncs::kMsMW, ncs::kMdChordLock, 100.0f));
        const Stereo w0 = held(mw, 1.5, 48), w1 = held(mw, 1.5, 48, {}, {cc(0.0, 1, 127)});
        check(lv(w0, 3 * f) > 0.03 && lv(w1, 3 * f) < 0.1 * lv(w0, 3 * f), "matrix destination Chord Lock: the wheel pulls the overtones in (partial 3: %.4f -> %.4f)", lv(w0, 3 * f), lv(w1, 3 * f));
    }
    noClick("Chord Lock jumped 0 -> 100 -> 0 %", saw, {{at3(0.6), ncs::kChordLock, 100.0f}, {at3(1.1), ncs::kChordLock, 0.0f}});
}
