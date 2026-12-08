// NoctoSynth engine checks, Phase 4 (the pattern engine), part 2. Included at the end of
// phase4_checks.h (it uses the helpers there).
//
//   patternKeys    Pat Hold and the sustain pedal; a change of keys is used from the next step on
//                  (Note Seq: the MPC's step buttons arrive as ordinary notes, on the grid or a sample
//                  either side of it); step-locked automation of Scan and Macro 1
//   patternStuck   nothing is left sounding: Pat Hold, changes of Pattern type, transport stop, voice
//                  stealing, Polyphony and Voice Mode changes, the pedal, and random playing
//   patternMutate  Pat Mutate varies what is played and never the stored steps
//   patternMod     the Step source; the destinations Pat Gate, Pat Depth, Pat Smooth

void patternKeys()
{
    using namespace ncs;
    std::printf("\n== Pattern keys: Pat Hold, key changes on the next step, step-locked automation ==\n");
    const double step8 = gSr / 4.0;                       // 1/8 at 120 BPM
    {   // Pat Hold: the chord plays on; a new key while none is held replaces it; one more while a key is held joins
        std::vector<Ev> ev;
        chordOn(ev, 0, {60, 64, 67}); chordOff(ev, gSr / 10, {60, 64, 67});
        ev.push_back(on(2.05, 72)); ev.push_back(off(2.15, 72));
        ev.push_back(on(3.05, 76)); ev.push_back(on(3.30, 79)); ev.push_back(off(4.0, 76)); ev.push_back(off(4.0, 79));
        NoctoSynth* s = blank(plus(kPat, {{kPatMode, 1.0f}, {kPatRate, kR8}, {kPatGate, 50.0f}, {kPatHold, 1.0f}}));
        song(120.0, {{0, false, 0.0}});
        gCuts.push_back((int)(4.55 * gSr));
        const Stereo o = render(*s, 5.3, ev, {{(int)(4.55 * gSr), kPatHold, 0.0f}});
        songOff();
        sameNotes("Pat Hold: C E G let go, then C5 alone, then E5 with G5 added",
                  stepNotes(o.L, 0, step8, 18, 0.1, 0.4), {60, 64, 67, 60, 64, 67, 60, 64, 67, 72, 72, 72, 72, 76, 76, 79, 76, 79});
        float tail = 0.0f;
        for (size_t i = (size_t)(4.9 * gSr); i < o.L.size(); ++i) tail = std::max(tail, std::fabs(o.L[i]));
        check(tail == 0.0f && s->get(kDVoices) == 0.0f, "Pat Hold switched off: the pattern stops (silence, 0 voices)");
        delete s;
    }
    {   // the sustain pedal holds an Arp's keys like Pat Hold
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(kPat, {{kPatMode, 1.0f}, {kPatRate, kR8}, {kPatGate, 50.0f}}), 2.0,
                             {cc(0.0, 64, 127), onAt(0, 60), offAt(gSr / 10, 60), cc(1.05, 64, 0)});
        songOff();
        float tail = 0.0f;
        for (size_t i = (size_t)(1.3 * gSr); i < o.L.size(); ++i) tail = std::max(tail, std::fabs(o.L[i]));
        check(onsets(o.L).size() == 5 && tail == 0.0f, "sustain pedal down: the Arp plays on after the key is let go (%d steps); pedal up: it stops", (int)onsets(o.L).size());
    }
    const Set seq = plus(kPat, {{kPatMode, 2.0f}, {kPatGate, 60.0f}});
    {   // a new key in the middle of a step: that step finishes on the old key
        song(120.0, {{0, false, 0.0}});
        const int at = (int)(2.4 * step8);
        const Stereo o = run(plus(seq, {{kPatRate, kR8}, {kPatGate, 80.0f}}), 1.55, {onAt(0, 60), offAt(at, 60), onAt(at, 67)});
        songOff();
        if (noteAt(o.L, (int)(2.5 * step8), (int)(2.75 * step8)) != 60 || onsets(o.L, 0, (int)(6 * step8) - 8).size() != 6)
            std::printf("      step 3 after the change: note %d; heard at %s\n", noteAt(o.L, (int)(2.5 * step8), (int)(2.75 * step8)), listOf(onsets(o.L)).c_str());
        check(noteAt(o.L, (int)(2.5 * step8), (int)(2.75 * step8)) == 60 && onsets(o.L, 0, (int)(6 * step8) - 8).size() == 6 &&
              stepNotes(o.L, 0, step8, 6) == std::vector<int>({60, 60, 60, 67, 67, 67}),
              "key changed in the middle of step 3: step 3 finishes on the old key, step 4 plays the new one, no extra hit (%s)", listOf(stepNotes(o.L, 0, step8, 6)).c_str());
    }
    {   // Note Seq: the new key arrives on the grid, a sample early or late, or within 3 ms: that step plays it, once
        const double step = stepSamples(120.0, 0.25);
        const int s4 = gridAt(step, 4);
        bool ok = true;
        char got[200] = "";
        const int grace = (int)(0.002 * gSr);
        for (int d : {-1, 0, 1, grace, 4 * grace})
        {
            song(120.0, {{0, true, 0.0}});
            const Stereo o = run(seq, 1.0, {onAt(0, 60), offAt(s4 + d, 60), onAt(s4 + d, 67)}, {}, 128);
            songOff();
            const std::vector<int> n = stepNotes(o.L, 0, step, 7, 0.3, 0.55);
            const int hits = (int)onsets(o.L, s4 - 100, s4 + (int)step - 100).size();
            const bool late = d > 2 * grace;
            ok = ok && hits == 1 && n[3] == 60 && n[4] == (late ? 60 : 67) && n[5] == 67;
            std::snprintf(got + std::strlen(got), sizeof(got) - std::strlen(got), " %+d: step 5 = %d (%d hit)", d, n[4], hits);
        }
        check(ok, "key changed around the start of step 5 (samples from the step:%s); only the last one is too late and waits for step 6", got);
    }
    {   // keys played together by hand (within 30 ms) all sound on the first step of a Seq
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(seq, {{kPatRate, kR8}, {kPatGate, 80.0f}}), 0.6, {onAt(0, 60), onAt(gSr / 100, 64), onAt(gSr / 50, 67)});
        songOff();
        const int a = (int)(0.3 * step8), b = (int)(0.7 * step8);
        check(hasTone(o.L, 60, a, b) && hasTone(o.L, 64, a, b) && hasTone(o.L, 67, a, b) && onsets(o.L).size() == 3,
              "a chord played by hand (keys 10 ms apart): all three sound on the first step, and the pattern does not restart");
    }
    {   // step-locked automation: Scan and Macro 1 change on every step, the step plays the new value
        const int build = waveNamed("Build");
        std::vector<Auto> scan, macro;
        const float sv[8] = {0, 100, 0, 100, 100, 0, 100, 0}, mv[8] = {0, 25, 50, 100, 0, 50, 25, 100};
        song(120.0, {{0, true, 0.0}});
        for (int k = 0; k < 8; ++k)
        {
            const int at = gridAt(step8, k);
            gCuts.push_back(at);
            scan.push_back({at, kScan, sv[k]});
            macro.push_back({at, kMacro1, mv[k]});
        }
        const Stereo a = run(plus(seq, {{kPatRate, kR8}, {kWaveA, (float)build}}), 2.05, {onAt(0, 48)}, scan);
        const Stereo b = run(plus(plus(seq, {{kPatRate, kR8}}), route(1, 0, kMdPitch, 100.0f)), 2.05, {onAt(0, 48)}, macro);
        songOff();
        bool okScan = true;
        std::vector<int> want, got = stepNotes(b.L, 0, step8, 8, 0.4, 0.58);
        for (int k = 0; k < 8; ++k)
        {
            const double t0 = (k + 0.4) * 0.25, t1 = (k + 0.58) * 0.25;
            const double h8 = db(tone(a.L, hzOf(48) * 8.0, t0, t1)) - db(tone(a.L, hzOf(48), t0, t1));
            okScan = okScan && (sv[k] > 50.0f ? h8 > -40.0 : h8 < -50.0);
            want.push_back(48 + (int)std::lround(mv[k] * 0.12));
        }
        check(okScan, "Scan automated per step (0 / 100 %% on a Build table): every step plays its own value (a sine or the full spectrum)");
        sameNotes("Macro 1 automated per step (0, 25, 50, 100 ... %, routed to Pitch, 12 st)", got, want);
    }
}

