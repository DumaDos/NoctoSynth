// NoctoSynth engine checks (not part of the plugin). tests/run.py compiles this for the computer
// and runs it; it drives the plugin class directly, the way the MPC host would.
//
//   engine_check <outdir> [sr=44100]
//
// What it does:
//   1. renders the built-in programs with a short phrase each          -> <outdir>/prog_<n>_<sr>.wav
//   2. pitch: a sine at A4 must be 440 Hz at this sample rate
//   3. Sub: energy must appear 1 octave / 2 octaves below the note
//   4. Scan: the Build table at 0 % is a pure sine, at 100 % a full spectrum, equally loud;
//      a slow Scan sweep through every table must not click            -> <outdir>/scan_<sr>.wav
//   5. every wave: finite, and about equally loud                      -> <outdir>/waves_<sr>.wav
//   6. two instances processed at the same time on two threads (shared worker pool) must each
//      produce exactly what one alone produces
//   7. CPU Test at every Quality, as a share of real time on this computer (orientation only)
//   8 to 14: the Phase 2 voice additions (tests/phase2_checks.h)
//   then the Phase 3 signature layers (tests/phase3_checks.h), the Phase 4 pattern engine
//   (tests/phase4_checks.h) and the Phase 5 FX (tests/phase5_checks.h, phase5_reverb.h; the click
//   check, automation, state round trips and load times in phase5_clicks.h), with demo renders of
//   the signature recipes, the patterns and the FX; then the Phase 6 UI checks (tests/phase6_checks.h:
//   the read-out list, macro names that follow the program, read-outs that move with the sound;
//   tests/phase6_helpers.h: the combined knobs, the MOD list editor and the STEPS bars)
//
//   engine_check <outdir> sr=44100 pattern | fx | clicks [verbose] | ui | bench [pattern | fx]   runs a part only
// Exit code 0 = every check passed.
#include "../src/NoctoSynth.cpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

using ncs::NoctoSynth;
int gSr = 44100, gFails = 0;
std::string gOut = ".";
double gBpm = 0.0;                                         // > 0: the transport plays at this tempo during render()
std::vector<float>* gTrack = nullptr;                      // if set, render() appends parameter gTrackIndex after every block
int gTrackIndex = 0;
// Pattern checks: if set, fills in the transport of every block (pos = the block's first sample); and
// sample positions no block may cross (a transport change or a parameter change lands exactly there).
std::function<void(int pos, mpc::Transport& tr)> gTransport;
std::vector<int> gCuts;

struct Ev { int at; mpc::MidiEvent e; };
struct Auto { int at; int index; float value; };          // a parameter change at a sample position
struct Stereo { std::vector<float> L, R; int bad = 0; double busySec = 0.0; };

void check(bool ok, const char* fmt, ...)
{
    char buf[512];
    va_list ap; va_start(ap, fmt); std::vsnprintf(buf, sizeof(buf), fmt, ap); va_end(ap);
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", buf);
    if (!ok) ++gFails;
}

void writeWav16(const std::string& path, const Stereo& s, int sr)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) { std::printf("cannot write %s\n", path.c_str()); return; }
    const uint32_t n = (uint32_t)s.L.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((uint32_t)sr); u32((uint32_t)sr * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (int c = 0; c < 2; ++c)
        {
            float x = c == 0 ? s.L[i] : s.R[i];
            x = x > 1.0f ? 1.0f : (x < -1.0f ? -1.0f : x);
            const int16_t v = (int16_t)std::lround(x * 32767.0f);
            std::fwrite(&v, 2, 1, f);
        }
    std::fclose(f);
}

