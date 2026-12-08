// NoctoSynth engine checks, Phase 2 (voice additions). Included by engine_check.cpp, inside its
// unnamed namespace, after the helpers there.
//
//   8.  the noise layer: level, Noise Tone, Noise Focus with Key Track, the voice's filter, stereo
//       with Spread, the six Noise Env modes (Amp, Env 2, Clap, Rain, Dust, LFO 2), no clicks
//   9.  Swirl: the partial classes turn at Swirl Rate, the fundamental stays in the middle, no clicks
//   10. Bloom: the partials arrive octave by octave, 8 octaves in 4 s at +100; reversed below 0
//   11. the 4 macros: each of the 8 routes moves its target; macros as matrix Source and Via
//   12. the matrix: every Phase 2 destination moves what it names
//   13. the LFO shapes Chaos (bounded, smooth, never repeating) and Turing (a 16-step loop; Mutate)
//   14. CPU of a worst case on this computer (orientation only)

typedef std::vector<std::pair<int, float>> Set;

// A plugin with every sound parameter at its default (no program's routes), Volume at 0 dB.
NoctoSynth* blank(const Set& p = {})
{
    NoctoSynth* s = new NoctoSynth();
    for (int i = 0; i < ncs::kNumProgramParams; ++i) s->set(i, s->param(i).def);
    s->set(ncs::kVolume, 0.0f);
    for (const auto& kv : p) s->set(kv.first, kv.second);
    s->prepare((double)gSr, 512);
    return s;
}
Stereo run(const Set& p, double len, std::vector<Ev> ev, std::vector<Auto> au = {}, int block = 0)
{
    NoctoSynth* s = blank(p);
    Stereo o = render(*s, len, ev, au, block);
    delete s;
    return o;
}
Set plus(Set a, const Set& b) { a.insert(a.end(), b.begin(), b.end()); return a; }
Set slot(int n, int src, int dst, float amt, int via = 0)
{
    const int p = ncs::kM1Src + 4 * (n - 1);
    return {{p, (float)src}, {p + 1, (float)dst}, {p + 2, amt}, {p + 3, (float)via}};
}
Set route(int macro, int r, int dst, float amt)          // r: 0 = Dest A, 1 = Dest B
{
    const int p = ncs::kMc1DstA + 4 * (macro - 1) + 2 * r;
    return {{p, (float)dst}, {p + 1, amt}};
}
Ev cc(double t, int num, int val) { return {(int)(t * gSr), mpc::MidiEvent::cc(0, num, val)}; }

// Two RBJ band-passes in a row, f1..f2.
std::vector<float> bandpass(const std::vector<float>& x, double f1, double f2)
{
    const double fc = std::sqrt(f1 * f2), q = fc / (f2 - f1), w0 = 2.0 * 3.141592653589793 * fc / gSr;
    const double alpha = std::sin(w0) / (2.0 * q), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, a1 = -2.0 * std::cos(w0) / a0, a2 = (1.0 - alpha) / a0;
    std::vector<float> y(x.begin(), x.end());
    for (int pass = 0; pass < 2; ++pass)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (float& v : y)
        {
            const double in = v, out = b0 * in - b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = in; y2 = y1; y1 = out;
            v = (float)out;
        }
    }
    return y;
}
double bandRms(const std::vector<float>& x, double f1, double f2, double t0, double t1) { return rms(bandpass(x, f1, f2), t0, t1); }
// "How bright": rms of the sample-to-sample difference over the rms.
double brightness(const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr) + 1, b = std::min(x.size(), (size_t)(t1 * gSr));
    double d = 0.0, s = 0.0;
    for (size_t i = a; i < b; ++i) { d += ((double)x[i] - x[i - 1]) * ((double)x[i] - x[i - 1]); s += (double)x[i] * x[i]; }
    return std::sqrt(d / (s + 1e-30));
}
double correlation(const Stereo& o, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(o.L.size(), (size_t)(t1 * gSr));
    double lr = 0, ll = 0, rr = 0;
    for (size_t i = a; i < b; ++i) { lr += (double)o.L[i] * o.R[i]; ll += (double)o.L[i] * o.L[i]; rr += (double)o.R[i] * o.R[i]; }
    return lr / std::sqrt(ll * rr + 1e-30);
}
double maxDiff(const Stereo& a, const Stereo& b)
{
    double d = 0.0;
    for (size_t i = 0; i < a.L.size() && i < b.L.size(); ++i)
        d = std::max(d, (double)std::max(std::fabs(a.L[i] - b.L[i]), std::fabs(a.R[i] - b.R[i])));
    return d;
}
// Bursts in a signal: |x| smoothed over about 2 ms, counted each time it rises through 25 % of its peak.
int countBursts(const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)(t1 * gSr));
    const double k = 1.0 - std::exp(-1.0 / (0.002 * gSr));
    std::vector<double> e(b - a);
    double s = 0.0, top = 0.0;
    for (size_t i = a; i < b; ++i) { s += (std::fabs((double)x[i]) - s) * k; e[i - a] = s; top = std::max(top, s); }
    int n = 0;
    bool up = false;
    for (double v : e)
    {
        if (!up && v > 0.25 * top) { up = true; ++n; }
        else if (up && v < 0.12 * top) up = false;
    }
    return n;
}

// The noise alone: a sine at key 0 (8 Hz, culled to almost nothing), so what sounds is the noise layer.
const Set kNoiseOnly = {{ncs::kWaveA, 6.0f}, {ncs::kNoise, 100.0f}, {ncs::kAmpS, 100.0f}, {ncs::kAmpR, 20.0f}};
Stereo noiseRun(const Set& more, double len = 2.0, int key = 0, std::vector<Ev> extra = {}, std::vector<Auto> au = {})
{
    std::vector<Ev> ev = {on(0.1, key, 127), off(len - 0.4, key)};
    ev.insert(ev.end(), extra.begin(), extra.end());
    return run(plus(kNoiseOnly, more), len, ev, au);
}

