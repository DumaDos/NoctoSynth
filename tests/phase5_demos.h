// NoctoSynth Phase 5: what the FX cost, and demo renders of each new effect. Included by
// engine_check.cpp, inside its unnamed namespace, after phase5_clicks.h.

// Each FX stage alone, fed a 16-voice-like signal in blocks of 128: its share of real time on this
// computer. The MPC is several times slower; README.md gives the factor measured on the device.
void fxCpu()
{
    using namespace ncs;
    std::printf("\n== FX CPU on this computer, each stage alone, %d Hz (orientation only) ==\n", gSr);
    const int n = 20 * gSr;
    std::vector<float> srcL((size_t)n), srcR((size_t)n);
    uint32_t seed = 12345u;
    double ph = 0.0;
    for (int i = 0; i < n; ++i)                            // a saw chord's worth of spectrum, about -18 dBFS, a little stereo
    {
        seed = seed * 1664525u + 1013904223u;
        const float nz = ((float)(seed >> 8) / 8388608.0f - 1.0f) * 0.03f;
        ph += 110.0 / gSr; if (ph >= 1.0) ph -= 1.0;
        const float saw = (float)(2.0 * ph - 1.0) * 0.15f;
        srcL[(size_t)i] = saw + nz; srcR[(size_t)i] = saw - nz;
    }
    std::vector<float> l((size_t)n), r((size_t)n);
    double total = 0.0, worstTotal = 0.0;
    auto timeIt = [&](const char* name, bool inTotal, bool inWorst, const std::function<void(float*, float*, int)>& f)
    {
        double best = 1e9;
        for (int k = 0; k < 3; ++k)
        {
            l = srcL; r = srcR;
            const auto t0 = std::chrono::steady_clock::now();
            for (int pos = 0; pos < n; pos += 128) f(l.data() + pos, r.data() + pos, std::min(128, n - pos));
            best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
        }
        double pk = 0.0; int bad = 0;
        for (int i = 0; i < n; ++i) { if (!std::isfinite(l[(size_t)i])) ++bad; pk = std::max(pk, (double)std::fabs(l[(size_t)i])); }
        const double pct = 100.0 * best / 20.0;
        if (inTotal) total += pct;
        if (inWorst) worstTotal += pct;
        std::printf("INFO  %-44s %.3f %% of real time\n", name, pct);
        if (bad || pk > 8.0) check(false, "%s alone: finite and bounded (peak %.1f dBFS, NaN/Inf %d)", name, db(pk), bad);
    };
    const float fs = (float)gSr;
    for (int type = 0; type < 4; ++type)
    {
        static const char* names[4] = {"Drive, Tape", "Drive, Tube", "Drive, Hard", "Drive, Fold"};
        Drive d; d.prepare(fs);
        timeIt(names[type], type == 0, type == 3, [&](float* a, float* b, int len) { d.process(a, b, len, 0.6f, type, 0.0f, 1.0f); });
    }
    {
        Lofi lo; lo.prepare(fs);
        timeIt("Lo-fi (Bits 10, 12 kHz, Wow 30 %, Noise 20 %)", false, true, [&](float* a, float* b, int len) { lo.process(a, b, len, 10.0f, 12000.0f, 0.3f, 0.2f); });
    }
    for (int mode = 0; mode < 4; ++mode)
    {
        static const char* names[4] = {"Ensemble, Chorus", "Ensemble, Ensemble (3 voices)", "Ensemble, Flanger", "Ensemble, Dimension"};
        Ensemble e; e.prepare(fs);
        timeIt(names[mode], mode == 0, mode == 1, [&](float* a, float* b, int len) { e.process(a, b, len, mode, 0.5f, 0.5f, 0.5f); });
    }
    for (int mode = 0; mode < 4; ++mode)
    {
        static const char* names[4] = {"Delay, Ping-pong", "Delay, Stereo", "Delay, Tape", "Delay, Diffuse"};
        Delay d; d.prepare(fs);
        Delay::Settings s; s.mode = mode; s.seconds = 0.375f; s.feedback = 0.5f; s.mix = 0.3f; s.mod = 0.3f; s.duck = 0.3f;
        timeIt(names[mode], mode == 0, mode == 3, [&](float* a, float* b, int len) { d.process(a, b, len, s); });
    }
    for (int k = 0; k < 4; ++k)
    {
        static const char* names[4] = {"Reverb (Mod 30 %)", "Reverb, Mod 0 %", "Reverb with Shimmer 50 %", "Reverb, frozen"};
        Reverb rv; rv.prepare(fs);
        Reverb::Settings s; s.mix = 0.3f; s.decay = 4.0f; s.mod = k == 1 ? 0.0f : 0.3f; s.shimmer = k == 2 ? 0.5f : 0.0f; s.freeze = k == 3;
        timeIt(names[k], k == 0, k == 2, [&](float* a, float* b, int len) { rv.process(a, b, len, s); });
    }
    {
        CutFilter lc, hc; lc.prepare(fs); hc.prepare(fs);
        timeIt("Low Cut + High Cut", true, true, [&](float* a, float* b, int len) { lc.process(a, b, len, 80.0f, true); hc.process(a, b, len, 9000.0f, false); });
        Width w; w.prepare(fs);
        timeIt("Width + Mono Bass", true, true, [&](float* a, float* b, int len) { w.process(a, b, len, 1.4f, 120.0f); });
    }
    std::printf("INFO  a typical chain (Tape drive, Chorus, Ping-pong, Reverb, both cuts, Width): %.2f %% of real time; the dearest of every stage (Fold, Lo-fi, Ensemble, Diffuse, Shimmer, cuts, Width): %.2f %%\n",
                total, worstTotal);
}

