// NoctoSynth engine checks, Phase 4 (the pattern engine), part 1. Included by engine_check.cpp,
// inside its unnamed namespace, after phase3_demos.h.
//
//   patternClock      every step starts on its own sample: 3 tempos, the pattern's own clock and the
//                     song position, blocks of 32 / 128 / 512 and mixed; other rates; Swing; a key that
//                     arrives just after a step
//   patternNotes      Arp orders and octaves, Level (rests, accents) and Pitch per step, Pat Length,
//                     Seq (transposed by the key, chords), Pat Smooth as a glide, Pat Gate as note length
//   patternGate       Pattern = Gate: depth, length, step levels, smooth edges, the Halo rings on, noise
//   patternTransport  start in the middle of a song, loop, stop
// Part 2 (phase4_keys.h): keys and Pat Hold, stuck notes, Pat Mutate, the Step source and the Pat
// destinations.

// A sine that ends at once: between two pattern notes the output is exactly zero, so the first
// sample of every note can be found.
const Set kPat = {{ncs::kWaveA, kSine}, {ncs::kAmpA, 1.0f}, {ncs::kAmpD, 100.0f}, {ncs::kAmpS, 100.0f}, {ncs::kAmpR, 1.0f}};
const float kR8 = 5.0f, kR16 = 8.0f, kR32 = 10.0f;        // Pat Rate choices 1/8, 1/16, 1/32
Ev onAt(int sample, int key, int vel = 100) { return {sample, mpc::MidiEvent::noteOn(0, key, vel)}; }
Ev offAt(int sample, int key) { return {sample, mpc::MidiEvent::noteOff(0, key)}; }
void chordOn(std::vector<Ev>& ev, int sample, std::initializer_list<int> keys, int vel = 100) { for (int k : keys) ev.push_back(onAt(sample, k, vel)); }
void chordOff(std::vector<Ev>& ev, int sample, std::initializer_list<int> keys) { for (int k : keys) ev.push_back(offAt(sample, k)); }

// The transport during render(): a list of stretches, each stopped or playing from a song position.
// A new stretch starts on a block edge, as on the MPC.
struct Seg { int from; bool playing; double ppq; };
void song(double bpm, std::vector<Seg> segs)
{
    gCuts.clear();
    for (const Seg& g : segs) gCuts.push_back(g.from);
    gTransport = [bpm, segs](int pos, mpc::Transport& t)
    {
        const Seg* s = &segs[0];
        for (const Seg& g : segs) if (pos >= g.from) s = &g;
        t.valid = t.tempoValid = t.ppqValid = true;
        t.bpm = bpm;
        t.playing = s->playing;
        t.ppqPos = s->ppq + (s->playing ? (double)(pos - s->from) / gSr * bpm / 60.0 : 0.0);
    };
}
void songOff() { gTransport = nullptr; gCuts.clear(); }

double stepSamples(double bpm, double beats) { return (double)gSr * 60.0 / bpm * beats; }
// The sample step k starts on (the first sample at or after its exact time), counted from the clock's zero.
int gridAt(double step, long k, double swing = 0.0) { return (int)std::ceil(((double)k + ((k & 1) ? swing : 0.0)) * step - 1e-6); }