// --- 8 ------------------------------------------------------------------------------------------
void noiseLayer()
{
    std::printf("\n== Noise layer ==\n");
    {   // level: 100 % is the waves' loudness (rms 0.3 x 0.5 headroom = -16.5 dBFS); the knob is squared
        const Stereo full = noiseRun({}), half = noiseRun({{ncs::kNoise, 50.0f}}), none = noiseRun({{ncs::kNoise, 0.0f}});
        const double f = rms(full.L, 0.4, 1.5), h = rms(half.L, 0.4, 1.5), z = bandRms(none.L, 100.0, 15000.0, 0.4, 1.5);
        check(full.bad == 0 && std::fabs(db(f) + 16.5) < 1.5 && std::fabs(db(h) - db(f) + 12.0) < 1.0 && db(z) < -90.0,
              "Noise 100%% = %.1f dBFS (wanted -16.5), 50%% = %.1f dB below it (wanted 12), 0%% = %.0f dBFS", db(f), db(f) - db(h), db(z));
        check(db(rms(full.L, 1.9, 2.0)) < -90.0, "the noise follows the amp envelope: %.0f dBFS 0.3 s after note off", db(rms(full.L, 1.9, 2.0)));
    }
    {   // Noise Tone: dark .. bright, same loudness
        const Stereo d = noiseRun({{ncs::kNoiseTone, -100.0f}}), m = noiseRun({}), b = noiseRun({{ncs::kNoiseTone, 100.0f}});
        const double bd = brightness(d.L, 0.4, 1.5), bm = brightness(m.L, 0.4, 1.5), bb = brightness(b.L, 0.4, 1.5);
        const double ld = db(rms(d.L, 0.4, 1.5)), lm = db(rms(m.L, 0.4, 1.5)), lb = db(rms(b.L, 0.4, 1.5));
        check(bd < 0.3 * bm && bb > 2.0 * bm && std::fabs(ld - lm) < 2.5 && std::fabs(lb - lm) < 2.5,
              "Noise Tone -100 / 0 / +100: brightness %.3f / %.3f / %.3f, level %.1f / %.1f / %.1f dBFS", bd, bm, bb, ld, lm, lb);
    }
    {   // Noise Focus: one band of the bank (about half an octave) at 1 kHz (Tone 0); Tone and Key Track move it
        const Stereo wide = noiseRun({}), foc = noiseRun({{ncs::kNoiseFocus, 100.0f}});
        const double inW = db(bandRms(wide.L, 700.0, 1400.0, 0.4, 1.5)) - db(rms(wide.L, 0.4, 1.5));
        const double inF = db(bandRms(foc.L, 700.0, 1400.0, 0.4, 1.5)) - db(rms(foc.L, 0.4, 1.5));
        const double third = db(bandRms(foc.L, 890.0, 1120.0, 0.4, 1.5)) - db(rms(foc.L, 0.4, 1.5));
        check(inF > -2.5 && inW < -6.0 && third > -6.5 && std::fabs(db(rms(foc.L, 0.4, 1.5)) - db(rms(wide.L, 0.4, 1.5))) < 2.0,
              "Noise Focus 100%%: the octave round 1 kHz holds %.1f dB of the noise (%.1f dB without Focus), its middle third %.1f dB",
              inF, inW, third);
        const Stereo up = noiseRun({{ncs::kNoiseFocus, 100.0f}, {ncs::kNoiseTone, 50.0f}});
        const double atUp = db(bandRms(up.L, 3150.0, 6300.0, 0.4, 1.5)) - db(rms(up.L, 0.4, 1.5));
        // Key Track 100 %: the band follows the key (C4 = 1 kHz, so C5 = 2 kHz and C3 = 500 Hz). The sine
        // sounds now, so compare the band against its octave neighbours instead of the total.
        const Set kt = {{ncs::kNoiseFocus, 100.0f}, {ncs::kKeyTrack, 100.0f}, {ncs::kAmpVel, 0.0f}};
        const Stereo hi = noiseRun(kt, 2.0, 72), lo = noiseRun(kt, 2.0, 48);
        const double hiIn = db(bandRms(hi.L, 1700.0, 2350.0, 0.4, 1.5)) - db(bandRms(hi.L, 850.0, 1175.0, 0.4, 1.5));
        const double loIn = db(bandRms(lo.L, 425.0, 590.0, 0.4, 1.5)) - db(bandRms(lo.L, 850.0, 1175.0, 0.4, 1.5));
        check(atUp > -2.5 && hiIn > 12.0 && loIn > 12.0,
              "the Focus band moves: Tone +50 puts %.1f dB of it in 3-6 kHz; Key Track 100%%: C5 has %.0f dB more at 2 kHz than at 1 kHz, C3 %.0f dB more at 500 Hz",
              atUp, hiIn, loIn);
    }
    {   // the voice's filter shapes the noise too
        const Stereo open = noiseRun({}), lp = noiseRun({{ncs::kFilterMode, (float)ncs::kFiltLP}, {ncs::kCutoff, 400.0f}});
        const Stereo hp = noiseRun({{ncs::kFilterMode, (float)ncs::kFiltHP}, {ncs::kCutoff, 4000.0f}});
        const double o = db(bandRms(open.L, 4000.0, 8000.0, 0.4, 1.5)), l = db(bandRms(lp.L, 4000.0, 8000.0, 0.4, 1.5));
        const double ol = db(bandRms(open.L, 100.0, 200.0, 0.4, 1.5)), h = db(bandRms(hp.L, 100.0, 200.0, 0.4, 1.5));
        check(l < o - 40.0 && h < ol - 40.0, "the filter applies to the noise: LP 400 Hz takes %.0f dB off 4-8 kHz, HP 4 kHz takes %.0f dB off 100-200 Hz", o - l, ol - h);
    }
    {   // stereo: one noise in the middle at Spread 0, two unrelated ones at Spread 100, same loudness
        const Stereo c = noiseRun({}), w = noiseRun({{ncs::kSpread, 100.0f}}), m = noiseRun({{ncs::kSpread, 50.0f}});
        double d = 0.0;
        for (size_t i = 0; i < c.L.size(); ++i) d = std::max(d, (double)std::fabs(c.L[i] - c.R[i]));
        const double cw = correlation(w, 0.4, 1.5), cm = correlation(m, 0.4, 1.5);
        check(d == 0.0 && std::fabs(cw) < 0.1 && cm > 0.45 && cm < 0.75 && std::fabs(db(rms(w.L, 0.4, 1.5)) - db(rms(c.L, 0.4, 1.5))) < 1.0 &&
              std::fabs(db(rms(w.R, 0.4, 1.5)) - db(rms(w.L, 0.4, 1.5))) < 1.0,
              "Spread widens the noise: left/right correlation 1 at Spread 0 (difference %.2g), %.2f at 50%%, %.2f at 100%%; level %.1f -> %.1f dBFS",
              d, cm, cw, db(rms(c.L, 0.4, 1.5)), db(rms(w.L, 0.4, 1.5)));
    }
    {   // Noise Env = Env 2: the noise has its own envelope and outlives the amp envelope
        NoctoSynth* s = blank(plus(kNoiseOnly, {{ncs::kWaveA, 0.0f}, {ncs::kNoiseEnv, (float)ncs::kNeEnv2}, {ncs::kAmpD, 30.0f}, {ncs::kAmpS, 0.0f},
                                                {ncs::kEnv2A, 1.0f}, {ncs::kEnv2S, 100.0f}, {ncs::kEnv2R, 400.0f}}));
        Stereo o = render(*s, 4.0, {on(0.1, 60, 127), off(1.0, 60)});
        const Stereo sawOnly = run(plus(kNoiseOnly, {{ncs::kWaveA, 0.0f}, {ncs::kNoise, 0.0f}, {ncs::kAmpD, 30.0f}, {ncs::kAmpS, 0.0f}}), 1.2, {on(0.1, 60, 127), off(1.0, 60)});
        const double tonal = rms(sawOnly.L, 0.6, 0.9), held = bandRms(o.L, 2000.0, 12000.0, 0.6, 0.9);
        const double rel = bandRms(o.L, 2000.0, 12000.0, 1.05, 1.15), end = rms(o.L, 3.5, 4.0);
        const float voices = s->get(ncs::kDVoices);
        check(db(tonal) < -80.0 && db(held) > -30.0 && db(rel) > -45.0 && db(rel) < db(held) - 1.0 && db(end) < -100.0 && voices == 0.0f,
              "Noise Env = Env 2: with the saw gone (%.0f dBFS) the noise holds at %.1f dBFS, fades after note off (%.1f dBFS at 0.1 s), then the voice ends (%.0f dBFS, %g voices)",
              db(tonal), db(held), db(rel), db(end), (double)voices);
        delete s;
    }
    {   // Clap: three bursts 10 ms apart, then Env 2's decay
        const Stereo o = noiseRun({{ncs::kNoiseEnv, (float)ncs::kNeClap}, {ncs::kNoiseTone, 60.0f}, {ncs::kEnv2A, 1.0f}, {ncs::kEnv2D, 300.0f}, {ncs::kEnv2S, 0.0f}});
        const std::vector<float> hp = bandpass(o.L, 3000.0, 16000.0);
        double pk[4], gap[3];
        for (int i = 0; i < 4; ++i) pk[i] = rms(hp, 0.1 + i * 0.01 + 0.0010, 0.1 + i * 0.01 + 0.0035);
        for (int i = 0; i < 3; ++i) gap[i] = rms(hp, 0.1 + i * 0.01 + 0.0080, 0.1 + i * 0.01 + 0.0100);
        const double tail = rms(hp, 0.2, 0.25), late = rms(hp, 1.0, 1.2);
        bool ok = true;
        for (int i = 0; i < 3; ++i) ok = ok && pk[i] > 2.0 * gap[i] && pk[i + 1] > 2.0 * gap[i];
        check(ok && tail < 0.6 * pk[3] && tail > 0.05 * pk[3] && db(late) < -80.0,
              "Clap: bursts %.1f / %.1f / %.1f dBFS with gaps %.1f / %.1f / %.1f, then the tail %.1f dBFS at 30 ms falling to %.1f at 100 ms",
              db(pk[0]), db(pk[1]), db(pk[2]), db(gap[0]), db(gap[1]), db(gap[2]), db(pk[3]), db(tail));
    }
    {   // Rain and Dust: droplets at random times
        const Stereo rain = noiseRun({{ncs::kNoiseEnv, (float)ncs::kNeRain}}, 11.0), dust = noiseRun({{ncs::kNoiseEnv, (float)ncs::kNeDust}}, 11.0);
        const std::vector<float> r = bandpass(rain.L, 400.0, 12000.0), d = bandpass(dust.L, 400.0, 12000.0);
        const double nr = countBursts(r, 0.2, 10.2) / 10.0, nd = countBursts(d, 0.2, 10.2) / 10.0;
        // four voices share the rain: the rate grows with the square root of the voices, not with the voices
        NoctoSynth* s4 = blank(plus(kNoiseOnly, {{ncs::kNoiseEnv, (float)ncs::kNeRain}}));
        const Stereo four = render(*s4, 11.0, {on(0.1, 0, 127), on(0.1, 1, 127), on(0.1, 2, 127), on(0.1, 3, 127)});
        delete s4;
        const double n4 = countBursts(bandpass(four.L, 400.0, 12000.0), 0.2, 10.2) / 10.0;
        check(nr > 9.0 && nr < 28.0 && nd > 1.5 && nd < 8.0 && n4 > nr && n4 < 3.0 * nr && rain.bad + dust.bad == 0,
              "Rain: %.1f droplets a second (about 20 start; close ones merge), Dust: %.1f a second (about 5 start); 4 voices of Rain: %.1f a second",
              nr, nd, n4);
        const Stereo foc = noiseRun({{ncs::kNoiseEnv, (float)ncs::kNeRain}, {ncs::kNoiseFocus, 100.0f}}, 6.0);
        const double in = db(bandRms(foc.L, 500.0, 2000.0, 0.2, 5.0)) - db(rms(foc.L, 0.2, 5.0));
        check(in > -1.5, "Rain sits in the Noise Focus band: %.1f dB of it within an octave of 1 kHz", in);
        char path[512];
        Stereo both = rain;
        both.L.insert(both.L.end(), dust.L.begin(), dust.L.end());
        both.R.insert(both.R.end(), dust.R.begin(), dust.R.end());
        std::snprintf(path, sizeof(path), "%s/rain_dust_%d.wav", gOut.c_str(), gSr);
        writeWav16(path, both, gSr);
    }
    {   // LFO 2: the noise breathes with it (4 Hz sine: four swells a second, down to silence between)
        const Stereo o = noiseRun({{ncs::kNoiseEnv, (float)ncs::kNeLfo2}, {ncs::kLfo2Rate, 4.0f}, {ncs::kLfo2Shape, 0.0f}}, 3.0);
        const std::vector<float> x = bandpass(o.L, 400.0, 12000.0);
        const int n = countBursts(x, 0.35, 2.35);
        double lo = 1e9, hi = 0.0;
        for (double t = 0.35; t < 2.3; t += 0.02) { const double v = rms(x, t, t + 0.02); lo = std::min(lo, v); hi = std::max(hi, v); }
        check(n >= 7 && n <= 9 && db(hi) - db(lo) > 20.0, "Noise Env = LFO 2 at 4 Hz: %d swells in 2 s, %.0f dB between loud and quiet", n, db(hi) - db(lo));
    }
    {   // switching the layer on and off under a held note: the level ramps, it never jumps
        const Stereo o = run(plus(kNoiseOnly, {{ncs::kNoise, 0.0f}}), 3.0, {on(0.1, 0, 127), off(2.6, 0)},
                             {{(int)(1.0 * gSr), ncs::kNoise, 100.0f}, {(int)(2.0 * gSr), ncs::kNoise, 0.0f}}, 32);
        const std::vector<float> x = bandpass(o.L, 400.0, 12000.0);
        const double steady = rms(x, 1.5, 1.9), on1 = rms(x, 1.0005, 1.0025), on2 = rms(x, 1.04, 1.06);
        const double off1 = rms(x, 2.0005, 2.0025), off2 = rms(x, 2.25, 2.3);
        check(on1 < 0.1 * steady && on2 > 0.5 * steady && off1 > 0.4 * steady && db(off2) < -100.0,
              "Noise switched on and off under a held note: %.0f%% of its level after 2 ms, %.0f%% after 50 ms; off: %.0f%% after 2 ms, %.0f dBFS after 250 ms",
              100.0 * on1 / steady, 100.0 * on2 / steady, 100.0 * off1 / steady, db(off2));
    }
}

