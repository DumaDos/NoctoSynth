// NoctoSynth Phase 5: the click check (DESIGN.md section 7, "m8check"), state round trips, load
// times and automation. Included by engine_check.cpp, inside its unnamed namespace, after
// phase5_reverb.h.
//
//   engine_check <outdir> sr=44100 clicks
//
// The plugin is driven through the entry points the MPC uses (internalProcess with VST MIDI events,
// setProgram, setNormalised, internalSaveState / internalLoadState), so the framework's "reset()
// before the next block after a load" path runs too. Scenes that need the song's transport call
// process() directly, like the other checks.
//
// Click measure (the same as SynthSike's m8check): the mono output is high-passed (4th order at
// 6 kHz) and its RMS taken over 64-sample windows. "burst" is the loudest window from 2 ms before to
// 25 ms after an event; "ref" is the loudest window of the steady sound before (60 .. 5 ms) and after
// (40 .. 120 ms) it. A click is a burst more than 6 dB over ref and above -70 dBFS. The source is a
// held sine chord (A2, E3, A3), which has almost nothing above 6 kHz, so a click stands out by tens
// of dB.

struct Rig5
{
    NoctoSynth* s = nullptr;
    int block;
    Stereo o;
    std::vector<Ev> evs;
    bool viaHost = true;                                  // false: process() with the song()'s transport

    explicit Rig5(int blk = 128, int program = 0) : block(blk)
    {
        s = new NoctoSynth();
        s->internalSetSampleRate((double)gSr);            // the MPC's order: rate, block size, program 0, resume
        s->internalSetBlockSize(block);
        s->setProgram(program);
        s->internalResume();
    }
    ~Rig5() { delete s; }
    Rig5(const Rig5&) = delete;

    // Every sound parameter at its default (no program's routes), like blank(); Volume -6 dB.
    void init(const Set& p = {})
    {
        for (int i = 0; i < ncs::kNumProgramParams; ++i) s->set(i, s->param(i).def);
        s->set(ncs::kVolume, -6.0f);
        for (const auto& kv : p) s->set(kv.first, kv.second);
    }
    void set(int p, float plain) { s->set(p, plain); }
    void on(double t, int key, int vel = 100) { evs.push_back({(int)(t * gSr), mpc::MidiEvent::noteOn(0, key, vel)}); }
    void off(double t, int key) { evs.push_back({(int)(t * gSr), mpc::MidiEvent::noteOff(0, key)}); }
    // A held sine chord (A2, E3, A3): low notes, so the sound has nothing above 6 kHz.
    void sineChord(double t)
    {
        set(ncs::kWaveA, 6.0f); set(ncs::kAmpVel, 0.0f); set(ncs::kAmpS, 100.0f); set(ncs::kAmpA, 5.0f); set(ncs::kAmpR, 200.0f);
        on(t, 45); on(t, 52); on(t, 57);
    }
    void chordOff(double t) { off(t, 45); off(t, 52); off(t, 57); }

    void runTo(double t)
    {
        const int target = (int)(t * gSr + 0.5);
        std::vector<VstMidiEvent> me;
        std::vector<char> storage;
        mpc::MidiEvent blockEv[128];
        while ((int)o.L.size() < target)
        {
            const int pos = (int)o.L.size();
            int n = std::min(block, target - pos);
            for (int c : gCuts) if (c > pos && c < pos + n) n = c - pos;
            float bl[1024] = {}, br[1024] = {};
            float* outs[2] = {bl, br};
            if (viaHost)
            {
                me.clear();
                for (const Ev& e : evs)
                    if (e.at >= pos && e.at < pos + n)
                    {
                        VstMidiEvent m{};
                        m.type = kVstMidiType; m.byteSize = sizeof(m); m.deltaFrames = e.at - pos;
                        for (int k = 0; k < 3; ++k) m.midiData[k] = (char)e.e.data[k];
                        me.push_back(m);
                    }
                if (!me.empty())
                {
                    storage.assign(sizeof(VstEvents) + sizeof(VstEvent*) * me.size(), 0);
                    VstEvents* ve = reinterpret_cast<VstEvents*>(storage.data());
                    ve->numEvents = (VstInt32)me.size();
                    for (size_t i = 0; i < me.size(); ++i) ve->events[i] = reinterpret_cast<VstEvent*>(&me[i]);
                    s->internalAddMidi(ve);
                }
                s->internalProcess(nullptr, outs, n);
            }
            else
            {
                int ne = 0;
                for (const Ev& e : evs)
                    if (e.at >= pos && e.at < pos + n && ne < 128) { blockEv[ne] = e.e; blockEv[ne].sampleOffset = e.at - pos; ++ne; }
                mpc::ProcessContext ctx;
                ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = n;
                ctx.midi = blockEv; ctx.numMidiEvents = ne; ctx.sampleRate = gSr;
                if (gTransport) gTransport(pos, ctx.transport);
                s->process(ctx);
            }
            for (int i = 0; i < n; ++i)
            {
                if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) { ++o.bad; bl[i] = br[i] = 0.0f; }
                o.L.push_back(bl[i]); o.R.push_back(br[i]);
            }
        }
    }
};

