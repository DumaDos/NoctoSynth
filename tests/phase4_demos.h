// NoctoSynth Phase 4: what the pattern engine costs, and demo renders of patterns (the Living Pattern
// recipe of DESIGN.md 2.0, an Arp, a Gate, a Seq). Included by engine_check.cpp, inside its unnamed
// namespace, after phase4_checks.h.

// The pattern logic alone (no key held, so nothing sounds), and patterns that start many voices.
void patternCpu()
{
    using namespace ncs;
    std::printf("\n== Pattern CPU on this computer (orientation only) ==\n");
    auto idle = [&](float mode)
    {
        NoctoSynth* s = blank({{kPatMode, mode}, {kPatRate, kR32}});
        song(120.0, {{0, true, 0.0}});
        render(*s, 1.0, {}, {}, 128);
        double best = 1e9;
        for (int k = 0; k < 3; ++k) best = std::min(best, render(*s, 10.0, {}, {}, 128).busySec);
        songOff();
        delete s;
        return best / (10.0 * gSr / 128.0) * 1e6;         // microseconds per block of 128
    };
    const double off = idle(0.0f), arp = idle(1.0f), gate = idle(3.0f);
    std::printf("INFO  no note sounding, song playing, 1/32: Pattern Off %.2f us per block of 128, Arp %.2f us, Gate %.2f us (a block lasts %.0f us)\n",
                off, arp, gate, 128.0 / gSr * 1e6);
    check(arp - off < 20.0 && gate - off < 20.0, "the pattern clock itself costs %.2f us (Arp) / %.2f us (Gate) per block: under 1 %% of a block", arp - off, gate - off);
    // 16 held keys, the default saw at Quality 256
    std::vector<Ev> ev;
    const int keys[16] = {36, 43, 48, 52, 55, 59, 60, 62, 64, 67, 69, 71, 72, 76, 79, 84};
    for (int k : keys) ev.push_back(onAt(0, k, 40));
    struct Row { const char* name; Set p; };
    const Row rows[] = {
        {"16 keys held, Pattern Off", {}},
        {"Gate 1/16", {{kPatMode, 3.0f}}},
        {"Arp Up 1/16 (one new note per step)", {{kPatMode, 1.0f}}},
        {"Seq 1/16 (16 notes start on every step)", {{kPatMode, 2.0f}}},
        {"Seq 1/32 (16 notes start on every step)", {{kPatMode, 2.0f}, {kPatRate, kR32}}},
        {"Seq 1/32, Pat Mutate 100 % (ratchets)", {{kPatMode, 2.0f}, {kPatRate, kR32}, {kPatMutate, 100.0f}}},
    };
    double base = 1.0;
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i)
    {
        NoctoSynth* s = blank(plus(rows[i].p, {{kVolume, -12.0f}}));
        song(120.0, {{0, true, 0.0}});
        render(*s, 1.0, ev, {}, 128);
        double best = 1e9, pk = 0.0;
        int bad = 0;
        for (int k = 0; k < 3; ++k) { const Stereo o = render(*s, 3.0, {}, {}, 128); best = std::min(best, o.busySec); pk = std::max(pk, peak(o)); bad += o.bad; }
        songOff();
        const float voices = s->get(kDVoices);
        delete s;
        if (i == 0) base = best;
        std::printf("INFO  %-42s audio thread %.2f%% of real time (x %.2f of the held chord), %2.0f voices, peak %.1f dBFS\n",
                    rows[i].name, 100.0 * best / 3.0, best / base, (double)voices, db(pk));
        if (bad || pk >= 1.0) check(false, "pattern output is finite and below full scale");
    }
}