// Renders `seconds` of audio from a prepared plugin. Block sizes vary (32..512) like on the MPC.
Stereo render(NoctoSynth& s, double seconds, std::vector<Ev> evs, std::vector<Auto> autos = {}, int fixedBlock = 0)
{
    const int total = (int)(seconds * gSr);
    Stereo o;
    o.L.assign((size_t)total, 0.0f); o.R.assign((size_t)total, 0.0f);
    std::vector<float> bl(512), br(512);
    float* outs[2] = {bl.data(), br.data()};
    mpc::MidiEvent blockEv[128];
    static const int sizes[] = {128, 32, 512, 64, 256, 100, 37, 480};
    int bi = 0;
    for (int pos = 0; pos < total;)
    {
        const int want = fixedBlock ? fixedBlock : sizes[bi++ % 8];
        int n = std::min(want, total - pos);
        for (int c : gCuts) if (c > pos && c < pos + n) n = c - pos;
        for (const Auto& a : autos) if (a.at >= pos && a.at < pos + n) s.set(a.index, a.value);
        int ne = 0;
        for (const Ev& e : evs)
            if (e.at >= pos && e.at < pos + n && ne < 128) { blockEv[ne] = e.e; blockEv[ne].sampleOffset = e.at - pos; ++ne; }
        for (int a = 1; a < ne; ++a)
            for (int c = a; c > 0 && blockEv[c].sampleOffset < blockEv[c - 1].sampleOffset; --c) std::swap(blockEv[c], blockEv[c - 1]);
        std::fill(bl.begin(), bl.end(), 0.0f);
        std::fill(br.begin(), br.end(), 0.0f);
        mpc::ProcessContext ctx;
        ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = n;
        ctx.midi = blockEv; ctx.numMidiEvents = ne; ctx.sampleRate = gSr;
        if (gTransport) gTransport(pos, ctx.transport);
        else if (gBpm > 0.0)
        {
            ctx.transport.valid = ctx.transport.playing = ctx.transport.tempoValid = ctx.transport.ppqValid = true;
            ctx.transport.bpm = gBpm;
            ctx.transport.ppqPos = (double)pos / gSr * gBpm / 60.0;
        }
        const auto t0 = std::chrono::steady_clock::now();
        s.process(ctx);
        o.busySec += std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (gTrack) gTrack->push_back(s.get(gTrackIndex));
        for (int i = 0; i < n; ++i)
        {
            if (!std::isfinite(bl[(size_t)i]) || !std::isfinite(br[(size_t)i])) { ++o.bad; bl[(size_t)i] = br[(size_t)i] = 0.0f; }
            o.L[(size_t)(pos + i)] = bl[(size_t)i];
            o.R[(size_t)(pos + i)] = br[(size_t)i];
        }
        pos += n;
    }
    return o;
}

Ev on(double t, int key, int vel = 100) { return {(int)(t * gSr), mpc::MidiEvent::noteOn(0, key, vel)}; }
Ev off(double t, int key) { return {(int)(t * gSr), mpc::MidiEvent::noteOff(0, key)}; }

double db(double x) { return 20.0 * std::log10(x + 1e-12); }
double rms(const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)(t1 * gSr));
    double s = 0.0;
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return std::sqrt(s / (double)std::max<size_t>(1, b - a));
}
double peak(const Stereo& s)
{
    double p = 0.0;
    for (size_t i = 0; i < s.L.size(); ++i) p = std::max(p, (double)std::max(std::fabs(s.L[i]), std::fabs(s.R[i])));
    return p;
}
// Amplitude of the component at `hz` between t0 and t1 (Hann window).
double tone(const std::vector<float>& x, double hz, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)(t1 * gSr));
    double re = 0.0, im = 0.0, wsum = 0.0;
    const double w = 2.0 * 3.141592653589793 * hz / gSr, n = (double)(b - a);
    for (size_t i = a; i < b; ++i)
    {
        const double h = 0.5 - 0.5 * std::cos(2.0 * 3.141592653589793 * (double)(i - a) / n);
        re += h * x[i] * std::cos(w * (double)i); im += h * x[i] * std::sin(w * (double)i); wsum += h;
    }
    return 2.0 * std::sqrt(re * re + im * im) / wsum;
}
// Frequency of a clean periodic signal from its rising zero crossings.
double zeroCrossHz(const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr), b = std::min(x.size(), (size_t)(t1 * gSr));
    double first = -1.0, last = -1.0; int count = 0;
    for (size_t i = a + 1; i < b; ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const double t = (double)(i - 1) + (double)(-x[i - 1]) / (double)(x[i] - x[i - 1]);
            if (first < 0.0) first = t;
            last = t; ++count;
        }
    return count > 1 ? (double)(count - 1) * gSr / (last - first) : 0.0;
}
// Largest jump between neighbouring samples that the neighbours do not explain (a click detector):
// |x[i] - 2 x[i-1] + x[i-2]|, the second difference.
double maxKink(const std::vector<float>& x, double t0, double t1)
{
    const size_t a = (size_t)(t0 * gSr) + 2, b = std::min(x.size(), (size_t)(t1 * gSr));
    double m = 0.0;
    for (size_t i = a; i < b; ++i) m = std::max(m, std::fabs((double)x[i] - 2.0 * x[i - 1] + x[i - 2]));
    return m;
}