struct Biquad5
{
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    static Biquad5 highpass(double fc, double q)
    {
        const double w = 2.0 * 3.141592653589793 * fc / gSr, al = std::sin(w) / (2.0 * q), c = std::cos(w), a0 = 1.0 + al;
        Biquad5 b; b.b0 = (1.0 + c) / 2.0 / a0; b.b1 = -(1.0 + c) / a0; b.b2 = b.b0; b.a1 = -2.0 * c / a0; b.a2 = (1.0 - al) / a0;
        return b;
    }
};

// HF envelope: 64-sample RMS windows every 16 samples, in dBFS, of the high-passed mono signal.
struct HfEnv
{
    std::vector<float> dbs;
    static constexpr int kHop = 16, kWin = 64;
    explicit HfEnv(const Stereo& o)
    {
        Biquad5 h1 = Biquad5::highpass(6000.0, 0.5412), h2 = Biquad5::highpass(6000.0, 1.3066);
        std::vector<double> sq(o.L.size());
        for (size_t i = 0; i < o.L.size(); ++i) { const double y = h2.run(h1.run(0.5 * (o.L[i] + o.R[i]))); sq[i] = y * y; }
        for (size_t i = 0; i + kWin <= sq.size(); i += kHop)
        {
            double s = 0.0;
            for (int k = 0; k < kWin; ++k) s += sq[i + (size_t)k];
            dbs.push_back((float)(10.0 * std::log10(s / kWin + 1e-30)));
        }
    }
    float maxIn(double t0, double t1) const
    {
        float m = -300.0f;
        for (int i = std::max(0, (int)(t0 * gSr / kHop)); i < (int)dbs.size() && i < (int)(t1 * gSr / kHop); ++i) m = std::max(m, dbs[(size_t)i]);
        return m;
    }
    // Windows that stand out of their surroundings (a tick in a moving sound): more than `over` dB
    // above everything 5 .. 40 ms before and after, and above -70 dBFS.
    int spikes(double t0, double t1, float over, float* worst = nullptr) const
    {
        int n = 0; float w = -300.0f;
        const double hop = (double)kHop / gSr;
        for (double t = t0; t < t1; t += hop)
        {
            const float v = maxIn(t, t + hop);
            const float around = std::max(maxIn(t - 0.040, t - 0.005), maxIn(t + 0.005, t + 0.040));
            if (v > -70.0f) w = std::max(w, v - around);
            if (v > -70.0f && v - around > over) { ++n; t += 0.040; }
        }
        if (worst) *worst = w;
        return n;
    }
};

int gClicks = 0, gClickEvents = 0;
float gClickWorst = -300.0f;
std::string gClickWorstName;
bool gClickVerbose = false;

// Judges the events (times in seconds) of a finished scene.
void judge(const char* name, const Rig5& r, const std::vector<double>& events)
{
    HfEnv hf(r.o);
    for (size_t k = 0; k < events.size(); ++k)
    {
        const double e = events[k];
        const float burst = hf.maxIn(e - 0.002, e + 0.025);
        const float ref = std::max(hf.maxIn(e - 0.060, e - 0.005), hf.maxIn(e + 0.040, e + 0.120));
        const bool click = (burst - ref > 6.0f && burst > -70.0f) || r.o.bad;
        ++gClickEvents;
        if (burst > -70.0f && burst - ref > gClickWorst) { gClickWorst = burst - ref; gClickWorstName = name; }
        if (click) ++gClicks;
        if (click || gClickVerbose)
            std::printf("%s %-52s ev%zu t=%5.2fs  block %3d  HF burst %6.1f  ref %6.1f  %s\n", click ? "CLICK" : "     ", name, k + 1, e, r.block, burst, ref, click ? "<<<" : "ok");
    }
}