// --- 9 ------------------------------------------------------------------------------------------
// Left/right balance of one partial over time: (R - L) / (R + L) in 40 ms windows, 20 ms apart.
std::vector<double> balanceOf(const Stereo& o, double hz, double t0, double t1)
{
    std::vector<double> b;
    for (double t = t0; t + 0.04 <= t1; t += 0.02)
    {
        const double l = tone(o.L, hz, t, t + 0.04), r = tone(o.R, hz, t, t + 0.04);
        b.push_back((r - l) / (r + l + 1e-12));
    }
    return b;
}
void swirl()
{
    std::printf("\n== Swirl ==\n");
    const Set base = {{ncs::kWaveA, 0.0f}, {ncs::kSpread, 100.0f}, {ncs::kSwirlRate, 1.0f}, {ncs::kAmpS, 100.0f}};
    const std::vector<Ev> ev = {on(0.0, 45, 127), off(3.6, 45)};       // A2 = 110 Hz; partial 6 = 660 Hz, the widest class
    auto stats = [](const std::vector<double>& b, double& lo, double& hi, int& zc)
    {
        lo = 1e9; hi = -1e9; zc = 0;
        for (size_t i = 0; i < b.size(); ++i)
        {
            lo = std::min(lo, b[i]); hi = std::max(hi, b[i]);
            if (i > 0 && (b[i - 1] < 0.0) != (b[i] < 0.0)) ++zc;
        }
    };
    double lo, hi; int zc;
    const Stereo still = run(base, 4.0, ev);
    stats(balanceOf(still, 660.0, 0.5, 3.5), lo, hi, zc);
    const bool stillOk = lo > 0.95 && zc == 0;
    const double sLo = lo;
    const Stereo turn = run(plus(base, {{ncs::kSwirl, 100.0f}}), 4.0, ev);
    stats(balanceOf(turn, 660.0, 0.5, 3.5), lo, hi, zc);
    const double f1 = std::fabs(tone(turn.L, 110.0, 0.5, 3.5) - tone(turn.R, 110.0, 0.5, 3.5)) / tone(turn.L, 110.0, 0.5, 3.5);
    check(stillOk && lo < -0.9 && hi > 0.9 && zc >= 5 && zc <= 7 && f1 < 0.01,
          "Swirl 100%% at 1 Hz: partial 6 swings left/right %.2f .. %.2f and crosses the middle %d times in 3 s (Swirl 0: it stays at %.2f); the fundamental stays centred (%.2f%% apart)",
          lo, hi, zc, sLo, 100.0 * f1);
    const Stereo half = run(plus(base, {{ncs::kSwirl, 50.0f}}), 4.0, ev);
    stats(balanceOf(half, 660.0, 0.5, 3.5), lo, hi, zc);
    const Stereo fast = run(plus(base, {{ncs::kSwirl, 100.0f}, {ncs::kSwirlRate, 4.0f}}), 4.0, ev);
    double flo, fhi; int fzc;
    stats(balanceOf(fast, 660.0, 0.5, 3.5), flo, fhi, fzc);
    check(lo > -0.2 && lo < 0.2 && hi > 0.95 && fzc >= 22 && fzc <= 26,
          "Swirl 50%%: partial 6 swings between %.2f and %.2f (half way); Swirl Rate 4 Hz: %d crossings in 3 s", lo, hi, fzc);
    {   // nothing to turn without Spread; and the width of the whole sound stays what Spread makes it
        const Stereo mono = run(plus(base, {{ncs::kSpread, 0.0f}, {ncs::kSwirl, 100.0f}}), 2.0, {on(0.0, 45, 127), off(1.6, 45)});
        double d = 0.0;
        for (size_t i = 0; i < mono.L.size(); ++i) d = std::max(d, (double)std::fabs(mono.L[i] - mono.R[i]));
        const double l0 = db(rms(still.L, 0.5, 3.5)), l1 = db(rms(turn.L, 0.5, 3.5)), r1 = db(rms(turn.R, 0.5, 3.5));
        check(d == 0.0 && std::fabs(l1 - l0) < 1.0 && std::fabs(r1 - l1) < 1.0,
              "Swirl with Spread 0 changes nothing (left = right, difference %.2g); with Spread 100 the level stays (%.1f dBFS still, %.1f / %.1f turning)", d, l0, l1, r1);
    }
    {   // switched on and off, and turned fast, under a held soft note: no clicks
        const Set soft = {{ncs::kWaveA, 1.0f}, {ncs::kSpread, 100.0f}, {ncs::kSwirlRate, 10.0f}, {ncs::kAmpS, 100.0f}};
        const std::vector<Ev> e2 = {on(0.0, 45, 127), off(2.8, 45)};
        const Stereo ref = run(soft, 3.0, e2);
        const Stereo sw = run(soft, 3.0, e2, {{(int)(0.7 * gSr), ncs::kSwirl, 100.0f}, {(int)(1.9 * gSr), ncs::kSwirl, 0.0f}});
        const double k0 = std::max(maxKink(ref.L, 0.3, 2.7), maxKink(ref.R, 0.3, 2.7)), k1 = std::max(maxKink(sw.L, 0.3, 2.7), maxKink(sw.R, 0.3, 2.7));
        check(k1 < 1.5 * k0 + 1e-4, "Swirl 0 -> 100 -> 0 %% at 10 Hz under a held note: largest kink %.5f (the same note without Swirl: %.5f)", k1, k0);
    }
    {   // cost: 16 voices with and without a turning picture (the classes are summed before panning)
        double busy[2];
        for (int i = 0; i < 2; ++i)
        {
            NoctoSynth* s = blank({{ncs::kSpread, 100.0f}, {ncs::kSwirl, i ? 100.0f : 0.0f}, {ncs::kSwirlRate, 2.0f}, {ncs::kCpuTest, 2.0f}});
            render(*s, 0.5, {}, {}, 128);
            double best = 1e9;
            for (int k = 0; k < 3; ++k) best = std::min(best, render(*s, 2.0, {}, {}, 128).busySec / 2.0);
            busy[i] = best;
            delete s;
        }
        std::printf("INFO  Swirl cost on this computer, Chord x16: %.2f%% of real time still, %.2f%% turning (x %.2f)\n",
                    100.0 * busy[0], 100.0 * busy[1], busy[1] / busy[0]);
    }
}