// Where sound starts after silence (at least `quiet` zero samples).
std::vector<int> onsets(const std::vector<float>& x, int from = 0, int to = -1, int quiet = 16)
{
    std::vector<int> r;
    const int end = to < 0 ? (int)x.size() : std::min(to, (int)x.size());
    int silent = quiet;
    for (int i = std::max(0, from); i < end; ++i)
    {
        if (std::fabs(x[(size_t)i]) > 1e-12f) { if (silent >= quiet) r.push_back(i); silent = 0; }
        else ++silent;
    }
    return r;
}
// How long the sound that starts at `from` lasts (samples until `quiet` zero samples follow).
int soundLen(const std::vector<float>& x, int from, int quiet = 16)
{
    int last = from, silent = 0;
    for (int i = from; i < (int)x.size() && silent < quiet; ++i)
    {
        if (std::fabs(x[(size_t)i]) > 1e-12f) { last = i; silent = 0; }
        else ++silent;
    }
    return last - from + 1;
}
double rmsAt(const std::vector<float>& x, int a, int b) { return rms(x, (double)a / gSr, (double)b / gSr); }
// The pitch between samples a and b as a MIDI note (fractional), or -1 if it is silent there.
double pitchAt(const std::vector<float>& x, int a, int b)
{
    if (rmsAt(x, a, b) < 1e-3) return -1.0;
    const double hz = zeroCrossHz(x, (double)a / gSr, (double)b / gSr);
    return hz > 0.0 ? 69.0 + 12.0 * std::log2(hz / 440.0) : -1.0;
}
int noteAt(const std::vector<float>& x, int a, int b) { const double p = pitchAt(x, a, b); return p < 0.0 ? -1 : (int)std::lround(p); }
// The note in each of `count` steps (-1 = silent), read between the shares a and b of the step.
std::vector<int> stepNotes(const std::vector<float>& x, int s0, double step, int count, double a = 0.2, double b = 0.7)
{
    std::vector<int> r;
    for (int k = 0; k < count; ++k) r.push_back(noteAt(x, s0 + (int)((k + a) * step), s0 + (int)((k + b) * step)));
    return r;
}
std::string listOf(const std::vector<int>& v)
{
    std::string s;
    for (int n : v) s += (s.empty() ? "" : " ") + (n < 0 ? std::string("-") : std::to_string(n));
    return s;
}
void sameNotes(const char* what, const std::vector<int>& got, const std::vector<int>& want)
{
    check(got == want, "%s: %s%s%s", what, listOf(got).c_str(), got == want ? "" : "   EXPECTED ", got == want ? "" : listOf(want).c_str());
}
bool hasTone(const std::vector<float>& x, int key, int a, int b) { return tone(x, hzOf(key), (double)a / gSr, (double)b / gSr) > 0.02; }

