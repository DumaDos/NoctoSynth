// NoctoSynth preset checks (DESIGN.md section 7, "m8check"), adapted from SynthSike's M8 checks. Not part
// of the plugin: build_presets.py compiles it for this computer and runs it.
//
//   m8check clicks [wavdir]   click scenes around the built-in programs: a program change and a browse
//                             load to every program mid-chord, every program's own sound cut by a program
//                             change, a project load mid-chord, pattern start / stop (Arp, Seq, Gate, song
//                             transport) and Freeze on / off
//   m8check state             project-style save / load round trips: every program, a browsed program with
//                             edits, a preset load into a running instance (Category, Patch, macro names)
//   m8check load              constructor, prepare and program-switch timings
//   m8check auto              what the host may automate; host callbacks after a browse load
//   m8check browse            Category / Patch browsing: every category, every patch, the names shown
//   m8check all               all of the above
//
// The plugin is created through VSTPluginMain with a host callback, and driven the way the MPC drives it:
// effProcessEvents + processReplacing, setParameter, effSetProgram, effGetChunk / effSetChunk. The host
// answers audioMasterGetTime with the song transport, so pattern scenes run on the song's clock. Scenes
// with a browse load process in real time, so the helper thread fades and loads as on the device.
//
// Click measure (the same as SynthSike's m8check and tests/phase5_clicks.h): the mono output is
// high-passed (4th order at 6 kHz) and its RMS taken over 64-sample windows. "burst" is the loudest window
// from 2 ms before to 25 ms after an event, "ref" the loudest window of the steady sound before (60..5 ms)
// and after (40..120 ms) it. A click is a burst more than 6 dB over ref and above -70 dBFS.
// A program with its Pattern on, held through a program change, starts a step every so often, and a step
// may start on the very sample of the change (the 10 ms fade then cuts its attack short): for those
// scenes "ref" also takes the loudest window of the second before, its own steps' attacks (Phase 13).
#include "../src/NoctoSynth.cpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

using ncs::NoctoSynth;
constexpr int SR = 44100;
int g_fail = 0;
std::string g_wavDir;

void expect(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) ++g_fail;
}

// ---------------------------------------------------------------------------------------------
// The host: a transport, and counters for the callbacks a browse load makes
// ---------------------------------------------------------------------------------------------
VstTimeInfo g_time{};
bool g_playing = false;
double g_bpm = 120.0;
std::atomic<int> g_automate[400];
std::atomic<int> g_updDisplay{0};

VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterGetTime) return reinterpret_cast<VstIntPtr>(&g_time);
    if (op == audioMasterAutomate && index >= 0 && index < 400) g_automate[index]++;
    if (op == audioMasterUpdateDisplay) g_updDisplay++;
    return 0;
}

struct Rig
{
    AEffect* e = nullptr;
    NoctoSynth* s = nullptr;
    int block;
    std::vector<float> L, R;
    struct Ev { int at; uint8_t b0, b1, b2; };
    std::vector<Ev> evs;
    struct Tr { int at; bool playing; };
    std::vector<Tr> transport;                            // song start / stop at sample positions
    double songStartPpq = 0.0;
    int songStartAt = 0;