NoctoSynth* fresh(int program = 0)
{
    NoctoSynth* s = new NoctoSynth();
    s->setProgram(program);
    s->prepare((double)gSr, 512);
    return s;
}

// --- 1 ------------------------------------------------------------------------------------------
void programs()
{
    std::printf("\n== Built-in programs ==\n");
    NoctoSynth probe;
    const int n = probe.numPrograms();
    // Programs come from presets/*.json (Phase 8 on); the 4 Init templates stay programs 0..3 for ever.
    const bool ini = n >= 4 && std::string(probe.programName(0)) == "INI Basic" && std::string(probe.programName(1)) == "INI Pad" &&
                     std::string(probe.programName(2)) == "INI Pattern" && std::string(probe.programName(3)) == "INI Drum";
    check(ini, "%d built-in programs; 0..3 are INI Basic, INI Pad, INI Pattern, INI Drum", n);
    for (int p = 0; p < n; ++p)
    {
        NoctoSynth* s = fresh(p);
        std::vector<Ev> ev;
        double len = 6.0;
        const std::string name = s->programName(p);
        if (name == "INI Pad")
        {
            for (int k : {48, 55, 60, 63, 67}) { ev.push_back(on(0.0, k, 90)); ev.push_back(off(3.5, k)); }
            len = 8.0;
        }
        else if (name == "INI Pattern")
        {
            // Pattern is Arp: two held chords, the arp plays them (1/16 at the default 120 BPM)
            for (int k : {48, 55, 60, 63}) { ev.push_back(on(0.0, k, 100)); ev.push_back(off(1.9, k)); }
            for (int k : {46, 53, 58, 62, 65}) { ev.push_back(on(2.0, k, 100)); ev.push_back(off(3.9, k)); }
            len = 5.0;
        }
        else if (name == "INI Drum")
        {
            const int keys[] = {36, 36, 43, 36, 48, 36, 31, 36};
            for (int i = 0; i < 8; ++i) { ev.push_back(on(i * 0.4, keys[i], i % 2 ? 90 : 120)); ev.push_back(off(i * 0.4 + 0.2, keys[i])); }
            len = 4.5;
        }
        else
        {
            for (int k : {48, 60, 64, 67}) { ev.push_back(on(0.0, k)); ev.push_back(off(2.0, k)); }
            ev.push_back(on(2.5, 72)); ev.push_back(off(3.0, 72));
            ev.push_back(on(3.0, 76)); ev.push_back(off(3.5, 76));
            ev.push_back({(int)(3.6 * gSr), mpc::MidiEvent::cc(0, 1, 127)});      // wheel up: its filter closes
            ev.push_back(on(3.7, 60)); ev.push_back(off(4.7, 60));
            len = 5.5;
        }
        Stereo o = render(*s, len, ev);
        char path[512];
        std::snprintf(path, sizeof(path), "%s/prog_%d_%d.wav", gOut.c_str(), p, gSr);
        writeWav16(path, o, gSr);
        const double pk = peak(o), tail = std::max(rms(o.L, len - 0.05, len), rms(o.R, len - 0.05, len));
        check(o.bad == 0 && pk > 0.01 && pk < 1.0, "program %d \"%s\": peak %.1f dBFS, rms %.1f dBFS, end of tail %.1f dBFS, NaN/Inf %d, %.2f%% of real time",
              p, name.c_str(), db(pk), db(rms(o.L, 0.0, len)), db(tail), o.bad, 100.0 * o.busySec / len);
        delete s;
    }
}