// ------------------------------------------------------------------------------------------------
void patternClock()
{
    using namespace ncs;
    std::printf("\n== Pattern clock: every step starts on its own sample ==\n");
    int d0 = 0;
    {   // where a plain note's first sample is, to compare with
        const Stereo o = run(kPat, 0.3, {onAt(1000, 60), offAt(5000, 60)}, {}, 128);
        const std::vector<int> on = onsets(o.L);
        d0 = on.empty() ? -9999 : on[0] - 1000;
        check(on.size() == 1 && d0 >= 0 && d0 <= 1, "reference: a plain note sent at sample 1000 is first heard at sample %d (%d onset)", 1000 + d0, (int)on.size());
    }
    const Set arp = plus(kPat, {{kPatMode, 1.0f}, {kPatGate, 25.0f}});
    // How far the onsets of a render are from the grid (worst case, samples); -1 if a step is missing or extra.
    auto gridError = [&](const Stereo& o, int s0, double step, double swing, int* steps)
    {
        const std::vector<int> on = onsets(o.L);
        size_t want = 0;
        while (s0 + gridAt(step, (long)want, swing) + d0 < (int)o.L.size() - 64) ++want;
        if (steps) *steps = (int)want;
        if (on.size() < want || on.size() > want + 1) return -1;
        int worst = 0;
        for (size_t k = 0; k < want; ++k)
        {
            const int e = on[k] - (s0 + gridAt(step, (long)k, swing) + d0);
            if (e != 0 && worst == 0) std::printf("      step %d is first heard at sample %d, expected %d\n", (int)k + 1, on[k], on[k] - e);
            worst = std::max(worst, std::abs(e));
        }
        return worst;
    };
    for (int locked = 0; locked < 2; ++locked)
        for (double bpm : {90.0, 120.0, 174.0})
        {
            const double step = stepSamples(bpm, 0.25);
            const int s0 = locked ? 0 : 1000;
            int worst = 0, steps = 0;
            for (int block : {32, 128, 512, 0})
            {
                song(bpm, {{0, locked != 0, 0.0}});
                const Stereo o = run(arp, 3.0, {onAt(s0, 60)}, {}, block);
                songOff();
                const int e = gridError(o, s0, step, 0.0, &steps);
                worst = e < 0 ? 99999 : std::max(worst, e);
            }
            check(worst == 0, "%s, %.0f BPM, 1/16 (a step is %.2f samples): %d steps in 3 s, each on its sample at blocks of 32, 128, 512 and mixed (worst error %d samples)",
                  locked ? "following the song position" : "own clock (transport stopped), key at sample 1000", bpm, step, steps, worst);
        }
    {   // other rates and Swing, following the song at 120 BPM, mixed blocks
        struct Rate { const char* name; float choice; double beats; float swing; };
        const Rate rates[] = {{"1/2", 0.0f, 2.0, 0.0f}, {"1/4T", 3.0f, 2.0 / 3.0, 0.0f}, {"1/8T", 6.0f, 1.0 / 3.0, 0.0f}, {"1/16D", 7.0f, 0.375, 0.0f},
                              {"1/32", 10.0f, 0.125, 0.0f}, {"1/16, Swing 50 %", 8.0f, 0.25, 50.0f}, {"1/8, Swing 33 %", 5.0f, 0.5, 33.0f}};
        for (const Rate& r : rates)
        {
            song(120.0, {{0, true, 0.0}});
            const Stereo o = run(plus(arp, {{kPatRate, r.choice}, {kPatSwing, r.swing}}), 3.5, {onAt(0, 60)});
            songOff();
            int steps = 0;
            const int e = gridError(o, 0, stepSamples(120.0, r.beats), r.swing * 0.01, &steps);
            check(e == 0, "Pat Rate %s at 120 BPM: %d steps on the grid (worst error %d samples)", r.name, steps, e);
        }
    }
    {   // a key just after a step still plays that step (late, ending where it would have); later it waits
        const double step = stepSamples(120.0, 0.25);
        song(120.0, {{0, true, 0.0}});
        const Stereo a = run(arp, 0.5, {onAt(500, 60)}, {}, 128);
        const Stereo b = run(arp, 0.5, {onAt(3000, 60)}, {}, 128);
        songOff();
        const std::vector<int> oa = onsets(a.L), ob = onsets(b.L);
        const int lenA = oa.empty() ? 0 : soundLen(a.L, oa[0]), endWant = (int)(0.25 * step);
        check(!oa.empty() && oa[0] == 500 + d0 && std::abs(oa[0] + lenA - endWant) < (int)(0.004 * gSr),
              "song playing, key 500 samples after a step: it plays at once (first sample %d) and ends with the step's gate (at %d, nominal %d)",
              oa.empty() ? -1 : oa[0], oa.empty() ? -1 : oa[0] + lenA, endWant);
        check(!ob.empty() && ob[0] == gridAt(step, 1) + d0, "song playing, key 3000 samples after a step: it waits for the next step (first sample %d, step 2 is at %d)",
              ob.empty() ? -1 : ob[0], gridAt(step, 1));
    }
}

