// NoctoSynth engine checks, Phase 5 (FX). Included by engine_check.cpp, inside its unnamed
// namespace, after phase4_keys.h.
//
//   fxFold       Drive Type Fold is a wavefolder (it used to play as Hard)
//   fxEnsemble   the four Ens Modes; Ens Rate, Ens Depth, Ens Mix
//   fxDelay      echo times at two tempos, Ping-pong / Stereo / Tape / Diffuse, Feedback, Tone, Mod,
//                Spread, Duck
//   (the Reverb, the output stage and the matrix: tests/phase5_reverb.h)
//
// "wet" below always means: the same sound rendered with the stage and without it, subtracted.

Stereo minus(const Stereo& a, const Stereo& b)
{
    Stereo o;
    const size_t n = std::min(a.L.size(), b.L.size());
    o.L.resize(n); o.R.resize(n);
    for (size_t i = 0; i < n; ++i) { o.L[i] = a.L[i] - b.L[i]; o.R[i] = a.R[i] - b.R[i]; }
    o.bad = a.bad + b.bad;
    return o;
}
std::vector<float> midOf(const Stereo& o) { std::vector<float> v(o.L.size()); for (size_t i = 0; i < v.size(); ++i) v[i] = 0.5f * (o.L[i] + o.R[i]); return v; }
std::vector<float> sideOf(const Stereo& o) { std::vector<float> v(o.L.size()); for (size_t i = 0; i < v.size(); ++i) v[i] = 0.5f * (o.L[i] - o.R[i]); return v; }
double maxAbs(const std::vector<float>& x, double t0 = 0.0, double t1 = 1e9)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)std::min(t1 * gSr, 4e9));
    double m = 0.0;
    for (size_t i = a; i < b; ++i) m = std::max(m, (double)std::fabs(x[i]));
    return m;
}
// The lag (samples, lo..hi) at which y repeats x[a..b) best.
int bestLag(const std::vector<float>& x, const std::vector<float>& y, int a, int b, int lo, int hi)
{
    double best = -1e30; int at = lo;
    for (int lag = lo; lag <= hi; ++lag)
    {
        double s = 0.0;
        for (int i = a; i < b; ++i) if (i + lag >= 0 && i + lag < (int)y.size()) s += (double)x[(size_t)i] * y[(size_t)(i + lag)];
        if (s > best) { best = s; at = lag; }
    }
    return at;
}
// Where the energy of x between t0 and t1 sits (its centre, seconds) and how far it is smeared (seconds).
void energySpread(const std::vector<float>& x, double t0, double t1, double& centre, double& spread)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)(t1 * gSr));
    double e = 0.0, m1 = 0.0, m2 = 0.0;
    for (size_t i = a; i < b; ++i) { const double p = (double)x[i] * x[i], t = (double)i / gSr; e += p; m1 += p * t; m2 += p * t * t; }
    centre = m1 / (e + 1e-30);
    spread = std::sqrt(std::max(0.0, m2 / (e + 1e-30) - centre * centre));
}
// The largest component of x near hz (searched +-span Hz in 1 Hz steps): its level, and where it is.
double lineNear(const std::vector<float>& x, double hz, double span, double t0, double t1, double* where = nullptr)
{
    double best = 0.0, at = hz;
    for (double f = hz - span; f <= hz + span; f += 1.0) { const double a = tone(x, f, t0, t1); if (a > best) { best = a; at = f; } }
    if (where) *where = at;
    return best;
}
// How much a pitch trace moves (highest - lowest, Hz), outliers at the edges left out.
double pitchSwing(const std::vector<float>& x, double t0, double t1)
{
    const std::vector<double> p = pitchTrace(x, t0, t1, 0.04, 0.02);
    return vmax(p) - vmin(p);
}
// The same sound with the gBpm tempo.
Stereo runAt(double bpm, const Set& p, double len, const std::vector<Ev>& ev, const std::vector<Auto>& au = {})
{
    gBpm = bpm;
    const Stereo o = run(p, len, ev, au);
    gBpm = 0.0;
    return o;
}

