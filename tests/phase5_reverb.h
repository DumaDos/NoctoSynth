// NoctoSynth engine checks, Phase 5 (FX), second part. Included by engine_check.cpp, inside its
// unnamed namespace, after phase5_checks.h.
//
//   fxReverb     decay times (0.3 .. 30 s, at every Size), Damp, Pre-delay, Size, Rev Mod, Rev Low Cut,
//                Shimmer (octaves, and it cannot run away), Freeze (holds, lets nothing in, releases),
//                true stereo
//   fxOut        Low Cut, High Cut, Width (0 % = mono, 200 %), Mono Bass
//   fxMatrix     the matrix's FX destinations; FX knobs of a stage that is off change nothing

// The time a tail takes to fall 60 dB, from the slope of its level between t0 and t1 (a straight-line
// fit through the level in dB of windows `win` long).
double t60Of(const std::vector<float>& x, double t0, double t1, double win)
{
    double sx = 0, sy = 0, sxx = 0, sxy = 0; int n = 0;
    for (double t = t0; t + win <= t1; t += 0.5 * win)
    {
        const double y = db(rms(x, t, t + win));
        sx += t; sy += y; sxx += t * t; sxy += t * y; ++n;
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx + 1e-30);       // dB per second
    return slope < 0.0 ? -60.0 / slope : 1e9;
}