// ------------------------------------------------------------------------------------------------
// Renders a scene and reports whether it ends in silence: every sample of the last 0.3 s exactly zero
// and no voice left. The sound holds at full level while a note is on, so a stuck note would show.
bool endsSilent(const char* what, const Set& p, double len, const std::vector<Ev>& ev, const std::vector<Auto>& au = {})
{
    NoctoSynth* s = blank(plus(plus(kPat, {{ncs::kAmpR, 30.0f}}), p));
    const Stereo o = render(*s, len, ev, au);
    float tail = 0.0f;
    for (size_t i = (size_t)((len - 0.3) * gSr); i < o.L.size(); ++i) tail = std::max(tail, std::max(std::fabs(o.L[i]), std::fabs(o.R[i])));
    const float voices = s->get(ncs::kDVoices);
    delete s;
    const bool ok = tail == 0.0f && voices == 0.0f && !o.bad && peak(o) > 0.01 && peak(o) < 1.0;
    if (what) check(ok, "%s: ends in silence (last 0.3 s peak %.1f dBFS, %d voices left, loudest %.1f dBFS)", what, db(tail), (int)voices, db(peak(o)));
    return ok;
}

void patternStuck()
{
    using namespace ncs;
    std::printf("\n== No stuck notes ==\n");
    auto at = [](double t) { return (int)(t * gSr); };
    song(120.0, {{0, false, 0.0}});
    {
        std::vector<Ev> ev;
        chordOn(ev, 0, {60, 64, 67}); chordOff(ev, at(0.4), {60, 64, 67});
        ev.push_back(on(0.8, 72)); ev.push_back(off(0.9, 72)); ev.push_back(on(1.5, 60)); ev.push_back(off(1.7, 60));
        endsSilent("Pat Hold switched on and off while keys go down and up (Arp)", {{kPatMode, 1.0f}}, 3.0, ev,
                   {{at(0.2), kPatHold, 1.0f}, {at(1.3), kPatHold, 0.0f}, {at(1.6), kPatHold, 1.0f}, {at(2.2), kPatHold, 0.0f}});
        endsSilent("the same in Gate", {{kPatMode, 3.0f}}, 3.0, ev,
                   {{at(0.2), kPatHold, 1.0f}, {at(1.3), kPatHold, 0.0f}, {at(1.6), kPatHold, 1.0f}, {at(2.2), kPatHold, 0.0f}});
    }
    {
        const int modes[13] = {1, 2, 3, 0, 2, 1, 3, 1, 0, 3, 2, 0, 1};       // every change from one type to another
        std::vector<Auto> au;
        for (int i = 0; i < 13; ++i) au.push_back({at(0.2 + 0.18 * i), kPatMode, (float)modes[i]});
        std::vector<Ev> held, early;
        chordOn(held, 0, {60, 64, 67}); chordOff(held, at(2.7), {60, 64, 67});
        chordOn(early, 0, {60, 64, 67}); chordOff(early, at(0.3), {60, 64, 67});
        for (int vm = 0; vm < 3; ++vm)
        {
            const std::string name = std::string("Pattern type changed 13 times under a held chord, Voice Mode ") + (vm == 0 ? "Poly" : vm == 1 ? "Mono" : "Legato");
            endsSilent(name.c_str(), {{kVoiceMode, (float)vm}}, 3.4, held, au);
        }
        std::vector<Auto> au2 = au;
        au2.push_back({at(2.8), kPatHold, 0.0f});
        endsSilent("Pattern type changed 13 times while Pat Hold holds a chord that was let go", {{kPatHold, 1.0f}, {kPatMode, 1.0f}}, 3.5, early, au2);
    }
    {
        std::vector<Ev> ev;
        chordOn(ev, 0, {48, 55, 60, 64}); chordOff(ev, at(1.5), {48, 55, 60, 64});
        endsSilent("voice stealing: Polyphony 2, a 4-key Seq at 1/32 with tied steps", {{kPatMode, 2.0f}, {kPatRate, kR32}, {kPatGate, 100.0f}, {kPolyphony, 2.0f}}, 2.2, ev);
        endsSilent("Polyphony changed while a Chord Arp runs (16, 1, 8, 3, 16)", {{kPatMode, 1.0f}, {kPatOrder, 6.0f}, {kPatGate, 100.0f}}, 2.2, ev,
                   {{at(0.3), kPolyphony, 1.0f}, {at(0.6), kPolyphony, 8.0f}, {at(0.9), kPolyphony, 3.0f}, {at(1.2), kPolyphony, 16.0f}});
        endsSilent("Voice Mode changed while a Seq runs (Poly, Mono, Legato, Poly)", {{kPatMode, 2.0f}}, 2.2, ev,
                   {{at(0.4), kVoiceMode, 1.0f}, {at(0.8), kVoiceMode, 2.0f}, {at(1.2), kVoiceMode, 0.0f}});
        endsSilent("Mono with tied steps", {{kPatMode, 1.0f}, {kPatGate, 100.0f}, {kVoiceMode, 1.0f}}, 2.2, ev);
        endsSilent("Legato with tied steps", {{kPatMode, 1.0f}, {kPatGate, 100.0f}, {kVoiceMode, 2.0f}}, 2.2, ev);
        endsSilent("Pat Mutate 100 % at 1/32 (ratchets, octave jumps)", {{kPatMode, 1.0f}, {kPatRate, kR32}, {kPatMutate, 100.0f}, {kPatOctaves, 4.0f}}, 2.2, ev);
        endsSilent("Pat Rate, Pat Length and Swing moved while it plays", {{kPatMode, 1.0f}}, 2.2, ev,
                   {{at(0.2), kPatRate, 10.0f}, {at(0.4), kPatSwing, 75.0f}, {at(0.6), kPatLength, 3.0f}, {at(0.8), kPatRate, 0.0f}, {at(1.0), kPatRate, 8.0f}, {at(1.2), kPatSwing, 0.0f}});
    }
    {
        std::vector<Ev> ev = {cc(0.1, 64, 127), on(0.2, 60), on(0.2, 67), off(0.4, 60), off(0.4, 67), cc(1.0, 64, 0)};
        endsSilent("sustain pedal down, keys let go, pedal up (Arp)", {{kPatMode, 1.0f}}, 1.8, ev);
        endsSilent("the same in Gate", {{kPatMode, 3.0f}}, 1.8, ev);
        endsSilent("the same, changing from Arp to Gate while the pedal holds", {{kPatMode, 1.0f}}, 1.8, ev, {{at(0.6), kPatMode, 3.0f}});
    }
    songOff();
    {   // random playing: keys, the pedal, every pattern setting, Voice Mode and Polyphony, the transport
        int failed = 0;
        const int keys[8] = {48, 52, 55, 60, 64, 67, 72, 76};
        for (uint32_t seed = 1; seed <= 6; ++seed)
        {
            uint32_t r = seed * 0x9E3779B9u;
            auto rnd = [&](int n) { r = r * 1664525u + 1013904223u; return (int)((r >> 8) % (uint32_t)n); };
            std::vector<Ev> ev;
            std::vector<Auto> au;
            bool down[8] = {}, pedal = false;
            for (double t = 0.05; t < 6.0; t += 0.005 + 0.001 * rnd(90))
            {
                const int a = at(t);
                switch (rnd(10))
                {
                    case 5: au.push_back({a, kPatMode, (float)rnd(4)}); break;
                    case 6: au.push_back({a, kPatHold, (float)rnd(2)}); break;
                    case 7:
                        switch (rnd(7))
                        {
                            case 0: au.push_back({a, kPatRate, (float)rnd(11)}); break;
                            case 1: au.push_back({a, kPatLength, (float)(1 + rnd(16))}); break;
                            case 2: au.push_back({a, kPatGate, rnd(3) == 0 ? 5.0f : (rnd(2) ? 50.0f : 100.0f)}); break;
                            case 3: au.push_back({a, kPatOrder, (float)rnd(7)}); break;
                            case 4: au.push_back({a, kPatOctaves, (float)(1 + rnd(4))}); break;
                            case 5: au.push_back({a, kPatSwing, (float)(25 * rnd(4))}); break;
                            default: au.push_back({a, kPatMutate, rnd(2) ? 100.0f : 0.0f}); break;
                        }
                        break;
                    case 8: if (rnd(2)) au.push_back({a, kVoiceMode, (float)rnd(3)}); else au.push_back({a, kPolyphony, (float)(1 + rnd(16))}); break;
                    case 9: pedal = !pedal; ev.push_back({a, mpc::MidiEvent::cc(0, 64, pedal ? 127 : 0)}); break;
                    default:
                    {
                        const int k = rnd(8);
                        down[k] = !down[k];
                        ev.push_back(down[k] ? onAt(a, keys[k], 30 + rnd(98)) : offAt(a, keys[k]));
                    }
                }
            }
            for (int k = 0; k < 8; ++k) if (down[k]) ev.push_back(offAt(at(6.1), keys[k]));
            ev.push_back({at(6.1), mpc::MidiEvent::cc(0, 64, 0)});
            au.push_back({at(6.2), kPatHold, 0.0f});
            song(120.0 + 9.0 * seed, {{0, false, 0.0}, {at(0.9), true, 3.1}, {at(2.0), true, 0.0}, {at(3.1), false, 0.0}, {at(4.0), true, 17.37}, {at(5.2), false, 0.0}});
            if (!endsSilent(nullptr, {{kPatMode, (float)(seed % 4)}}, 7.0, ev, au)) { ++failed; std::printf("      seed %u left something sounding\n", seed); }
            songOff();
        }
        check(failed == 0, "6 runs of random playing (about 120 key, pedal, pattern, Voice Mode, Polyphony changes each; the song started, looped and stopped): all end in silence");
    }
}

