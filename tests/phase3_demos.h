// NoctoSynth Phase 3: the CPU table of the signature layers and a demo render of every signature
// recipe (DESIGN.md 2.0). Included by engine_check.cpp, inside its unnamed namespace, after
// phase3_checks.h.

// One per-frame mover: LFO 1 at 0.5 Hz on Brightness.
const Set kMover = plus(slot(1, ncs::kMsLfo1, ncs::kMdBright, 60.0f), {{ncs::kLfo1Rate, 0.5f}});

//   engine_check <outdir> sr=44100 bench
void benchPhase3()
{
    using namespace ncs;
    const float vowelA = (float)waveNamed("Vowel A"), glass = (float)waveNamed("Glass"), fmBell = (float)waveNamed("FM Bell");
    const Set four = {{kWaveA, kSaw}, {kWaveB, kSquare}, {kWaveC, kTri}, {kWaveD, kSine}, {kMorph, 40.0f}, {kMorphY, 60.0f}};
    const Set mixed = {{kWaveA, kSaw}, {kWaveB, fmBell}, {kWaveC, vowelA}, {kWaveD, glass}, {kMorph, 50.0f}, {kMorphY, 50.0f}};
    auto orb = [](float hz) { return Set{{kOrbitShape, (float)kOrbCircle}, {kOrbitRate, hz}, {kOrbitSize, 100.0f}}; };
    const Set cloud = {{kCloud, 100.0f}, {kGrainSize, 120.0f}};
    const Set lock = {{kChordLock, 100.0f}, {kChord, 8.0f}};
    const Set halo = {{kHaloMix, 50.0f}, {kHaloDecay, 6.0f}};
    auto asc = [](int w, float rate) { return Set{{kAscend, 1.0f}, {kAscendWidth, (float)w}, {kAscendRate, rate}}; };
    benchTable({
        {"plain saw", {}},
        {"LFO 1 -> Bright (one mover)", kMover},
        {"vibrato 30 ct", {{kVibDepth, 30.0f}}},
        {"Shimmer 50 + Drift 50", {{kShimmer, 50.0f}, {kDrift, 50.0f}}},
        {"four waves, still", four},
        {"Orbit 0.2 Hz, harmonic waves", plus(four, orb(0.2f))},
        {"Orbit 5 Hz, harmonic waves", plus(four, orb(5.0f))},
        {"Orbit 0.2 Hz, Bell/Vowel/Glass", plus(mixed, orb(0.2f))},
        {"Orbit 5 Hz, Bell/Vowel/Glass", plus(mixed, orb(5.0f))},
        {"Cloud 100, 120 ms", cloud},
        {"Cloud 100, 120 ms, Scatter 50", plus(cloud, {{kScatter, 50.0f}})},
        {"Cloud 100, 10 ms", {{kCloud, 100.0f}, {kGrainSize, 10.0f}}},
        {"Chord Lock 100 (Min9), still", lock},
        {"Chord Lock moved by LFO 1", plus(plus(slot(1, kMsLfo1, kMdChordLock, 100.0f), {{kLfo1Rate, 0.5f}}), {{kChord, 8.0f}})},
        {"Halo Mix 50", halo},
        {"Unison 2", {{kUnison, 2.0f}}},
        {"Ascend 2 layers, Hold", asc(2, 0.9375f)},
        {"Ascend 2 layers, 10 s", asc(2, 6.0f)},
        {"Unison 3", {{kUnison, 3.0f}}},
        {"Stack Major, Unison 3", {{kUnison, 3.0f}, {kStack, 4.0f}}},
        {"Stack Major, Unison 3, Strum 100", {{kUnison, 3.0f}, {kStack, 4.0f}, {kStrum, 100.0f}}},
        {"Ascend 3 layers, 10 s", asc(3, 6.0f)},
        {"Ascend 3 layers, 0.25 s", asc(3, 240.0f)},
        {"Ascend 3 layers, 10 s + mover", plus(asc(3, 6.0f), kMover)},
        {"Unison 4", {{kUnison, 4.0f}}},
        {"Unison 4 + mover", plus({{kUnison, 4.0f}}, kMover)},
        {"Ascend 4 layers, 10 s", asc(4, 6.0f)},
        {"Orbit 0.2 Hz + Cloud", plus(plus(mixed, orb(0.2f)), cloud)},
        {"Orbit + Cloud + Lock + Halo, Unison 2", plus(plus(plus(plus(plus(mixed, orb(0.2f)), cloud), lock), halo), {{kUnison, 2.0f}})},
    });
}

// A chord at time t for `len` seconds.
void chordAt(std::vector<Ev>& ev, double t, double len, std::initializer_list<int> keys, int vel = 100, double roll = 0.0)
{
    int i = 0;
    for (int k : keys) { ev.push_back(on(t + roll * i, k, vel)); ev.push_back(off(t + len, k)); ++i; }
}

void demo(const char* name, const Set& p, double len, const std::vector<Ev>& ev, const std::vector<Auto>& au = {}, double bpm = 0.0)
{
    gBpm = bpm;
    const Stereo o = run(p, len, ev, au);
    gBpm = 0.0;
    const std::string path = gOut + "/" + name + "_" + std::to_string(gSr) + ".wav";
    writeWav16(path, o, gSr);
    check(!o.bad && peak(o) < 1.0 && rms(o.L, 0.5, len - 0.5) > 0.003,
          "demo %s: %.0f s, peak %.1f dBFS, level %.1f dBFS -> %s", name, len, db(peak(o)), db(rms(o.L, 0.5, len - 0.5)), path.c_str());
}