// One group of scenes ends with one PASS / FAIL line.
void clickGroup(const char* what, const std::function<void()>& body)
{
    const int c0 = gClicks, e0 = gClickEvents;
    gClickWorst = -300.0f; gClickWorstName.clear();
    body();
    check(gClicks == c0, "%s: %d events, %d clicks; the largest burst over the steady sound is %.1f dB (%s)",
          what, gClickEvents - e0, gClicks - c0, (double)gClickWorst, gClickWorstName.empty() ? "nothing above -70 dBFS anywhere" : gClickWorstName.c_str());
}

// A knob thrown from one value to another at 1.0 s and back at 1.8 s under the held sine chord.
struct Jump { const char* name; Set pre; int p; float a, b; double echo; };

void jumpScene(const Jump& j, int block)
{
    Rig5 r(block);
    r.init(j.pre);
    r.set(j.p, j.a);
    r.sineChord(0.2);
    r.runTo(1.0);
    r.set(j.p, j.b);
    r.runTo(1.8);
    r.set(j.p, j.a);
    r.runTo(2.7);
    std::vector<double> ev = {1.0, 1.8};
    if (j.echo > 0.0) { ev.push_back(1.0 + j.echo); ev.push_back(1.8 + j.echo); }     // where the first echo arrives
    judge(j.name, r, ev);
}

