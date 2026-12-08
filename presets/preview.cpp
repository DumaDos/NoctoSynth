// NoctoSynth preset preview renderer (DESIGN.md section 7). Not part of the plugin: build_presets.py
// compiles it for this computer and runs it once per render.
//
//   preview params out.json
//       writes the plugin's parameter table (id, name, kind, range, default, choices, automatable) and
//       every built-in program's 218 values, read from the plugin class itself
//
//   preview out.wav program=N [phrase=chords] [vel=100] [mw=0] [at=0] [bpm=0] [block=128] [sr=44100]
//                   [p<index>=<plain> ...]
//       loads built-in program N exactly like the MPC does (setProgram before prepare), applies the
//       p<index> overrides (used by the audit to switch a layer off), plays a phrase and writes a 16-bit
//       stereo WAV. mw / at hold the mod wheel / aftertouch (channel and poly) at that value for the
//       whole phrase. bpm > 0 runs the song transport at that tempo, so patterns play in time; bpm=0
//       leaves the transport stopped (patterns run on their own clock). Prints peak, RMS over the held
//       part, the BS.1770 momentary-max loudness the tool levels by, and the audio thread's time.
//
//   preview cpu program=N [test=1] [p<index>=<plain> ...]      (test=1: Low x16 instead of Chord x16)
//       the CPU Test chord (Chord x16: 16 voices C2..C6, Quality as the program sets it) through the
//       program's sound for 3 x 2 s at 44.1 kHz; prints the audio thread's share of real time and the
//       CPU Total read-out (all threads, % of one core). build_presets.py turns the ratio to INI Basic
//       into an estimate for the Live III.
//
// Phrases (beats at bpm, 100 BPM when bpm=0): chords, stabs, melody, bass, arp (a chord held 8 beats for
// a pattern), drums (single hits on several keys), swell (one note held 6 s), hold (a chord held 6 s),
// note (C3 held 6 s), low (C2 held 6 s), repeat (C4 played 12 times, half a beat apart: how one pluck
// differs from the next), slow (two chords of 7 s), long (one chord held 24 s), seq (one key moving C3 for 8
// beats, A-flat 2 for 4, B-flat 2 for 4: a sequence transposed by the held key) and seqlow (the same an
// octave down).
//
// Compiled with -DNCS_NO_PRESETS for the parameter dump, so the dump never depends on the generated
// preset table (synth/params.h).
#include "../src/NoctoSynth.cpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

using ncs::NoctoSynth;
struct Note { double on, off; int key, vel; };