void demos()
{
    using namespace ncs;
    std::printf("\n== Demo renders of the signature recipes ==\n");
    const float vowelA = (float)waveNamed("Vowel A"), vowelO = (float)waveNamed("Vowel O"), glass = (float)waveNamed("Glass"),
                fmBell = (float)waveNamed("FM Bell");
    const Set space = {{kReverbMix, 30.0f}, {kReverbDecay, 5.0f}, {kVolume, -12.0f}};
    {   // Melt: the Orbit between an FM bell and vowels
        std::vector<Ev> ev;
        chordAt(ev, 0.2, 5.0, {45, 57, 64}); chordAt(ev, 5.6, 5.0, {41, 60, 65, 69});
        demo("demo_melt", plus(space, {{kWaveA, fmBell}, {kWaveB, vowelA}, {kWaveC, vowelO}, {kWaveD, fmBell}, {kMorph, 50.0f}, {kMorphY, 50.0f},
                                       {kOrbitShape, (float)kOrbFigure8}, {kOrbitRate, 0.25f}, {kOrbitSize, 100.0f},
                                       {kAmpA, 400.0f}, {kAmpS, 90.0f}, {kAmpR, 1500.0f}, {kSpread, 50.0f}}), 13.0, ev);
    }
    {   // Rain Halo: rain noise rings a Min9 chord
        std::vector<Ev> ev;
        chordAt(ev, 0.2, 5.0, {45}); chordAt(ev, 5.6, 5.0, {41});
        demo("demo_rain_halo", plus(space, {{kWaveA, kSine}, {kVolume, -6.0f}, {kNoise, 100.0f}, {kNoiseEnv, 3.0f}, {kNoiseTone, 30.0f},
                                            {kHaloMix, 100.0f}, {kHaloFeed, 1.0f}, {kHaloDecay, 4.0f}, {kChord, 8.0f}, {kHaloTone, 20.0f},
                                            {kAmpA, 800.0f}, {kAmpS, 100.0f}, {kAmpR, 2000.0f}}), 13.0, ev);
    }
    {   // Endless Bloom: Ascend + Bloom + shimmer reverb
        std::vector<Ev> ev;
        chordAt(ev, 0.2, 11.0, {48, 55, 64});
        demo("demo_endless_bloom", plus(space, {{kWaveA, kSaw}, {kWaveB, kSine}, {kMorph, 40.0f}, {kAscend, 1.0f}, {kAscendRate, 15.0f}, {kAscendWidth, 3.0f},
                                                {kBloom, 60.0f}, {kAmpA, 3000.0f}, {kAmpS, 100.0f}, {kAmpR, 3000.0f}, {kReverbShimmer, 40.0f},
                                                {kReverbMix, 40.0f}, {kReverbDecay, 8.0f}, {kBrightness, -30.0f}}), 15.0, ev);
    }
    {   // Tuned Cloud: grains on the highs, overtones locked to a Min9 chord
        std::vector<Ev> ev;
        chordAt(ev, 0.2, 5.0, {45, 52, 60}); chordAt(ev, 5.6, 5.0, {43, 50, 59});
        demo("demo_tuned_cloud", plus(space, {{kWaveA, kSaw}, {kCloud, 100.0f}, {kGrainSize, 90.0f}, {kCloudTilt, 80.0f}, {kScatter, 25.0f},
                                              {kChordLock, 100.0f}, {kChord, 8.0f}, {kChordRoot, 11.0f}, {kSpread, 80.0f},
                                              {kAmpA, 300.0f}, {kAmpS, 100.0f}, {kAmpR, 1500.0f}}), 13.0, ev);
    }
    {   // Strummed Halo: each key strums a chord that keeps ringing
        std::vector<Ev> ev;
        const int keys[6] = {57, 60, 55, 53, 57, 52};
        for (int i = 0; i < 6; ++i) chordAt(ev, 0.2 + 1.6 * i, 0.5, {keys[i]});
        demo("demo_strummed_halo", plus(space, {{kWaveA, kTri}, {kWaveB, kSaw}, {kMorph, 30.0f}, {kUnison, 4.0f}, {kStack, 7.0f}, {kStrum, 70.0f}, {kDetune, 0.0f},
                                                {kUnisonSpread, 80.0f}, {kAmpA, 2.0f}, {kAmpD, 500.0f}, {kAmpS, 0.0f}, {kAmpR, 400.0f}, {kPolyphony, 8.0f},
                                                {kHaloMix, 45.0f}, {kHaloDecay, 5.0f}, {kChord, 6.0f}, {kChordRoot, 11.0f}}), 12.0, ev);
    }
    // Living Pattern needs the pattern engine: it is rendered in phase4_demos.h.
    {   // Locked Vector: the Orbit moves the colour, Chord Lock keeps the overtones in harmony
        std::vector<Ev> ev;
        chordAt(ev, 0.2, 5.0, {38, 50, 57}); chordAt(ev, 5.6, 5.0, {36, 48, 55});
        demo("demo_locked_vector", plus(space, {{kWaveA, kSaw}, {kWaveB, fmBell}, {kWaveC, vowelA}, {kWaveD, glass}, {kMorph, 50.0f}, {kMorphY, 50.0f},
                                                {kOrbitShape, (float)kOrbCircle}, {kOrbitRate, 0.3f}, {kOrbitSize, 100.0f},
                                                {kChordLock, 100.0f}, {kChord, 2.0f}, {kChordRoot, 4.0f},
                                                {kAmpA, 600.0f}, {kAmpS, 100.0f}, {kAmpR, 1500.0f}, {kSpread, 60.0f}}), 13.0, ev);
    }
}