// ------------------------------------------------------------------------------------------------
// What each step of a render did, against the plain pattern.
enum { kPlain = 0, kUp, kDown, kLoud, kSkip, kRat2, kRat3, kOther };
std::vector<int> stepKinds(const std::vector<float>& x, double step, int count, const int* lane, int len, double refLevel)
{
    std::vector<int> r;
    for (int k = 0; k < count; ++k)
    {
        const int a = gridAt(step, k), b = gridAt(step, k + 1);
        const std::vector<int> on = onsets(x, a - 2, b - 8, 8);
        if (on.empty()) { r.push_back(kSkip); continue; }
        if (on.size() == 2) { r.push_back(kRat2); continue; }
        if (on.size() == 3) { r.push_back(kRat3); continue; }
        const int w0 = on[0] + (int)(0.05 * step), w1 = on[0] + (int)(0.45 * step);
        const int n = noteAt(x, w0, w1) - 60 - lane[k % len];
        if (n == 12) r.push_back(kUp);
        else if (n == -12) r.push_back(kDown);
        else if (n != 0) r.push_back(kOther);
        else r.push_back(db(rmsAt(x, w0, w1)) > db(refLevel) + 1.2 ? kLoud : kPlain);
    }
    return r;
}

void patternMutate()
{
    using namespace ncs;
    std::printf("\n== Pat Mutate ==\n");
    const int lane[8] = {0, 2, 4, 5, 7, 9, 11, 12};
    Set seq = plus(kPat, {{kPatMode, 2.0f}, {kPatLength, 8.0f}, {kPatGate, 50.0f}});
    for (int i = 0; i < 8; ++i) seq.push_back({kStepPitch1 + i, (float)lane[i]});
    const double step = stepSamples(120.0, 0.25);
    const int count = 48;                                 // 6 passes of the 8 steps
    auto kindsOf = [&](float mutate, double ref, int steps = 48)
    {
        song(120.0, {{0, true, 0.0}});
        const Stereo o = run(plus(seq, {{kPatMutate, mutate}}), steps * 0.125 + 0.1, {onAt(0, 60, 80)});
        songOff();
        return stepKinds(o.L, step, steps, lane, 8, ref);
    };
    double ref = 0.0;
    {
        song(120.0, {{0, true, 0.0}});
        const Stereo o = run(seq, 1.0, {onAt(0, 60, 80)});
        songOff();
        ref = rmsAt(o.L, (int)(0.05 * step), (int)(0.45 * step));
    }
    auto countOf = [](const std::vector<int>& v, int kind) { int n = 0; for (int k : v) n += k == kind ? 1 : 0; return n; };
    const std::vector<int> none = kindsOf(0.0f, ref), all = kindsOf(100.0f, ref, 96), some = kindsOf(40.0f, ref), again = kindsOf(40.0f, ref);
    check(countOf(none, kPlain) == count, "Pat Mutate 0: all %d steps play as stored", count);
    check(countOf(all, kPlain) == 0 && countOf(all, kOther) == 0 && countOf(all, kUp) > 0 && countOf(all, kDown) > 0 && countOf(all, kLoud) > 0 &&
          countOf(all, kSkip) > 0 && countOf(all, kRat2) > 0 && countOf(all, kRat3) > 0,
          "Pat Mutate 100 %%, 96 steps: every step is varied: %d octave up, %d octave down, %d accents, %d skipped, %d ratchets of 2, %d of 3",
          countOf(all, kUp), countOf(all, kDown), countOf(all, kLoud), countOf(all, kSkip), countOf(all, kRat2), countOf(all, kRat3));
    {
        const int varied = count - countOf(some, kPlain);
        bool passesDiffer = false;
        for (int p = 1; p < 6 && !passesDiffer; ++p)
            for (int i = 0; i < 8; ++i) passesDiffer = passesDiffer || some[(size_t)(p * 8 + i)] != some[(size_t)i];
        check(varied >= 10 && varied <= 30 && passesDiffer && countOf(some, kOther) == 0 && some == again,
              "Pat Mutate 40 %%: %d of %d steps varied (about 19 expected), the passes differ from each other, and the same place in the song always plays the same",
              varied, count);
    }
    {   // the stored steps: read before and after, then Pat Mutate back to 0 on the same instance
        NoctoSynth* s = blank(plus(seq, {{kPatMutate, 100.0f}}));
        std::vector<float> before, after;
        for (int i = 0; i < 16; ++i) { before.push_back(s->get(kStepLevel1 + i)); before.push_back(s->get(kStepPitch1 + i)); }
        song(120.0, {{0, true, 0.0}});
        render(*s, 4.0, {onAt(0, 60, 80)});
        for (int i = 0; i < 16; ++i) { after.push_back(s->get(kStepLevel1 + i)); after.push_back(s->get(kStepPitch1 + i)); }
        s->set(kPatMutate, 0.0f);
        const Stereo o = render(*s, 4.1, {});
        songOff();
        const std::vector<int> k = stepKinds(o.L, step, 32, lane, 8, ref);
        check(before == after && countOf(k, kPlain) == 32, "after 4 s at Pat Mutate 100 %% the 16 Level and 16 Pitch values are unchanged, and at Pat Mutate 0 the pattern plays as stored again");
        delete s;
    }
    {   // Gate: skipped steps stay closed, ratchets open 2 or 3 times
        song(120.0, {{0, true, 0.0}});
        const Stereo o = run(plus(kPat, {{kPatMode, 3.0f}, {kPatMutate, 100.0f}}), 6.1, {onAt(0, 60)});
        songOff();
        int shut = 0, twice = 0, thrice = 0;
        for (int k = 1; k < count; ++k)
        {
            const size_t n = onsets(o.L, gridAt(step, k) - 2, gridAt(step, k + 1) - 8, 8).size();
            shut += n == 0; twice += n == 2; thrice += n == 3;
        }
        check(shut > 0 && twice > 0 && thrice > 0, "Pat Mutate 100 %% on a Gate: %d steps stay shut, %d open twice, %d three times", shut, twice, thrice);
    }
}