std::vector<Note> phrase(const std::string& name, int vel, double bpm)
{
    const double b = 60.0 / (bpm > 0.0 ? bpm : 100.0);
    std::vector<Note> n;
    auto chord = [&](double on, double off, std::initializer_list<int> keys, int v) {
        for (int k : keys) n.push_back({on, off, k, v});
    };
    if (name == "bass")
    {
        n.push_back({0.0 * b, 1.6 * b, 36, vel});
        n.push_back({2.0 * b, 2.6 * b, 36, vel - 15});
        n.push_back({3.0 * b, 4.6 * b, 36, vel});
        n.push_back({4.4 * b, 5.8 * b, 43, vel});           // overlaps: glide on legato presets
        n.push_back({5.6 * b, 7.6 * b, 34, vel});
        n.push_back({8.0 * b, 10.5 * b, 31, vel});
    }
    else if (name == "melody")
    {
        const int keys[] = {72, 75, 77, 79, 82, 79, 77, 75};
        const int vels[] = {0, -20, -10, -5, 0, -20, -10, -15};
        for (int i = 0; i < 8; ++i)
        {
            const double len = (i == 3 || i == 7) ? 0.6 * b : 0.45 * b;
            n.push_back({i * 0.5 * b, i * 0.5 * b + len, keys[i], vel + vels[i]});
        }
        n.push_back({4.0 * b, 7.0 * b, 72, vel});
    }
    else if (name == "stabs")
    {
        const double at[] = {0.0, 0.75, 1.5, 2.5};
        for (double t : at) chord(t * b, t * b + 0.35 * b, {60, 63, 67, 70}, vel);
        chord(3.0 * b, 3.35 * b, {58, 62, 65, 69}, vel - 10);
        chord(4.0 * b, 6.0 * b, {56, 60, 63, 67}, vel);
    }
    else if (name == "arp") chord(0.0, 8.0 * b, {48, 55, 60, 63}, vel);
    else if (name == "drums")
    {
        const int keys[] = {36, 38, 42, 36, 45, 38, 48, 42};
        for (int i = 0; i < 8; ++i) n.push_back({i * 0.5 * b, i * 0.5 * b + 0.25 * b, keys[i], vel - (i % 2) * 20});
    }
    else if (name == "swell") n.push_back({0.0, 6.0, 60, vel});
    else if (name == "hold") chord(0.0, 6.0, {48, 55, 63, 70}, vel);
    else if (name == "note") n.push_back({0.0, 6.0, 48, vel});
    else if (name == "low") n.push_back({0.0, 6.0, 36, vel});
    else if (name == "repeat")                                              // plucks: the same key 12 times
        for (int i = 0; i < 12; ++i) n.push_back({i * 0.5 * b, i * 0.5 * b + 0.3 * b, 60, vel});
    else if (name == "seq" || name == "seqlow")                             // sequences: one key, C then A-flat, B-flat
    {
        const int o = name == "seq" ? 0 : -12;                              // seqlow: an octave down (bass lines)
        n.push_back({0.0 * b, 8.0 * b, 48 + o, vel});
        n.push_back({8.0 * b, 12.0 * b, 44 + o, vel});
        n.push_back({12.0 * b, 16.0 * b, 46 + o, vel});
    }
    else if (name == "long") chord(0.0, 24.0, {48, 55, 63, 70}, vel);     // soundscapes: 24 s to evolve in
    else if (name == "slow")                                                // pads: two chords of 7 s
    {
        chord(0.0, 7.0, {48, 55, 58, 62, 63}, vel);                         // C minor add 9
        chord(7.0, 14.0, {44, 51, 55, 60, 63}, vel - 10);                   // A-flat major 7
    }
    else  // chords
    {
        chord(0.0, 4.5 * b, {48, 55, 58, 62, 63}, vel);            // C minor add 9
        chord(4.5 * b, 9.0 * b, {44, 51, 55, 60, 63}, vel - 10);    // A-flat major 7
    }
    for (Note& x : n) x.vel = std::max(1, std::min(127, x.vel));
    return n;
}