// --- 10 -----------------------------------------------------------------------------------------
void bloom()
{
    std::printf("\n== Bloom ==\n");
    const double f0 = 65.406;                              // C2: partial 128 is 7 octaves up, at 8.4 kHz
    const std::vector<Ev> ev = {on(0.0, 36, 127), off(4.7, 36)};
    const Set base = {{ncs::kWaveA, 0.0f}, {ncs::kAmpS, 100.0f}, {ncs::kAmpA, 2.0f}};
    auto part = [&](const Stereo& o, int k, double t) { return tone(o.L, f0 * k, t - 0.1, t + 0.1); };
    {
        const Stereo o = run(plus(base, {{ncs::kBloom, 100.0f}}), 5.0, ev);
        const double a16 = part(o, 16, 0.5) / part(o, 16, 4.4), b16 = part(o, 16, 1.0) / part(o, 16, 4.4);
        const double a128 = part(o, 128, 1.75) / part(o, 128, 4.4), b128 = part(o, 128, 3.7) / part(o, 128, 4.4);
        const double fund = part(o, 1, 0.2) / part(o, 1, 4.4);
        check(a16 > 0.08 && a16 < 0.26 && b16 > 0.4 && b16 < 0.6 && a128 > 0.38 && a128 < 0.62 && b128 > 0.95 && fund > 0.97,
              "Bloom +100: partial 16 (4 octaves up, due at 2 s) is at %.0f%% after 0.5 s and %.0f%% after 1 s; partial 128 (7 octaves, due at 3.5 s) at %.0f%% after 1.75 s and %.0f%% after 3.7 s; the fundamental is there at once (%.0f%%)",
              100.0 * a16, 100.0 * b16, 100.0 * a128, 100.0 * b128, 100.0 * fund);
        const double kb = maxKink(o.L, 0.05, 4.2), ks = maxKink(o.L, 4.25, 4.65);
        check(kb < 1.1 * ks, "Bloom +100: no clicks while the partials arrive or when the last one is in (largest kink %.4f, the finished saw's own %.4f)", kb, ks);
    }
    {
        const Stereo o = run(plus(base, {{ncs::kBloom, -100.0f}}), 5.0, ev);
        const double f = part(o, 1, 0.5) / part(o, 1, 4.4), g = part(o, 1, 1.0) / part(o, 1, 4.4), h16 = part(o, 16, 0.2) / part(o, 16, 4.4);
        check(f > 0.08 && f < 0.26 && g > 0.4 && g < 0.6 && h16 > 0.97,
              "Bloom -100: the highs flash first (partial 16 at %.0f%% after 0.2 s) and the fundamental settles in (%.0f%% after 0.5 s, %.0f%% after 1 s)",
              100.0 * h16, 100.0 * f, 100.0 * g);
    }
    {
        const Stereo o = run(plus(base, {{ncs::kBloom, 30.0f}}), 5.0, ev), z = run(base, 5.0, ev);
        const double e = part(o, 128, 0.16) / part(o, 128, 4.4), l = part(o, 128, 0.5) / part(o, 128, 4.4), n = part(z, 128, 0.15) / part(z, 128, 4.4);
        check(e < 0.75 && l > 0.97 && n > 0.97, "Bloom +30 is short (0.36 s in all): partial 128 at %.0f%% after 0.16 s, %.0f%% after 0.5 s; Bloom 0: %.0f%% at once", 100.0 * e, 100.0 * l, 100.0 * n);
    }
    {   // the matrix destination Bloom scales the setting when the note starts: velocity -> Bloom -100 %
        const Set p = plus(plus(base, {{ncs::kBloom, 100.0f}}), slot(1, ncs::kMsVel, ncs::kMdBloom, -100.0f));
        const Stereo hard = run(p, 5.0, ev), softer = run(p, 5.0, {on(0.0, 36, 64), off(4.7, 36)});
        const double h = part(hard, 16, 0.3) / part(hard, 16, 4.4), s = part(softer, 16, 0.3) / part(softer, 16, 4.4);
        check(h > 0.97 && s < 0.8, "matrix Velocity -> Bloom -100%%: a hard note has no Bloom (partial 16 at %.0f%% after 0.3 s), a softer one keeps some (%.0f%%)", 100.0 * h, 100.0 * s);
    }
}