void fxClicks()
{
    using namespace ncs;
    std::printf("\n== Clicks: every FX stage and mode switched while a sine chord sounds (at blocks of 32, 128 and 512) ==\n");
    const double eT = 0.375;                               // 1/8D at 120 BPM, the default Delay Time
    const Set dl = {{kDelayMix, 50.0f}, {kDelayFeedback, 60.0f}};
    const Set rv = {{kReverbMix, 50.0f}};
    const Set wide = {{kEnsMix, 50.0f}};
    const std::vector<Jump> drive = {
        {"Drive 0 <> 60 % (Tape)", {{kDriveType, 0.0f}}, kDrive, 0, 60, 0}, {"Drive 0 <> 60 % (Tube)", {{kDriveType, 1.0f}}, kDrive, 0, 60, 0},
        {"Drive 0 <> 60 % (Hard)", {{kDriveType, 2.0f}}, kDrive, 0, 60, 0}, {"Drive 0 <> 60 % (Fold)", {{kDriveType, 3.0f}}, kDrive, 0, 60, 0},
        {"Drive 0 <> 100 % (Fold)", {{kDriveType, 3.0f}}, kDrive, 0, 100, 0},
        {"Drive Type Tape <> Tube", {{kDrive, 60.0f}}, kDriveType, 0, 1, 0}, {"Drive Type Tube <> Hard", {{kDrive, 60.0f}}, kDriveType, 1, 2, 0},
        {"Drive Type Hard <> Fold", {{kDrive, 60.0f}}, kDriveType, 2, 3, 0}, {"Drive Type Fold <> Tape", {{kDrive, 60.0f}}, kDriveType, 3, 0, 0},
        {"Drive Mix 100 <> 0 % (Fold)", {{kDrive, 60.0f}, {kDriveType, 3.0f}}, kDriveMix, 100, 0, 0},
        {"Drive Tone -100 <> +100", {{kDrive, 60.0f}}, kDriveTone, -100, 100, 0},
        {"Bits 24 <> 8", {}, kLofiBits, 24, 8, 0}, {"Sample Rate off <> 6 kHz", {}, kLofiRate, 48000, 6000, 0},
        {"Wow/Flutter 0 <> 100 %", {}, kLofiWow, 0, 100, 0}, {"Lofi Noise 0 <> 60 %", {}, kLofiNoise, 0, 60, 0},
    };
    const std::vector<Jump> ens = {
        {"Ens Mix 0 <> 60 % (Chorus)", {{kEnsMode, 0.0f}}, kEnsMix, 0, 60, 0}, {"Ens Mix 0 <> 60 % (Ensemble)", {{kEnsMode, 1.0f}}, kEnsMix, 0, 60, 0},
        {"Ens Mix 0 <> 60 % (Flanger)", {{kEnsMode, 2.0f}}, kEnsMix, 0, 60, 0}, {"Ens Mix 0 <> 60 % (Dimension)", {{kEnsMode, 3.0f}}, kEnsMix, 0, 60, 0},
        {"Ens Mix 0 <> 100 % (Flanger)", {{kEnsMode, 2.0f}}, kEnsMix, 0, 100, 0},
        {"Ens Mode Chorus <> Ensemble", {{kEnsMix, 60.0f}}, kEnsMode, 0, 1, 0}, {"Ens Mode Ensemble <> Flanger", {{kEnsMix, 60.0f}}, kEnsMode, 1, 2, 0},
        {"Ens Mode Flanger <> Dimension", {{kEnsMix, 60.0f}}, kEnsMode, 2, 3, 0}, {"Ens Mode Dimension <> Chorus", {{kEnsMix, 60.0f}}, kEnsMode, 3, 0, 0},
        {"Ens Rate 0.05 <> 5 Hz (Chorus)", {{kEnsMix, 60.0f}}, kEnsRate, 0.05f, 5, 0}, {"Ens Rate 0.05 <> 5 Hz (Ensemble)", {{kEnsMix, 60.0f}, {kEnsMode, 1.0f}}, kEnsRate, 0.05f, 5, 0},
        {"Ens Rate 0.05 <> 5 Hz (Flanger)", {{kEnsMix, 60.0f}, {kEnsMode, 2.0f}}, kEnsRate, 0.05f, 5, 0}, {"Ens Rate 0.05 <> 5 Hz (Dimension)", {{kEnsMix, 60.0f}, {kEnsMode, 3.0f}}, kEnsRate, 0.05f, 5, 0},
        {"Ens Depth 0 <> 100 % (Chorus)", {{kEnsMix, 60.0f}}, kEnsDepth, 0, 100, 0}, {"Ens Depth 0 <> 100 % (Ensemble)", {{kEnsMix, 60.0f}, {kEnsMode, 1.0f}}, kEnsDepth, 0, 100, 0},
        {"Ens Depth 0 <> 100 % (Flanger)", {{kEnsMix, 60.0f}, {kEnsMode, 2.0f}}, kEnsDepth, 0, 100, 0}, {"Ens Depth 0 <> 100 % (Dimension)", {{kEnsMix, 60.0f}, {kEnsMode, 3.0f}}, kEnsDepth, 0, 100, 0},
    };
    const std::vector<Jump> delay = {
        {"Delay Mix 0 <> 50 % (Ping-pong)", {{kDelayFeedback, 60.0f}, {kDelayMode, 0.0f}}, kDelayMix, 0, 50, eT},
        {"Delay Mix 0 <> 50 % (Stereo)", {{kDelayFeedback, 60.0f}, {kDelayMode, 1.0f}}, kDelayMix, 0, 50, eT},
        {"Delay Mix 0 <> 50 % (Tape)", {{kDelayFeedback, 60.0f}, {kDelayMode, 2.0f}}, kDelayMix, 0, 50, eT},
        {"Delay Mix 0 <> 50 % (Diffuse)", {{kDelayFeedback, 60.0f}, {kDelayMode, 3.0f}}, kDelayMix, 0, 50, eT},
        {"Delay Mix 50 <> 100 %", dl, kDelayMix, 50, 100, 0},
        {"Delay Mode Ping-pong <> Stereo", dl, kDelayMode, 0, 1, eT}, {"Delay Mode Stereo <> Tape", dl, kDelayMode, 1, 2, eT},
        {"Delay Mode Tape <> Diffuse", dl, kDelayMode, 2, 3, eT}, {"Delay Mode Diffuse <> Ping-pong", dl, kDelayMode, 3, 0, eT},
        {"Delay Time 1/8D <> 1/4", dl, kDelayTime, 6, 8, 0}, {"Delay Time 1/8D <> 1/32 (Tape)", plus(dl, {{kDelayMode, 2.0f}}), kDelayTime, 6, 0, 0},
        {"Delay Time 1/8D <> 1/16 (Diffuse)", plus(dl, {{kDelayMode, 3.0f}}), kDelayTime, 6, 2, 0},
        {"Delay Fdbk 0 <> 95 %", dl, kDelayFeedback, 0, 95, 0}, {"Delay Tone -100 <> +100", dl, kDelayTone, -100, 100, 0},
        {"Delay Mod 0 <> 100 % (Stereo)", plus(dl, {{kDelayMode, 1.0f}}), kDelayMod, 0, 100, 0}, {"Delay Mod 0 <> 100 % (Tape)", plus(dl, {{kDelayMode, 2.0f}}), kDelayMod, 0, 100, 0},
        {"Delay Spread 0 <> 100 % (Ping-pong)", dl, kDelaySpread, 0, 100, 0}, {"Delay Spread 0 <> 100 % (Stereo)", plus(dl, {{kDelayMode, 1.0f}}), kDelaySpread, 0, 100, 0},
        {"Delay Duck 0 <> 100 %", dl, kDelayDuck, 0, 100, 0},
    };
    const std::vector<Jump> reverb = {
        {"Rev Mix 0 <> 50 %", {}, kReverbMix, 0, 50, 0}, {"Rev Mix 50 <> 100 %", rv, kReverbMix, 50, 100, 0},
        {"Rev Decay 2.5 s <> Freeze", rv, kReverbDecay, 2.5f, 31.5f, 0}, {"Rev Decay 0.3 <> 29 s", rv, kReverbDecay, 0.3f, 29, 0},
        {"Rev Decay 8 s <> Freeze (Shimmer 60 %, Mod 100 %)", plus(rv, {{kReverbShimmer, 60.0f}, {kReverbMod, 100.0f}}), kReverbDecay, 8, 31.5f, 0},
        {"Rev Size 20 <> 90 %", rv, kReverbSize, 20, 90, 0}, {"Pre-delay 0 <> 300 ms", rv, kReverbPredelay, 0, 300, 0},
        {"Rev Damp 0 <> 100 %", rv, kReverbDamp, 0, 100, 0}, {"Rev Mod 0 <> 100 %", rv, kReverbMod, 0, 100, 0},
        {"Rev Shimmer 0 <> 100 %", rv, kReverbShimmer, 0, 100, 0}, {"Rev Low Cut off <> 1 kHz", rv, kReverbLowCut, 20, 1000, 0},
    };
    const std::vector<Jump> out = {
        {"Low Cut off <> 500 Hz", {}, kLowCut, 20, 500, 0}, {"Low Cut 100 <> 1000 Hz", {}, kLowCut, 100, 1000, 0},
        {"High Cut off <> 1.5 kHz", {}, kHighCut, 20000, 1500, 0}, {"High Cut 1 <> 10 kHz", {}, kHighCut, 1000, 10000, 0},
        {"Width 100 <> 0 % (through the Chorus)", wide, kWidth, 100, 0, 0}, {"Width 100 <> 200 % (through the Chorus)", wide, kWidth, 100, 200, 0},
        {"Mono Bass off <> 200 Hz (through the Chorus)", wide, kMonoBass, 35, 200, 0}, {"Mono Bass 60 <> 300 Hz (through the Chorus)", wide, kMonoBass, 60, 300, 0},
    };
    struct G { const char* name; const std::vector<Jump>* list; };
    const G groups[] = {{"Drive and Lo-fi", &drive}, {"Ensemble", &ens}, {"Delay", &delay}, {"Reverb", &reverb}, {"Low Cut, High Cut, Width, Mono Bass", &out}};
    for (const G& g : groups)
        clickGroup(g.name, [&] { for (int block : {128, 32, 512}) for (const Jump& j : *g.list) jumpScene(j, block); });

    // --- the measure itself: the same switches made WITHOUT the crossfade must be flagged ----------------
    {
        const int c0 = gClicks, e0 = gClickEvents;
        int caught = 0, tried = 0;
        struct Hard { const char* name; Set on; };
        const Hard hard[] = {{"Rev Mix 50 %", {{kReverbMix, 50.0f}}}, {"Delay Mix 50 %", {{kDelayMix, 50.0f}, {kDelayTime, 0.0f}}}, {"Ens Mix 60 %", {{kEnsMix, 60.0f}}},
                             {"Low Cut 500 Hz", {{kLowCut, 500.0f}}}, {"Drive 60 % (Fold)", {{kDrive, 60.0f}, {kDriveType, 3.0f}}}};
        for (const Hard& h : hard)
        {
            Rig5 a(128), b(128);
            a.init(); b.init(h.on);
            a.sineChord(0.2); b.sineChord(0.2);
            a.runTo(2.0); b.runTo(2.0);
            const size_t cut = (size_t)(1.0 * gSr);
            for (size_t i = cut; i < a.o.L.size(); ++i) { a.o.L[i] = b.o.L[i]; a.o.R[i] = b.o.R[i]; }   // a hard switch at 1.0 s
            const int before = gClicks;
            const bool v = gClickVerbose; gClickVerbose = false;
            judge(h.name, a, {1.0});
            gClickVerbose = v;
            ++tried; if (gClicks > before) ++caught;
        }
        gClicks = c0; gClickEvents = e0;                   // these do not count as the plugin's clicks
        check(caught == tried, "the measure catches a hard switch: %d of %d stages spliced in without a crossfade are flagged as clicks", caught, tried);
    }

    // --- everything on at once, then every stage off and on again in turn -----------------------------
    clickGroup("all eight stages on, each switched off and on in turn", [&] {
        for (int block : {128, 32, 512})
        {
            Rig5 r(block);
            r.init({{kDrive, 30.0f}, {kLofiBits, 12.0f}, {kEnsMix, 40.0f}, {kDelayMix, 30.0f}, {kReverbMix, 30.0f}, {kLowCut, 80.0f}, {kHighCut, 9000.0f}, {kWidth, 140.0f}});
            r.sineChord(0.2);
            struct Sw { int p; float offV, onV; };
            const Sw sw[] = {{kDrive, 0, 30}, {kLofiBits, 24, 12}, {kEnsMix, 0, 40}, {kDelayMix, 0, 30}, {kReverbMix, 0, 30}, {kLowCut, 20, 80}, {kHighCut, 20000, 9000}, {kWidth, 100, 140}};
            std::vector<double> ev;
            double t = 1.0;
            for (const Sw& w : sw)
            {
                r.runTo(t); r.set(w.p, w.offV); ev.push_back(t); t += 0.5;
                r.runTo(t); r.set(w.p, w.onV); ev.push_back(t); t += 0.5;
            }
            r.runTo(t + 0.5);
            judge("all stages on, one off and on", r, ev);
        }
    });

    // --- the pattern and the transport, with the FX ringing -------------------------------------------
    clickGroup("pattern start / stop and song start / stop, Delay and Reverb on", [&] {
        const Set fx = {{kDelayMix, 30.0f}, {kDelayFeedback, 50.0f}, {kReverbMix, 30.0f}, {kPatSmooth, 30.0f}, {kPatRate, kR16}};
        for (float mode : {1.0f, 2.0f, 3.0f})              // Arp, Seq, Gate
        {
            static const char* names[4] = {"", "Arp", "Seq", "Gate"};
            {   // Pattern switched on and off while the song plays
                Rig5 r(128); r.viaHost = false; r.init(fx);
                song(120.0, {{0, true, 0.0}});
                gCuts.push_back((int)(1.0 * gSr)); gCuts.push_back((int)(2.5 * gSr));
                r.sineChord(0.2);
                r.runTo(1.0); r.set(kPatMode, mode);
                r.runTo(2.5); r.set(kPatMode, 0.0f);
                r.runTo(3.5);
                songOff();
                judge((std::string("Pattern Off > ") + names[(int)mode] + " > Off, song playing").c_str(), r, {1.0, 2.5});
            }
            {   // the song started and stopped while the pattern holds a chord
                Rig5 r(128); r.viaHost = false; r.init(plus(fx, {{kPatMode, mode}}));
                song(120.0, {{0, false, 0.0}, {(int)(1.0 * gSr), true, 0.0}, {(int)(2.5 * gSr), false, 3.0}});
                r.sineChord(0.2);
                r.runTo(3.5);
                songOff();
                judge((std::string("song start > stop, Pattern ") + names[(int)mode]).c_str(), r, {1.0, 2.5});
            }
        }
        {   // the tempo jumps: the synced echo time glides
            Rig5 r(128); r.viaHost = false; r.init({{kDelayMix, 50.0f}, {kDelayFeedback, 60.0f}});
            const int cut = (int)(1.5 * gSr);
            gCuts.push_back(cut);
            gTransport = [cut](int pos, mpc::Transport& t) { t.valid = t.tempoValid = t.ppqValid = t.playing = true; t.bpm = pos < cut ? 120.0 : 87.0; t.ppqPos = (double)pos / gSr * 2.0; };
            r.sineChord(0.2);
            r.runTo(3.0);
            songOff();
            judge("tempo 120 > 87 BPM with a synced Delay", r, {1.5});
        }
    });

    // --- Freeze with only the tail left -----------------------------------------------------------------
    clickGroup("Freeze on and off with only the tail sounding", [&] {
        for (int block : {128, 32, 512})
        {
            Rig5 r(block);
            r.init({{kReverbMix, 60.0f}, {kReverbDecay, 6.0f}, {kReverbShimmer, 40.0f}});
            r.sineChord(0.2); r.chordOff(0.8);
            r.runTo(1.5); r.set(kReverbDecay, 31.5f);
            r.runTo(3.0); r.set(kReverbDecay, 6.0f);
            r.runTo(4.0);
            judge("Freeze on > off, tail only", r, {1.5, 3.0});
        }
    });

    // --- program changes and loads while the FX ring ------------------------------------------------------
    clickGroup("program change and project load while the chord and the FX tails sound", [&] {
        const Set fx = {{kEnsMix, 40.0f}, {kDelayMix, 40.0f}, {kDelayFeedback, 60.0f}, {kReverbMix, 40.0f}, {kReverbDecay, 6.0f}};
        for (int block : {128, 512})
        {
            {
                Rig5 r(block); r.init(fx); r.sineChord(0.2);
                r.runTo(1.0); r.s->setProgram(1); r.runTo(2.0);
                judge("program change mid-chord, FX on", r, {1.0});
            }
            {
                Rig5 r(block); r.init(fx); r.sineChord(0.2); r.chordOff(0.6);
                r.runTo(1.0); r.s->setProgram(0); r.runTo(2.0);
                judge("program change, only Delay and Reverb tails ringing", r, {1.0});
            }
            {
                Rig5 r(block); r.init(fx); r.sineChord(0.2);
                r.runTo(1.0);
                std::vector<uint8_t> st = r.s->internalSaveState();
                r.s->internalLoadState(st.data(), st.size());
                r.runTo(2.0);
                judge("project load mid-chord, FX on", r, {1.0});
            }
            {
                Rig5 r(block); r.init(plus(fx, {{kReverbDecay, 31.5f}})); r.sineChord(0.2); r.chordOff(0.6);
                r.runTo(1.0);
                std::vector<uint8_t> st = r.s->internalSaveState();
                r.s->internalLoadState(st.data(), st.size());
                r.runTo(2.0);
                judge("project load with a frozen Reverb", r, {1.0});
            }
        }
    });
    std::printf("INFO  click check: %d events judged, %d click(s) flagged\n", gClickEvents, gClicks);
}