// Loudness as ITU-R BS.1770 measures it: K-weighting (high shelf + high-pass), mean square over 400 ms
// windows every 100 ms, both channels summed. Returns the loudest window (momentary max, LUFS).
double momentaryMax(const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    struct Bq { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0;
                double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    auto shelf = [&]() {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan(3.141592653589793 * f0 / sr), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        Bq q; q.b0 = (Vh + Vb * K / Q + K * K) / a0; q.b1 = 2.0 * (K * K - Vh) / a0; q.b2 = (Vh - Vb * K / Q + K * K) / a0;
        q.a1 = 2.0 * (K * K - 1.0) / a0; q.a2 = (1.0 - K / Q + K * K) / a0; return q; };
    auto highpass = [&]() {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan(3.141592653589793 * f0 / sr), a0 = 1.0 + K / Q + K * K;
        Bq q; q.b0 = 1.0; q.b1 = -2.0; q.b2 = 1.0; q.a1 = 2.0 * (K * K - 1.0) / a0; q.a2 = (1.0 - K / Q + K * K) / a0; return q; };
    Bq s1[2] = {shelf(), shelf()}, s2[2] = {highpass(), highpass()};
    const size_t n = L.size(), hop = (size_t)(sr / 10), win = 4 * hop;
    std::vector<double> sq((n + hop - 1) / hop + 1, 0.0);
    for (size_t i = 0; i < n; ++i)
    {
        const double l = s2[0].run(s1[0].run(L[i])), r = s2[1].run(s1[1].run(R[i]));
        sq[i / hop] += l * l + r * r;
    }
    double best = 1e-30;
    for (size_t b = 0; b + 4 <= sq.size(); ++b)
        best = std::max(best, (sq[b] + sq[b + 1] + sq[b + 2] + sq[b + 3]) / (double)win);
    return -0.691 + 10.0 * std::log10(best);
}

void writeWav16(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::printf("cannot write %s\n", path); std::exit(1); }
    const uint32_t n = (uint32_t)L.size(), bytes = n * 4;
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(1); u16(2); u32((uint32_t)sr); u32((uint32_t)sr * 4); u16(4); u16(16);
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

std::string jstr(const std::string& s)
{
    std::string o = "\"";
    for (char c : s)
    {
        if (c == '"' || c == '\\') o += '\\';
        if ((unsigned char)c < 32) { o += ' '; continue; }
        o += c;
    }
    return o + "\"";
}

int dumpParams(const char* path)
{
    NoctoSynth* s = new NoctoSynth();
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::printf("cannot write %s\n", path); return 1; }
    static const char* const kinds[] = {"float", "int", "bool", "choice"};
    std::fprintf(f, "{\n  \"numProgramParams\": %d,\n  \"params\": [\n", ncs::kNumProgramParams);
    for (int i = 0; i < s->numParams(); ++i)
    {
        const mpc::Param& p = s->param(i);
        std::string ch = "[";
        for (size_t k = 0; k < p.choices.size(); ++k) ch += (k ? ", " : "") + jstr(p.choices[k]);
        ch += "]";
        std::fprintf(f, "    {\"index\": %d, \"id\": %s, \"name\": %s, \"unit\": %s, \"kind\": \"%s\", \"min\": %.9g, "
                        "\"max\": %.9g, \"default\": %.9g, \"log\": %s, \"automatable\": %s, \"choices\": %s}%s\n",
                     i, jstr(p.id).c_str(), jstr(p.name).c_str(), jstr(p.unit).c_str(), kinds[(int)p.kind], p.min, p.max,
                     p.def, p.logarithmic ? "true" : "false", p.automatable ? "true" : "false", ch.c_str(),
                     i + 1 < s->numParams() ? "," : "");
    }
    std::fprintf(f, "  ]\n}\n");
    std::fclose(f);
    delete s;
    std::printf("wrote %s\n", path);
    return 0;
}

// The built-in programs' values, for comparing a build with an earlier one.
int dumpPrograms(const char* path)
{
    NoctoSynth* s = new NoctoSynth();
    FILE* f = std::fopen(path, "wb");
    if (!f) return 1;
    std::fprintf(f, "{\n  \"programs\": [\n");
    const int n = s->numPrograms();
    for (int p = 0; p < n; ++p)
    {
        s->setProgram(p);                                 // values as the host sees them after a program change
        std::fprintf(f, "    {\"name\": %s, \"values\": [", jstr(s->programName(p)).c_str());
        for (int k = 0; k < ncs::kNumProgramParams; ++k) std::fprintf(f, "%s%.9g", k ? ", " : "", s->get(k));
        std::fprintf(f, "]}%s\n", p + 1 < n ? "," : "");
    }
    std::fprintf(f, "  ]\n}\n");
    std::fclose(f);
    delete s;
    std::printf("wrote %s (%d programs)\n", path, n);
    return 0;
}

struct Args
{
    int program = 0, vel = 100, block = 128, mw = 0, at = 0, sr = 44100, test = 2;
    double bpm = 0.0;
    std::string phrase = "chords";
    std::vector<std::pair<int, float>> sets;
};

Args parse(int argc, char** argv, int first)
{
    Args a;
    for (int i = first; i < argc; ++i)
    {
        const std::string s = argv[i];
        const size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = s.substr(0, eq), v = s.substr(eq + 1);
        if (k == "program") a.program = std::atoi(v.c_str());
        else if (k == "phrase") a.phrase = v;
        else if (k == "vel") a.vel = std::atoi(v.c_str());
        else if (k == "block") a.block = std::max(16, std::min(1024, std::atoi(v.c_str())));
        else if (k == "sr") a.sr = std::max(22050, std::min(96000, std::atoi(v.c_str())));
        else if (k == "bpm") a.bpm = std::max(0.0, std::min(300.0, std::atof(v.c_str())));
        else if (k == "test") a.test = std::atoi(v.c_str()) == 1 ? 1 : 2;      // cpu: 1 = Low x16, 2 = Chord x16
        else if (k == "mw") a.mw = std::max(0, std::min(127, std::atoi(v.c_str())));
        else if (k == "at") a.at = std::max(0, std::min(127, std::atoi(v.c_str())));
        else if (k.size() > 1 && k[0] == 'p' && k[1] >= '0' && k[1] <= '9')
            a.sets.push_back({std::atoi(k.c_str() + 1), (float)std::atof(v.c_str())});
    }
    return a;
}