// --- 11 -----------------------------------------------------------------------------------------
double pitchOf(const Set& p, std::vector<Ev> pre = {}, double t0 = 0.6, double t1 = 1.2)
{
    std::vector<Ev> ev = pre;
    ev.push_back(on(0.3, 69, 127)); ev.push_back(off(1.3, 69));
    const Stereo o = run(plus({{ncs::kWaveA, 6.0f}, {ncs::kAmpS, 100.0f}}, p), 1.5, ev);
    return zeroCrossHz(o.L, t0, t1);
}
void macros()
{
    std::printf("\n== Macros ==\n");
    {   // every route of every macro: Pitch +50 % = 6 semitones at Macro 100 %
        bool ok = true;
        double worst = 0.0;
        for (int m = 1; m <= 4; ++m)
            for (int r = 0; r < 2; ++r)
            {
                const Set rt = route(m, r, ncs::kMdPitch, 50.0f);
                const double at0 = pitchOf(rt), at50 = pitchOf(plus(rt, {{ncs::kMacro1 + m - 1, 50.0f}})), at100 = pitchOf(plus(rt, {{ncs::kMacro1 + m - 1, 100.0f}}));
                const double other = pitchOf(plus(rt, {{ncs::kMacro1 + (m % 4), 100.0f}}));      // another macro must not move it
                const double e = std::max(std::max(std::fabs(at0 - 440.0), std::fabs(at50 - 440.0 * std::pow(2.0, 3.0 / 12.0))),
                                          std::max(std::fabs(at100 - 440.0 * std::pow(2.0, 6.0 / 12.0)), std::fabs(other - 440.0)));
                worst = std::max(worst, e);
                ok = ok && e < 0.3;
            }
        check(ok, "all 8 macro routes (Macro 1-4, Dest A and B) move their target: Pitch +50%% gives 0 / 3 / 6 semitones at Macro 0 / 50 / 100 (largest error %.3f Hz)", worst);
        const double both = pitchOf(plus(plus(route(2, 0, ncs::kMdPitch, 50.0f), route(2, 1, ncs::kMdPitch, 50.0f)), {{ncs::kMacro2, 100.0f}}));
        const double down = pitchOf(plus(route(3, 1, ncs::kMdPitch, -100.0f), {{ncs::kMacro3, 100.0f}}));
        check(std::fabs(both - 880.0) < 0.5 && std::fabs(down - 220.0) < 0.2, "a macro's two routes add up (A + B = %.2f Hz, wanted 880) and amounts can be negative (%.2f Hz, wanted 220)", both, down);
    }
    {   // macros as matrix Source and as Via
        const double src = pitchOf(plus(slot(1, ncs::kMsMacro3, ncs::kMdPitch, 100.0f), {{ncs::kMacro3, 100.0f}}));
        const Set via = slot(2, ncs::kMsVel, ncs::kMdPitch, 100.0f, ncs::kMsMacro2);
        const double v0 = pitchOf(via), v50 = pitchOf(plus(via, {{ncs::kMacro2, 50.0f}})), v100 = pitchOf(plus(via, {{ncs::kMacro2, 100.0f}}));
        check(std::fabs(src - 880.0) < 0.5 && std::fabs(v0 - 440.0) < 0.2 && std::fabs(v50 - 622.25) < 0.5 && std::fabs(v100 - 880.0) < 0.5,
              "Macro 3 as a matrix Source: %.2f Hz (wanted 880); Macro 2 as Via on Velocity -> Pitch: %.2f / %.2f / %.2f Hz at 0 / 50 / 100 (wanted 440 / 622.25 / 880)",
              src, v0, v50, v100);
    }
    {   // other kinds of destination: a spectral one, a level, an effect (with no note's help)
        const std::vector<Ev> ev = {on(0.2, 48, 127), off(1.2, 48)};
        const Set lp = {{ncs::kFilterMode, (float)ncs::kFiltLP}, {ncs::kCutoff, 300.0f}, {ncs::kAmpS, 100.0f}};
        const Set cut = plus(lp, route(1, 0, ncs::kMdCutoff, 100.0f));
        const double c0 = brightness(run(cut, 1.5, ev).L, 0.5, 1.1), c1 = brightness(run(plus(cut, {{ncs::kMacro1, 100.0f}}), 1.5, ev).L, 0.5, 1.1);
        const Set vol = plus(lp, route(4, 1, ncs::kMdVolume, -50.0f));
        const double v0 = rms(run(vol, 1.5, ev).L, 0.5, 1.1), v1 = rms(run(plus(vol, {{ncs::kMacro4, 100.0f}}), 1.5, ev).L, 0.5, 1.1);
        const Set rev = plus(lp, plus(route(2, 0, ncs::kMdRevMix, 60.0f), {{ncs::kReverbDecay, 4.0f}}));
        const double r0 = rms(run(rev, 3.0, ev).L, 2.0, 2.5), r1 = rms(run(plus(rev, {{ncs::kMacro2, 100.0f}}), 3.0, ev).L, 2.0, 2.5);
        check(c1 > 4.0 * c0 && std::fabs(db(v1) - db(v0) + 6.0) < 0.5 && db(r0) < -100.0 && db(r1) > -70.0,
              "Macro 1 -> Cutoff opens the filter (brightness %.3f -> %.3f); Macro 4 -> Volume -50%% takes %.1f dB off; Macro 2 -> Rev Mix brings a tail (%.0f -> %.0f dBFS)",
              c0, c1, db(v0) - db(v1), db(r0), db(r1));
        // a macro turned under a held note: smoothed, no click
        const std::vector<Ev> hold = {on(0.0, 45, 127), off(2.7, 45)};
        const Set softLp = plus({{ncs::kWaveA, 1.0f}, {ncs::kFilterMode, (float)ncs::kFiltLP}, {ncs::kCutoff, 300.0f}, {ncs::kAmpS, 100.0f}}, route(1, 0, ncs::kMdCutoff, 50.0f));
        const Stereo moved = run(softLp, 3.0, hold, {{(int)(1.0 * gSr), ncs::kMacro1, 100.0f}, {(int)(2.0 * gSr), ncs::kMacro1, 0.0f}});
        const Stereo open = run(plus(softLp, {{ncs::kMacro1, 100.0f}}), 3.0, hold);
        const double km = maxKink(moved.L, 0.3, 2.6), ko = maxKink(open.L, 0.3, 2.6);
        check(km < 1.5 * ko + 1e-4, "Macro 1 jumped 0 -> 100 -> 0 %% under a held note: largest kink %.5f (the open sound's own: %.5f)", km, ko);
    }
}