// --- 2, 3 ---------------------------------------------------------------------------------------
void pitchAndSub()
{
    std::printf("\n== Pitch and Sub ==\n");
    {
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, 6.0f);                         // Sine
        s->set(ncs::kFilterMode, 0.0f);
        s->prepare((double)gSr, 512);
        Stereo o = render(*s, 1.5, {on(0.0, 69), off(1.4, 69)});
        const double hz = zeroCrossHz(o.L, 0.3, 1.3);
        check(std::fabs(hz - 440.0) < 0.05, "sine at A4 is %.3f Hz at %d Hz sample rate", hz, gSr);
        delete s;
    }
    for (int oct = 0; oct < 2; ++oct)
    {
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, 6.0f);
        s->set(ncs::kFilterMode, 0.0f);
        s->set(ncs::kSub, 100.0f);
        s->set(ncs::kSubOct, (float)oct);
        s->prepare((double)gSr, 512);
        Stereo o = render(*s, 1.5, {on(0.0, 69), off(1.4, 69)});
        const double f = tone(o.L, 440.0, 0.4, 1.2), s1 = tone(o.L, 220.0, 0.4, 1.2), s2 = tone(o.L, 110.0, 0.4, 1.2);
        const double want = oct == 0 ? s1 : s2, other = oct == 0 ? s2 : s1;
        check(std::fabs(db(want) - db(f)) < 0.5 && db(other) < db(want) - 50.0 && std::fabs(tone(o.L, oct ? 110.0 : 220.0, 0.4, 1.2) - tone(o.R, oct ? 110.0 : 220.0, 0.4, 1.2)) < 1e-4,
              "Sub %s at 100%%: note %.1f dB, 220 Hz %.1f dB, 110 Hz %.1f dB (the Sub is as loud as the sine, centred)",
              oct == 0 ? "-1 Oct" : "-2 Oct", db(f), db(s1), db(s2));
        delete s;
    }
    {   // Sub moved by a knob while a note sounds: no click
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, 6.0f);
        s->set(ncs::kFilterMode, 0.0f);
        s->prepare((double)gSr, 512);
        Stereo o = render(*s, 2.0, {on(0.0, 45), off(1.9, 45)}, {{(int)(0.5 * gSr), ncs::kSub, 100.0f}, {(int)(1.2 * gSr), ncs::kSub, 0.0f}});
        const double k = maxKink(o.L, 0.3, 1.8);
        check(k < 0.002, "Sub switched 0 -> 100 -> 0 %% under a held note: largest kink %.5f (a click would be > 0.01)", k);
        delete s;
    }
}