NoctoSynth* load(const Args& a)
{
    NoctoSynth* s = new NoctoSynth();
    if (a.program < 0 || a.program >= s->numPrograms()) { std::printf("no program %d\n", a.program); std::exit(1); }
    s->setProgram(a.program);
    for (const auto& kv : a.sets)
        if (kv.first >= 0 && kv.first < ncs::kNumProgramParams) s->set(kv.first, kv.second);
    s->prepare((double)a.sr, a.block);
    return s;
}

// One block through process(), with the transport running at bpm (> 0) from sample 0.
void block(NoctoSynth* s, const Args& a, int pos, int n, mpc::MidiEvent* ev, int ne, float* l, float* r)
{
    float* outs[2] = {l, r};
    std::fill(l, l + n, 0.0f);
    std::fill(r, r + n, 0.0f);
    mpc::ProcessContext ctx;
    ctx.outputs = outs; ctx.numOutputs = 2; ctx.numFrames = n;
    ctx.midi = ev; ctx.numMidiEvents = ne; ctx.sampleRate = a.sr;
    if (a.bpm > 0.0)
    {
        ctx.transport.valid = ctx.transport.playing = ctx.transport.tempoValid = ctx.transport.ppqValid = true;
        ctx.transport.bpm = a.bpm;
        ctx.transport.ppqPos = (double)pos / a.sr * a.bpm / 60.0;
        ctx.transport.samplePos = (double)pos;
    }
    s->process(ctx);
}