// --- automation: every FX knob swept by the host while the chord sounds ---------------------------------
void fxAutomation()
{
    using namespace ncs;
    std::printf("\n== Automation: every FX parameter swept 0 > 100 > 0 %% of its range in 2 s, a value per block, under the sine chord ==\n");
    int ticks = 0, swept = 0;
    float worst = -300.0f; std::string worstName, flagged;
    for (int p = kDrive; p <= kReverbLowCut; ++p)
    {
        Rig5 r(128);
        // every stage on, so every knob does something
        r.init({{kDrive, 30.0f}, {kEnsMix, 40.0f}, {kDelayMix, 40.0f}, {kDelayFeedback, 50.0f}, {kReverbMix, 40.0f}, {kLofiWow, 20.0f}});
        r.sineChord(0.2);
        r.runTo(1.0);
        const int blocks = (int)(2.0 * gSr / 128.0);
        for (int b = 0; b < blocks; ++b)
        {
            const float x = (float)b / (float)(blocks - 1);
            r.s->setNormalised(p, x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x);
            r.runTo(1.0 + (double)(b + 1) * 128.0 / gSr);
        }
        r.runTo(3.6);
        HfEnv hf(r.o);
        float w = -300.0f;
        const bool stepped = r.s->param(p).kind != mpc::Param::Kind::Float;   // choice lists and Bits: every step is a switch
        const int n = hf.spikes(0.9, 3.5, stepped ? 20.0f : 12.0f, &w);
        ++swept;
        if (w > worst) { worst = w; worstName = r.s->param(p).name; }
        if (n || r.o.bad) { ++ticks; flagged += std::string(flagged.empty() ? "" : ", ") + r.s->param(p).name; }
    }
    check(ticks == 0, "%d FX parameters swept: %d with a tick%s%s; the sharpest moment stands %.1f dB out of the sound round it (%s)",
          swept, ticks, ticks ? ": " : "", flagged.c_str(), (double)worst, worstName.c_str());
}