    explicit Rig(int blk = 128, int program = 0) : block(blk)
    {
        g_playing = false;
        e = VSTPluginMain(host);
        s = static_cast<NoctoSynth*>(static_cast<mpc::Plugin*>(e->object));
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, (float)SR);   // the MPC's order: rate, block, program, resume
        e->dispatcher(e, effSetBlockSize, 0, block, nullptr, 0.0f);
        e->dispatcher(e, effSetProgram, 0, program, nullptr, 0.0f);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
    }
    ~Rig()
    {
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
    }
    Rig(const Rig&) = delete;

    int idx(double t) const { return (int)(t * SR + 0.5); }
    void midi(double t, uint8_t a, uint8_t b, uint8_t c) { evs.push_back({idx(t), a, b, c}); }
    void on(double t, int note, int vel = 100) { midi(t, 0x90, (uint8_t)note, (uint8_t)vel); }
    void off(double t, int note) { midi(t, 0x80, (uint8_t)note, 0); }
    void song(double t, bool play) { transport.push_back({idx(t), play}); }
    void set(int p, float plain) { s->set(p, plain); }
    void program(int p) { e->dispatcher(e, effSetProgram, 0, p, nullptr, 0.0f); }
    // A held sine chord (A2, E3, A3): low notes, so the sound has nothing above 6 kHz.
    void sineChord(double t)
    {
        set(ncs::kWaveA, 6.0f); set(ncs::kAmpVel, 0.0f); set(ncs::kAmpS, 100.0f); set(ncs::kAmpA, 5.0f);
        set(ncs::kAmpR, 200.0f);
        on(t, 45); on(t, 52); on(t, 57);
    }

    void step()
    {
        const int pos = (int)L.size();
        int n = block;
        for (const Tr& tr : transport) if (tr.at > pos && tr.at < pos + n) n = tr.at - pos;
        for (const Tr& tr : transport)
            if (tr.at == pos && tr.playing != g_playing) { g_playing = tr.playing; songStartAt = pos; }
        std::vector<VstMidiEvent> me;
        for (const Ev& v : evs)
            if (v.at >= pos && v.at < pos + n)
            {
                VstMidiEvent m{};
                m.type = kVstMidiType; m.byteSize = sizeof(m); m.deltaFrames = v.at - pos;
                m.midiData[0] = (char)v.b0; m.midiData[1] = (char)v.b1; m.midiData[2] = (char)v.b2;
                me.push_back(m);
            }
        std::vector<char> storage;
        if (!me.empty())
        {
            storage.assign(sizeof(VstEvents) + sizeof(VstEvent*) * me.size(), 0);
            VstEvents* ve = reinterpret_cast<VstEvents*>(storage.data());
            ve->numEvents = (VstInt32)me.size();
            for (size_t i = 0; i < me.size(); ++i) ve->events[i] = reinterpret_cast<VstEvent*>(&me[i]);
            e->dispatcher(e, effProcessEvents, 0, 0, ve, 0.0f);
        }
        g_time = VstTimeInfo{};
        g_time.sampleRate = SR; g_time.tempo = g_bpm; g_time.samplePos = pos;
        g_time.ppqPos = songStartPpq + (double)(pos - songStartAt) / SR * g_bpm / 60.0;
        g_time.timeSigNumerator = 4; g_time.timeSigDenominator = 4;
        g_time.flags = kVstTempoValid | kVstPpqPosValid | kVstTimeSigValid | (g_playing ? kVstTransportPlaying : 0);
        float bl[1024] = {}, br[1024] = {};
        float* outs[2] = {bl, br};
        e->processReplacing(e, nullptr, outs, n);
        for (int i = 0; i < n; ++i) { L.push_back(bl[i]); R.push_back(br[i]); }
    }
    void runTo(double t) { while ((int)L.size() < idx(t)) step(); }
    // As fast as real time and no faster, so the helper thread sees the audio thread running.
    void runRealtimeTo(double t)
    {
        const auto start = std::chrono::steady_clock::now();
        const int from = (int)L.size();
        while ((int)L.size() < idx(t))
        {
            step();
            std::this_thread::sleep_until(start + std::chrono::microseconds((long long)((L.size() - from) * 1e6 / SR)));
        }
    }
    void waitHelper(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
};

const char* const kCodes[] = {"", "INI", "PAD", "SCP", "BAS", "LED", "KEY", "PLK", "BRS", "STR", "FX", "ARP", "SEQ",
                              "RHY", "PRC"};

// Does program p belong to Category cat (0 = All)? Its name starts with the category's code and a space.
bool inCategory(const NoctoSynth* s, int p, int cat)
{
    if (cat == 0) return true;
    const std::string nm = s->programName(p), c = kCodes[cat];
    return nm.size() > c.size() && nm.compare(0, c.size(), c) == 0 && nm[c.size()] == ' ';
}

int findProgram(const NoctoSynth* s, const char* name)
{
    for (int i = 0; i < s->numPrograms(); ++i) if (std::strcmp(s->programName(i), name) == 0) return i;
    return -1;
}

std::string macroNames(NoctoSynth* s)
{
    std::string n;
    for (int i = 0; i < 4; ++i) n += (i ? "/" : "") + s->param(ncs::kMacro1 + i).name;
    return n;
}