//   engine_check <outdir> sr=44100 bench   (after the Phase 3 table)
// CPU Test with Pattern on Arp or Seq makes the 16 test notes the pattern's keys (notes.h, updateBench),
// so these rows are what CPU Test shows on the device with the same settings.
void benchPhase4()
{
    using namespace ncs;
    benchTable({
        {"plain saw (16 held voices)", {}},
        {"Pattern Gate 1/16", {{kPatMode, 3.0f}}},
        {"Arp Up 1/16, 16 keys", {{kPatMode, 1.0f}}},
        {"Arp Chord 1/16, 16 keys", {{kPatMode, 1.0f}, {kPatOrder, 6.0f}}},
        {"Seq 1/16, 16 keys", {{kPatMode, 2.0f}}},
        {"Seq 1/16, 16 keys, Pat Gate 100", {{kPatMode, 2.0f}, {kPatGate, 100.0f}}},
        {"Seq 1/32, 16 keys", {{kPatMode, 2.0f}, {kPatRate, kR32}}},
        {"Seq 1/32, 16 keys, Pat Mutate 100", {{kPatMode, 2.0f}, {kPatRate, kR32}, {kPatMutate, 100.0f}}},
        {"Seq 1/32, 16 keys, Unison 2 + mover", plus({{kPatMode, 2.0f}, {kPatRate, kR32}, {kUnison, 2.0f}}, kMover)},
    });
}

// A demo with the song playing from beat 0.
void demoSong(const char* name, const Set& p, double len, const std::vector<Ev>& ev, double bpm, const std::vector<Auto>& au = {})
{
    song(bpm, {{0, true, 0.0}});
    const Stereo o = run(p, len, ev, au);
    songOff();
    const std::string path = gOut + "/" + name + "_" + std::to_string(gSr) + ".wav";
    writeWav16(path, o, gSr);
    check(!o.bad && peak(o) < 1.0 && rms(o.L, 0.5, len - 0.5) > 0.003,
          "demo %s: %.0f s, peak %.1f dBFS, level %.1f dBFS -> %s", name, len, db(peak(o)), db(rms(o.L, 0.5, len - 0.5)), path.c_str());
}