// --- 12 -----------------------------------------------------------------------------------------
double spreadOf(const std::vector<double>& v)
{
    double m = 0.0, s = 0.0;
    for (double x : v) m += x;
    m /= (double)v.size();
    for (double x : v) s += (x - m) * (x - m);
    return std::sqrt(s / (double)v.size());
}
void matrixDests()
{
    std::printf("\n== Matrix: the Phase 2 destinations (wheel down / wheel up) ==\n");
    const std::vector<Ev> up = {cc(0.0, 1, 127)};
    auto mw = [](int dst, float amt) { return slot(1, ncs::kMsMW, dst, amt); };
    {   // Noise, Noise Tone
        const Set n = plus(kNoiseOnly, plus({{ncs::kNoise, 0.0f}}, mw(ncs::kMdNoise, 100.0f)));
        const std::vector<Ev> ev = {on(0.3, 0, 127), off(1.6, 0)};
        std::vector<Ev> evUp = ev; evUp.push_back(up[0]);
        const double n0 = bandRms(run(n, 2.0, ev).L, 100.0, 15000.0, 0.6, 1.5), n1 = rms(run(n, 2.0, evUp).L, 0.6, 1.5);
        const Set t = plus(kNoiseOnly, mw(ncs::kMdNoiseTone, 100.0f));
        const double t0 = brightness(run(t, 2.0, ev).L, 0.6, 1.5), t1 = brightness(run(t, 2.0, evUp).L, 0.6, 1.5);
        check(db(n0) < -90.0 && std::fabs(db(n1) + 16.5) < 1.5 && t1 > 2.0 * t0,
              "Noise: %.0f -> %.1f dBFS; Noise Tone: brightness %.3f -> %.3f", db(n0), db(n1), t0, t1);
    }
    {   // Shimmer (partials flicker), Drift (they wander in pitch), Swirl (they turn)
        const std::vector<Ev> ev = {on(0.3, 45, 127), off(3.4, 45)};
        std::vector<Ev> evUp = ev; evUp.push_back(up[0]);
        auto flicker = [&](const Stereo& o) { std::vector<double> a; for (double t = 0.6; t < 3.2; t += 0.04) a.push_back(tone(o.L, 880.0, t, t + 0.04)); return spreadOf(a) / tone(o.L, 880.0, 0.6, 3.2); };
        const Set sh = plus({{ncs::kWaveA, 0.0f}, {ncs::kAmpS, 100.0f}}, mw(ncs::kMdShimmer, 100.0f));
        const double s0 = flicker(run(sh, 3.6, ev)), s1 = flicker(run(sh, 3.6, evUp));
        auto wander = [&](const Stereo& o) { std::vector<double> a; for (double t = 0.6; t < 3.2; t += 0.1) a.push_back(zeroCrossHz(o.L, t, t + 0.1)); return spreadOf(a); };
        const Set dr = plus({{ncs::kWaveA, 6.0f}, {ncs::kAmpS, 100.0f}}, mw(ncs::kMdDrift, 100.0f));
        const double d0 = wander(run(dr, 3.6, ev)), d1 = wander(run(dr, 3.6, evUp));
        const Set sw = plus({{ncs::kWaveA, 0.0f}, {ncs::kAmpS, 100.0f}, {ncs::kSpread, 100.0f}, {ncs::kSwirlRate, 1.0f}}, mw(ncs::kMdSwirl, 100.0f));
        const double w0 = spreadOf(balanceOf(run(sw, 3.6, ev), 660.0, 0.6, 3.2)), w1 = spreadOf(balanceOf(run(sw, 3.6, evUp), 660.0, 0.6, 3.2));
        check(s0 < 0.02 && s1 > 0.05 && d0 < 0.005 && d1 > 0.03 && w0 < 0.01 && w1 > 0.5,
              "Shimmer: partial 8 flickers %.1f%% -> %.1f%%; Drift: the pitch wanders %.3f -> %.3f Hz; Swirl: partial 6's left/right swing %.2f -> %.2f",
              100.0 * s0, 100.0 * s1, d0, d1, w0, w1);
    }
    {   // Ens Mix, Dly Fdbk, Rev Decay (per instance)
        const std::vector<Ev> ev = {on(0.3, 57, 127), off(0.4, 57)};
        std::vector<Ev> evUp = ev; evUp.push_back(up[0]);
        const Set dry = {{ncs::kWaveA, 6.0f}, {ncs::kAmpR, 30.0f}};
        const Stereo plain = run(dry, 1.0, ev);
        const Set ens = plus(dry, mw(ncs::kMdEnsMix, 100.0f));
        const double e0 = maxDiff(run(ens, 1.0, ev), plain), e1 = maxDiff(run(ens, 1.0, evUp), plain);
        const Set dly = plus(dry, plus({{ncs::kDelayMix, 50.0f}, {ncs::kDelayFeedback, 0.0f}}, mw(ncs::kMdDelayFb, 80.0f)));   // 1/8D at 120 = 0.375 s
        const double y0 = rms(run(dly, 2.6, ev).L, 1.75, 2.45) + rms(run(dly, 2.6, ev).R, 1.75, 2.45);
        const double y1 = rms(run(dly, 2.6, evUp).L, 1.75, 2.45) + rms(run(dly, 2.6, evUp).R, 1.75, 2.45);
        const Set rv = plus(dry, plus({{ncs::kReverbMix, 50.0f}, {ncs::kReverbDecay, 0.3f}}, mw(ncs::kMdRevDecay, 100.0f)));
        const double r0 = rms(run(rv, 3.0, ev).L, 2.3, 2.9), r1 = rms(run(rv, 3.0, evUp).L, 2.3, 2.9);
        check(e0 == 0.0 && e1 > 0.01 && db(y0) < -90.0 && db(y1) > -45.0 && db(r0) < -90.0 && db(r1) > -50.0,
              "Ens Mix: the chorus comes in (difference from dry %.2g -> %.3f); Dly Fdbk: the 4th echo %.0f -> %.0f dBFS; Rev Decay: the tail after 2 s %.0f -> %.0f dBFS",
              e0, e1, db(y0), db(y1), db(r0), db(r1));
    }
    {   // Attack, Decay, Release: note-start scalers of the amp envelope (wheel up = 16 times longer)
        const std::vector<Ev> ev = {on(0.3, 57, 127), off(1.0, 57)};
        std::vector<Ev> evUp = ev; evUp.push_back(up[0]);
        const Set b = {{ncs::kWaveA, 6.0f}, {ncs::kAmpA, 20.0f}, {ncs::kAmpD, 60.0f}, {ncs::kAmpS, 0.0f}, {ncs::kAmpR, 40.0f}};
        const Set a = plus(b, mw(ncs::kMdAttack, 100.0f)), d = plus(b, mw(ncs::kMdDecay, 100.0f));
        const double a0 = rms(run(a, 2.0, ev).L, 0.31, 0.32), a1 = rms(run(a, 2.0, evUp).L, 0.31, 0.32);
        const double d0 = rms(run(d, 2.0, ev).L, 0.6, 0.7), d1 = rms(run(d, 2.0, evUp).L, 0.6, 0.7);
        const Set rb = {{ncs::kWaveA, 6.0f}, {ncs::kAmpS, 100.0f}, {ncs::kAmpR, 40.0f}};
        const Set r = plus(rb, mw(ncs::kMdRelease, 100.0f)), rneg = plus(plus(rb, {{ncs::kAmpR, 640.0f}}), mw(ncs::kMdRelease, -100.0f));
        const double r0 = rms(run(r, 2.0, ev).L, 1.2, 1.3), r1 = rms(run(r, 2.0, evUp).L, 1.2, 1.3), r2 = rms(run(rneg, 2.0, evUp).L, 1.2, 1.3);
        check(a1 < 0.35 * a0 && db(d0) < -80.0 && db(d1) > -50.0 && db(r0) < -80.0 && db(r1) > -55.0 && db(r2) < -80.0,
              "Attack: the level 15 ms in drops to %.0f%%; Decay: 0.35 s in, %.0f -> %.0f dBFS; Release: 0.25 s after note off, %.0f -> %.0f dBFS (and -100%% shortens a long one: %.0f dBFS)",
              100.0 * a1 / a0, db(d0), db(d1), db(r0), db(r1), db(r2));
    }
    {   // Glide and Pitch Env: note-start scalers (wheel up with -100 % = none)
        const Set g = plus({{ncs::kWaveA, 6.0f}, {ncs::kAmpS, 100.0f}, {ncs::kGlide, 600.0f}}, mw(ncs::kMdGlide, -100.0f));
        const std::vector<Ev> ev = {on(0.3, 57, 127), off(0.8, 57), on(0.8, 69, 127), off(1.4, 69)};
        std::vector<Ev> evUp = ev; evUp.push_back(up[0]);
        const double g0 = zeroCrossHz(run(g, 1.6, ev).L, 0.85, 0.95), g1 = zeroCrossHz(run(g, 1.6, evUp).L, 0.85, 0.95);
        const Set pe = plus({{ncs::kPitchEnvAmt, 12.0f}, {ncs::kPitchEnvDecay, 4000.0f}}, mw(ncs::kMdPitchEnv, -100.0f));
        const Set pe2 = plus({{ncs::kPitchEnvAmt, 6.0f}, {ncs::kPitchEnvDecay, 4000.0f}}, mw(ncs::kMdPitchEnv, 100.0f));
        const double p0 = pitchOf(pe, {}, 0.32, 0.42), p1 = pitchOf(pe, up, 0.32, 0.42), p2 = pitchOf(pe2, up, 0.32, 0.42);
        check(g0 < 400.0 && std::fabs(g1 - 440.0) < 0.5 && p0 > 750.0 && std::fabs(p1 - 440.0) < 0.5 && std::fabs(p2 - p0) < 8.0,
              "Glide: 0.1 s after the second note %.1f Hz gliding, %.1f Hz with Glide scaled to nothing; Pitch Env: the note starts at %.1f Hz, at %.1f Hz scaled to nothing, and 6 st doubled is %.1f Hz",
              g0, g1, p0, p1, p2);
    }
}