int renderPhrase(const char* out, const Args& a)
{
    const std::vector<Note> notes = phrase(a.phrase, a.vel, a.bpm);
    double held = 0.0;
    for (const Note& n : notes) held = std::max(held, n.off);
    const int sr = a.sr, total = (int)((held + 3.0) * sr);
    NoctoSynth* s = load(a);

    struct Ev { int at; mpc::MidiEvent e; };
    std::vector<Ev> evs;
    if (a.mw) evs.push_back({0, mpc::MidiEvent::cc(0, 1, a.mw)});
    if (a.at) { mpc::MidiEvent e; e.size = 2; e.data[0] = 0xD0; e.data[1] = (uint8_t)a.at; evs.push_back({0, e}); }
    for (const Note& n : notes)
    {
        evs.push_back({(int)(n.on * sr), mpc::MidiEvent::noteOn(0, n.key, n.vel)});
        if (a.at)
        {
            mpc::MidiEvent e; e.size = 3; e.data[0] = 0xA0; e.data[1] = (uint8_t)n.key; e.data[2] = (uint8_t)a.at;
            evs.push_back({(int)(n.on * sr) + 1, e});
        }
        evs.push_back({(int)(n.off * sr), mpc::MidiEvent::noteOff(0, n.key)});
    }
    std::vector<float> L((size_t)total, 0.0f), R((size_t)total, 0.0f), bl((size_t)a.block), br((size_t)a.block);
    mpc::MidiEvent blockEv[256];
    uint64_t busy = 0;
    int bad = 0;
    for (int pos = 0; pos < total; pos += a.block)
    {
        const int n = std::min(a.block, total - pos);
        int ne = 0;
        for (const Ev& e : evs)
            if (e.at >= pos && e.at < pos + n && ne < 256) { blockEv[ne] = e.e; blockEv[ne].sampleOffset = e.at - pos; ++ne; }
        for (int x = 1; x < ne; ++x)
            for (int c = x; c > 0 && blockEv[c].sampleOffset < blockEv[c - 1].sampleOffset; --c) std::swap(blockEv[c], blockEv[c - 1]);
        const auto t0 = std::chrono::steady_clock::now();
        block(s, a, pos, n, blockEv, ne, bl.data(), br.data());
        busy += (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
        for (int i = 0; i < n; ++i)
        {
            if (!std::isfinite(bl[(size_t)i]) || !std::isfinite(br[(size_t)i])) { ++bad; bl[(size_t)i] = br[(size_t)i] = 0.0f; }
            L[(size_t)(pos + i)] = bl[(size_t)i];
            R[(size_t)(pos + i)] = br[(size_t)i];
        }
    }
    float peak = 0.0f;
    double sum = 0.0;
    const int heldN = std::min(total, (int)(held * sr));
    for (int i = 0; i < total; ++i)
    {
        peak = std::max(peak, std::max(std::fabs(L[(size_t)i]), std::fabs(R[(size_t)i])));
        if (i < heldN) sum += 0.5 * ((double)L[(size_t)i] * L[(size_t)i] + (double)R[(size_t)i] * R[(size_t)i]);
    }
    const double audio = (double)total / sr;
    std::printf("%s: program %d (%s), %.1f s, peak %.1f dBFS, rms %.1f dBFS, loudness %.1f LUFS (momentary max), "
                "cpu %.1f%% of real time (audio thread), NaN/Inf %d\n",
                out, a.program, s->programName(a.program), audio, 20.0 * std::log10(peak + 1e-12),
                10.0 * std::log10(sum / std::max(1, heldN) + 1e-24), momentaryMax(L, R, sr),
                100.0 * (double)busy * 1e-9 / audio, bad);
    writeWav16(out, L, R, sr);
    delete s;
    return bad ? 2 : 0;
}

// The CPU Test chord through the program: best of 3 runs of 2 s after 1 s of warm-up.
int cpu(const Args& in)
{
    Args a = in;
    a.sr = 44100; a.block = 128;
    a.sets.push_back({ncs::kVolume, -12.0f});
    NoctoSynth* s = load(a);
    s->set(ncs::kCpuTest, (float)a.test);                 // Chord x16, or Low x16 with test=1
    std::vector<float> l(128), r(128);
    double audio = 1e9, total = 1e9, partials = 0.0;
    float peak = 0.0f;
    int pos = 0;
    for (int run = -1; run < 3; ++run)
    {
        const int n = (run < 0 ? 1 : 2) * a.sr;
        uint64_t busy = 0;
        double sum = 0.0;
        int count = 0;
        for (int done = 0; done < n; done += 128, pos += 128)
        {
            const auto t0 = std::chrono::steady_clock::now();
            block(s, a, pos, 128, nullptr, 0, l.data(), r.data());
            busy += (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count();
            sum += s->get(ncs::kDCpu); ++count;
            for (int i = 0; i < 128; ++i) peak = std::max(peak, std::max(std::fabs(l[(size_t)i]), std::fabs(r[(size_t)i])));
        }
        if (run < 0) continue;
        audio = std::min(audio, 100.0 * (double)busy * 1e-9 / ((double)n / a.sr));
        total = std::min(total, sum / std::max(1, count));
        partials = s->get(ncs::kDPartials);
    }
    std::printf("cpu: program %d (%s), audio %.2f%%, total %.2f%%, partials %.0f, peak %.1f dBFS\n", a.program,
                s->programName(a.program), audio, total, partials, 20.0 * std::log10(peak + 1e-12));
    delete s;
    return std::isfinite(peak) ? 0 : 2;
}

}  // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: preview params out.json | preview programs out.json | preview cpu program=N | "
                    "preview out.wav program=N [phrase=..] [vel=..] [mw=..] [at=..] [bpm=..] [p<i>=v]\n");
        return 1;
    }
    const std::string cmd = argv[1];
    if (cmd == "params") return argc > 2 ? dumpParams(argv[2]) : 1;
    if (cmd == "programs") return argc > 2 ? dumpPrograms(argv[2]) : 1;
    if (cmd == "cpu") return cpu(parse(argc, argv, 2));
    return renderPhrase(argv[1], parse(argc, argv, 2));
}