void demosPhase4()
{
    using namespace ncs;
    std::printf("\n== Demo renders of patterns ==\n");
    const double bpm = 110.0, bar = 4.0 * 60.0 / bpm;
    auto chords = [&](std::vector<Ev>& ev, std::initializer_list<std::initializer_list<int>> list, double bars, int vel = 100)
    {
        int i = 0;
        for (const auto& keys : list)
        {
            for (int k : keys) { ev.push_back(on(i * bars * bar, k, vel)); ev.push_back(off((i + 1) * bars * bar - 0.02, k)); }
            ++i;
        }
    };
    // Accents from the step levels: strong on the beat, ghost notes between, one rest.
    const float acc[16] = {100, 40, 60, 40, 90, 40, 70, 0, 100, 40, 60, 50, 90, 40, 70, 55};
    Set accents;
    for (int i = 0; i < 16; ++i) accents.push_back({kStepLevel1 + i, acc[i]});
    {   // Living Pattern (the recipe of DESIGN.md: "ARP Night Drive"): Arp Up over 2 octaves at 1/16, a saw
        // pluck, accents from the step levels, Pat Mutate 15 %, a Turing LFO 2 synced to 1/16 on the Cutoff
        // (with its own Mutate), delay 1/8D. 8 bars: the figure never plays twice the same way.
        std::vector<Ev> ev;
        chords(ev, {{45, 52, 57, 60}, {41, 48, 53, 57}, {36, 48, 52, 55}, {43, 50, 55, 59}}, 2.0);
        demoSong("demo_living_pattern",
                 plus(plus(accents, slot(1, kMsLfo2, kMdCutoff, 35.0f)),
                      {{kWaveA, kSaw}, {kFilterMode, (float)kFiltLP}, {kCutoff, 1800.0f}, {kResonance, 30.0f}, {kDecayTilt, 40.0f},
                       {kAmpA, 1.0f}, {kAmpD, 260.0f}, {kAmpS, 0.0f}, {kAmpR, 200.0f}, {kAmpVel, 70.0f},
                       {kPatMode, 1.0f}, {kPatOrder, 0.0f}, {kPatOctaves, 2.0f}, {kPatRate, kR16}, {kPatGate, 60.0f}, {kPatMutate, 15.0f},
                       {kLfo2Shape, 8.0f}, {kLfo2Sync, 1.0f}, {kLfo2Rate, 8.0f}, {kMutate, 15.0f},
                       {kDelayTime, 6.0f}, {kDelayMix, 28.0f}, {kDelayFeedback, 45.0f}, {kReverbMix, 15.0f}, {kReverbDecay, 3.0f},
                       {kSpread, 40.0f}, {kVolume, 0.0f}}), 8.0 * bar + 2.0, ev, bpm);
    }
    {   // Arp: Up-Down over 2 octaves with Swing, tied steps in Legato with Pat Smooth (a sliding line)
        std::vector<Ev> ev;
        chords(ev, {{48, 55, 60, 63}, {46, 53, 58, 62}}, 2.0);
        demoSong("demo_arp",
                 plus(accents, {{kWaveA, kSquare}, {kWaveB, kSaw}, {kMorph, 40.0f}, {kFilterMode, (float)kFiltLP}, {kCutoff, 2400.0f}, {kResonance, 25.0f},
                                {kAmpA, 2.0f}, {kAmpD, 400.0f}, {kAmpS, 40.0f}, {kAmpR, 150.0f}, {kVoiceMode, (float)kLegato}, {kSub, 30.0f},
                                {kPatMode, 1.0f}, {kPatOrder, 2.0f}, {kPatOctaves, 2.0f}, {kPatRate, kR16}, {kPatSwing, 30.0f},
                                {kPatGate, 100.0f}, {kPatSmooth, 30.0f}, {kPatDepth, 60.0f},
                                {kDelayTime, 6.0f}, {kDelayMix, 20.0f}, {kVolume, 0.0f}}), 4.0 * bar + 1.5, ev, bpm);
    }
    {   // Gate: a pad chopped by the step levels, the Halo and the reverb ringing on behind the gate
        std::vector<Ev> ev;
        chords(ev, {{45, 57, 60, 64}, {41, 53, 57, 60}}, 2.0, 90);
        const float lv[16] = {100, 0, 70, 100, 0, 60, 100, 40, 100, 0, 70, 100, 50, 0, 100, 80};
        Set g;
        for (int i = 0; i < 16; ++i) g.push_back({kStepLevel1 + i, lv[i]});
        demoSong("demo_gate",
                 plus(g, {{kWaveA, 1.0f}, {kWaveB, (float)waveNamed("Vowel A")}, {kMorph, 35.0f}, {kUnison, 2.0f}, {kDetune, 14.0f}, {kUnisonSpread, 70.0f},
                          {kAmpA, 30.0f}, {kAmpS, 100.0f}, {kAmpR, 600.0f},
                          {kPatMode, 3.0f}, {kPatRate, kR16}, {kPatGate, 65.0f}, {kPatSmooth, 20.0f}, {kPatDepth, 100.0f}, {kPatMutate, 10.0f},
                          {kHaloMix, 25.0f}, {kHaloDecay, 3.0f}, {kChord, 8.0f}, {kReverbMix, 22.0f}, {kReverbDecay, 4.0f}, {kVolume, -10.0f}}),
                 4.0 * bar + 3.0, ev, bpm);
    }
    {   // Seq: a 16-step bass line stored in the Pitch and Level lanes, transposed by one key per bar
        std::vector<Ev> ev;
        chords(ev, {{36}, {36}, {39}, {34}}, 1.0);
        const float pitch[16] = {0, 0, 12, 0, 7, 0, 12, 10, 0, 0, 12, 0, 3, 5, 7, 10};
        const float lv[16] = {100, 60, 80, 0, 90, 50, 80, 60, 100, 60, 80, 0, 90, 60, 80, 70};
        Set q;
        for (int i = 0; i < 16; ++i) { q.push_back({kStepPitch1 + i, pitch[i]}); q.push_back({kStepLevel1 + i, lv[i]}); }
        demoSong("demo_seq",
                 plus(plus(q, slot(1, kMsStep, kMdCutoff, 30.0f)),
                      {{kWaveA, kSaw}, {kFilterMode, (float)kFiltLP}, {kCutoff, 500.0f}, {kResonance, 45.0f}, {kSub, 40.0f},
                       {kAmpA, 1.0f}, {kAmpD, 200.0f}, {kAmpS, 30.0f}, {kAmpR, 80.0f}, {kVoiceMode, (float)kMono},
                       {kPatMode, 2.0f}, {kPatRate, kR16}, {kPatGate, 55.0f}, {kPatSmooth, 0.0f}, {kVolume, 0.0f}}), 4.0 * bar + 1.0, ev, bpm);
    }
}