//   engine_check <outdir> sr=44100 bench   (after the Phase 4 table)
// The CPU Test chords with each FX stage switched in: what CPU Test shows on the device with the same settings.
void benchPhase5()
{
    using namespace ncs;
    const Set all = {{kDrive, 40.0f}, {kDriveType, 3.0f}, {kLofiBits, 12.0f}, {kLofiWow, 30.0f}, {kEnsMode, 1.0f}, {kEnsMix, 40.0f},
                     {kDelayMode, 3.0f}, {kDelayMix, 30.0f}, {kDelayMod, 30.0f}, {kReverbMix, 30.0f}, {kReverbShimmer, 50.0f},
                     {kLowCut, 60.0f}, {kHighCut, 12000.0f}, {kWidth, 130.0f}, {kMonoBass, 120.0f}};
    benchTable({
        {"plain saw (16 held voices), no FX", {}},
        {"+ Drive 40 % (Fold)", {{kDrive, 40.0f}, {kDriveType, 3.0f}}},
        {"+ Ensemble: Chorus, Mix 40 %", {{kEnsMix, 40.0f}}},
        {"+ Ensemble: Ensemble, Mix 40 %", {{kEnsMix, 40.0f}, {kEnsMode, 1.0f}}},
        {"+ Ensemble: Flanger, Mix 40 %", {{kEnsMix, 40.0f}, {kEnsMode, 2.0f}}},
        {"+ Ensemble: Dimension, Mix 40 %", {{kEnsMix, 40.0f}, {kEnsMode, 3.0f}}},
        {"+ Delay: Ping-pong, Mix 30 %", {{kDelayMix, 30.0f}}},
        {"+ Delay: Tape, Mix 30 %", {{kDelayMix, 30.0f}, {kDelayMode, 2.0f}}},
        {"+ Delay: Diffuse, Mix 30 %", {{kDelayMix, 30.0f}, {kDelayMode, 3.0f}}},
        {"+ Reverb, Mix 30 %", {{kReverbMix, 30.0f}}},
        {"+ Reverb, Mix 30 %, Shimmer 50 %", {{kReverbMix, 30.0f}, {kReverbShimmer, 50.0f}}},
        {"+ Low Cut, High Cut, Width, Mono Bass", {{kLowCut, 60.0f}, {kHighCut, 12000.0f}, {kWidth, 130.0f}, {kMonoBass, 120.0f}}},
        {"+ Chorus, Ping-pong, Reverb (a usual patch)", {{kEnsMix, 40.0f}, {kDelayMix, 30.0f}, {kReverbMix, 30.0f}}},
        {"+ every stage on, the dearest modes", all},
    });
}