// ------------------------------------------------------------------------------------------------
void patternNotes()
{
    using namespace ncs;
    std::printf("\n== Arp and Seq: what the steps play ==\n");
    const double step = gSr / 4.0;                        // 1/8 at 120 BPM
    const Set base = plus(kPat, {{kPatMode, 1.0f}, {kPatRate, kR8}, {kPatGate, 80.0f}});
    auto play = [&](const Set& more, const std::vector<Ev>& ev, int count)
    {
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(base, more), count * 0.25 + 0.05, ev);
        songOff();
        return o;
    };
    std::vector<Ev> triad;
    chordOn(triad, 0, {64, 60, 67});
    auto order = [&](float o, float oct) { return stepNotes(play({{kPatOrder, o}, {kPatOctaves, oct}}, triad, 8).L, 0, step, 8); };
    sameNotes("Arp Up, keys C E G", order(0, 1), {60, 64, 67, 60, 64, 67, 60, 64});
    sameNotes("Arp Down", order(1, 1), {67, 64, 60, 67, 64, 60, 67, 64});
    sameNotes("Arp Up-Down (the ends once)", order(2, 1), {60, 64, 67, 64, 60, 64, 67, 64});
    sameNotes("Arp Down-Up", order(3, 1), {67, 64, 60, 64, 67, 64, 60, 64});
    sameNotes("Arp Up, 2 octaves", order(0, 2), {60, 64, 67, 72, 76, 79, 60, 64});
    sameNotes("Arp Down, 2 octaves", order(1, 2), {79, 76, 72, 67, 64, 60, 79, 76});
    sameNotes("Arp Up-Down, 2 octaves", order(2, 2), {60, 64, 67, 72, 76, 79, 76, 72});
    {
        const std::vector<Ev> ev = {onAt(0, 64), onAt(gSr / 100, 60), onAt(gSr / 50, 67)};   // E, then C, then G
        sameNotes("Arp Played (E, C, G in that order)", stepNotes(play({{kPatOrder, 4.0f}}, ev, 8).L, 0, step, 8), {64, 60, 67, 64, 60, 67, 64, 60});
    }
    {
        const std::vector<int> n = stepNotes(play({{kPatOrder, 5.0f}}, triad, 24).L, 0, step, 24);
        bool in = true, repeat = false;
        int seen[3] = {0, 0, 0};
        for (size_t i = 0; i < n.size(); ++i)
        {
            const int k = n[i] == 60 ? 0 : n[i] == 64 ? 1 : n[i] == 67 ? 2 : -1;
            if (k < 0) { in = false; continue; }
            ++seen[k];
            repeat = repeat || (i > 0 && n[i] == n[i - 1]);
        }
        bool cycle = true;
        for (size_t i = 3; i < n.size(); ++i) cycle = cycle && n[i] == n[i - 3];
        check(in && !repeat && seen[0] > 2 && seen[1] > 2 && seen[2] > 2 && !cycle, "Arp Random, 24 steps: %s (only the held keys, never the same twice in a row, no fixed cycle)", listOf(n).c_str());
    }
    {
        const Stereo o = play({{kPatOrder, 6.0f}, {kPatOctaves, 2.0f}}, triad, 4);
        bool ok = true;
        for (int k = 0; k < 4; ++k)
        {
            const int a = (int)((k + 0.2) * step), b = (int)((k + 0.7) * step), up = (k & 1) ? 12 : 0;
            for (int key : {60, 64, 67}) ok = ok && hasTone(o.L, key + up, a, b) && !hasTone(o.L, key + 12 - up, a, b);
        }
        check(ok, "Arp Chord, 2 octaves: every step plays C E G together, every second step an octave up");
    }
    {   // Level: 0 = a rest (the arp does not move on), 50 % = a softer hit; Pitch adds semitones; Pat Length 4
        const Set lane = {{kPatLength, 4.0f}, {kStepLevel1 + 1, 0.0f}, {kStepLevel1 + 2, 50.0f}, {kStepPitch1 + 3, 7.0f}};
        const Stereo o = play(lane, triad, 8), flat = play(plus(lane, {{kPatDepth, 0.0f}}), triad, 8);
        sameNotes("Pat Length 4, Level 2 = 0 (a rest), Pitch 4 = +7", stepNotes(o.L, 0, step, 8), {60, -1, 64, 74, 60, -1, 64, 74});
        const int a = (int)(2.2 * step), b = (int)(2.7 * step);
        const double got = db(rmsAt(o.L, a, b)) - db(rmsAt(flat.L, a, b));
        const double want = db((0.3 + 0.7 * (50.0 / 127.0) * (50.0 / 127.0)) / (0.3 + 0.7 * (100.0 / 127.0) * (100.0 / 127.0)));
        check(std::fabs(got - want) < 0.3, "Level 3 = 50 %%: that step is %.2f dB softer than with Pat Depth 0 (velocity 100 -> 50 is %.2f dB at Amp Velocity 70 %%)", -got, -want);
        sameNotes("Pat Depth 0: the levels no longer count, the rest still rests", stepNotes(flat.L, 0, step, 8), {60, -1, 64, 74, 60, -1, 64, 74});
    }
    {   // Seq: the Pitch lane, transposed by the key; a chord plays whole on every step
        const Set seq = {{kPatMode, 2.0f}, {kPatLength, 4.0f}, {kStepPitch1 + 1, 3.0f}, {kStepPitch1 + 2, 7.0f}, {kStepPitch1 + 3, 12.0f}};
        sameNotes("Seq, Pitch 0 +3 +7 +12, key C4", stepNotes(play(seq, {onAt(0, 60)}, 8).L, 0, step, 8), {60, 63, 67, 72, 60, 63, 67, 72});
        sameNotes("Seq, the same steps on key D3", stepNotes(play(seq, {onAt(0, 50)}, 8).L, 0, step, 8), {50, 53, 57, 62, 50, 53, 57, 62});
        std::vector<Ev> ev;
        chordOn(ev, 0, {60, 67});
        const Stereo o = play(seq, ev, 4);
        bool ok = true;
        const int add[4] = {0, 3, 7, 12};
        for (int k = 0; k < 4; ++k)
            for (int key : {60, 67}) ok = ok && hasTone(o.L, key + add[k], (int)((k + 0.2) * step), (int)((k + 0.7) * step));
        check(ok, "Seq with a held chord (C4 + G4): both notes on every step, moved by the Pitch lane");
    }
    {   // Pat Smooth: the pitch glides from the step before
        const Set seq = {{kPatMode, 2.0f}, {kPatLength, 2.0f}, {kStepPitch1 + 1, 12.0f}};
        const Stereo hard = play(seq, {onAt(0, 60)}, 4), soft = play(plus(seq, {{kPatSmooth, 50.0f}}), {onAt(0, 60)}, 4);
        const int e0 = (int)(1.02 * step), e1 = (int)(1.10 * step), l0 = (int)(1.6 * step), l1 = (int)(1.78 * step);
        const double h = pitchAt(hard.L, e0, e1), s = pitchAt(soft.L, e0, e1), late = pitchAt(soft.L, l0, l1);
        check(std::fabs(h - 72.0) < 0.1 && s > 61.0 && s < 71.0 && std::fabs(late - 72.0) < 0.1,
              "Pat Smooth 50 %%: step 2 (an octave up) starts at note %.1f and arrives at %.2f; with Smooth 0 it starts at %.2f", s, late, h);
    }
    {   // Pat Gate is the length of the notes; 100 % ties the steps
        double worst = 0.0;
        char got[96] = "";
        for (float g : {25.0f, 50.0f, 75.0f})
        {
            const Stereo o = play({{kPatGate, g}}, {onAt(0, 60)}, 4);
            const std::vector<int> on = onsets(o.L);
            const double share = on.size() < 3 ? 0.0 : (double)soundLen(o.L, on[2]) / step;
            worst = std::max(worst, std::fabs(share - g * 0.01));
            std::snprintf(got + std::strlen(got), sizeof(got) - std::strlen(got), " %.0f %% -> %.1f %%", g, 100.0 * share);
        }
        check(worst < 0.02, "Pat Gate, sounding share of a step:%s", got);
        const Stereo tie = play({{kPatGate, 100.0f}}, {onAt(0, 60), onAt(0, 67)}, 6);
        const Stereo leg = play({{kPatGate, 100.0f}, {kVoiceMode, (float)kLegato}}, {onAt(0, 60), onAt(0, 67)}, 6);
        const Stereo half = play({{kPatGate, 50.0f}, {kVoiceMode, (float)kLegato}}, {onAt(0, 60), onAt(0, 67)}, 6);
        sameNotes("Pat Gate 100 %, Poly: the steps touch (C G C G ...)", stepNotes(tie.L, 0, step, 6), {60, 67, 60, 67, 60, 67});
        // Legato: tied steps slide without a new attack, so the level never dips at a step
        double dipLeg = 1e9, dipHalf = 1e9;
        for (int k = 1; k < 6; ++k)
        {
            dipLeg = std::min(dipLeg, rmsAt(leg.L, (int)(k * step) - 250, (int)(k * step) + 250));
            dipHalf = std::min(dipHalf, rmsAt(half.L, (int)(k * step) - 80, (int)(k * step) - 8));   // just before the step
        }
        if (onsets(tie.L).size() != 1 || onsets(leg.L).size() != 1 || dipHalf >= 1e-6)
            std::printf("      tied Poly heard at %s; tied Legato heard at %s (notes %s); Legato at Pat Gate 50 %%: %.1f dB at the steps\n", listOf(onsets(tie.L)).c_str(),
                        listOf(onsets(leg.L)).c_str(), listOf(stepNotes(leg.L, 0, step, 6)).c_str(), db(dipHalf));
        check(onsets(tie.L).size() == 1 && onsets(leg.L).size() == 1 && db(dipLeg) > db(rmsAt(leg.L, (int)(0.3 * step), (int)(0.7 * step))) - 1.5 && dipHalf < 1e-6 &&
              stepNotes(leg.L, 0, step, 6) == std::vector<int>({60, 67, 60, 67, 60, 67}),
              "Pat Gate 100 %% ties the steps (no silence between them); in Voice Mode Legato they slide (level at the step changes %.1f dB of the note's; at Pat Gate 50 %% it is silent there)",
              db(dipLeg) - db(rmsAt(leg.L, (int)(0.3 * step), (int)(0.7 * step))));
    }
}