// The macro names a program should show ("M1 Bloom/M2 Air/..."), from a fresh instance on that program.
std::string wantMacroNames(int prog)
{
    Rig r(128, prog);
    for (int k = 0; k < 50; ++k) { r.waitHelper(10); if (macroNames(r.s).rfind("M1 ", 0) == 0) break; }
    return macroNames(r.s);
}

// ---------------------------------------------------------------------------------------------
// Click measure
// ---------------------------------------------------------------------------------------------
struct Biquad
{
    double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
    double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    static Biquad highpass(double fc, double q)
    {
        const double w = 2.0 * 3.141592653589793 * fc / SR, al = std::sin(w) / (2.0 * q), c = std::cos(w), a0 = 1.0 + al;
        Biquad b; b.b0 = (1.0 + c) / 2.0 / a0; b.b1 = -(1.0 + c) / a0; b.b2 = b.b0; b.a1 = -2.0 * c / a0; b.a2 = (1.0 - al) / a0;
        return b;
    }
};

struct HfEnv
{
    std::vector<float> db;
    static constexpr int kHop = 16, kWin = 64;
    HfEnv(const std::vector<float>& L, const std::vector<float>& R)
    {
        Biquad h1 = Biquad::highpass(6000.0, 0.5412), h2 = Biquad::highpass(6000.0, 1.3066);
        std::vector<double> sq(L.size());
        for (size_t i = 0; i < L.size(); ++i) { const double y = h2.run(h1.run(0.5 * (L[i] + R[i]))); sq[i] = y * y; }
        for (size_t i = 0; i + kWin <= sq.size(); i += kHop)
        {
            double s = 0.0;
            for (int k = 0; k < kWin; ++k) s += sq[i + (size_t)k];
            db.push_back((float)(10.0 * std::log10(s / kWin + 1e-30)));
        }
    }
    float maxIn(double t0, double t1) const
    {
        float m = -300.0f;
        for (int i = std::max(0, (int)(t0 * SR / kHop)); i < (int)db.size() && i < (int)(t1 * SR / kHop); ++i) m = std::max(m, db[(size_t)i]);
        return m;
    }
};

void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)L.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32(SR); u32(SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c)
        {
            float x = c == 0 ? L[i] : R[i];
            x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
            const int16_t v = (int16_t)std::lround(x * 32767.0f);
            std::fwrite(&v, 2, 1, f);
        }
    std::fclose(f);
}

int g_scenes = 0, g_events = 0, g_clicks = 0;

// One scene: body() schedules notes and changes on the rig and returns the event times to judge.
void scene(const std::string& name, const std::function<std::vector<double>(Rig&)>& body, int block = 128,
           double stepRef = 0.0)                       // > 0: the steps of a pattern count as the steady sound
{
    Rig r(block);
    const std::vector<double> events = body(r);
    HfEnv hf(r.L, r.R);
    ++g_scenes;
    for (size_t k = 0; k < events.size(); ++k)
    {
        const double t = events[k];
        const float burst = hf.maxIn(t - 0.002, t + 0.025);
        float ref = std::max(hf.maxIn(t - 0.060, t - 0.005), hf.maxIn(t + 0.040, t + 0.120));
        if (stepRef > 0.0) ref = std::max(ref, hf.maxIn(t - stepRef, t - 0.005));
        const bool click = burst - ref > 6.0f && burst > -70.0f;
        ++g_events;
        if (click) { ++g_clicks; ++g_fail; }
        if (click || g_wavDir.size())
            std::printf("%-56s ev%zu t=%5.2fs  HF burst %6.1f  ref %6.1f  %s\n", name.c_str(), k + 1, t, burst, ref,
                        click ? "CLICK" : "ok");
    }
    if (!g_wavDir.empty())
    {
        std::string fn = g_wavDir + "/";
        for (char c : name) fn += (std::isalnum((unsigned char)c) ? c : '_');
        writeWav(fn + ".wav", r.L, r.R);
    }
}

