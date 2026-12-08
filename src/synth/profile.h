// profile.h - the on-device CPU profiler (Phase 15). Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT
//
// Compiled ONLY into a test build:  python tools/build.py plugins/NoctoSynth --define NCS_PROFILE=1
// The release build (no define) contains none of this code.
//
// What it does: in the test build, switching SETUP's CPU Test to Chord x16 starts an automatic run
// through every built-in program. For each program it loads the program the way the MPC's PRESET
// field does, plays the CPU Test chord (Chord x16) for 1 s of warm-up and 10 s of measuring, then
// Low x16 the same way, and writes one line to "profile.csv" in the plugin's own folder (beside
// plugin.json), so `mpc_remote.py export` brings it back. About 23 s per program, about 42 minutes
// for 108 programs. Switching CPU Test to anything else stops the run (what was measured stays in the
// file). At the end CPU Test goes back to Off and the program that was loaded before is loaded again.
//
// It runs on the helper thread (display.h, notifierLoop), never on the audio thread: it only reads the
// read-outs the audio thread already publishes (DSP Load, DSP Peak, CPU Total, Partials), writes
// parameters and the file. The audio code is the release code.

#ifndef NOCTO_SYNTH_PROFILE_H
#define NOCTO_SYNTH_PROFILE_H

#include "synth/plugin.h"

#if NCS_PROFILE

#include <algorithm>
#include <cstdio>
#include <ctime>

#ifndef NCS_PROFILE_COUNT
#define NCS_PROFILE_COUNT numPrograms()              // a smaller number only for testing the profiler itself
#endif

