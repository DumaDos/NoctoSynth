// NoctoSynth CPU bench (not part of the plugin). Included by engine_check.cpp, inside its unnamed
// namespace, after phase2_checks.h (it uses blank(), plus(), slot()).
//
//   engine_check <outdir> sr=44100 bench
//
// prints, for the CPU Test chords (16 voices, Quality 256), the audio thread's share of real time and
// the total over all threads (the CPU Total read-out) for a list of sounds. The MPC is several times
// slower than this computer; what carries over is the RATIO between a row and the plain saw.

struct BenchRow { const char* name; Set p; };

// One sound: best of 3 runs of 2 s. total = all threads' time as a share of one core.
void benchOne(const Set& p, int mode, double& audio, double& total, double& partials)
{
    NoctoSynth* s = blank(plus(p, {{ncs::kCpuTest, (float)mode}, {ncs::kVolume, -12.0f}}));
    render(*s, 1.0, {}, {}, 128);
    audio = 1e9; total = 1e9; partials = 0.0;
    for (int k = 0; k < 3; ++k)
    {
        std::vector<float> tr;
        gTrack = &tr; gTrackIndex = ncs::kDCpu;
        const Stereo o = render(*s, 2.0, {}, {}, 128);
        gTrack = nullptr;
        double sum = 0.0;
        for (float v : tr) sum += v;
        audio = std::min(audio, 100.0 * o.busySec / 2.0);
        total = std::min(total, sum / (double)std::max<size_t>(1, tr.size()));
        partials = s->get(ncs::kDPartials);
        if (o.bad || peak(o) >= 1.0) check(false, "bench output is finite and below full scale (peak %.1f dBFS)", db(peak(o)));
    }
    delete s;
}

void benchTable(const std::vector<BenchRow>& rows)
{
    std::printf("\n== CPU bench on this computer, 16 voices, Quality 256, %d Hz ==\n", gSr);
    std::printf("      %-44s | Chord x16: audio  total   x  | Low x16: audio  total   x\n", "sound");
    double base[3] = {0, 1, 1};
    for (size_t i = 0; i < rows.size(); ++i)
    {
        double a[3], t[3], n[3];
        for (int mode = 2; mode >= 1; --mode) benchOne(rows[i].p, mode, a[mode], t[mode], n[mode]);
        if (i == 0) { base[1] = t[1]; base[2] = t[2]; }
        std::printf("BENCH %-44s |          %6.2f %6.2f %5.2f |        %6.2f %6.2f %5.2f   (%4.0f / %4.0f partials)\n",
                    rows[i].name, a[2], t[2], t[2] / base[2], a[1], t[1], t[1] / base[1], n[2], n[1]);
    }
}