// ------------------------------------------------------------------------------------------------
void patternMod()
{
    using namespace ncs;
    std::printf("\n== The Step source and the destinations Pat Gate, Pat Depth, Pat Smooth ==\n");
    const double step = gSr / 4.0;                        // 1/8 at 120 BPM
    auto play = [&](const Set& p, std::vector<Ev> ev, double len = 2.05)
    {
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(plus(kPat, {{kPatRate, kR8}}), p), len, ev);
        songOff();
        return o;
    };
    const Set levels = {{kPatLength, 4.0f}, {kStepLevel1 + 1, 50.0f}, {kStepLevel1 + 2, 25.0f}, {kStepLevel1 + 3, 0.0f}, {kPatDepth, 0.0f}};
    const Set stepPitch = slot(1, kMsStep, kMdPitch, 100.0f);
    {   // a pattern's note reads its own step's level
        const Stereo o = play(plus(plus(levels, stepPitch), {{kPatMode, 1.0f}, {kPatGate, 80.0f}}), {onAt(0, 60)});
        sameNotes("Step -> Pitch (12 st) on an Arp, Levels 100 / 50 / 25 / 0 %", stepNotes(o.L, 0, step, 8), {72, 66, 63, -1, 72, 66, 63, -1});
    }
    {   // a held note (Gate, Pat Depth 0 so the gate itself does nothing): Step moves it; Pat Smooth rounds the steps
        const Stereo hard = play(plus(plus(levels, stepPitch), {{kPatMode, 3.0f}}), {onAt(0, 60)});
        const Stereo soft = play(plus(plus(levels, stepPitch), {{kPatMode, 3.0f}, {kPatSmooth, 100.0f}}), {onAt(0, 60)});
        sameNotes("Step -> Pitch on a held note under a Gate", stepNotes(hard.L, 0, step, 8, 0.5, 0.9), {72, 66, 63, 60, 72, 66, 63, 60});
        const double early = pitchAt(soft.L, (int)(4.05 * step), (int)(4.2 * step)), jump = pitchAt(hard.L, (int)(4.05 * step), (int)(4.2 * step));
        check(std::fabs(jump - 72.0) < 0.2 && early > 60.5 && early < 70.0, "Pat Smooth 100 %% rounds the Step source: just after step 1 the pitch is at %.1f (without: %.1f)", early, jump);
    }
    {   // Pat Gate as a destination: Macro 1 at 100 % with a -50 % route shortens the notes from 80 % to 30 %
        const Set arp = plus({{kPatMode, 1.0f}, {kPatGate, 80.0f}}, route(1, 0, kMdPatGate, -50.0f));
        double share[2];
        for (int m = 0; m < 2; ++m)
        {
            const Stereo o = play(plus(arp, {{kMacro1, m ? 100.0f : 0.0f}}), {onAt(0, 60)}, 1.05);
            const std::vector<int> on = onsets(o.L);
            share[m] = on.size() < 3 ? 0.0 : (double)soundLen(o.L, on[0]) / step;
        }
        check(std::fabs(share[0] - 0.8) < 0.02 && std::fabs(share[1] - 0.3) < 0.02, "Macro 1 -> Pat Gate -50 %%: the first note lasts %.0f %% of a step at Macro 0, %.0f %% at Macro 100",
              100.0 * share[0], 100.0 * share[1]);
    }
    {   // Pat Depth and Pat Smooth as destinations, on a Gate
        const Set gate = {{kPatMode, 3.0f}, {kPatDepth, 0.0f}};
        auto closed = [&](const Stereo& o) { return rmsAt(o.L, (int)(3.6 * step), (int)(3.9 * step)); };
        const Stereo off = play(plus(gate, slot(1, kMsMW, kMdPatDepth, 100.0f)), {onAt(0, 60)});
        const Stereo up = play(plus(gate, slot(1, kMsMW, kMdPatDepth, 100.0f)), {cc(0.0, 1, 127), onAt(0, 60)});
        check(db(closed(off)) > -20.0 && db(closed(up)) < -80.0, "Mod Wheel -> Pat Depth +100 %%: wheel down the gate does nothing (%.1f dB in the closed half), wheel up it closes (%.1f dB)",
              db(closed(off)), db(closed(up)));
        const Set g2 = plus({{kPatMode, 3.0f}}, route(2, 0, kMdPatSmooth, 100.0f));
        const Stereo hard = play(plus(g2, {{kMacro2, 0.0f}}), {onAt(0, 60)}), soft = play(plus(g2, {{kMacro2, 100.0f}}), {onAt(0, 60)});
        auto quarter = [&](const Stereo& o) { return rmsAt(o.L, (int)(3.2 * step), (int)(3.3 * step)); };
        check(db(quarter(soft)) < db(quarter(hard)) - 3.0, "Macro 2 -> Pat Smooth +100 %%: the gate's edges turn into slopes (a quarter into a step: %.1f dB against %.1f dB)",
              db(quarter(soft)), db(quarter(hard)));
    }
}