// --- 4 ------------------------------------------------------------------------------------------
void scan()
{
    std::printf("\n== Scan ==\n");
    double level[2] = {0, 0}, h8[2] = {0, 0};
    for (int i = 0; i < 2; ++i)
    {
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, 34.0f);                        // Build
        s->set(ncs::kScan, i ? 100.0f : 0.0f);
        s->set(ncs::kFilterMode, 0.0f);
        s->prepare((double)gSr, 512);
        Stereo o = render(*s, 1.2, {on(0.0, 36), off(1.1, 36)});
        level[i] = rms(o.L, 0.3, 1.0);
        h8[i] = tone(o.L, 65.406 * 8.0, 0.3, 1.0);
        delete s;
    }
    check(db(h8[0]) < db(level[0]) - 60.0 && db(h8[1]) > db(level[1]) - 40.0 && std::fabs(db(level[0]) - db(level[1])) < 1.0,
          "Build table: Scan 0%% rms %.1f dB (8th harmonic %.1f dB), Scan 100%% rms %.1f dB (8th harmonic %.1f dB)",
          db(level[0]), db(h8[0]), db(level[1]), db(h8[1]));

    // Every table, Scan swept 0 -> 100 -> 0 % over 4 s under a held note: equal loudness and no clicks.
    Stereo all;
    for (int w = ncs::kFirstTable; w < ncs::kNumWaves; ++w)
    {
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, (float)w);
        s->set(ncs::kFilterMode, 0.0f);
        s->prepare((double)gSr, 512);
        std::vector<Auto> au;
        for (int i = 0; i <= 400; ++i)
        {
            const double t = 0.25 + i * 0.01;
            au.push_back({(int)(t * gSr), ncs::kScan, (float)(i <= 200 ? i * 0.5 : (400 - i) * 0.5)});
        }
        Stereo o = render(*s, 4.6, {on(0.0, 48), off(4.4, 48)}, au);
        double lo = 1e9, hi = 0.0;
        for (double t = 0.3; t < 4.2; t += 0.1) { const double r = rms(o.L, t, t + 0.1); lo = std::min(lo, r); hi = std::max(hi, r); }
        check(o.bad == 0 && db(hi) - db(lo) < 4.0, "table %d \"%s\": Scan sweep rms %.1f .. %.1f dB (spread %.1f dB), peak %.1f dBFS",
              w, ncs::WaveBank::shared().name(w), db(lo), db(hi), db(hi) - db(lo), db(peak(o)));
        all.L.insert(all.L.end(), o.L.begin(), o.L.end());
        all.R.insert(all.R.end(), o.R.begin(), o.R.end());
        delete s;
    }
    char path[512];
    std::snprintf(path, sizeof(path), "%s/scan_%d.wav", gOut.c_str(), gSr);
    writeWav16(path, all, gSr);
}

// --- 5 ------------------------------------------------------------------------------------------
void waves()
{
    std::printf("\n== Waves ==\n");
    Stereo all;
    double lo = 1e9, hi = 0.0;
    int bad = 0;
    for (int w = 0; w < ncs::kNumWaves; ++w)
    {
        NoctoSynth* s = fresh(0);
        s->set(ncs::kWaveA, (float)w);
        s->set(ncs::kFilterMode, 0.0f);
        s->prepare((double)gSr, 512);
        Stereo o = render(*s, 0.9, {on(0.0, 48), off(0.7, 48)});
        const double r = rms(o.L, 0.2, 0.7);
        std::printf("      %2d %-10s rms %6.1f dB  peak %6.1f dBFS\n", w, ncs::WaveBank::shared().name(w), db(r), db(peak(o)));
        lo = std::min(lo, r); hi = std::max(hi, r);
        bad += o.bad + (peak(o) >= 1.0 ? 1 : 0);
        all.L.insert(all.L.end(), o.L.begin(), o.L.end());
        all.R.insert(all.R.end(), o.R.begin(), o.R.end());
        delete s;
    }
    check(bad == 0 && db(hi) - db(lo) < 6.0, "%d waves at C3: rms %.1f .. %.1f dB (spread %.1f dB), none clipped, no NaN/Inf",
          ncs::kNumWaves, db(lo), db(hi), db(hi) - db(lo));
    char path[512];
    std::snprintf(path, sizeof(path), "%s/waves_%d.wav", gOut.c_str(), gSr);
    writeWav16(path, all, gSr);
}

