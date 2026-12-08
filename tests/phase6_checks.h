// NoctoSynth engine checks, Phase 6 (functional touch UI). Included by engine_check.cpp, inside its
// unnamed namespace, after phase5_demos.h.
//
//   uiNames     the read-out list (parameters 224..284) is the fixed Phase 6 list; the macro names
//               follow the program (PRESET field, project load), at most 12 characters, with their
//               ids unchanged
//   uiReadouts  the read-outs added in Phase 6 move with the sound: Delay / Reverb / Halo Now,
//               Amp Env / Env2 Now, Mod 1..8 Now, Morph Y / Scan Now, Cloud / Ascend Now, Swirl Now;
//               every read-out stays finite and inside its range

// Polls until ok() (the helper thread renames the macros at the Anim Rate, 60 Hz by default).
bool waitFor(const std::function<bool()>& ok, int ms = 2000)
{
    for (int t = 0; t < ms; t += 10)
    {
        if (ok()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return ok();
}

std::string macroNames(NoctoSynth& s)
{
    std::string r;
    for (int i = 0; i < 4; ++i) r += (i ? " / " : "") + s.param(ncs::kMacro1 + i).name;
    return r;
}

void uiNames()
{
    using namespace ncs;
    std::printf("\n== Phase 6: parameter names ==\n");
    {   // the read-out list
        NoctoSynth s;
        std::vector<std::string> want = {"Voices Now", "DSP Load", "DSP Peak", "CPU Total", "Partials", "Out Level",
                                         "LFO1 Now", "LFO2 Now", "Morph Now", "Bright Now"};
        for (int b = 1; b <= 16; ++b) want.push_back("Band " + std::to_string(b));
        for (int t = 1; t <= 16; ++t) want.push_back("Trace " + std::to_string(t));
        for (const char* n : {"Step Now", "Morph Y Now", "Scan Now", "Cloud Now", "Ascend Now", "Halo Now",
                              "Amp Env Now", "Env2 Now", "Delay Now", "Reverb Now"}) want.push_back(n);
        for (int m = 1; m <= 8; ++m) want.push_back("Mod " + std::to_string(m) + " Now");
        want.push_back("Swirl Now");
        int bad = 0, longest = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            const int idx = kDVoices + (int)i;
            const bool ok = idx < s.numParams() && s.param(idx).name == want[i] && s.param(idx).id.rfind("disp_", 0) == 0;
            if (!ok) { ++bad; std::printf("      parameter %d: want \"%s\", is \"%s\"\n", idx, want[i].c_str(), idx < s.numParams() ? s.param(idx).name.c_str() : "-"); }
        }
        for (int i = 0; i < s.numParams(); ++i) longest = std::max(longest, (int)s.param(i).name.size());
        check(bad == 0 && kDVoices == 224 && kFirstHelper == 224 + (int)want.size(),
              "the read-out list is the Phase 6 list: %zu read-outs from parameter 224 (Step Now 266, Mod 1 Now 276, Swirl Now 284), %d differ",
              want.size(), bad);
        check(longest <= 12, "every parameter name fits the MPC's caption (longest %d characters, at most 12)", longest);
    }
    {   // the macro names follow the program: PRESET field, every program, project load
        NoctoSynth* s = fresh(0);
        const bool p0 = waitFor([&] { return s->param(kMacro1).name == "M1 Bright"; });
        const std::string n0 = macroNames(*s);
        s->setProgram(1);
        const bool p1 = waitFor([&] { return s->param(kMacro1).name == "M1 Bloom"; });
        const std::string n1 = macroNames(*s);
        check(p0 && n0 == "M1 Bright / M2 Motion / M3 Space / M4 Grit" && p1 && n1 == "M1 Bloom / M2 Air / M3 Width / M4 Dark",
              "the macro names follow the program: INI Basic \"%s\", after the PRESET field chose INI Pad \"%s\"", n0.c_str(), n1.c_str());
        {   // BROWSE follows the PRESET field (the Patch knob and the top bar name the playing program),
            // and following it loads nothing: after BROWSE's settle time the sound is still INI Pad
            const bool followed = waitFor([&] { return s->displayText(kPatch) == "INI Pad"; });
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            NoctoSynth ref;
            ref.setProgram(1);
            int diff = 0;
            for (int i = 0; i < kNumProgramParams; ++i) diff += s->get(i) != ref.get(i) ? 1 : 0;
            check(followed && s->displayText(kCategory) == "All" && diff == 0 && s->currentProgram() == 1,
                  "after the PRESET field chose INI Pad, Patch shows \"%s\" (Category \"%s\") and the sound stays INI Pad's (%d parameters differ)",
                  s->displayText(kPatch).c_str(), s->displayText(kCategory).c_str(), diff);
        }
        int tooLong = 0, unnamed = 0;
        for (int p = 0; p < s->numPrograms(); ++p)
        {
            s->setProgram(p);
            std::this_thread::sleep_for(std::chrono::milliseconds(150));   // several helper-thread ticks
            for (int i = 0; i < 4; ++i)
            {
                const std::string& n = s->param(kMacro1 + i).name;
                if (n.size() > 12) ++tooLong;
                if (n.rfind("Macro", 0) == 0) ++unnamed;
            }
        }
        int idsKept = 0;
        for (int i = 0; i < 4; ++i) idsKept += s->param(kMacro1 + i).id == "macro" + std::to_string(i + 1) ? 1 : 0;
        check(tooLong == 0 && unnamed == 0 && idsKept == 4, "all %d programs name their 4 macros, each name at most 12 characters (%d too long, %d unnamed); the ids stay macro1..macro4",
              s->numPrograms(), tooLong, unnamed);
        s->setProgram(2);
        waitFor([&] { return s->param(kMacro1).name == "M1 Gate"; });
        const std::vector<uint8_t> st = s->internalSaveState();
        NoctoSynth* t = fresh(0);
        waitFor([&] { return t->param(kMacro1).name == "M1 Bright"; });
        t->internalLoadState(st.data(), st.size());
        const bool loaded = waitFor([&] { return t->param(kMacro1).name == "M1 Gate"; });
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        check(loaded && t->get(kPatch) == s->get(kPatch) && t->displayText(kPatch) == "INI Pattern",
              "a project saved on INI Pattern and loaded into an instance on INI Basic shows INI Pattern's macro names (\"%s\") and its saved Patch (\"%s\")",
              macroNames(*t).c_str(), t->displayText(kPatch).c_str());
        delete t;
        delete s;
    }
    {   // a new instance starts as INI Basic, the program the PRESET field names (not the bare defaults)
        NoctoSynth a, b;
        b.setProgram(0);
        int diff = 0, moved = 0;
        for (int i = 0; i < kNumProgramParams; ++i)
        {
            diff += a.get(i) != b.get(i) ? 1 : 0;
            moved += a.get(i) != a.param(i).def ? 1 : 0;
        }
        check(diff == 0 && moved > 0 && a.currentProgram() == 0 && a.displayText(kPatch) == "INI Basic",
              "a new instance holds INI Basic's sound (%d parameters differ from the program, %d differ from the bare defaults) and Patch shows \"%s\"",
              diff, moved, a.displayText(kPatch).c_str());
    }
}

void uiReadouts()
{
    using namespace ncs;
    std::printf("\n== Phase 6: read-outs ==\n");
    // The read-outs are written at the end of process(): sample them every 50 ms of a phrase. After a
    // reset (here: prepare) they hold their values for 0.5 s, so each phrase starts after 0.6 s of silence.
    struct Trace { std::vector<std::vector<float>> at; int outside = 0; };
    auto play = [](NoctoSynth& s, double len, double offAt, int key = 60) {
        Trace tr;
        render(s, 0.6, {});
        std::vector<Ev> ev = {on(0.0, key)};
        for (double t = 0.0; t < len; t += 0.05)
        {
            std::vector<Ev> now;
            for (const Ev& e : ev) if (e.at >= (int)(t * gSr) && e.at < (int)((t + 0.05) * gSr)) now.push_back({e.at - (int)(t * gSr), e.e});
            if (offAt >= t && offAt < t + 0.05) now.push_back({(int)((offAt - t) * gSr), mpc::MidiEvent::noteOff(0, key)});
            render(s, 0.05, now);
            std::vector<float> row((size_t)(kFirstHelper - kDVoices));
            for (int i = kDVoices; i < kFirstHelper; ++i)
            {
                const float v = s.get(i);
                if (!std::isfinite(v) || v < s.param(i).min || v > s.param(i).max) ++tr.outside;
                row[(size_t)(i - kDVoices)] = v;
            }
            tr.at.push_back(row);
        }
        return tr;
    };
    auto val = [](const Trace& tr, double t, int idx) { return tr.at[std::min(tr.at.size() - 1, (size_t)(t / 0.05))][(size_t)(idx - kDVoices)]; };
    auto top = [](const Trace& tr, double t0, double t1, int idx) {
        float m = -1e9f;
        for (size_t k = (size_t)(t0 / 0.05); k < tr.at.size() && k < (size_t)(t1 / 0.05); ++k) m = std::max(m, tr.at[k][(size_t)(idx - kDVoices)]);
        return m;
    };
    auto low = [](const Trace& tr, double t0, double t1, int idx) {
        float m = 1e9f;
        for (size_t k = (size_t)(t0 / 0.05); k < tr.at.size() && k < (size_t)(t1 / 0.05); ++k) m = std::min(m, tr.at[k][(size_t)(idx - kDVoices)]);
        return m;
    };
    int outside = 0;
    {   // FX meters: a note through the delay and the reverb; the halo
        NoctoSynth* dry = blank({{kAmpR, 100.0f}});
        const Trace d = play(*dry, 2.0, 0.5);
        NoctoSynth* s = blank({{kAmpR, 100.0f}, {kDelayMix, 50.0f}, {kReverbMix, 50.0f}, {kHaloMix, 60.0f}});
        const Trace w = play(*s, 3.0, 0.5);
        outside += d.outside + w.outside;
        check(top(d, 0.0, 2.0, kDDelay) == 0.0f && top(d, 0.0, 2.0, kDReverb) == 0.0f && top(d, 0.0, 2.0, kDHalo) == 0.0f,
              "Delay / Reverb / Halo Now stay at 0 while their mixes are at 0");
        check(top(w, 0.1, 1.0, kDDelay) > 0.4f && top(w, 0.1, 1.0, kDReverb) > 0.4f && top(w, 0.1, 1.0, kDHalo) > 0.4f && top(w, 0.7, 1.5, kDReverb) > 0.3f,
              "with the mixes up they move: Delay Now %.2f, Reverb Now %.2f (%.2f in the tail), Halo Now %.2f",
              top(w, 0.1, 1.0, kDDelay), top(w, 0.1, 1.0, kDReverb), top(w, 0.7, 1.5, kDReverb), top(w, 0.1, 1.0, kDHalo));
        delete s;
        delete dry;
    }
    {   // envelopes: Amp Env Now rises to the sustain and falls back to 0 after the release
        NoctoSynth* s = blank({{kAmpA, 50.0f}, {kAmpS, 80.0f}, {kAmpR, 200.0f}, {kEnv2A, 300.0f}, {kEnv2S, 50.0f}, {kEnv2R, 200.0f}});
        const Trace tr = play(*s, 2.0, 1.0);
        outside += tr.outside;
        const float sus = val(tr, 0.8, kDAmpEnv), e2 = val(tr, 0.8, kDEnv2), e2early = val(tr, 0.0, kDEnv2);   // after the first 50 ms
        check(std::fabs(sus - 0.8f) < 0.05f && std::fabs(e2 - 0.5f) < 0.05f && e2early < 0.35f && val(tr, 1.9, kDAmpEnv) == 0.0f && val(tr, 1.9, kDEnv2) == 0.0f,
              "Amp Env Now holds the sustain (%.2f, want 0.80), Env2 Now rises (%.2f after 50 ms) to its sustain (%.2f, want 0.50); both back to 0 after the release",
              sus, e2early, e2);
        delete s;
    }
    {   // Mod Now: slot 1 = LFO 1 to Brightness at +100 % swings both ways; the empty slots rest at 0.5
        NoctoSynth* s = blank({{kM1Src, (float)kMsLfo1}, {kM1Src + 1, (float)kMdBright}, {kM1Src + 2, 100.0f}, {kLfo1Rate, 2.0f}, {kAmpR, 50.0f}});
        const Trace tr = play(*s, 1.5, 1.4);
        outside += tr.outside;
        float restMin = 1.0f, restMax = 0.0f;
        for (int m = 1; m < 8; ++m) { restMin = std::min(restMin, low(tr, 0.0, 1.5, kDMod1 + m)); restMax = std::max(restMax, top(tr, 0.0, 1.5, kDMod1 + m)); }
        check(top(tr, 0.0, 1.4, kDMod1) > 0.9f && low(tr, 0.0, 1.4, kDMod1) < 0.1f && restMin == 0.5f && restMax == 0.5f,
              "Mod 1 Now follows LFO 1 x +100 %% (%.2f..%.2f); Mod 2..8 Now, empty, stay at 0.5", low(tr, 0.0, 1.4, kDMod1), top(tr, 0.0, 1.4, kDMod1));
        delete s;
    }
    {   // Morph Y / Scan Now show the knobs while no note sounds; Swirl Now turns
        NoctoSynth* s = blank({{kMorphY, 70.0f}, {kScan, 30.0f}, {kSwirl, 50.0f}});
        render(*s, 0.7, {});
        const float y = s->get(kDMorphY), sc = s->get(kDScan);
        const Trace tr = play(*s, 1.0, 0.9);
        outside += tr.outside;
        check(std::fabs(y - 0.7f) < 0.02f && std::fabs(sc - 0.3f) < 0.02f && top(tr, 0.0, 1.0, kDSwirl) - low(tr, 0.0, 1.0, kDSwirl) > 0.05f,
              "Morph Y Now %.2f (knob 70 %%), Scan Now %.2f (knob 30 %%) with no note; Swirl Now turns (%.2f..%.2f)",
              y, sc, low(tr, 0.0, 1.0, kDSwirl), top(tr, 0.0, 1.0, kDSwirl));
        delete s;
    }
    {   // Cloud Now flickers with the grains; Ascend Now climbs while Ascend is Up (60 octaves a minute
        // through a 3-octave window: a third of the window a second), rests at 0 when Off
        NoctoSynth* c = blank({{kCloud, 100.0f}, {kGrainSize, 50.0f}});
        const Trace tc = play(*c, 1.0, 0.9);
        NoctoSynth* a = blank({{kAscend, 1.0f}, {kAscendRate, 60.0f}});
        const Trace ta = play(*a, 1.5, 1.4);
        NoctoSynth* off = blank();
        const Trace t0 = play(*off, 0.5, 0.4);
        outside += tc.outside + ta.outside + t0.outside;
        check(top(tc, 0.1, 0.9, kDCloud) - low(tc, 0.1, 0.9, kDCloud) > 0.1f && top(t0, 0.0, 0.5, kDCloud) == 0.0f,
              "Cloud Now flickers while Cloud is up (%.2f..%.2f) and stays at 0 with Cloud at 0", low(tc, 0.1, 0.9, kDCloud), top(tc, 0.1, 0.9, kDCloud));
        check(top(ta, 0.1, 1.4, kDAscend) - low(ta, 0.1, 1.4, kDAscend) > 0.2f && top(t0, 0.0, 0.5, kDAscend) == 0.0f,
              "Ascend Now moves while Ascend is Up (%.2f..%.2f) and stays at 0 while Off", low(ta, 0.1, 1.4, kDAscend), top(ta, 0.1, 1.4, kDAscend));
        delete off;
        delete a;
        delete c;
    }
    check(outside == 0, "every read-out stayed finite and inside its range in every 50 ms sample above (%d outside)", outside);
}