// --- Drive Type Fold ------------------------------------------------------------------------------
void fxFold()
{
    using namespace ncs;
    std::printf("\n== Drive: Fold ==\n");
    const Set sine = {{kWaveA, kSine}, {kAmpVel, 0.0f}};
    const Stereo dry = held(sine, 1.5, 45);
    const double inPeak = maxAbs(dry.L, 0.5, 1.4), f0 = hzOf(45);
    auto with = [&](float type, float drive) { return held(plus(sine, {{kDrive, drive}, {kDriveType, type}}), 1.5, 45); };
    const Stereo hard = with(2.0f, 100.0f), fold = with(3.0f, 100.0f), mild = with(3.0f, 3.0f);
    const double zHard = zeroCrossHz(hard.L, 0.5, 1.4), zFold = zeroCrossHz(fold.L, 0.5, 1.4);
    check(!fold.bad && maxDiff(hard, fold) > 0.05 && std::fabs(zHard - f0) < 0.5 && zFold > 2.5 * f0 && peak(fold) < 1.0,
          "Fold at Drive 100 %% folds a sine of peak %.2f back on itself: the output crosses zero %.1f times per period (Hard: %.1f), peak %.1f dBFS",
          inPeak, zFold / f0, zHard / f0, db(peak(fold)));
    // the more drive, the more folds: the high harmonics grow where a clipper's would level off
    double h[3];
    const float drives[3] = {30.0f, 60.0f, 100.0f};
    for (int i = 0; i < 3; ++i) { const Stereo o = with(3.0f, drives[i]); h[i] = bandRms(o.L, 1500.0, 6000.0, 0.5, 1.4); }
    check(h[0] < h[1] && h[1] < h[2], "Fold: energy 1.5 .. 6 kHz at Drive 30 / 60 / 100 %%: %.1f / %.1f / %.1f dBFS (more folds, more highs)", db(h[0]), db(h[1]), db(h[2]));
    check(std::fabs(db(rms(mild.L, 0.5, 1.4)) - db(rms(dry.L, 0.5, 1.4))) < 1.5 && std::fabs(db(rms(fold.L, 0.5, 1.4)) - db(rms(dry.L, 0.5, 1.4))) < 6.0,
          "Fold keeps the level: dry %.1f dBFS, Drive 3 %% %.1f dBFS, Drive 100 %% %.1f dBFS",
          db(rms(dry.L, 0.5, 1.4)), db(rms(mild.L, 0.5, 1.4)), db(rms(fold.L, 0.5, 1.4)));
    {   // a bright saw at full Fold: the oversampling-free shaper must not alias badly (nothing loud between the harmonics)
        const Stereo o = held({{kWaveA, kSine}, {kDrive, 100.0f}, {kDriveType, 3.0f}}, 1.5, 93);       // A6, 1760 Hz
        const double f = hzOf(93);
        double between = 0.0;
        for (double k = 0.5; k < 6.0; k += 1.0) if (k * f < 0.45 * gSr) between = std::max(between, tone(o.L, k * f, 0.5, 1.4));
        const double fund = tone(o.L, f, 0.5, 1.4);
        check(db(between) < db(fund) - 30.0, "Fold on a 1760 Hz sine: the loudest alias between the harmonics is %.1f dB below the fundamental", db(fund) - db(between));
    }
}