// --- 6 ------------------------------------------------------------------------------------------
void twoInstances()
{
    std::printf("\n== Several instances (one shared worker pool) ==\n");
    std::vector<Ev> ev;
    for (int k : {36, 48, 55, 60, 64, 67, 72, 76}) { ev.push_back(on(0.0, k)); ev.push_back(off(1.5, k)); }
    auto make = [&]() { NoctoSynth* s = fresh(1); s->set(ncs::kUnison, 4.0f); s->prepare((double)gSr, 512); return s; };
    NoctoSynth* ref = make();
    const Stereo alone = render(*ref, 2.0, ev, {}, 128);
    delete ref;
    NoctoSynth* a = make();
    NoctoSynth* b = make();
    NoctoSynth* c = make();
    Stereo oa, ob, oc;
    std::thread ta([&] { oa = render(*a, 2.0, ev, {}, 128); });
    std::thread tb([&] { ob = render(*b, 2.0, ev, {}, 128); });
    std::thread tc([&] { oc = render(*c, 2.0, ev, {}, 128); });
    ta.join(); tb.join(); tc.join();
    delete a; delete b; delete c;
    double diff = 0.0;
    for (size_t i = 0; i < alone.L.size(); ++i)
        diff = std::max(diff, (double)std::max(std::max(std::fabs(alone.L[i] - oa.L[i]), std::fabs(alone.L[i] - ob.L[i])), std::fabs(alone.R[i] - oc.R[i])));
    check(diff == 0.0 && oa.bad + ob.bad + oc.bad == 0, "3 instances on 3 threads at once: each output equals a lone instance's (largest difference %.2g)", diff);
    NoctoSynth* again = make();                         // the pool stopped with the last instance; it must start again
    const Stereo later = render(*again, 2.0, ev, {}, 128);
    delete again;
    double d2 = 0.0;
    for (size_t i = 0; i < alone.L.size(); ++i) d2 = std::max(d2, (double)std::fabs(alone.L[i] - later.L[i]));
    check(d2 == 0.0, "pool stopped with the last instance and started again for a new one (difference %.2g)", d2);
}

// --- 7 ------------------------------------------------------------------------------------------
void cpu()
{
    std::printf("\n== CPU Test on this computer (orientation only; the MPC is several times slower) ==\n");
    for (int mode = 1; mode <= 2; ++mode)
        for (int q = 0; q < 4; ++q)
        {
            NoctoSynth* s = fresh(0);
            s->set(ncs::kFilterMode, 0.0f);
            s->set(ncs::kQuality, (float)q);
            s->set(ncs::kCpuTest, (float)mode);
            s->prepare((double)gSr, 512);
            render(*s, 0.5, {}, {}, 128);
            Stereo o = render(*s, 3.0, {}, {}, 128);
            std::printf("INFO  %s, Quality %d: audio thread %.2f%% of real time, partials %.0f, peak %.1f dBFS\n",
                        mode == 1 ? "Low x16  " : "Chord x16", 64 << q, 100.0 * o.busySec / 3.0, (double)s->get(ncs::kDPartials), db(peak(o)));
            if (o.bad || peak(o) >= 1.0) check(false, "CPU Test output is finite and below full scale");
            delete s;
        }
}