void demosPhase5()
{
    using namespace ncs;
    std::printf("\n== Demo renders of the FX ==\n");
    const Set pluck = {{kWaveA, kSaw}, {kFilterMode, (float)kFiltLP}, {kCutoff, 2200.0f}, {kResonance, 25.0f},
                       {kAmpA, 1.0f}, {kAmpD, 260.0f}, {kAmpS, 0.0f}, {kAmpR, 200.0f}, {kVolume, -3.0f}};
    const Set pad = {{kWaveA, kSaw}, {kWaveB, kSquare}, {kMorph, 30.0f}, {kUnison, 2.0f}, {kDetune, 10.0f}, {kFilterMode, (float)kFiltLP}, {kCutoff, 2600.0f},
                     {kAmpA, 250.0f}, {kAmpS, 100.0f}, {kAmpR, 700.0f}, {kVolume, -9.0f}};
    // a one-bar phrase of 8 notes at 110 BPM (2.18 s)
    const double beat = 60.0 / 110.0;
    auto phrase = [&](std::vector<Ev>& ev, double t)
    {
        const int keys[8] = {57, 60, 64, 67, 69, 67, 64, 60};
        for (int i = 0; i < 8; ++i) { ev.push_back(on(t + i * 0.5 * beat, keys[i], i % 2 ? 80 : 110)); ev.push_back(off(t + i * 0.5 * beat + 0.12, keys[i])); }
    };
    {   // Fold: a sine line, the Drive climbing from 0 to 100 % over four bars, then back
        std::vector<Ev> ev;
        std::vector<Auto> au;
        const int keys[4] = {33, 36, 40, 31};
        for (int i = 0; i < 16; ++i) { ev.push_back(on(0.2 + i * 0.6, keys[i % 4] + (i % 8 >= 4 ? 12 : 0), 110)); ev.push_back(off(0.2 + i * 0.6 + 0.5, keys[i % 4] + (i % 8 >= 4 ? 12 : 0))); }
        for (int i = 0; i <= 190; ++i) au.push_back({at3(0.2 + i * 0.05), kDrive, (float)(i <= 110 ? i * 100.0 / 110.0 : (190 - i) * 100.0 / 80.0)});
        demo("demo_fx_fold", {{kWaveA, kSine}, {kWaveB, kTri}, {kMorph, 30.0f}, {kDriveType, 3.0f}, {kAmpA, 3.0f}, {kAmpS, 80.0f}, {kAmpR, 120.0f}, {kReverbMix, 12.0f}, {kVolume, -6.0f}}, 10.5, ev, au);
    }
    {   // Ensemble: the same pad chord four times: Chorus, Ensemble, Flanger, Dimension
        std::vector<Ev> ev;
        std::vector<Auto> au;
        for (int m = 0; m < 4; ++m)
        {
            chordAt(ev, 0.3 + m * 5.0, 3.6, {45, 52, 57, 60, 64}, 90);
            au.push_back({at3(0.1 + m * 5.0), kEnsMode, (float)m});
        }
        demo("demo_fx_ensemble", plus(pad, {{kUnison, 1.0f}, {kEnsMix, 55.0f}, {kEnsDepth, 60.0f}, {kEnsRate, 0.6f}}), 20.5, ev, au);
    }
    {   // Delay: the same phrase four times: Ping-pong, Stereo (with Spread), Tape (with Mod), Diffuse
        std::vector<Ev> ev;
        std::vector<Auto> au;
        for (int m = 0; m < 4; ++m)
        {
            phrase(ev, 0.3 + m * 6.0);
            au.push_back({at3(0.1 + m * 6.0), kDelayMode, (float)m});
        }
        au.push_back({at3(0.1 + 12.0), kDelayMod, 60.0f});
        au.push_back({at3(0.1 + 18.0), kDelayMod, 0.0f});
        demo("demo_fx_delay", plus(pluck, {{kDelayMix, 40.0f}, {kDelayFeedback, 60.0f}, {kDelayTime, 6.0f}, {kDelaySpread, 100.0f}}), 25.0, ev, au, 110.0);
    }
    {   // Duck: the phrase twice without Duck, twice with: the echoes stay out of the way of the notes and bloom after them
        std::vector<Ev> ev;
        for (int m = 0; m < 4; ++m) phrase(ev, 0.3 + m * 4.0 * beat + (m >= 2 ? 3.0 : 0.0));
        demo("demo_fx_duck", plus(pluck, {{kDelayMix, 70.0f}, {kDelayFeedback, 65.0f}, {kDelayTime, 5.0f}, {kDelayTone, -20.0f}}), 8.0 * beat + 11.0, ev,
             {{at3(0.3 + 8.0 * beat + 2.5), kDelayDuck, 100.0f}}, 110.0);
    }
    {   // Reverb: one stab in a small room, a hall with Pre-delay, a huge modulated space
        std::vector<Ev> ev;
        std::vector<Auto> au;
        const float decay[3] = {0.7f, 3.0f, 14.0f}, size[3] = {10.0f, 60.0f, 100.0f}, pre[3] = {0.0f, 60.0f, 20.0f}, mod[3] = {10.0f, 30.0f, 80.0f};
        const double at[3] = {0.3, 3.5, 9.5};
        for (int m = 0; m < 3; ++m)
        {
            chordAt(ev, at[m], 0.25, {48, 55, 60, 64}, 110);
            chordAt(ev, at[m] + 0.9, 0.25, {50, 57, 62, 65}, 100);
            for (int p = 0; p < 4; ++p)
                au.push_back({at3(at[m] - 0.2), p == 0 ? kReverbDecay : p == 1 ? kReverbSize : p == 2 ? kReverbPredelay : kReverbMod, p == 0 ? decay[m] : p == 1 ? size[m] : p == 2 ? pre[m] : mod[m]});
        }
        demo("demo_fx_reverb", plus(pluck, {{kReverbMix, 45.0f}, {kReverbDamp, 40.0f}, {kAmpD, 500.0f}}), 24.0, ev, au);
    }
    {   // Shimmer: a slow chord three times, Rev Shimmer 0, 50, 100 %
        std::vector<Ev> ev;
        std::vector<Auto> au;
        for (int m = 0; m < 3; ++m)
        {
            chordAt(ev, 0.3 + m * 9.0, 4.0, {45, 52, 57, 61}, 85);
            au.push_back({at3(0.1 + m * 9.0), kReverbShimmer, m * 50.0f});
        }
        demo("demo_fx_shimmer", plus(pad, {{kUnison, 1.0f}, {kCutoff, 1400.0f}, {kReverbMix, 55.0f}, {kReverbDecay, 9.0f}, {kReverbSize, 80.0f}, {kReverbDamp, 35.0f}, {kReverbLowCut, 150.0f}}), 28.0, ev, au);
    }
    {   // Freeze: a chord, frozen at 2.5 s; a line played over the frozen tail (it does not enter it); released at 13 s
        std::vector<Ev> ev;
        chordAt(ev, 0.3, 2.0, {45, 52, 57, 60, 64}, 90);
        const int line[8] = {69, 72, 76, 74, 72, 69, 67, 69};
        for (int i = 0; i < 8; ++i) { ev.push_back(on(4.0 + i * 1.0, line[i], 100)); ev.push_back(off(4.0 + i * 1.0 + 0.7, line[i])); }
        demo("demo_fx_freeze", plus(pad, {{kUnison, 1.0f}, {kAmpA, 30.0f}, {kAmpR, 300.0f}, {kReverbMix, 50.0f}, {kReverbDecay, 5.0f}, {kReverbSize, 70.0f}, {kReverbShimmer, 20.0f}}), 18.0, ev,
             {{at3(2.5), kReverbDecay, 31.5f}, {at3(13.0), kReverbDecay, 3.0f}});
    }
    {   // Width: a wide pad at 100 %, then mono (0 %), then 200 %, then 200 % with Mono Bass at 250 Hz
        std::vector<Ev> ev;
        chordAt(ev, 0.3, 15.0, {33, 45, 52, 57, 60}, 90);
        demo("demo_fx_width", plus(pad, {{kUnisonSpread, 100.0f}, {kEnsMode, 3.0f}, {kEnsMix, 50.0f}, {kLowCut, 30.0f}}), 17.0, ev,
             {{at3(4.0), kWidth, 0.0f}, {at3(8.0), kWidth, 200.0f}, {at3(12.0), kMonoBass, 250.0f}});
    }
    {   // EQ: a bright pad, the High Cut closing to 1 kHz and opening, then the Low Cut rising to 1 kHz and falling
        std::vector<Ev> ev;
        std::vector<Auto> au;
        chordAt(ev, 0.3, 11.0, {36, 48, 55, 60, 64}, 90);
        for (int i = 0; i <= 100; ++i)
        {
            const double x = i <= 50 ? i / 50.0 : (100 - i) / 50.0;
            au.push_back({at3(1.0 + i * 0.05), kHighCut, (float)(20000.0 * std::pow(0.05, x))});
            au.push_back({at3(6.0 + i * 0.05), kLowCut, (float)(20.0 * std::pow(50.0, x))});
        }
        demo("demo_fx_cuts", plus(pad, {{kCutoff, 9000.0f}}), 12.5, ev, au);
    }
}