// --- Ensemble -------------------------------------------------------------------------------------
void fxEnsemble()
{
    using namespace ncs;
    std::printf("\n== Ensemble ==\n");
    static const char* names[4] = {"Chorus", "Ensemble", "Flanger", "Dimension"};
    const Set saw = {{kWaveA, kSaw}, {kAmpVel, 0.0f}};
    const Stereo dry = held(saw, 3.0, 48);
    Stereo out[4];
    for (int m = 0; m < 4; ++m)
    {
        out[m] = held(plus(saw, {{kEnsMode, (float)m}, {kEnsMix, 50.0f}}), 3.0, 48);
        const double lvl = db(rms(out[m].L, 0.5, 2.9)) - db(rms(dry.L, 0.5, 2.9));
        check(!out[m].bad && maxDiff(out[m], dry) > 0.02 && correlation(out[m], 0.5, 2.9) < 0.995 && std::fabs(lvl) < 3.0,
              "%-9s Mix 50 %%: changes the sound (largest difference %.2f), left and right differ (correlation %.3f), level %+.1f dB against dry",
              names[m], maxDiff(out[m], dry), correlation(out[m], 0.5, 2.9), lvl);
    }
    double least = 1e9;
    for (int a = 0; a < 4; ++a) for (int b = a + 1; b < 4; ++b) least = std::min(least, maxDiff(out[a], out[b]));
    check(least > 0.02, "the four modes are four different effects (the two most alike differ by %.2f)", least);
    {   // Mix 0 is off whatever the other knobs say; Mix 100 is the wet signal alone
        const Stereo off = held(plus(saw, {{kEnsMode, 2.0f}, {kEnsRate, 3.0f}, {kEnsDepth, 100.0f}}), 3.0, 48);
        check(maxDiff(off, dry) == 0.0, "Ens Mix 0 %%: the stage is out of the path (difference to dry %.2g)", maxDiff(off, dry));
    }
    // Depth: a held low sine through each mode; how much its level moves over time
    const Set sine = {{kWaveA, kSine}, {kAmpVel, 0.0f}};
    auto swing = [&](int mode, float depth, float rate, double len, std::vector<double>* tr = nullptr, double win = 0.03)
    {
        const Stereo o = held(plus(sine, {{kEnsMode, (float)mode}, {kEnsMix, 50.0f}, {kEnsDepth, depth}, {kEnsRate, rate}}), len, 45);
        const std::vector<double> v = levelTrace(o.L, hzOf(45), 0.6, len - 0.1, win, 0.01);
        if (tr) *tr = v;
        return (vmax(v) - vmin(v)) / vmean(v);
    };
    for (int m = 0; m < 4; ++m)
    {
        // (windows of 0.1 s = 11 whole periods of the sine, so a still level reads as still)
        const double d0 = swing(m, 0.0f, 0.5f, 6.0, nullptr, 0.1), d10 = swing(m, 10.0f, 0.5f, 6.0, nullptr, 0.1), d100 = swing(m, 100.0f, 0.5f, 6.0, nullptr, 0.1);
        check(d0 < 0.002 && d10 > 10.0 * d0 + 0.002 && d100 > 1.5 * d10,
              "%-9s Ens Depth 0 / 10 / 100 %%: the level of a held 110 Hz sine moves by %.2f / %.1f / %.1f %% (0 %% stands still)",
              names[m], 100.0 * d0, 100.0 * d10, 100.0 * d100);
    }
    {   // Rate: Flanger sweeps once per cycle of Ens Rate, Dimension once per two (its LFO runs at half the rate)
        std::vector<double> a, b, c, d;
        swing(2, 10.0f, 0.5f, 9.0, &a); swing(2, 10.0f, 2.0f, 9.0, &b);
        swing(3, 100.0f, 0.5f, 9.0, &c); swing(3, 100.0f, 2.0f, 9.0, &d);
        const double span = 8.3;
        check(std::abs(risings(a) - (int)(0.5 * span)) <= 1 && std::abs(risings(b) - (int)(2.0 * span)) <= 1,
              "Flanger: Ens Rate 0.5 Hz gives %d sweeps in %.1f s, 2 Hz gives %d (expected %d and %d)", risings(a), span, risings(b), (int)(0.5 * span), (int)(2.0 * span));
        check(std::abs(risings(c) - (int)(0.25 * span)) <= 1 && std::abs(risings(d) - (int)(1.0 * span)) <= 1,
              "Dimension: Ens Rate 0.5 Hz gives %d sweeps in %.1f s, 2 Hz gives %d (expected %d and %d)", risings(c), span, risings(d), (int)(0.25 * span), (int)(1.0 * span));
        std::vector<double> e, f, g, h;
        swing(0, 10.0f, 0.3f, 9.0, &e); swing(0, 10.0f, 3.0f, 9.0, &f);
        swing(1, 10.0f, 0.3f, 9.0, &g); swing(1, 10.0f, 3.0f, 9.0, &h);
        check(risings(f) > 3 * risings(e) && risings(h) > risings(g),
              "Chorus and Ensemble move faster with Ens Rate: Chorus %d -> %d level swings (0.3 -> 3 Hz), Ensemble %d -> %d", risings(e), risings(f), risings(g), risings(h));
    }
    {   // the pitch wobble stays about the same at a high rate (the travel shrinks as the rate grows)
        auto wob = [&](float rate) {
            const Stereo o = held(plus(sine, {{kEnsMode, 0.0f}, {kEnsMix, 100.0f}, {kEnsDepth, 100.0f}, {kEnsRate, rate}}), 5.0, 81);
            return pitchSwing(o.L, 0.6, 4.8) / hzOf(81) * 1200.0 / std::log(2.0) * 0.5; };    // +- cents
        const double w1 = wob(0.5f), w2 = wob(5.0f);
        check(w1 > 3.0 && w2 < 3.0 * w1 && w2 < 60.0, "Chorus, wet only, Depth 100 %%: pitch wobble +-%.0f cents at 0.5 Hz, +-%.0f cents at 5 Hz", w1, w2);
    }
}