void fxReverb()
{
    using namespace ncs;
    std::printf("\n== Reverb ==\n");
    // a burst of noise (with a sine under it), 0.1 .. 0.2 s; after 0.25 s only the tail is left
    const std::vector<Ev> burst = {on(0.1, 60, 127), off(0.2, 60)};
    const Set base = plus(kNoiseOnly, {{kReverbMix, 50.0f}, {kReverbMod, 0.0f}, {kReverbDamp, 0.0f}, {kVolume, -12.0f}});
    auto tail = [&](const Set& p, double len) { return run(plus(base, p), len, burst); };
    {   // Decay, measured on the lows (100 Hz .. 1 kHz)
        struct D { float knob; double len, t0, t1, win; };
        const D ds[] = {{0.3f, 0.7, 0.30, 0.55, 0.02}, {1.0f, 1.4, 0.35, 1.2, 0.05}, {2.5f, 2.6, 0.4, 2.4, 0.1}, {8.0f, 5.0, 0.5, 4.8, 0.2}, {29.0f, 9.0, 0.5, 8.8, 0.25}};
        std::string line; double worst = 0.0;
        for (const D& d : ds)
        {
            const Stereo o = tail({{kReverbDecay, d.knob}}, d.len);
            const double t = t60Of(bandpass(o.L, 100.0, 1000.0), d.t0, d.t1, d.win);
            worst = std::max(worst, std::fabs(t / d.knob - 1.0));
            char buf[64]; std::snprintf(buf, sizeof(buf), "%s%.1f s -> %.2f s", line.empty() ? "" : ", ", (double)d.knob, t);
            line += buf;
        }
        check(worst < 0.10, "Rev Decay (Damp 0, Mod 0), knob -> measured time to fall 60 dB: %s; largest error %.1f %%", line.c_str(), 100.0 * worst);
        double ts[3];
        const float sizes[3] = {0.0f, 50.0f, 100.0f};
        for (int i = 0; i < 3; ++i) ts[i] = t60Of(bandpass(tail({{kReverbDecay, 2.5f}, {kReverbSize, sizes[i]}}, 2.6).L, 100.0, 1000.0), 0.45, 2.4, 0.1);
        check(std::fabs(ts[0] / 2.5 - 1.0) < 0.10 && std::fabs(ts[1] / 2.5 - 1.0) < 0.10 && std::fabs(ts[2] / 2.5 - 1.0) < 0.10,
              "Rev Decay 2.5 s at Rev Size 0 / 50 / 100 %%: %.2f / %.2f / %.2f s (the Size does not change the time)", ts[0], ts[1], ts[2]);
        const double tm = t60Of(bandpass(tail({{kReverbDecay, 2.5f}, {kReverbMod, 100.0f}}, 2.6).L, 100.0, 1000.0), 0.45, 2.4, 0.1);
        check(std::fabs(tm / 2.5 - 1.0) < 0.12, "Rev Decay 2.5 s with Rev Mod 100 %%: %.2f s (the modulation does not eat the tail)", tm);
    }
    {   // Damp: the highs die sooner, the lows keep the Decay
        double lo[3], hi[3];
        const float damps[3] = {0.0f, 50.0f, 100.0f};
        for (int i = 0; i < 3; ++i)
        {
            const Stereo o = tail({{kReverbDecay, 4.0f}, {kReverbDamp, damps[i]}}, 3.2);
            lo[i] = t60Of(bandpass(o.L, 100.0, 400.0), 0.45, 3.0, 0.1);
            hi[i] = t60Of(bandpass(o.L, 5000.0, 9000.0), 0.3, i == 0 ? 3.0 : 0.3 + 0.35 * (i == 1 ? 2.0 : 1.0), i == 0 ? 0.1 : 0.03);
        }
        check(std::fabs(lo[0] / 4.0 - 1.0) < 0.1 && std::fabs(hi[0] / 4.0 - 1.0) < 0.15 && std::fabs(lo[1] / 4.0 - 1.0) < 0.15 && hi[1] < 0.5 * lo[1] && hi[2] < 0.6 * hi[1] && lo[2] > 2.5,
              "Rev Damp 0 / 50 / 100 %% at Decay 4 s: lows (100 .. 400 Hz) %.2f / %.2f / %.2f s, highs (5 .. 9 kHz) %.2f / %.2f / %.2f s",
              lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    }
    // from here on: a sine source, so the tail can be taken out exactly (with the reverb - without it)
    const Set sine = plus(kPat, {{kReverbMix, 50.0f}, {kReverbMod, 0.0f}, {kReverbDamp, 0.0f}});
    auto wetOf = [&](const Set& p, double len, const std::vector<Ev>& ev, const std::vector<Auto>& au = {}, Stereo* dryOut = nullptr)
    {
        const Stereo a = run(plus(sine, p), len, ev, au), b = run(plus(sine, plus(p, {{kReverbMix, 0.0f}})), len, ev, au);
        if (dryOut) *dryOut = b;
        return minus(a, b);
    };
    const std::vector<Ev> blip = {on(0.1, 71, 127), off(0.104, 71)};
    auto firstSound = [&](const std::vector<float>& x) { for (size_t i = 0; i < x.size(); ++i) if (std::fabs(x[i]) > 1e-9f) return (int)i; return -1; };
    {   // Size: the first reflection arrives after the shortest line's length
        std::string line; int worst = 0;
        for (float size : {0.0f, 50.0f, 100.0f})
        {
            Stereo dry;
            const Stereo w = wetOf({{kReverbSize, size}}, 0.4, blip, {}, &dry);
            const int got = firstSound(w.L) - firstSound(dry.L);
            const int want = (int)std::floor(1031.0 * (0.3 + 1.3 * size * 0.01) * gSr / 44100.0 + 0.5);
            worst = std::max(worst, std::abs(got - want));
            char buf[64]; std::snprintf(buf, sizeof(buf), "%s%.1f ms (%.1f)", line.empty() ? "" : ", ", 1000.0 * got / gSr, 1000.0 * want / gSr);
            line += buf;
        }
        check(worst <= 1, "Rev Size 0 / 50 / 100 %%: the first reflection comes after %s (expected in brackets)", line.c_str());
    }
    {   // Pre-delay: the same tail, later
        const Stereo w0 = wetOf({}, 1.2, blip);
        std::string line; double worst = 0.0;
        for (float ms : {50.0f, 200.0f, 500.0f})
        {
            const Stereo w = wetOf({{kReverbPredelay, ms}}, 1.2, blip);
            const int shift = (int)std::lround(ms * 0.001 * gSr);
            double d = 0.0;
            for (size_t i = 0; i + (size_t)shift < w.L.size(); ++i) d = std::max(d, (double)std::fabs(w.L[i + (size_t)shift] - w0.L[i]));
            worst = std::max(worst, d / maxAbs(w0.L));
            char buf[64]; std::snprintf(buf, sizeof(buf), "%s%.0f ms: %.1e", line.empty() ? "" : ", ", (double)ms, d / maxAbs(w0.L));
            line += buf;
        }
        check(worst < 1e-4, "Pre-delay: the tail is the same tail, exactly that much later (difference as a share of its peak: %s)", line.c_str());
    }
    {   // Rev Mod: a held sine's tail stands still without it, moves with it
        const std::vector<Ev> note = {on(0.1, 69, 127), off(6.9, 69)};
        double move[2];
        for (int i = 0; i < 2; ++i)
        {
            const Stereo w = wetOf({{kReverbDecay, 2.0f}, {kReverbMod, i ? 100.0f : 0.0f}}, 7.0, note);
            const std::vector<double> v = levelTrace(w.L, 440.0, 3.5, 6.8, 0.1, 0.05);
            move[i] = (vmax(v) - vmin(v)) / vmean(v);
        }
        check(move[0] < 0.02 && move[1] > 0.2, "Rev Mod 0 / 100 %%: the level of a held sine's tail moves by %.2f / %.0f %%", 100.0 * move[0], 100.0 * move[1]);
    }
    {   // Rev Low Cut
        const std::vector<Ev> note = {on(0.1, 33, 127), off(1.5, 33)};
        const Stereo a = wetOf({{kWaveA, kSaw}}, 1.6, note), b = wetOf({{kWaveA, kSaw}, {kReverbLowCut, 1000.0f}}, 1.6, note);
        const double la = bandRms(a.L, 40.0, 120.0, 0.8, 1.4), lb = bandRms(b.L, 40.0, 120.0, 0.8, 1.4);
        const double ha = bandRms(a.L, 4000.0, 8000.0, 0.8, 1.4), hb = bandRms(b.L, 4000.0, 8000.0, 0.8, 1.4);
        check(db(lb) < db(la) - 15.0 && std::fabs(db(hb) - db(ha)) < 1.5, "Rev Low Cut 1 kHz: the tail's lows (40 .. 120 Hz) fall by %.1f dB, its highs (4 .. 8 kHz) by %.1f dB", db(la) - db(lb), db(ha) - db(hb));
    }
    {   // Shimmer: octaves above a sine
        const std::vector<Ev> note = {on(0.1, 57, 127), off(2.1, 57)};
        const Set p = {{kReverbMix, 100.0f}, {kReverbDecay, 6.0f}, {kReverbMod, 30.0f}, {kAmpA, 30.0f}, {kAmpR, 150.0f}};   // soft edges: no click in the tail
        const Stereo w0 = wetOf(p, 5.0, note), w1 = wetOf(plus(p, {{kReverbShimmer, 100.0f}}), 5.0, note), w2 = wetOf(plus(p, {{kReverbShimmer, 40.0f}}), 5.0, note);
        double at1 = 0, at2 = 0;
        const double f = tone(w1.L, 220.0, 2.5, 4.5), o1 = lineNear(w1.L, 440.0, 25.0, 2.5, 4.5, &at1), o2 = lineNear(w1.L, 880.0, 40.0, 2.5, 4.5, &at2);
        const double n1 = lineNear(w0.L, 440.0, 25.0, 2.5, 4.5), m1 = lineNear(w2.L, 440.0, 25.0, 2.5, 4.5);
        check(db(o1) > db(f) - 30.0 && db(o2) > db(f) - 50.0 && db(n1) < db(f) - 60.0 && m1 < o1 && db(m1) > db(f) - 45.0,
              "Rev Shimmer 100 %% on a 220 Hz sine: the tail holds 220 Hz at %.1f dB, an octave up (%.0f Hz) at %.1f dB, two octaves up (%.0f Hz) at %.1f dB; at 40 %% the octave is at %.1f dB; without Shimmer %.0f dB",
              db(f), at1, db(o1), at2, db(o2), db(m1), db(n1));
    }
    {   // Shimmer cannot run away: the worst case held for 12 s, then let go
        std::vector<Ev> ev;
        for (int k : {36, 48, 55, 60, 64}) { ev.push_back(on(0.1, k, 127)); ev.push_back(off(12.0, k)); }
        const Set p = {{kWaveA, kSaw}, {kReverbMix, 100.0f}, {kReverbDecay, 29.0f}, {kReverbDamp, 0.0f}, {kReverbMod, 30.0f}, {kVolume, -24.0f}};
        const Stereo a = run(plus(p, {{kReverbShimmer, 100.0f}}), 20.0, ev), b = run(p, 20.0, ev);
        const double s1 = rms(a.L, 10.0, 12.0), s0 = rms(b.L, 10.0, 12.0), e1 = rms(a.L, 19.0, 20.0), g1 = rms(a.L, 13.0, 14.0);
        check(!a.bad && db(s1) < db(s0) + 9.0 && e1 < 0.7 * g1,
              "Rev Shimmer 100 %%, Decay 29 s, Damp 0, a 5-note saw chord held 12 s: level with Shimmer %.1f dBFS, without %.1f dBFS; 1 s after the chord %.1f dBFS, 7 s after it %.1f dBFS (it dies away)",
              db(s1), db(s0), db(g1), db(e1));
    }
    {   // Freeze: holds, lets nothing in, releases at the Decay set
        std::vector<Ev> ev;
        for (int k : {45, 52, 57}) { ev.push_back(on(0.1, k, 127)); ev.push_back(off(0.9, k)); }
        ev.push_back(on(4.0, 90, 127)); ev.push_back(off(5.0, 90));                         // a new note while frozen
        const std::vector<Auto> au = {{at3(1.0), kReverbDecay, 31.5f}, {at3(31.0), kReverbDecay, 2.0f}};
        const Set p = {{kReverbDecay, 4.0f}, {kReverbMod, 30.0f}, {kReverbDamp, 50.0f}, {kReverbShimmer, 30.0f}};
        const Stereo w = wetOf(p, 34.0, ev, au);
        // both sides together, over 4 s each (a frozen tail is a handful of tones that beat slowly)
        auto lvl = [&](const Stereo& o, double t0, double t1) { const double l = rms(o.L, t0, t1), r = rms(o.R, t0, t1); return std::sqrt(0.5 * (l * l + r * r)); };
        const double a = lvl(w, 2.0, 6.0), b = lvl(w, 14.0, 18.0), c = lvl(w, 26.0, 30.0), in = tone(w.L, hzOf(90), 6.0, 8.0), ref = tone(w.L, 110.0, 6.0, 8.0);
        const double t = t60Of(w.L, 31.3, 32.8, 0.1);
        const Stereo n = wetOf(p, 12.0, ev, {});                                           // the same without Freeze
        check(std::fabs(db(b) - db(a)) < 0.3 && std::fabs(db(c) - db(a)) < 0.3 && db(in) < db(ref) - 50.0 && std::fabs(t / 2.0 - 1.0) < 0.15 && db(lvl(n, 8.0, 9.0)) < db(a) - 40.0,
              "Freeze (Rev Decay at its top, 1 .. 31 s): the tail is at %.2f dBFS after 1 .. 5 s, %.2f dBFS after 13 .. 17 s, %.2f dBFS after 25 .. 29 s (without Freeze it is at %.0f dBFS after 7 s); a note played meanwhile is %.0f dB below it in the tail; released, it falls 60 dB in %.2f s (Decay 2 s)",
              db(a), db(b), db(c), db(lvl(n, 8.0, 9.0)), db(ref) - db(in), t);
        check(kinkOf(w, 0.95, 1.2) < 2.0 * kinkOf(w, 0.7, 0.95) + 1e-4 && kinkOf(w, 30.95, 31.2) < 2.0 * kinkOf(w, 30.7, 30.95) + 1e-4,
              "Freeze on and off: the tail's largest kink %.5f / %.5f (just before: %.5f / %.5f)", kinkOf(w, 0.95, 1.2), kinkOf(w, 30.95, 31.2), kinkOf(w, 0.7, 0.95), kinkOf(w, 30.7, 30.95));
    }
    {   // True stereo: the reverb alone, a click on one side only
        for (int side = 0; side < 2; ++side)
        {
            ncs::Reverb rv;
            rv.prepare((float)gSr);
            ncs::Reverb::Settings s;
            s.mix = 1.0f; s.decay = 2.0f; s.mod = 0.0f; s.damp = 0.3f;
            const int n = (int)(1.5 * gSr);
            Stereo o; o.L.assign((size_t)n, 0.0f); o.R.assign((size_t)n, 0.0f);
            (side ? o.R : o.L)[100] = 1.0f;
            for (int pos = 0; pos < n; pos += 128) rv.process(o.L.data() + pos, o.R.data() + pos, std::min(128, n - pos), s);
            (side ? o.R : o.L)[100] = 0.0f;                  // take the dry click out again
            const std::vector<float>& here = side ? o.R : o.L, &there = side ? o.L : o.R;
            const double e0 = rms(here, 0.0, 0.04), f0 = rms(there, 0.0, 0.04), e1 = rms(here, 0.5, 1.4), f1 = rms(there, 0.5, 1.4);
            check(db(f0) < db(e0) - 40.0 && std::fabs(db(e1) - db(f1)) < 2.0 && std::fabs(correlation(o, 0.5, 1.4)) < 0.3,
                  "true stereo: a click on the %s starts on the %s (first 40 ms: %.1f dB there, %.0f dB on the other side), then fills both (%.1f / %.1f dB, correlation %.2f)",
                  side ? "right" : "left", side ? "right" : "left", db(e0), db(f0), db(e1), db(f1), correlation(o, 0.5, 1.4));
        }
    }
}

// --- Low Cut, High Cut, Width, Mono Bass ----------------------------------------------------------
void fxOut()
{
    using namespace ncs;
    std::printf("\n== Low Cut, High Cut, Width, Mono Bass ==\n");
    const Set sine = {{kWaveA, kSine}, {kAmpVel, 0.0f}};
    const double pi = 3.141592653589793;
    {   // the two filters against the 12 dB/octave curve they should follow
        std::string line; double worst = 0.0;
        auto level = [&](const Set& p, int key) { return tone(held(plus(sine, p), 1.0, key).L, hzOf(key), 0.4, 0.9); };
        for (int key : {31, 43, 55, 91})                  // 49, 98, 196, 1568 Hz against a Low Cut at 200 Hz
        {
            const double got = db(level({{kLowCut, 200.0f}}, key)) - db(level({}, key));
            const double r = std::tan(pi * hzOf(key) / gSr) / std::tan(pi * 200.0 / gSr), want = db(r * r / std::sqrt(1.0 + r * r * r * r));
            worst = std::max(worst, std::fabs(got - want));
            char buf[64]; std::snprintf(buf, sizeof(buf), "%s%.0f Hz %+.1f dB (%+.1f)", line.empty() ? "" : ", ", hzOf(key), got, want);
            line += buf;
        }
        check(worst < 0.3, "Low Cut 200 Hz: %s (12 dB/octave curve in brackets)", line.c_str());
        line.clear(); worst = 0.0;
        for (int key : {55, 95, 107, 119})                // 196, 1976, 3951, 7902 Hz against a High Cut at 2 kHz
        {
            const double got = db(level({{kHighCut, 2000.0f}}, key)) - db(level({}, key));
            const double r = std::tan(pi * hzOf(key) / gSr) / std::tan(pi * 2000.0 / gSr), want = db(1.0 / std::sqrt(1.0 + r * r * r * r));
            worst = std::max(worst, std::fabs(got - want));
            char buf[64]; std::snprintf(buf, sizeof(buf), "%s%.0f Hz %+.1f dB (%+.1f)", line.empty() ? "" : ", ", hzOf(key), got, want);
            line += buf;
        }
        check(worst < 0.3, "High Cut 2 kHz: %s", line.c_str());
        const Stereo a = held(plus(sine, {{kLowCut, 20.0f}, {kHighCut, 20000.0f}}), 1.0, 48), b = held(sine, 1.0, 48);
        check(maxDiff(a, b) == 0.0, "Low Cut at 20 Hz and High Cut at 20 kHz are out of the path (difference %.2g)", maxDiff(a, b));
    }
    // a stereo sound: a saw through the Chorus
    const Set wide = {{kWaveA, kSaw}, {kAmpVel, 0.0f}, {kEnsMix, 50.0f}};
    {
        const Stereo w100 = held(wide, 2.0, 45), w0 = held(plus(wide, {{kWidth, 0.0f}}), 2.0, 45), w200 = held(plus(wide, {{kWidth, 200.0f}}), 2.0, 45);
        const std::vector<float> m100 = midOf(w100), m0 = midOf(w0), m200 = midOf(w200), s100 = sideOf(w100), s0 = sideOf(w0), s200 = sideOf(w200);
        double dm = 0.0, d2 = 0.0;
        for (size_t i = 0; i < m100.size(); ++i)
        {
            dm = std::max(dm, (double)std::max(std::fabs(m0[i] - m100[i]), std::fabs(m200[i] - m100[i])));
            d2 = std::max(d2, (double)std::fabs(s200[i] - 2.0f * s100[i]));
        }
        check(maxAbs(s0) < 1e-7 && dm < 1e-5 && d2 < 1e-5 && maxAbs(s100) > 0.01,
              "Width: 0 %% is mono (left - right at most %.2g; at 100 %% it is %.2f), 200 %% is exactly twice the side signal (error %.2g), the middle never changes (error %.2g)",
              2.0 * maxAbs(s0), 2.0 * maxAbs(s100), d2, dm);
    }
    {   // Mono Bass
        const Stereo a = held(wide, 3.0, 33), b = held(plus(wide, {{kMonoBass, 300.0f}}), 3.0, 33);       // A1, 55 Hz
        const std::vector<float> sa = sideOf(a), sb = sideOf(b), ma = midOf(a), mb = midOf(b);
        const double lowA = bandRms(sa, 40.0, 75.0, 0.5, 2.9), lowB = bandRms(sb, 40.0, 75.0, 0.5, 2.9);
        const double hiA = bandRms(sa, 2000.0, 6000.0, 0.5, 2.9), hiB = bandRms(sb, 2000.0, 6000.0, 0.5, 2.9);
        double dm = 0.0;
        for (size_t i = 0; i < ma.size(); ++i) dm = std::max(dm, (double)std::fabs(ma[i] - mb[i]));
        const double r = std::tan(pi * 55.0 / gSr) / std::tan(pi * 300.0 / gSr), want = db(r * r / std::sqrt(1.0 + r * r * r * r));
        check(std::fabs(db(lowB) - db(lowA) - want) < 3.0 && std::fabs(db(hiB) - db(hiA)) < 0.5 && dm < 1e-5,
              "Mono Bass 300 Hz: the side signal at 55 Hz falls by %.1f dB (%.1f expected), at 2 .. 6 kHz by %.2f dB; the middle is untouched (error %.2g)",
              db(lowA) - db(lowB), -want, db(hiA) - db(hiB), dm);
        const Stereo c = held(plus(wide, {{kMonoBass, 35.0f}}), 3.0, 33);
        check(maxDiff(a, c) == 0.0, "Mono Bass at its lowest position (below 40 Hz) is off (difference %.2g)", maxDiff(a, c));
    }
}

// --- the matrix's FX destinations, and stages that are off ------------------------------------------
void fxMatrix()
{
    using namespace ncs;
    std::printf("\n== Matrix: the FX destinations (wheel down / wheel up) ==\n");
    const Set sine = {{kWaveA, kSine}, {kAmpVel, 0.0f}, {kAmpS, 100.0f}, {kAmpA, 1.0f}, {kAmpR, 5.0f}};
    auto mw = [](int dst, float amt) { return slot(1, kMsMW, dst, amt); };
    auto both = [&](const Set& p, double len, double noteLen, int key, Stereo& down, Stereo& up)
    {
        const std::vector<Ev> ev = {on(0.3, key, 127), off(0.3 + noteLen, key)};
        std::vector<Ev> evUp = ev; evUp.push_back(cc(0.0, 1, 127));
        gBpm = 120.0;
        down = run(plus(sine, p), len, ev); up = run(plus(sine, p), len, evUp);
        gBpm = 0.0;
    };
    Stereo d, u;
    {
        both(mw(kMdDrive, 100.0f), 1.5, 1.0, 45, d, u);
        const double h0 = tone(d.L, 330.0, 0.6, 1.2), h1 = tone(u.L, 330.0, 0.6, 1.2), f = tone(d.L, 110.0, 0.6, 1.2);
        check(db(h0) < db(f) - 70.0 && db(h1) > db(f) - 30.0, "Drive: the 3rd harmonic of a sine %.0f -> %.1f dB (against the sine itself)", db(h0) - db(f), db(h1) - db(f));
    }
    {
        both(mw(kMdLofi, 100.0f), 1.5, 1.0, 69, d, u);
        auto dirt = [&](const Stereo& o) { const double r = rms(o.L, 0.6, 1.2), t = tone(o.L, 440.0, 0.6, 1.2) / std::sqrt(2.0); return std::sqrt(std::max(0.0, r * r - t * t)) / r; };
        check(dirt(d) < 0.01 && dirt(u) > 0.05, "Lofi: what is not the 440 Hz sine makes up %.2f -> %.1f %% of the sound", 100.0 * dirt(d), 100.0 * dirt(u));
    }
    {
        both(mw(kMdEnsMix, 100.0f), 2.5, 2.0, 57, d, u);
        check(correlation(d, 0.6, 2.2) > 0.9999 && correlation(u, 0.6, 2.2) < 0.999, "Ens Mix: left / right correlation %.4f -> %.4f", correlation(d, 0.6, 2.2), correlation(u, 0.6, 2.2));
    }
    {
        both(plus(mw(kMdDelayMix, 100.0f), {{kDelayTime, 5.0f}}), 1.2, 0.05, 69, d, u);
        check(db(rms(d.L, 0.58, 0.68)) < -100.0 && db(rms(u.L, 0.58, 0.68)) > -40.0, "Delay Mix: the echo after a short note %.0f -> %.1f dBFS", db(rms(d.L, 0.58, 0.68)), db(rms(u.L, 0.58, 0.68)));
        both(plus(mw(kMdDelayFb, 100.0f), {{kDelayTime, 5.0f}, {kDelayMix, 100.0f}, {kDelayFeedback, 0.0f}, {kDelayMode, 1.0f}}), 1.2, 0.05, 69, d, u);
        check(db(rms(d.L, 0.83, 0.93)) < -100.0 && db(rms(u.L, 0.83, 0.93)) > -40.0, "Delay Fdbk: the second echo %.0f -> %.1f dBFS", db(rms(d.L, 0.83, 0.93)), db(rms(u.L, 0.83, 0.93)));
    }
    {
        both(mw(kMdRevMix, 100.0f), 1.5, 0.3, 69, d, u);
        check(db(rms(d.L, 0.8, 1.2)) < -100.0 && db(rms(u.L, 0.8, 1.2)) > -50.0, "Rev Mix: the tail after a note %.0f -> %.1f dBFS", db(rms(d.L, 0.8, 1.2)), db(rms(u.L, 0.8, 1.2)));
        both(plus(mw(kMdRevDecay, 100.0f), {{kReverbMix, 50.0f}, {kReverbDecay, 1.0f}}), 3.0, 0.3, 69, d, u);
        check(db(rms(u.L, 2.4, 2.9)) > db(rms(d.L, 2.4, 2.9)) + 40.0, "Rev Decay: the tail 2 s after a note %.0f -> %.1f dBFS", db(rms(d.L, 2.4, 2.9)), db(rms(u.L, 2.4, 2.9)));
    }
    {   // knobs of stages that are off change nothing
        const Stereo a = held({{kWaveA, kSaw}}, 1.5, 48);
        const Stereo b = held({{kWaveA, kSaw}, {kDriveType, 3.0f}, {kDriveTone, 60.0f}, {kEnsMode, 2.0f}, {kEnsRate, 3.0f}, {kEnsDepth, 100.0f},
                               {kDelayMode, 3.0f}, {kDelayMod, 100.0f}, {kDelaySpread, 100.0f}, {kDelayDuck, 100.0f}, {kDelayTone, -50.0f}, {kDelayFeedback, 90.0f},
                               {kReverbDecay, 31.5f}, {kReverbPredelay, 300.0f}, {kReverbShimmer, 100.0f}, {kReverbMod, 100.0f}, {kReverbLowCut, 500.0f}, {kReverbSize, 100.0f}}, 1.5, 48);
        check(maxDiff(a, b) == 0.0, "with Drive, Ens Mix, Delay Mix and Rev Mix at 0, every other FX knob changes nothing (difference %.2g)", maxDiff(a, b));
    }
}