// --- state round trip and load times ------------------------------------------------------------------------
void fxState()
{
    using namespace ncs;
    std::printf("\n== State round trip and load times ==\n");
    {   // every sound parameter away from its default, saved, loaded into a fresh instance
        Rig5 a(128);
        for (int i = 0; i < kNumProgramParams; ++i)
        {
            const float n = std::fmod(0.137f + 0.618034f * (float)i, 1.0f);
            a.s->setNormalised(i, n);
        }
        a.runTo(0.1);
        const std::vector<uint8_t> st = a.s->internalSaveState();
        std::vector<float> want((size_t)kNumProgramParams);
        for (int i = 0; i < kNumProgramParams; ++i) want[(size_t)i] = a.s->get(i);
        Rig5 b(128);
        b.s->internalLoadState(st.data(), st.size());
        b.runTo(0.1);
        int diff = 0, fxDiff = 0;
        for (int i = 0; i < kNumProgramParams; ++i)
            if (b.s->get(i) != want[(size_t)i]) { ++diff; if (i >= kDrive && i <= kReverbLowCut) ++fxDiff; std::printf("      parameter %d \"%s\": saved %g, loaded %g\n", i, b.s->param(i).name.c_str(), (double)want[(size_t)i], (double)b.s->get(i)); }
        const std::vector<uint8_t> again = b.s->internalSaveState();
        check(diff == 0 && again.size() == st.size(), "all %d sound parameters set away from their defaults, saved (%zu bytes) and loaded into a new instance: %d differ (%d of the 32 FX parameters)",
              (int)kNumProgramParams, st.size(), diff, fxDiff);
        // and the two instances sound the same from there
        Rig5 c(128);
        c.s->internalLoadState(st.data(), st.size());
        c.runTo(0.1);                                      // the same block edges as the first one
        for (Rig5* r : {&b, &c}) { r->on(0.2, 48); r->on(0.2, 55); r->off(0.8, 48); r->off(0.8, 55); r->runTo(1.5); }
        check(maxDiff(b.o, c.o) == 0.0 && !b.o.bad, "two instances loaded from that state play the same notes identically (difference %.2g, NaN/Inf %d)", maxDiff(b.o, c.o), b.o.bad);
    }
    {   // every program survives a round trip
        Rig5 d(128);
        int worst = 0;
        for (int p = 0; p < d.s->numPrograms(); ++p)
        {
            d.s->setProgram(p);
            const std::vector<uint8_t> st = d.s->internalSaveState();
            std::vector<float> v((size_t)kNumProgramParams);
            for (int i = 0; i < kNumProgramParams; ++i) v[(size_t)i] = d.s->get(i);
            d.s->setProgram((p + 1) % d.s->numPrograms());
            d.s->internalLoadState(st.data(), st.size());
            int diff = 0;
            for (int i = 0; i < kNumProgramParams; ++i) if (d.s->get(i) != v[(size_t)i]) ++diff;
            worst = std::max(worst, diff);
        }
        check(worst == 0, "all %d programs: set, save, switch to another program, load: every parameter comes back", d.s->numPrograms());
    }
    {   // load times
        auto ms = [](const std::function<void()>& f) { const auto t0 = std::chrono::steady_clock::now(); f(); return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        NoctoSynth warm;                                   // the first instance builds the shared waves
        NoctoSynth* s = nullptr;
        const double tNew = ms([&] { s = new NoctoSynth(); });
        const double tPrep = ms([&] { s->internalSetSampleRate((double)gSr); s->internalSetBlockSize(128); s->setProgram(0); s->internalResume(); });
        const double tProg = ms([&] { s->setProgram(1); });
        const std::vector<uint8_t> st = s->internalSaveState();
        const double tLoad = ms([&] { s->internalLoadState(st.data(), st.size()); });
        float bl[512] = {}, br[512] = {};
        float* outs[2] = {bl, br};
        const double tFirst = ms([&] { s->internalProcess(nullptr, outs, 128); });
        delete s;
        check(tPrep < 250.0 && tLoad < 50.0, "load times on this computer: new instance %.1f ms, prepare (allocates every FX buffer: 6 s of delay per side, the reverb) %.1f ms, program change %.2f ms, project load %.2f ms, first block after it %.2f ms",
              tNew, tPrep, tProg, tLoad, tFirst);
    }
}