// --- 13 -----------------------------------------------------------------------------------------
// The LFO 1 read-out (LFO1 Now, 0..1) after every block of 64 samples while a note is held.
std::vector<float> lfoTrace(const Set& p, double seconds, double bpm = 0.0, std::vector<Auto> au = {}, std::vector<Ev> ev = {})
{
    NoctoSynth* s = blank(plus({{ncs::kWaveA, 6.0f}, {ncs::kAmpS, 100.0f}}, p));
    std::vector<float> tr;
    gTrack = &tr; gTrackIndex = ncs::kDLfo1; gBpm = bpm;
    if (ev.empty()) ev = {on(1.0, 60, 100)};
    render(*s, seconds, ev, au, 64);
    gTrack = nullptr; gBpm = 0.0;
    delete s;
    return tr;
}
float at(const std::vector<float>& tr, double t) { return tr[std::min(tr.size() - 1, (size_t)(t * gSr / 64.0))]; }

void lfoShapes()
{
    std::printf("\n== LFO shapes: Chaos and Turing ==\n");
    {   // Chaos at 4 Hz for 40 s
        const double rate = 4.0, len = 42.0, dtB = 64.0 / gSr;
        const std::vector<float> tr = lfoTrace({{ncs::kLfo1Shape, (float)ncs::kLfoChaos}, {ncs::kLfo1Rate, (float)rate}}, len);
        const size_t a = (size_t)(1.5 / dtB), b = tr.size();
        double lo = 1e9, hi = -1e9, step = 0.0, mean = 0.0;
        for (size_t i = a; i < b; ++i) { lo = std::min(lo, (double)tr[i]); hi = std::max(hi, (double)tr[i]); mean += tr[i]; if (i > a) step = std::max(step, (double)std::fabs(tr[i] - tr[i - 1])); }
        mean /= (double)(b - a);
        int peaks = 0;                                     // turning points: one per trip round a lobe
        const size_t w = (size_t)(0.02 / dtB);
        for (size_t i = a + w; i + w < b; ++i)
            if (tr[i] > tr[i - 1] && tr[i] >= tr[i + 1] && tr[i] > tr[i - w] + 0.002f && tr[i] > tr[i + w] + 0.002f) ++peaks;
        const double perSec = peaks / ((double)(b - a) * dtB);
        double worst = 0.0;                                // does any stretch come back? autocorrelation at lags of 1 .. 20 s
        for (double lag = 1.0; lag <= 20.0; lag += 0.05)
        {
            const size_t L = (size_t)(lag / dtB);
            double c = 0.0, v0 = 0.0, v1 = 0.0;
            for (size_t i = a; i + L < b; ++i) { c += (tr[i] - mean) * (tr[i + L] - mean); v0 += (tr[i] - mean) * (tr[i] - mean); v1 += (tr[i + L] - mean) * (tr[i + L] - mean); }
            worst = std::max(worst, c / std::sqrt(v0 * v1 + 1e-30));
        }
        check(lo >= 0.0 && hi <= 1.0 && lo < 0.2 && hi > 0.8 && step < 0.03 && perSec > 0.4 * rate && perSec < 2.5 * rate && worst < 0.6,
              "Chaos at 4 Hz over 40 s: stays within %.2f .. %.2f, moves smoothly (largest step in 1.5 ms: %.3f), turns %.1f times a second, and never comes back to itself (best match of any two stretches 1 to 20 s apart: %.2f; a sine's is 1.00)",
              lo, hi, step, perSec, worst);
        // every note starts it somewhere else
        const std::vector<float> two = lfoTrace({{ncs::kLfo1Shape, (float)ncs::kLfoChaos}, {ncs::kLfo1Rate, 4.0f}, {ncs::kAmpR, 5.0f}}, 7.0, 0.0, {},
                                                {on(1.0, 60, 100), off(3.5, 60), on(4.0, 60, 100)});
        double diff = 0.0;
        for (double t = 0.05; t < 2.4; t += 0.01) diff += std::fabs(at(two, 1.0 + t) - at(two, 4.0 + t)) / 235.0;
        // and it stays inside its bounds at the fastest rate, pushed 16 times faster by the matrix
        const std::vector<float> fast = lfoTrace(plus({{ncs::kLfo1Shape, (float)ncs::kLfoChaos}, {ncs::kLfo1Rate, 50.0f}, {ncs::kLfo2Shape, (float)ncs::kLfoChaos}, {ncs::kLfo2Rate, 0.01f}},
                                                      slot(1, ncs::kMsVel, ncs::kMdLfo1Rate, 100.0f)), 20.0);
        double flo = 1e9, fhi = -1e9; bool finite = true;
        for (size_t i = (size_t)(1.5 / dtB); i < fast.size(); ++i) { flo = std::min(flo, (double)fast[i]); fhi = std::max(fhi, (double)fast[i]); finite = finite && std::isfinite(fast[i]); }
        check(diff > 0.05 && finite && flo >= 0.0 && fhi <= 1.0 && fhi - flo > 0.5,
              "Chaos: two notes take different paths (average distance %.2f); at 50 Hz pushed 16 times faster it stays inside %.2f .. %.2f", diff, flo, fhi);
    }
    {   // Turing at 20 Hz: 16 steps of 50 ms. Sample the middle of every step.
        const Set base = {{ncs::kLfo1Shape, (float)ncs::kLfoTuring}, {ncs::kLfo1Rate, 20.0f}};
        auto steps = [&](const std::vector<float>& tr, int loops) { std::vector<float> v; for (int k = 0; k < 16 * loops; ++k) v.push_back(at(tr, 1.0 + (k + 0.5) * 0.05)); return v; };
        auto changed = [](const std::vector<float>& v, int loopA, int loopB) { int n = 0; for (int k = 0; k < 16; ++k) n += v[loopA * 16 + k] != v[loopB * 16 + k] ? 1 : 0; return n; };
        const std::vector<float> locked = steps(lfoTrace(plus(base, {{ncs::kMutate, 0.0f}}), 8.5), 9);
        int same = 0, distinct = 0;
        for (int l = 1; l < 9; ++l) same += 16 - changed(locked, 0, l);
        for (int k = 0; k < 16; ++k) { bool first = true; for (int j = 0; j < k; ++j) first = first && locked[j] != locked[k]; distinct += first ? 1 : 0; }
        float lo = 1.0f, hi = 0.0f;
        for (int k = 0; k < 16; ++k) { lo = std::min(lo, locked[k]); hi = std::max(hi, locked[k]); }
        const std::vector<float> again = steps(lfoTrace(plus(base, {{ncs::kMutate, 0.0f}}), 2.0), 1);
        int sameStart = 0;
        for (int k = 0; k < 16; ++k) sameStart += again[k] == locked[k] ? 1 : 0;
        check(same == 8 * 16 && distinct == 16 && hi - lo > 0.6 && sameStart == 16,
              "Turing, Mutate 0: 16 different steps (%.2f .. %.2f) that loop exactly (8 more loops: %d of 128 steps the same); a fresh instance plays the same loop",
              lo, hi, same);
        const std::vector<float> wild = steps(lfoTrace(plus(base, {{ncs::kMutate, 100.0f}}), 8.5), 9);
        int ch100 = 0;
        for (int l = 1; l < 9; ++l) ch100 += changed(wild, l - 1, l);
        const std::vector<float> some = steps(lfoTrace(plus(base, {{ncs::kMutate, 50.0f}}), 17.0), 19);
        int ch50 = 0;
        for (int l = 1; l < 19; ++l) ch50 += changed(some, l - 1, l);
        // Mutate turned down to 0 freezes whatever the loop has become
        const std::vector<float> frozen = steps(lfoTrace(plus(base, {{ncs::kMutate, 100.0f}}), 8.5, 0.0, {{(int)(3.0 * gSr), ncs::kMutate, 0.0f}}), 9);
        int after = 0;
        for (int l = 5; l < 9; ++l) after += changed(frozen, 4, l);
        check(ch100 == 128 && ch50 > 0.3 * 288 && ch50 < 0.7 * 288 && after == 0 && changed(frozen, 4, 0) > 12,
              "Mutate 100: every step is new each loop (%d of 128 changed); Mutate 50: %d of 288 (about half); back to 0: the new loop is locked (%d changed)",
              ch100, ch50, after);
    }
    {   // synced Turing follows the song: at 120 bpm and 1/16 a step lasts 0.125 s and the loop 2 s
        NoctoSynth probe;
        float norm16 = 0.0f;
        for (int i = 0; i < ncs::kNumLfoDivs; ++i) if (std::string(ncs::kLfoDivs[i].name) == "1/16") norm16 = (float)i / (float)(ncs::kNumLfoDivs - 1);
        const float rate16 = probe.param(ncs::kLfo1Rate).toPlain(norm16);
        const std::vector<float> tr = lfoTrace({{ncs::kLfo1Shape, (float)ncs::kLfoTuring}, {ncs::kLfo1Sync, 1.0f}, {ncs::kLfo1Rate, rate16}, {ncs::kMutate, 0.0f}}, 7.5, 120.0);
        int same = 0, distinct = 0;
        std::vector<float> v;
        for (int k = 0; k < 48; ++k) v.push_back(at(tr, 1.0 + (k + 0.5) * 0.125));
        for (int k = 0; k < 32; ++k) same += v[k] == v[k + 16] ? 1 : 0;
        for (int k = 0; k < 16; ++k) { bool first = true; for (int j = 0; j < k; ++j) first = first && v[j] != v[k]; distinct += first ? 1 : 0; }
        check(same == 32 && distinct == 16, "Turing synced at 1/16, 120 bpm: 16 steps of 0.125 s that repeat every 2 s (%d of 32 the same, %d different steps)", same, distinct);
    }
    {   // audible: Turing on pitch is a 16-note figure; Chaos on Noise Tone never clicks or blows up
        const Set fig = plus({{ncs::kWaveA, 3.0f}, {ncs::kAmpS, 100.0f}, {ncs::kLfo1Shape, (float)ncs::kLfoTuring}, {ncs::kLfo1Rate, 8.0f}, {ncs::kMutate, 15.0f},
                              {ncs::kLfo2Shape, (float)ncs::kLfoChaos}, {ncs::kLfo2Rate, 0.5f}, {ncs::kFilterMode, (float)ncs::kFiltLP}, {ncs::kCutoff, 900.0f},
                              {ncs::kReverbMix, 25.0f}},
                             plus(slot(1, ncs::kMsLfo1, ncs::kMdPitch, 50.0f), slot(2, ncs::kMsLfo2, ncs::kMdCutoff, 35.0f)));
        const Stereo o = run(fig, 9.0, {on(0.0, 57, 110), off(8.0, 57)});
        char path[512];
        std::snprintf(path, sizeof(path), "%s/turing_chaos_%d.wav", gOut.c_str(), gSr);
        writeWav16(path, o, gSr);
        check(o.bad == 0 && peak(o) < 1.0 && peak(o) > 0.02, "Turing on Pitch with Chaos on Cutoff renders clean (peak %.1f dBFS) -> turing_chaos_%d.wav", db(peak(o)), gSr);
    }
}