#include "phase2_checks.h"
#include "cpu_bench.h"
#include "phase3_checks.h"
#include "phase3_demos.h"
#include "phase4_checks.h"
#include "phase4_demos.h"
#include "phase5_checks.h"
#include "phase5_reverb.h"
#include "phase5_clicks.h"
#include "phase5_demos.h"
#include "phase6_checks.h"
#include "phase6_helpers.h"
#include "phase7_checks.h"

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: engine_check <outdir> [sr=44100]\n"); return 1; }
    gOut = argv[1];
    bool bench = false, patternOnly = false, fxOnly = false, clicksOnly = false, uiOnly = false;
    for (int i = 2; i < argc; ++i)
    {
        if (std::strncmp(argv[i], "sr=", 3) == 0) gSr = std::atoi(argv[i] + 3);
        if (std::strcmp(argv[i], "bench") == 0) bench = true;       // only the CPU table (tests/cpu_bench.h)
        if (std::strcmp(argv[i], "pattern") == 0) patternOnly = true;
        if (std::strcmp(argv[i], "fx") == 0) fxOnly = true;
        if (std::strcmp(argv[i], "clicks") == 0) clicksOnly = true;     // "clicks verbose" prints every event
        if (std::strcmp(argv[i], "ui") == 0) uiOnly = true;
        if (std::strcmp(argv[i], "verbose") == 0) gClickVerbose = true;
    }
    if (bench)                                              // "bench pattern": only the pattern table; "bench fx": only the FX tables
    {
        if (!patternOnly && !fxOnly) benchPhase3();
        if (!fxOnly) benchPhase4();
        if (!patternOnly) { benchPhase5(); fxCpu(); }
        return gFails ? 1 : 0;
    }
    if (patternOnly)                                        // only the Phase 4 checks: engine_check <outdir> sr=44100 pattern
    {
        patternClock(); patternNotes(); patternGate(); patternTransport(); patternKeys(); patternStuck(); patternMutate(); patternMod(); patternCpu(); demosPhase4();
        std::printf("\n%s (%d failed)\n", gFails ? "FAILED" : "ALL PASSED", gFails);
        return gFails ? 1 : 0;
    }
    if (uiOnly)                                             // only the Phase 6 checks: engine_check <outdir> sr=44100 ui
    {
        uiNames(); uiReadouts(); uiHelpers(); lookReadouts();
        std::printf("\n%s (%d failed)\n", gFails ? "FAILED" : "ALL PASSED", gFails);
        return gFails ? 1 : 0;
    }
    if (clicksOnly)                                         // only the click check: engine_check <outdir> sr=44100 clicks
    {
        fxClicks(); fxAutomation(); fxState();
        std::printf("\n%s (%d failed)\n", gFails ? "FAILED" : "ALL PASSED", gFails);
        return gFails ? 1 : 0;
    }
    if (fxOnly)                                             // only the Phase 5 checks: engine_check <outdir> sr=44100 fx
    {
        fxFold(); fxEnsemble(); fxDelay(); fxReverb(); fxOut(); fxMatrix(); fxClicks(); fxAutomation(); fxState(); fxCpu(); demosPhase5();
        std::printf("\n%s (%d failed)\n", gFails ? "FAILED" : "ALL PASSED", gFails);
        return gFails ? 1 : 0;
    }
    std::printf("NoctoSynth engine checks at %d Hz\n", gSr);
    {
        const auto t0 = std::chrono::steady_clock::now();
        NoctoSynth s;                                       // the first one also builds the 46 waves
        const double ms1 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const auto t1 = std::chrono::steady_clock::now();
        NoctoSynth s2;
        const double ms2 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        check(s.numParams() == ncs::kNumParams, "%d parameters declared (planned %d); creating the first instance took %.1f ms, the next %.1f ms",
              s.numParams(), (int)ncs::kNumParams, ms1, ms2);
    }
    programs();
    pitchAndSub();
    scan();
    waves();
    twoInstances();
    cpu();
    noiseLayer();
    swirl();
    bloom();
    macros();
    matrixDests();
    lfoShapes();
    cpuPhase2();
    fourWaves();
    orbit();
    stackAndStrum();
    cloudLayer();
    ascendLayer();
    halo();
    chordLock();
    patternClock();
    patternNotes();
    patternGate();
    patternTransport();
    patternKeys();
    patternStuck();
    patternMutate();
    patternMod();
    patternCpu();
    fxFold();
    fxEnsemble();
    fxDelay();
    fxReverb();
    fxOut();
    fxMatrix();
    fxClicks();
    fxAutomation();
    fxState();
    fxCpu();
    uiNames();
    uiReadouts();
    uiHelpers();
    lookReadouts();
    demos();
    demosPhase4();
    demosPhase5();
    std::printf("\n%s (%d failed)\n", gFails ? "FAILED" : "ALL PASSED", gFails);
    return gFails ? 1 : 0;
}