// --- Delay ----------------------------------------------------------------------------------------
void fxDelay()
{
    using namespace ncs;
    std::printf("\n== Delay ==\n");
    // a 4 ms blip of a 494 Hz sine at 0.1 s
    const std::vector<Ev> blip = {on(0.1, 71, 127), off(0.104, 71)};
    const int b0 = (int)(0.1 * gSr), b1 = (int)(0.112 * gSr);
    auto wetOf = [&](double bpm, const Set& p, double len, const std::vector<Ev>& ev, Stereo* dryOut = nullptr)
    {
        const Stereo a = runAt(bpm, plus(kPat, p), len, ev), b = runAt(bpm, plus(kPat, plus(p, {{kDelayMix, 0.0f}})), len, ev);
        if (dryOut) *dryOut = b;
        return minus(a, b);
    };
    const Set stereo = {{kDelayMode, 1.0f}, {kDelayMix, 100.0f}, {kDelayFeedback, 0.0f}, {kDelaySpread, 0.0f}};
    {   // echo times
        struct T { int choice; const char* name; double beats; };
        const T times[] = {{2, "1/16", 0.25}, {5, "1/8", 0.5}, {6, "1/8D", 0.75}, {7, "1/4T", 2.0 / 3.0}, {8, "1/4", 1.0}, {11, "1/2", 2.0}};
        for (double bpm : {120.0, 93.0})
        {
            std::string line;
            double worst = 0.0;
            for (const T& t : times)
            {
                Stereo dry;
                const double want = t.beats * 60.0 / bpm * gSr;
                const Stereo wet = wetOf(bpm, plus(stereo, {{kDelayTime, (float)t.choice}}), 0.3 + want / gSr, blip, &dry);
                const int lagL = bestLag(dry.L, wet.L, b0, b1, (int)want - 300, (int)want + 300);
                const int lagR = bestLag(dry.R, wet.R, b0, b1, (int)want - 300, (int)want + 300);
                worst = std::max(worst, std::max(std::fabs(lagL - want), std::fabs(lagR - want)));
                char buf[96];
                std::snprintf(buf, sizeof(buf), "%s%s %.2f ms (%.2f)", line.empty() ? "" : ", ", t.name, 1000.0 * lagL / gSr, 1000.0 * want / gSr);
                line += buf;
            }
            check(worst <= 4.0, "echo times at %.0f BPM, measured (exact): %s; largest error %.1f samples", bpm, line.c_str(), worst);
        }
    }
    const double T = 0.25;                                 // 1/8 at 120 BPM
    auto echo = [&](const std::vector<float>& x, int k) { return rms(x, 0.1 + k * T - 0.005, 0.1 + k * T + 0.03); };
    {   // Ping-pong: left at 1, 3 x the time, right at 2, 4 x; Spread 0 puts both in the middle
        const Set pp = {{kDelayMode, 0.0f}, {kDelayMix, 100.0f}, {kDelayFeedback, 60.0f}, {kDelayTime, 5.0f}};
        const Stereo w = wetOf(120.0, plus(pp, {{kDelaySpread, 100.0f}}), 1.5, blip);
        const double l1 = echo(w.L, 1), r1 = echo(w.R, 1), l2 = echo(w.L, 2), r2 = echo(w.R, 2), l3 = echo(w.L, 3), r3 = echo(w.R, 3), r4 = echo(w.R, 4);
        check(db(r1) < db(l1) - 80.0 && db(l2) < db(r2) - 80.0 && db(r3) < db(l3) - 80.0 && std::fabs(db(r2) - db(l1) + 4.44) < 0.8 && std::fabs(db(r4) - db(r2) + 8.87) < 1.2,
              "Ping-pong, Spread 100 %%, Feedback 60 %%: echo 1 left %.1f dB (right %.0f), echo 2 right %.1f dB (left %.0f), echo 3 left %.1f dB, echo 4 right %.1f dB",
              db(l1), db(r1), db(r2), db(l2), db(l3), db(r4));
        const Stereo c = wetOf(120.0, plus(pp, {{kDelaySpread, 0.0f}}), 1.5, blip);
        double d = 0.0;
        for (size_t i = 0; i < c.L.size(); ++i) d = std::max(d, (double)std::fabs(c.L[i] - c.R[i]));
        const Stereo h = wetOf(120.0, plus(pp, {{kDelaySpread, 50.0f}}), 1.5, blip);
        check(d < 1e-6 && std::fabs(db(echo(h.R, 1)) - db(echo(h.L, 1)) + 9.54) < 0.5,
              "Ping-pong Spread: 0 %% puts every echo in the middle (left - right %.2g), 50 %% leaves the other side %.1f dB lower",
              d, db(echo(h.L, 1)) - db(echo(h.R, 1)));
    }
    {   // Stereo: each side feeds itself; Feedback; Spread delays the right echo
        const Stereo w = wetOf(120.0, plus(stereo, {{kDelayTime, 5.0f}, {kDelayFeedback, 50.0f}}), 1.5, blip);
        const double e1 = echo(w.L, 1), e2 = echo(w.L, 2), e3 = echo(w.L, 3);
        check(std::fabs(db(e2) - db(e1) + 6.02) < 0.8 && std::fabs(db(e3) - db(e2) + 6.02) < 0.8 && maxAbs(sideOf(w)) < 1e-6,
              "Stereo, Feedback 50 %%: each echo is %.1f / %.1f dB below the one before (6.0 expected); a centred sound stays centred", db(e1) - db(e2), db(e2) - db(e3));
        Stereo dry;
        const Stereo s = wetOf(120.0, plus(stereo, {{kDelayTime, 5.0f}, {kDelaySpread, 100.0f}}), 0.6, blip, &dry);
        const int want = (int)(T * gSr);
        const int lagL = bestLag(dry.L, s.L, b0, b1, want - 300, want + 300), lagR = bestLag(dry.R, s.R, b0, b1, want - 300, want + 2000);
        check(std::abs(lagR - lagL - (int)(0.025 * gSr)) <= 2, "Stereo, Spread 100 %%: the right echo is %.2f ms later than the left one (25 ms expected)", 1000.0 * (lagR - lagL) / gSr);
    }
    {   // Tone: a saw blip's first echo, dark / neutral / thin
        const std::vector<Ev> sawBlip = {on(0.1, 45, 127), off(0.16, 45)};
        double hi[3], lo[3];
        const float tones[3] = {-100.0f, 0.0f, 100.0f};
        for (int i = 0; i < 3; ++i)
        {
            const Stereo w = wetOf(120.0, plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}, {kDelayTone, tones[i]}}), 0.6, sawBlip);
            hi[i] = bandRms(w.L, 3000.0, 8000.0, 0.1 + T, 0.18 + T); lo[i] = bandRms(w.L, 80.0, 250.0, 0.1 + T, 0.18 + T);
        }
        check(db(hi[0]) < db(hi[1]) - 12.0 && db(lo[2]) < db(lo[1]) - 10.0 && hi[2] > hi[1] && std::fabs(db(lo[0]) - db(lo[1])) < 1.5,
              "Delay Tone -100 / 0 / +100: the echo's highs (3 .. 8 kHz) %.1f / %.1f / %.1f dB, its lows (80 .. 250 Hz) %.1f / %.1f / %.1f dB",
              db(hi[0]), db(hi[1]), db(hi[2]), db(lo[0]), db(lo[1]), db(lo[2]));
        // Tape: duller than Stereo
        const Stereo st = wetOf(120.0, plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}}), 0.6, sawBlip);
        const Stereo tp = wetOf(120.0, plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}, {kDelayMode, 2.0f}}), 0.6, sawBlip);
        const double a = bandRms(st.L, 6000.0, 10000.0, 0.1 + T, 0.18 + T), b = bandRms(tp.L, 6000.0, 10000.0, 0.1 + T, 0.18 + T);
        check(db(b) < db(a) - 1.5, "Tape: its echo has %.1f dB less at 6 .. 10 kHz than Stereo's", db(a) - db(b));
    }
    {   // Mod and Tape wow: the pitch of a held sine's echo
        const std::vector<Ev> note = {on(0.1, 69, 127), off(4.9, 69)};
        auto swing = [&](float mode, float mod) {
            const Stereo w = wetOf(120.0, plus(stereo, {{kDelayTime, 2.0f}, {kDelayMode, mode}, {kDelayMod, mod}}), 5.0, note);
            return pitchSwing(w.L, 0.5, 4.8); };
        const double m0 = swing(1.0f, 0.0f), m100 = swing(1.0f, 100.0f), m50 = swing(1.0f, 50.0f), t0 = swing(2.0f, 0.0f), t100 = swing(2.0f, 100.0f);
        check(m0 < 0.05 && std::fabs(m100 - 5.14) < 0.7 && std::fabs(m50 - 1.29) < 0.3,
              "Delay Mod 0 / 50 / 100 %% (Stereo): the echo of a 440 Hz sine moves by %.2f / %.2f / %.2f Hz (0, 1.29 and 5.14 expected: +-3 ms at 0.31 Hz)", m0, m50, m100);
        check(t0 > 0.8 && t100 > 3.0 * t0, "Tape: wow and flutter move the echo's pitch by %.2f Hz at Mod 0 %%, %.2f Hz at Mod 100 %%", t0, t100);
    }
    {   // Diffuse: the echo is smeared, and still sits on the beat
        const std::vector<Ev> sawBlip = {on(0.1, 69, 127), off(0.105, 69)};
        double c[2], s[2];
        for (int i = 0; i < 2; ++i)
        {
            const Stereo w = wetOf(120.0, plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}, {kDelayMode, i ? 3.0f : 1.0f}}), 0.7, sawBlip);
            energySpread(w.L, 0.1 + T - 0.08, 0.1 + T + 0.2, c[i], s[i]);
        }
        check(s[0] < 0.004 && s[1] > 0.006 && std::fabs(c[1] - c[0]) < 0.008,
              "Diffuse: the echo of a 5 ms blip is smeared over +-%.1f ms (Stereo: +-%.1f ms), its centre %.1f ms from Stereo's echo", 1000.0 * s[1], 1000.0 * s[0], 1000.0 * (c[1] - c[0]));
        // and it melts: later repeats are smeared more
        const Stereo w = wetOf(120.0, plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}, {kDelayMode, 3.0f}, {kDelayFeedback, 70.0f}}), 1.2, sawBlip);
        double c1, s1, c3, s3;
        energySpread(w.L, 0.1 + T - 0.08, 0.1 + T + 0.17, c1, s1); energySpread(w.L, 0.1 + 3 * T - 0.08, 0.1 + 3 * T + 0.17, c3, s3);
        check(s3 > 1.3 * s1, "Diffuse, Feedback 70 %%: echo 1 is smeared over +-%.1f ms, echo 3 over +-%.1f ms", 1000.0 * s1, 1000.0 * s3);
    }
    {   // Duck: the echoes dip while a note plays and come back after it
        const std::vector<Ev> note = {on(0.1, 45, 127), off(1.1, 45)};
        const Set d = plus(stereo, {{kWaveA, kSaw}, {kDelayTime, 5.0f}, {kDelayFeedback, 70.0f}});
        Stereo dry;
        const Stereo w0 = wetOf(120.0, d, 3.0, note, &dry);
        const Stereo w50 = wetOf(120.0, plus(d, {{kDelayDuck, 50.0f}}), 3.0, note), w100 = wetOf(120.0, plus(d, {{kDelayDuck, 100.0f}}), 3.0, note);
        const double in = maxAbs(dry.L, 0.3, 1.0);
        const double p0 = rms(w0.L, 0.6, 1.05), p50 = rms(w50.L, 0.6, 1.05), p100 = rms(w100.L, 0.6, 1.05);
        const double q0 = rms(w0.L, 2.2, 2.7), q50 = rms(w50.L, 2.2, 2.7), q100 = rms(w100.L, 2.2, 2.7);
        const double mid0 = rms(w0.L, 1.2, 1.3), mid100 = rms(w100.L, 1.2, 1.3);
        check(db(p100) < db(p0) - 20.0 && std::fabs(db(p50) - db(p0) + 6.0) < 1.5 && std::fabs(db(q100) - db(q0)) < 0.5 && std::fabs(db(q50) - db(q0)) < 0.5
              && mid100 < mid0 && db(mid100) > db(p100),
              "Delay Duck (input peak %.2f): under the note the echoes are %.1f dB (50 %%) and %.1f dB (100 %%) lower; 0.15 s after it %.1f dB lower; 1.1 s after it %.2f dB (back)",
              in, db(p0) - db(p50), db(p0) - db(p100), db(mid0) - db(mid100), db(q0) - db(q100));
    }
}