// ------------------------------------------------------------------------------------------------
void patternGate()
{
    using namespace ncs;
    std::printf("\n== Pattern = Gate ==\n");
    const double step = gSr / 4.0;                        // 1/8 at 120 BPM
    const Set base = plus(kPat, {{kPatMode, 3.0f}, {kPatRate, kR8}});
    auto play = [&](const Set& more, double len = 2.05, int block = 0, int key = 60)
    {
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(base, more), len, {onAt(0, key)}, {}, block);
        songOff();
        return o;
    };
    auto open = [&](const Stereo& o, int k) { return rmsAt(o.L, (int)((k + 0.10) * step), (int)((k + 0.40) * step)); };
    auto closed = [&](const Stereo& o, int k) { return rmsAt(o.L, (int)((k + 0.60) * step), (int)((k + 0.90) * step)); };
    const Stereo plain = play({{kPatMode, 0.0f}});
    const double full = open(plain, 2);
    {
        const Stereo o = play({});
        const Stereo half = play({{kPatDepth, 50.0f}});
        const Stereo lvl = play({{kStepLevel1 + 1, 50.0f}});
        check(std::fabs(db(open(o, 2)) - db(full)) < 0.1 && closed(o, 2) == 0.0,
              "Pat Gate 50 %%, Pat Depth 100 %%: the first half of a step is at full level (%.2f dB), the second half is silent (%.1f dB)",
              db(open(o, 2)) - db(full), db(closed(o, 2)));
        check(std::fabs(db(closed(half, 2)) - db(full) + 6.02) < 0.1, "Pat Depth 50 %%: the gate closes to %.2f dB", db(closed(half, 2)) - db(full));
        check(std::fabs(db(open(lvl, 1)) - db(full) + 6.02) < 0.1 && std::fabs(db(open(lvl, 2)) - db(full)) < 0.1,
              "Level 2 = 50 %%: step 2 opens to %.2f dB, step 3 to %.2f dB", db(open(lvl, 1)) - db(full), db(open(lvl, 2)) - db(full));
        const double kink = maxKink(o.L, 0.1, 2.0), amp = peak(plain);
        check(kink < 0.05 * amp, "Pat Smooth 0: the edges are 1.5 ms ramps, largest kink %.4f (a hard cut of this note would be about %.2f)", kink, amp);
    }
    {   // the edges land on the step, whatever the block size
        int worst = 0;
        for (int block : {32, 128, 512, 0})
        {
            const std::vector<int> on = onsets(play({}, 2.05, block).L);
            if (on.size() != 9) { worst = 99999; break; }
            for (size_t k = 1; k < on.size(); ++k) worst = std::max(worst, std::abs(on[k] - gridAt(step, (long)k)));
        }
        check(worst <= 1, "the gate opens on the step's sample at blocks of 32, 128, 512 and mixed (worst error %d sample)", worst);
    }
    {
        const Stereo o = play({{kPatSmooth, 100.0f}}), tie = play({{kPatGate, 100.0f}});
        const double mid = rmsAt(o.L, (int)(2.20 * step), (int)(2.30 * step));
        double lo = 1e9;
        for (double t = 0.3; t < 1.9; t += 0.02) lo = std::min(lo, rms(tie.L, t, t + 0.1));
        check(db(mid) - db(full) < -3.0 && db(mid) - db(full) > -12.0 && maxKink(o.L, 0.1, 2.0) < 0.3 * maxKink(play({}).L, 0.1, 2.0),
              "Pat Smooth 100 %%: the gate opens over half a step (a quarter of a step in it is at %.1f dB), kinks %.0f %% of the hard gate's",
              db(mid) - db(full), 100.0 * maxKink(o.L, 0.1, 2.0) / maxKink(play({}).L, 0.1, 2.0));
        check(std::fabs(db(lo) - db(full)) < 0.1, "Pat Gate 100 %%: the gate never closes (lowest level %.2f dB)", db(lo) - db(full));
    }
    {   // after the voices, before the Halo: the Halo rings on while the gate is closed
        const Stereo o = play({{kHaloMix, 50.0f}, {kHaloDecay, 3.0f}});
        check(db(closed(o, 3)) > -60.0 && db(closed(o, 3)) < db(open(o, 3)) - 3.0, "with the Halo on, the closed half of a step still rings (%.1f dB; open %.1f dB): the gate sits before the Halo and the FX",
              db(closed(o, 3)), db(open(o, 3)));
        song(120.0, {{0, false, 0.0}});
        const Stereo n = run(plus(kNoiseOnly, {{kPatMode, 3.0f}, {kPatRate, kR8}}), 2.05, {onAt(0, 0, 127)});
        songOff();
        check(db(open(n, 3)) > -50.0 && closed(n, 3) == 0.0, "the noise layer is gated with the voices (open %.1f dB, closed %.1f dB)", db(open(n, 3)), db(closed(n, 3)));
    }
    {   // Pat Hold keeps the notes; a key is not needed for the clock once the song plays
        song(120.0, {{0, false, 0.0}});
        const Stereo o = run(plus(base, {{kPatHold, 1.0f}}), 3.0, {onAt(0, 60), offAt(gSr / 10, 60), onAt(2 * gSr, 67), offAt(2 * gSr + gSr / 10, 67)});
        songOff();
        check(noteAt(o.L, (int)(6.1 * step), (int)(6.4 * step)) == 60 && noteAt(o.L, (int)(10.1 * step), (int)(10.4 * step)) == 67 && !hasTone(o.L, 60, (int)(10.1 * step), (int)(10.4 * step)),
              "Gate with Pat Hold: the note sounds on after the key is let go, and a new key replaces it");
    }
}