namespace ncs {

namespace profdetail {
inline float median(float* v, int n)
{
    if (n <= 0) return 0.0f;
    std::sort(v, v + n);
    return (n & 1) ? v[n / 2] : 0.5f * (v[n / 2 - 1] + v[n / 2]);
}
// The highest mean over 4 readings in a row (1 s): a sustained peak, not one noisy reading.
inline float maxOf1s(const float* v, int n)
{
    if (n <= 0) return 0.0f;
    if (n < 4) { float s = 0.0f; for (int i = 0; i < n; ++i) s += v[i]; return s / (float)n; }
    float best = 0.0f;
    for (int i = 0; i + 4 <= n; ++i) best = std::max(best, 0.25f * (v[i] + v[i + 1] + v[i + 2] + v[i + 3]));
    return best;
}
} // namespace profdetail

inline void NoctoSynth::profWrite(const char* text, bool truncate)
{
    const std::string path = mpc::pluginFolder() + "/profile.csv";
    if (std::FILE* f = std::fopen(path.c_str(), truncate ? "w" : "a"))
    {
        std::fputs(text, f);
        std::fclose(f);
    }
}

inline void NoctoSynth::profSetCpuTest(int v)
{
    prof_.expect = v;
    set(kCpuTest, (float)v);
    notifyHostParameterChanged(kCpuTest);
}

// One mode finished: its numbers as CSV fields.
inline void NoctoSynth::profSummarise(char* out, size_t size)
{
    Prof& P = prof_;
    float tmp[Prof::kMaxSamples];
    const int n = P.n;
    std::copy(P.dsp, P.dsp + n, tmp);  const float dspMed = profdetail::median(tmp, n);
    std::copy(P.cpu, P.cpu + n, tmp);  const float cpuMed = profdetail::median(tmp, n);
    const float dspMax = profdetail::maxOf1s(P.dsp, n), cpuMax = profdetail::maxOf1s(P.cpu, n);
    float peak = 0.0f, parts = 0.0f;
    for (int i = 0; i < n; ++i) { peak = std::max(peak, P.peak[i]); parts += P.parts[i]; }
    std::snprintf(out, size, "%.2f,%.2f,%.2f,%.1f,%.1f,%.0f", dspMed, dspMax, peak, cpuMed, cpuMax, n ? parts / (float)n : 0.0f);
}

// Helper thread, every tick.
inline void NoctoSynth::profileTick()
{
    Prof& P = prof_;
    const int cpu = getInt(kCpuTest);
    const uint64_t now = ncs::nowNs();
    const double kWarm = 1.0, kMeasure = 10.0, kEvery = 0.25;   // seconds

    if (P.phase == Prof::kIdle)
    {
        const uint64_t loaded = loadNs_.load(std::memory_order_acquire);
        const bool afterLoad = loaded != 0 && now >= loaded && now - loaded < 3000000000ull;
        if (cpu == 2 && P.lastSeen != 2 && !afterLoad)
        {   // the user switched CPU Test to Chord x16: start
            P.prog = 0;
            P.startProg = racyLoad(currentProgram_);
            P.expect = 2;
            char head[1024];
            const std::time_t t = std::time(nullptr);
            char when[64] = "?";
            if (const std::tm* lt = std::localtime(&t)) std::strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", lt);
            const int rt = pool_ ? (int)pool_->realtimeStatus() : -1;
            std::snprintf(head, sizeof(head),
                          "# NoctoSynth CPU profile (test build, version %d), %s\n"
                          "# sample rate %.0f Hz, %d programs, worker threads %d, worker priority %d "
                          "(0 unknown, 1 realtime ok, 2 failed, 3 host not realtime), Polyphony %d, Quality %d partials\n"
                          "# per mode: 1 s warm-up, then 10 s of read-outs every 0.25 s. med = median, max1s = highest 1 s "
                          "mean, peak = worst DSP Peak read-out, parts = mean partials rendered\n"
                          "prog,name,chord_dsp_med,chord_dsp_max1s,chord_peak,chord_cpu_med,chord_cpu_max1s,chord_parts,"
                          "low_dsp_med,low_dsp_max1s,low_peak,low_cpu_med,low_cpu_max1s,low_parts\n",
                          (int)info().version, when, (double)fs_, (int)(NCS_PROFILE_COUNT), pool_ ? pool_->numWorkers() : 0, rt,
                          getInt(kPolyphony), 64 << mpc::clamp(getInt(kQuality), 0, 3));
            profWrite(head, true);
            P.phase = Prof::kLoad;
        }
        P.lastSeen = cpu;
        return;
    }

    if (cpu != P.expect)
    {   // the user moved CPU Test: stop, keep what was written
        char line[128];
        std::snprintf(line, sizeof(line), "# stopped by the user at program %d\n", P.prog);
        profWrite(line, false);
        P.phase = Prof::kIdle;
        P.lastSeen = cpu;
        return;
    }

    const double since = (double)(now - P.t0) * 1e-9;
    switch (P.phase)
    {
    case Prof::kLoad:
        if (cpu != 2) profSetCpuTest(2);
        applyProgram(P.prog);                    // fades the old sound out, loads, the audio thread resets
        P.t0 = ncs::nowNs();
        P.phase = Prof::kChordWarm;
        break;
    case Prof::kChordWarm:
    case Prof::kLowWarm:
        if (since >= kWarm)
        {
            P.n = 0;
            P.t0 = P.tLast = now;
            P.phase = P.phase == Prof::kChordWarm ? Prof::kChordMeasure : Prof::kLowMeasure;
        }
        break;
    case Prof::kChordMeasure:
    case Prof::kLowMeasure:
        if ((double)(now - P.tLast) * 1e-9 >= kEvery && P.n < Prof::kMaxSamples)
        {
            P.tLast = now;
            P.dsp[P.n] = get(kDLoad);
            P.cpu[P.n] = get(kDCpu);
            P.peak[P.n] = get(kDPeak);
            P.parts[P.n] = get(kDPartials);
            ++P.n;
        }
        if (since >= kMeasure)
        {
            if (P.phase == Prof::kChordMeasure)
            {
                profSummarise(P.chord, sizeof(P.chord));
                profSetCpuTest(1);
                P.t0 = ncs::nowNs();
                P.phase = Prof::kLowWarm;
            }
            else
            {
                char low[128], line[512];
                profSummarise(low, sizeof(low));
                const char* name = programName(P.prog);
                std::snprintf(line, sizeof(line), "%d,%s,%s,%s\n", P.prog, name ? name : "?", P.chord, low);
                profWrite(line, false);
                if (++P.prog < NCS_PROFILE_COUNT) P.phase = Prof::kLoad;
                else
                {
                    profWrite("# done\n", false);
                    profSetCpuTest(0);
                    if (P.startProg >= 0 && P.startProg < numPrograms()) applyProgram(P.startProg);
                    P.phase = Prof::kIdle;
                    P.lastSeen = 0;
                }
            }
        }
        break;
    default:
        P.phase = Prof::kIdle;
        break;
    }
}

} // namespace ncs

#endif // NCS_PROFILE

#endif // NOCTO_SYNTH_PROFILE_H