int clicks()
{
    const int nProg = Rig(128).s->numPrograms();
    for (int p = 0; p < nProg; ++p)
    {
        char nm[64];
        Rig probe(128, p);
        const std::string name = probe.s->programName(p);
        std::snprintf(nm, sizeof(nm), "program change to %s mid-chord", name.c_str());
        scene(nm, [p](Rig& r) { r.sineChord(0.2); r.runTo(1.0); r.program(p); r.runTo(1.8); return std::vector<double>{1.0}; });
        std::snprintf(nm, sizeof(nm), "%s held, then a program change", name.c_str());
        const bool pattern = probe.s->getNormalised(ncs::kPatMode) > 0.0f;   // Arp, Seq or Gate
        scene(nm, [p](Rig& r) {
            r.program(p); r.on(0.1, 45); r.on(0.1, 52); r.on(0.1, 57); r.runTo(1.5);
            r.program(0); r.runTo(2.3); return std::vector<double>{1.5}; }, 128, pattern ? 1.0 : 0.0);
        std::snprintf(nm, sizeof(nm), "browse load of %s mid-chord (real time)", name.c_str());
        scene(nm, [p, nProg](Rig& r) {
            r.sineChord(0.2); r.runTo(0.6);
            const float pv = (float)(((2 * p + 1) * 1024) / (2 * nProg));          // Category All: the middle of p's slice
            r.set(ncs::kPatch, pv);
            const double t = (double)r.L.size() / SR;
            r.runRealtimeTo(t + 0.6);
            return std::vector<double>{t + 0.12, t + 0.2, t + 0.3}; });            // around the load (settle 120 ms)
        std::snprintf(nm, sizeof(nm), "project load of %s mid-chord", name.c_str());
        scene(nm, [p](Rig& r) {
            std::vector<uint8_t> st;
            { Rig src(128, p); src.runTo(0.05); st = src.s->internalSaveState(); }
            r.sineChord(0.2); r.runTo(1.0);
            r.e->dispatcher(r.e, effSetChunk, 0, (VstIntPtr)st.size(), st.data(), 0.0f);
            r.runTo(1.8); return std::vector<double>{1.0}; });
    }
    // Pattern start / stop on the song's transport, with a sine so only the switching itself can click.
    const char* modes[] = {"Off", "Arp", "Seq", "Gate"};
    for (int mode = 1; mode <= 3; ++mode)
    {
        scene(std::string("pattern ") + modes[mode] + ": song start, stop, start (sine, 1/8)", [mode](Rig& r) {
            r.sineChord(0.1); r.set(ncs::kAmpA, 8.0f); r.set(ncs::kAmpR, 30.0f);
            r.set(ncs::kPatMode, (float)mode); r.set(ncs::kPatRate, 5.0f); r.set(ncs::kPatGate, 100.0f);
            r.set(ncs::kPatSmooth, 50.0f);
            g_bpm = 120.0;
            r.song(1.03, true); r.song(2.07, false); r.song(3.11, true);
            r.runTo(4.0);
            return std::vector<double>{1.03, 2.07, 3.11}; });
        scene(std::string("pattern ") + modes[mode] + " switched on and off mid-chord (sine)", [mode](Rig& r) {
            r.sineChord(0.1); r.set(ncs::kAmpA, 8.0f); r.set(ncs::kPatGate, 100.0f); r.set(ncs::kPatSmooth, 50.0f);
            r.runTo(1.0); r.set(ncs::kPatMode, (float)mode); r.runTo(2.0); r.set(ncs::kPatMode, 0.0f); r.runTo(3.0);
            return std::vector<double>{1.0, 2.0}; });
    }
    const int pat = findProgram(Rig(128).s, "INI Pattern");
    // A program change while a pattern plays. Between two steps (1/16 at 120 BPM = 125 ms) the steady sound
    // is the reference as usual. On a step, the step's own pluck has just begun, and its attack is what
    // the 10 ms fade cuts short: there the reference is the attack of the step before (1.375 s), and a
    // click is a burst more than 6 dB over a normal step.
    if (pat >= 0)
    {
        scene("INI Pattern running, program change between steps", [pat](Rig& r) {
            r.program(pat); g_bpm = 120.0; r.song(0.0, true);
            r.on(0.05, 48); r.on(0.05, 55); r.on(0.05, 60); r.runTo(1.5625); r.program(0); r.runTo(2.3);
            return std::vector<double>{1.5625}; });
        Rig r;
        r.program(pat); g_bpm = 120.0; r.song(0.0, true);
        r.on(0.05, 48); r.on(0.05, 55); r.on(0.05, 60); r.runTo(1.5); r.program(0); r.runTo(2.3);
        HfEnv hf(r.L, r.R);
        const float burst = hf.maxIn(1.498, 1.525), step = hf.maxIn(1.373, 1.400);
        const bool click = burst - step > 6.0f && burst > -70.0f;
        ++g_scenes; ++g_events;
        if (click) { ++g_clicks; ++g_fail; }
        std::printf("%-56s ev1 t= 1.50s  HF burst %6.1f  a normal step %6.1f  %s\n",
                    "INI Pattern running, program change on a step", burst, step, click ? "CLICK" : "ok");
    }
    // Freeze: Rev Decay to its top (Freeze) while a chord rings, release, then let go.
    scene("Freeze on, notes off, Freeze off (sine, Rev Mix 50)", [](Rig& r) {
        r.sineChord(0.1); r.set(ncs::kReverbMix, 50.0f); r.runTo(1.0);
        r.set(ncs::kReverbDecay, 31.5f); r.off(1.4, 45); r.off(1.4, 52); r.off(1.4, 57); r.runTo(2.5);
        r.set(ncs::kReverbDecay, 2.5f); r.runTo(3.5);
        return std::vector<double>{1.0, 2.5}; });
    scene("program change while frozen", [](Rig& r) {
        r.sineChord(0.1); r.set(ncs::kReverbMix, 50.0f); r.set(ncs::kReverbDecay, 31.5f); r.runTo(1.5);
        r.program(0); r.runTo(2.3); return std::vector<double>{1.5}; });
    std::printf("\nclicks: %d scenes, %d events, %d click(s) flagged\n", g_scenes, g_events, g_clicks);
    return g_clicks ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------
int state()
{
    const int bad0 = g_fail;
    const int keep = ncs::kFirstDisplay;                  // sound, browse and setup: 0..223
    {   // every program: setProgram -> save -> other program -> load restores it
        Rig d;
        const int n = d.s->numPrograms();
        int worst = 0;
        for (int p = 0; p < n; ++p)
        {
            d.program(p);
            std::vector<uint8_t> st = d.s->internalSaveState();
            std::vector<float> v((size_t)keep);
            for (int i = 0; i < keep; ++i) v[(size_t)i] = d.s->getNormalised(i);
            d.program((p + 1) % n);
            d.s->internalLoadState(st.data(), st.size());
            int diff = 0;
            for (int i = 0; i < keep; ++i) diff += d.s->getNormalised(i) != v[(size_t)i];
            worst = std::max(worst, diff);
        }
        expect(worst == 0, "all " + std::to_string(n) + " programs: save -> other program -> load restores parameters 0..223");
    }
    // A browsed program with edits, saved, then reloaded into a fresh instance (a project reload) and
    // into a running instance that browsed elsewhere (a plugin preset load). Browse by Category, then Patch.
    for (int cat = 1; cat <= 14; ++cat)
    {
        std::vector<uint8_t> saved;
        std::vector<float> want((size_t)keep);
        std::string names;
        int prog = -1;
        {
            Rig a;
            const int before = a.s->currentProgram();
            a.runRealtimeTo(0.1);
            a.set(ncs::kCategory, (float)cat);
            a.runRealtimeTo(0.5);
            prog = a.s->currentProgram();
            if (!inCategory(a.s, prog, cat) || (prog == before && !inCategory(a.s, before, cat))) continue;   // none yet
            a.set(ncs::kCutoff, 1234.0f); a.set(ncs::kMorph, 37.0f); a.set(ncs::kReverbMix, 22.0f);
            a.runRealtimeTo(0.7);
            saved = a.s->internalSaveState();
            for (int i = 0; i < keep; ++i) want[(size_t)i] = a.s->getNormalised(i);
            names = macroNames(a.s);
        }
        const std::string pn = Rig(128).s->programName(prog);
        {
            Rig b;
            b.e->dispatcher(b.e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0.0f);
            b.runRealtimeTo(0.5);
            int diff = 0;
            for (int i = 0; i < keep; ++i) diff += b.s->getNormalised(i) != want[(size_t)i];
            expect(diff == 0 && b.s->get(ncs::kCutoff) > 1233.0f && b.s->get(ncs::kCutoff) < 1235.0f,
                   "project reload of " + pn + " (browsed, edited): 0..223 restored exactly, the edits not overwritten");
            expect(macroNames(b.s) == names, "project reload of " + pn + ": macro names \"" + macroNames(b.s) + "\"");
        }
        {
            Rig c;
            c.runRealtimeTo(0.1);
            c.set(ncs::kPatch, 1000.0f);
            c.runRealtimeTo(0.5);
            c.e->dispatcher(c.e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0.0f);
            c.runRealtimeTo(0.9);
            int diff = 0;
            for (int i = 0; i < keep; ++i) diff += c.s->getNormalised(i) != want[(size_t)i];
            expect(diff == 0 && macroNames(c.s) == names,
                   "preset load of " + pn + " into a running instance: every parameter restored, nothing re-browsed, macro names follow");
        }
    }
    return g_fail > bad0 ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------
// Load times
// ---------------------------------------------------------------------------------------------
int load()
{
    using clk = std::chrono::steady_clock;
    auto ms = [](clk::time_point a, clk::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    for (int rep = 0; rep < 3; ++rep)
    {
        const auto t0 = clk::now();
        AEffect* e = VSTPluginMain(host);
        const auto t1 = clk::now();
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, (float)SR);
        e->dispatcher(e, effSetBlockSize, 0, 128, nullptr, 0.0f);
        e->dispatcher(e, effSetProgram, 0, 0, nullptr, 0.0f);
        char name[64];
        for (int i = 0; i < e->numPrograms; ++i) e->dispatcher(e, effGetProgramNameIndexed, i, 0, name, 0.0f);
        const auto t2 = clk::now();
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0.0f);
        const auto t3 = clk::now();
        double worst = 0.0, total = 0.0;
        for (int p = 0; p < e->numPrograms; ++p)
        {
            const auto a = clk::now();
            e->dispatcher(e, effSetProgram, 0, p, nullptr, 0.0f);
            const auto b = clk::now();
            worst = std::max(worst, ms(a, b)); total += ms(a, b);
        }
        const int nProg = e->numPrograms;
        const auto t4 = clk::now();
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0.0f);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0.0f);
        const auto t5 = clk::now();
        (void)t4;
        std::printf("run %d: construct %.1f ms, program 0 + %d names %.2f ms, resume (prepare) %.1f ms, "
                    "setProgram avg %.3f ms worst %.3f ms, close %.1f ms\n", rep + 1, ms(t0, t1), nProg,
                    ms(t1, t2), ms(t2, t3), total / std::max(1, nProg), worst, ms(t4, t5));
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Automation and browse callbacks
// ---------------------------------------------------------------------------------------------
int automation()
{
    const int bad0 = g_fail;
    Rig r;
    AEffect* e = r.e;
    int nAuto = 0, soundAuto = 0;
    std::string notAuto;
    for (int i = 0; i < e->numParams; ++i)
    {
        const bool a = e->dispatcher(e, effCanBeAutomated, i, 0, nullptr, 0.0f) != 0;
        nAuto += a;
        if (i < ncs::kNumProgramParams) soundAuto += a;
        else if (i < ncs::kFirstDisplay && a) notAuto += std::to_string(i) + " ";
    }
    std::printf("INFO  automatable: %d of %d parameters\n", nAuto, e->numParams);
    expect(soundAuto == ncs::kNumProgramParams, "every sound parameter (0..217) is automatable");
    expect(notAuto.empty(), "browse and setup (218..223) are not automatable" + (notAuto.empty() ? "" : ": " + notAuto));
    const int n = r.s->numPrograms();
    for (int k = 0; k < std::min(n, 4); ++k)
    {
        r.runRealtimeTo((double)r.L.size() / SR + 0.3);
        for (auto& a : g_automate) a = 0;
        g_updDisplay = 0;
        const int target = (k + 1) % n;
        e->setParameter(e, ncs::kPatch, (float)(((2 * target + 1) * 1024) / (2 * n)) / 1023.0f);
        r.runRealtimeTo((double)r.L.size() / SR + 0.6);
        int sound = 0, browse = 0;
        for (int i = 0; i < 400; ++i)
        {
            const int c = g_automate[i].load();
            if (i < ncs::kNumProgramParams) sound += c; else if (i < ncs::kFirstDisplay) browse += c;
        }
        char pn[64] = {};
        e->dispatcher(e, effGetProgramName, 0, 0, pn, 0.0f);
        std::printf("INFO  browse load %d: program now \"%s\"; Automate calls: sound %d, browse/setup %d; UpdateDisplay %d\n",
                    k + 1, pn, sound, browse, g_updDisplay.load());
        expect(r.s->currentProgram() == target && g_updDisplay.load() > 0,
               std::string("browse load of ") + r.s->programName(target) + ": the program loads and the host is asked to redraw");
    }
    return g_fail > bad0 ? 1 : 0;
}

// ---------------------------------------------------------------------------------------------
// Browsing: every category, every patch
// ---------------------------------------------------------------------------------------------
int browse()
{
    const int bad0 = g_fail;
    Rig r;
    AEffect* e = r.e;
    const int n = r.s->numPrograms();
    auto inCat = [&](int p, int cat) { return inCategory(r.s, p, cat); };
    auto patchText = [&]() { char t[64] = {}; e->dispatcher(e, effGetParamDisplay, ncs::kPatch, 0, t, 0.0f); return std::string(t); };
    r.runRealtimeTo(0.2);
    for (int cat = 0; cat <= 14; ++cat)
    {
        std::vector<int> list;
        for (int p = 0; p < n; ++p) if (inCat(p, cat)) list.push_back(p);
        const int before = r.s->currentProgram();
        r.set(ncs::kCategory, (float)cat);
        r.runRealtimeTo((double)r.L.size() / SR + 0.5);
        const std::string catName = r.s->param(ncs::kCategory).choices[(size_t)cat];
        if (list.empty())
        {
            expect(r.s->currentProgram() == before && patchText() == "(none yet)",
                   "Category " + catName + ": no programs yet; nothing loads and Patch shows \"" + patchText() + "\"");
            continue;
        }
        expect(r.s->currentProgram() == list[0], "Category " + catName + " jumps to its first program, " +
                                                     r.s->programName(r.s->currentProgram()));
        int ok = 0;
        std::string seen;
        for (size_t k = 0; k < list.size(); ++k)
        {
            const float pv = (float)(((2 * (int)k + 1) * 1024) / (2 * (int)list.size()));
            r.set(ncs::kPatch, pv);
            r.runRealtimeTo((double)r.L.size() / SR + 0.45);
            const int cur = r.s->currentProgram();
            const bool good = cur == list[k] && patchText() == r.s->programName(list[k]) &&
                              macroNames(r.s) == wantMacroNames(list[k]);
            ok += good;
            if (!good) seen += std::string(" [") + std::to_string(k) + ": " + r.s->programName(cur) + ", " + macroNames(r.s) + "]";
        }
        expect(ok == (int)list.size(), "Category " + catName + ": Patch reaches all " + std::to_string(list.size()) +
                                           " programs in order, the Patch text names each and the macro names follow" + seen);
    }
    // The MPC's own PRESET field: Category / Patch follow it, and the macro names change.
    r.set(ncs::kCategory, 0.0f);
    r.runRealtimeTo((double)r.L.size() / SR + 0.4);
    for (int p = n - 1; p >= 0; p -= std::max(1, n / 4))
    {
        r.program(p);
        r.runRealtimeTo((double)r.L.size() / SR + 0.4);
        expect(patchText() == r.s->programName(p) && macroNames(r.s) == wantMacroNames(p),
               std::string("PRESET field to ") + r.s->programName(p) + ": Patch follows (\"" + patchText() + "\"), macros " + macroNames(r.s));
    }
    return g_fail > bad0 ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv)
{
    const std::string cmd = argc > 1 ? argv[1] : "all";
    if (argc > 2) g_wavDir = argv[2];
    int code = 0;
    if (cmd == "clicks" || cmd == "all") { std::printf("== clicks ==\n"); code |= clicks(); }
    if (cmd == "state" || cmd == "all") { std::printf("== state ==\n"); code |= state(); }
    if (cmd == "load" || cmd == "all") { std::printf("== load ==\n"); code |= load(); }
    if (cmd == "auto" || cmd == "all") { std::printf("== automation ==\n"); code |= automation(); }
    if (cmd == "browse" || cmd == "all") { std::printf("== browse ==\n"); code |= browse(); }
    std::printf("\nm8check %s: %s (%d failure(s))\n", cmd.c_str(), g_fail ? "FAILED" : "ALL PASSED", g_fail);
    return g_fail ? 1 : code;
}