// ------------------------------------------------------------------------------------------------
void patternTransport()
{
    using namespace ncs;
    std::printf("\n== Pattern and the transport: start, loop, stop ==\n");
    // A Seq whose step n plays n - 1 semitones above the key: the note says which step is playing.
    Set lane = plus(kPat, {{kPatMode, 2.0f}, {kPatGate, 40.0f}});
    for (int i = 0; i < 16; ++i) lane.push_back({kStepPitch1 + i, (float)i});
    const double step = stepSamples(120.0, 0.25), spb = stepSamples(120.0, 1.0);
    const int d0 = 0;
    auto notesAt = [&](const Stereo& o, const std::vector<int>& starts)
    {
        std::vector<int> r;
        for (int s : starts) r.push_back(noteAt(o.L, s + (int)(0.05 * step), s + (int)(0.35 * step)) - 60);
        return r;
    };
    {   // stopped (own clock from step 1), then the song starts in the middle of a step at beat 8.3
        const int s1 = (int)(0.6 * gSr);
        song(120.0, {{0, false, 0.0}, {s1, true, 8.3}});
        const Stereo o = run(lane, 1.6, {onAt(0, 60)});
        songOff();
        std::vector<int> want, steps;
        for (int k = 0; gridAt(step, k) + (int)(0.45 * step) < s1; ++k) { want.push_back(gridAt(step, k)); steps.push_back(k % 16); }
        const size_t before = want.size();
        want.push_back(s1); steps.push_back(33 % 16);                     // beat 8.3 is inside step 34 (it began at 8.25): it plays at once
        for (int k = 34; ; ++k)
        {
            const int s = s1 + (int)std::ceil((k * 0.25 - 8.3) * spb - 1e-6);
            if (s > (int)o.L.size() - (int)step) break;
            want.push_back(s); steps.push_back(k % 16);
        }
        std::vector<int> on = onsets(o.L);
        if (on.size() == want.size() + 1) on.pop_back();                 // the last one has no room to be read
        int worst = on.size() == want.size() ? 0 : 99999;
        for (size_t i = 0; i < on.size() && i < want.size(); ++i) worst = std::max(worst, std::abs(on[i] - want[i] - d0));
        if (worst > 1) std::printf("      heard at %s\n      expected %s\n", listOf(on).c_str(), listOf(want).c_str());
        check(worst <= 1 && notesAt(o, want) == steps,
              "stopped: %d steps on the pattern's own clock from step 1; song started at beat 8.3: the pattern jumps to the song's grid (steps %s, worst error %d sample)",
              (int)before, listOf(std::vector<int>(steps.begin() + (long)before, steps.end())).c_str(), worst);
    }
    for (int pass = 0; pass < 2; ++pass)
    {   // a 2-beat loop; then a loop that ends in the middle of a step (1.9 beats)
        const int loop = pass == 0 ? (int)(2.0 * spb) : (int)(1.9 * spb);
        song(120.0, {{0, true, 0.0}, {loop, true, 0.0}, {2 * loop, true, 0.0}});
        const Stereo o = run(lane, 3.0 * loop / (double)gSr, {onAt(0, 60)});
        songOff();
        std::vector<int> want, steps;
        for (int p = 0; p < 3; ++p)
            for (int k = 0; gridAt(step, k) < loop; ++k) { want.push_back(p * loop + gridAt(step, k)); steps.push_back(k); }
        want.pop_back(); steps.pop_back();                               // the last one has no room to be read
        std::vector<int> on = onsets(o.L);
        if (on.size() == want.size() + 1) on.pop_back();
        int worst = on.size() == want.size() ? 0 : 99999;
        for (size_t i = 0; i < on.size() && i < want.size(); ++i) worst = std::max(worst, std::abs(on[i] - want[i] - d0));
        check(worst <= 1 && notesAt(o, want) == steps, "loop of %s beats, 3 passes: every pass starts at step 1 on the loop's first sample and plays the same steps (%d steps, worst error %d sample)",
              pass == 0 ? "2" : "1.9", (int)want.size(), worst);
    }
    {   // the song stops while a key is held: the pattern carries on from step 1 on its own clock
        const int s1 = (int)(0.59 * gSr);
        song(120.0, {{0, true, 0.0}, {s1, false, 0.0}});
        const Stereo o = run(lane, 1.3, {onAt(0, 60)});
        songOff();
        const std::vector<int> on = onsets(o.L, s1 - 8);
        std::vector<int> want;
        for (int k = 0; k < 4; ++k) want.push_back(s1 + gridAt(step, k));
        int worst = on.size() >= 4 ? 0 : 99999;
        for (size_t i = 0; i < 4 && i < on.size(); ++i) worst = std::max(worst, std::abs(on[i] - want[i]));
        check(worst <= 1 && notesAt(o, want) == std::vector<int>({0, 1, 2, 3}), "song stopped with a key held: the pattern restarts at step 1 on the stop's sample (worst error %d sample)", worst);
    }
    {   // the song stops while Pat Hold is holding the keys: silence, nothing stuck
        const int s1 = (int)(1.0 * gSr);
        NoctoSynth* s = blank(plus(lane, {{kPatHold, 1.0f}, {kAmpR, 30.0f}}));
        song(120.0, {{0, true, 0.0}, {s1, false, 0.0}});
        std::vector<float> tr;
        gTrack = &tr; gTrackIndex = kDStep;
        const Stereo o = render(*s, 1.8, {onAt(0, 60), offAt(gSr / 5, 60)});
        gTrack = nullptr;
        songOff();
        float tail = 0.0f, top = 0.0f;
        for (size_t i = (size_t)(1.2 * gSr); i < o.L.size(); ++i) tail = std::max(tail, std::fabs(o.L[i]));
        for (float v : tr) top = std::max(top, v);
        check(onsets(o.L, gSr / 2, s1).size() == 4 && tail == 0.0f && s->get(kDVoices) == 0.0f && tr.back() == 0.0f && top >= 7.0f,
              "song stopped while Pat Hold held the key: the pattern stops with it (4 steps in the last half second before, then silence, 0 voices, Step Now back to 0)");
        delete s;
    }
}

#include "phase4_keys.h"