// --- 14 -----------------------------------------------------------------------------------------
// The worst case measured on the MPC: every Phase 2 feature on, 16 voices (CPU Test), Quality 256.
Set worstCase(bool mover)
{
    Set p = {{ncs::kNoise, 60.0f}, {ncs::kNoiseFocus, 40.0f}, {ncs::kNoiseEnv, (float)ncs::kNeRain}, {ncs::kSpread, 100.0f},
             {ncs::kSwirl, 100.0f}, {ncs::kSwirlRate, 2.0f}, {ncs::kBloom, 100.0f},
             {ncs::kLfo1Shape, (float)ncs::kLfoChaos}, {ncs::kLfo2Shape, (float)ncs::kLfoTuring}, {ncs::kLfo2Rate, 8.0f},
             {ncs::kMacro1, 50.0f}, {ncs::kMacro2, 50.0f}, {ncs::kMacro3, 50.0f}, {ncs::kMacro4, 50.0f}};
    p = plus(p, plus(route(1, 0, ncs::kMdNoiseTone, 30.0f), route(1, 1, ncs::kMdVolume, -10.0f)));
    p = plus(p, plus(route(2, 0, ncs::kMdSwirl, 20.0f), route(2, 1, ncs::kMdNoise, 20.0f)));
    p = plus(p, plus(route(3, 0, ncs::kMdRevDecay, 20.0f), route(3, 1, ncs::kMdDelayFb, 20.0f)));
    p = plus(p, plus(route(4, 0, ncs::kMdEnsMix, 20.0f), route(4, 1, ncs::kMdBloom, 50.0f)));
    p = plus(p, plus(slot(1, ncs::kMsLfo1, ncs::kMdNoiseTone, 40.0f), slot(2, ncs::kMsLfo2, ncs::kMdVolume, 20.0f)));
    p = plus(p, plus(slot(3, ncs::kMsMacro1, ncs::kMdSwirl, 20.0f, ncs::kMsMacro2), slot(4, ncs::kMsAmpEnv, ncs::kMdNoise, 20.0f)));
    p = plus(p, plus(slot(5, ncs::kMsRand, ncs::kMdAttack, 30.0f), slot(6, ncs::kMsKey, ncs::kMdRelease, 30.0f)));
    p = plus(p, slot(7, ncs::kMsVel, ncs::kMdPitchEnv, 30.0f));
    // one thing that moves the spectrum on every control frame (the old +40 % kind): Chaos on Shimmer and Drift
    if (mover) p = plus(p, plus(slot(8, ncs::kMsLfo1, ncs::kMdShimmer, 60.0f), {{ncs::kShimmer, 40.0f}, {ncs::kDrift, 40.0f}}));
    return p;
}
void cpuPhase2()
{
    std::printf("\n== CPU with the Phase 2 features on this computer (orientation only) ==\n");
    const char* names[3] = {"plain saw chord (as Phase 1)        ", "every Phase 2 feature on             ", "... and a spectral mover (Chaos on Shimmer)"};
    for (int i = 0; i < 3; ++i)
    {
        NoctoSynth* s = blank(plus(i == 0 ? Set{} : worstCase(i == 2), {{ncs::kCpuTest, 2.0f}}));
        render(*s, 0.5, {}, {}, 128);
        double best = 1e9;
        Stereo o;
        for (int k = 0; k < 3; ++k) { o = render(*s, 2.0, {}, {}, 128); best = std::min(best, o.busySec / 2.0); }
        std::printf("INFO  Chord x16, %s: audio thread %.2f%% of real time, peak %.1f dBFS\n", names[i], 100.0 * best, db(peak(o)));
        if (o.bad || peak(o) >= 1.0) check(false, "the worst case is finite and below full scale (peak %.1f dBFS)", db(peak(o)));
        delete s;
    }
    // CPU Test voices have no Bloom (they never start), so measure it with 16 played notes: the 3.5 s
    // while a +100 Bloom is still bringing partials in, against the same notes without Bloom.
    double busy[3];
    for (int i = 0; i < 3; ++i)
    {
        std::vector<Ev> ev;
        for (int k = 0; k < 16; ++k) ev.push_back(on(0.0, 36 + k, 100));
        double best = 1e9;
        for (int k = 0; k < 3; ++k)
        {
            NoctoSynth* s = blank(i == 2 ? plus(worstCase(false), {{ncs::kNoiseEnv, (float)ncs::kNeAmp}}) : Set{{ncs::kBloom, i ? 100.0f : 0.0f}});
            best = std::min(best, render(*s, 3.5, ev, {}, 128).busySec / 3.5);
            delete s;
        }
        busy[i] = best;
    }
    std::printf("INFO  16 played notes (C2 up), first 3.5 s: %.2f%% of real time without Bloom, %.2f%% with Bloom +100, %.2f%% with every Phase 2 feature on\n",
                100.0 * busy[0], 100.0 * busy[1], 100.0 * busy[2]);
}
