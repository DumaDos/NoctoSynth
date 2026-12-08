// NoctoSynth engine checks, the helper settings of the condensed screen (0.6.1; src/synth/helpers.h).
// Included by engine_check.cpp, inside its unnamed namespace, after phase6_checks.h.
//
//   uiHelpers   parameters 285..323 are the fixed helper list; they change no sound by existing (the
//               programs load as before, and writing every helper setting with the value it already
//               has leaves the output identical, sample for sample); Transpose and Sub Blend are exact
//               in both directions; every other combined knob moves its parts without a jump, comes
//               back exactly, and follows its parts when something else moves them; a project keeps
//               all of it with no waiting, and a project saved before the helper settings existed
//               loads; the MOD list editor and the STEPS bars equal the row / lane they show, both ways

void uiHelpers()
{
    using namespace ncs;
    std::printf("\n== Phase 6: helper settings (combined knobs, MOD list, step bars) ==\n");
    auto sound = [](NoctoSynth& s) { std::vector<float> v((size_t)kNumProgramParams); for (int i = 0; i < kNumProgramParams; ++i) v[(size_t)i] = s.getNormalised(i); return v; };
    auto differ = [](const std::vector<float>& a, const std::vector<float>& b) { int n = 0; for (size_t i = 0; i < a.size(); ++i) n += a[i] != b[i] ? 1 : 0; return n; };

    {   // the list
        NoctoSynth s;
        std::vector<std::string> want = {"Transpose", "Sub Blend", "Wide", "Tilt", "Vel Feel", "Vibrato", "Sweep", "Crush", "Ensemble",
                                         "Cut", "Rev Space", "Rev Tone", "Edit Macro", "Edit Slot", "Macro Dest A", "Macro Amt A",
                                         "Macro Dest B", "Macro Amt B", "Slot Source", "Slot Dest", "Slot Amount", "Slot Via", "Step Lane"};
        for (int i = 1; i <= 16; ++i) want.push_back("Step " + std::to_string(i));
        int bad = 0, autoBad = 0;
        for (size_t i = 0; i < want.size(); ++i)
        {
            const int idx = kFirstHelper + (int)i;
            if (idx >= s.numParams() || s.param(idx).name != want[i]) { ++bad; continue; }
            autoBad += s.param(idx).automatable != (idx <= kCRevTone) ? 1 : 0;   // the knobs can be automated, the editors not
        }
        check(bad == 0 && autoBad == 0 && kEndHelper == 324 && s.numParams() == kNumParams && kFirstHelper == 285 && want.size() == 39,
              "the helper list is fixed: %zu settings from parameter 285 (Transpose) to 323 (Step 16), %d differ; %d parameters in all; "
              "only the 12 combined knobs can be automated (%d wrong)", want.size(), bad, s.numParams(), autoBad);
    }
    {   // they change no sound by existing
        NoctoSynth* a = fresh(1);
        const bool pad = a->get(kSpread) == 40.0f && a->get(kUnisonSpread) == 70.0f && a->get(kReverbSize) == 70.0f && std::fabs(a->get(kReverbDecay) - 5.0f) < 1e-3f;
        check(pad && std::fabs(a->get(kCWide) - 40.0f) < 1e-3f && std::fabs(a->get(kCRevSpace) - 70.0f) < 1e-3f && a->getInt(kCTranspose) == 0,
              "INI Pad loads as written (Spread %.0f %%, Uni Spread %.0f %%, Rev Size %.0f %%, Rev Decay %.1f s) and the knobs take their places from it: Wide %s, Rev Space %s",
              a->get(kSpread), a->get(kUnisonSpread), a->get(kReverbSize), a->get(kReverbDecay), a->displayText(kCWide).c_str(), a->displayText(kCRevSpace).c_str());
        int moved = 0;
        for (int p = 0; p < a->numPrograms(); ++p)
        {
            NoctoSynth* s = fresh(p);
            const std::vector<float> before = sound(*s);
            for (int i = kFirstHelper; i < kEndHelper; ++i) s->setNormalised(i, s->getNormalised(i));
            s->setNormalised(kEdMacro, 1.0f); s->setNormalised(kEdSlot, 1.0f); s->setNormalised(kStepLane, 1.0f);   // choosing a row or a lane edits nothing
            moved += differ(before, sound(*s));
            delete s;
        }
        std::vector<Ev> ev;
        for (int k : {48, 55, 60, 64}) { ev.push_back(on(0.0, k)); ev.push_back(off(0.8, k)); }
        NoctoSynth* b = fresh(1);
        for (int i = kFirstHelper; i < kEndHelper; ++i) b->setNormalised(i, b->getNormalised(i));
        const Stereo oa = render(*a, 1.2, ev, {}, 128), ob = render(*b, 1.2, ev, {}, 128);
        double diff = 0.0, peak = 0.0;
        for (size_t i = 0; i < oa.L.size(); ++i)
        {
            diff = std::max(diff, (double)std::max(std::fabs(oa.L[i] - ob.L[i]), std::fabs(oa.R[i] - ob.R[i])));
            peak = std::max(peak, (double)std::fabs(oa.L[i]));
        }
        check(moved == 0 && diff == 0.0 && peak > 0.01,
              "writing every helper setting with the value it already has, and choosing another row and lane, moves %d sound parameters in %d programs; "
              "an INI Pad chord then sounds the same, sample for sample (largest difference %.2g, peak %.2f)", moved, a->numPrograms(), diff, peak);
        delete b;
        delete a;
    }
    {   // Transpose = 12 x Octave + Semitone, exact both ways
        NoctoSynth* s = fresh(0);
        s->set(kCTranspose, 7.0f);
        const bool up = s->getInt(kOctave) == 0 && s->getInt(kSemitone) == 7 && s->displayText(kCTranspose) == "+7 st";
        s->set(kCTranspose, -19.0f);
        const bool down = s->getInt(kOctave) == -1 && s->getInt(kSemitone) == -7;
        s->set(kCTranspose, 48.0f);
        const bool top = s->getInt(kOctave) == 3 && s->getInt(kSemitone) == 12;
        s->set(kOctave, 1.0f); s->set(kSemitone, -3.0f);
        const bool back = s->getInt(kCTranspose) == 9;
        s->set(kOctave, 0.0f); s->set(kSemitone, 12.0f);       // a preset's own split of +12 stays as it is
        s->set(kCTranspose, 12.0f);
        const bool kept = s->getInt(kOctave) == 0 && s->getInt(kSemitone) == 12 && s->getInt(kCTranspose) == 12;
        int wrong = 0;
        for (int t = -48; t <= 48; ++t) { s->set(kCTranspose, (float)t); wrong += 12 * s->getInt(kOctave) + s->getInt(kSemitone) != t ? 1 : 0; }
        check(up && down && top && back && kept && wrong == 0,
              "Transpose: +7 = Octave 0 / Semitone +7 (%d), -19 = -1 / -7 (%d), +48 = +3 / +12 (%d); Octave +1 with Semitone -3 reads +9 (%d); "
              "a preset's Octave 0 / Semitone +12 stays when Transpose is written as +12 (%d); all 97 values come out exact (%d wrong)", up, down, top, back, kept, wrong);
        delete s;
    }
    {   // Sub Blend = Sub with its octave folded in
        NoctoSynth* s = fresh(0);
        s->set(kCSubBlend, -40.0f);
        const bool left = s->getInt(kSubOct) == 1 && std::fabs(s->get(kSub) - 40.0f) < 1e-3f && s->displayText(kCSubBlend) == "-2 Oct 40%";
        s->set(kCSubBlend, 60.0f);
        const bool right = s->getInt(kSubOct) == 0 && std::fabs(s->get(kSub) - 60.0f) < 1e-3f && s->displayText(kCSubBlend) == "-1 Oct 60%";
        s->set(kSubOct, 1.0f); s->set(kSub, 25.0f);
        const bool back = std::fabs(s->get(kCSubBlend) + 25.0f) < 1e-3f;
        s->set(kCSubBlend, 0.0f);
        const bool off = s->get(kSub) == 0.0f && s->getInt(kSubOct) == 1 && s->displayText(kCSubBlend) == "Off";
        check(left && right && back && off,
              "Sub Blend: -40 = Sub 40 %% at -2 Oct (%d), +60 = Sub 60 %% at -1 Oct (%d); Sub 25 %% at -2 Oct reads -25 (%d); the centre is Sub 0 %%, \"Off\" (%d)",
              left, right, back, off);
        delete s;
    }
    {   // the knobs that move two or three parts along lines, keeping each part's distance from its line
        struct Knob { int knob; std::vector<int> parts; float steepest; };   // steepest: part travel (0..1) per knob travel (0..1)
        const std::vector<Knob> knobs = {
            {kCWide, {kSpread, kUnisonSpread}, 1.0f}, {kCTilt, {kDecayTilt, kReleaseTilt}, 1.0f},
            {kCVelFeel, {kAmpVel, kEnv2Vel, kVelBright}, 1.0f}, {kCVibrato, {kVibDepth, kVibRate}, 1.0f},
            {kCSweep, {kSweepDepth, kSweepRate}, 1.0f}, {kCCrush, {kLofiRate, kLofiBits, kLofiNoise}, 1.0f},
            {kCEnsemble, {kEnsDepth, kEnsRate}, 1.0f}, {kCCut, {kLowCut, kHighCut}, 2.0f},
            {kCRevSpace, {kReverbSize, kReverbDecay}, 1.0f}, {kCRevTone, {kReverbDamp, kReverbLowCut}, 1.6f}};
        int jumps = 0, drift = 0, stray = 0, ends = 0, cases = 0;
        double worst = 0.0;
        NoctoSynth probe;
        for (int p = 0; p < probe.numPrograms(); ++p)
            for (const Knob& k : knobs)
            {
                NoctoSynth* s = fresh(p);
                ++cases;
                auto parts = [&] { std::vector<float> v; for (int i : k.parts) v.push_back(s->getNormalised(i)); return v; };
                const std::vector<float> all0 = sound(*s), p0 = parts();
                const float k0 = s->getNormalised(k.knob);
                s->setNormalised(k.knob, k0);                               // touched, not moved: nothing changes
                for (size_t i = 0; i < p0.size(); ++i) if (std::fabs(parts()[i] - p0[i]) > 1e-6f) ++jumps;
                const float d = k0 + 0.01f <= 1.0f ? 0.01f : -0.01f;        // a small turn: each part moves at most along its line
                s->setNormalised(k.knob, k0 + d);
                for (size_t i = 0; i < p0.size(); ++i)
                {
                    const double moved = std::fabs(parts()[i] - p0[i]);
                    worst = std::max(worst, moved);
                    if (moved > k.steepest * 0.01 + 1e-5) ++jumps;
                }
                s->setNormalised(k.knob, 1.0f);
                const float leadTop = s->getNormalised(k.parts[0]);
                s->setNormalised(k.knob, 0.0f);
                const float leadLow = s->getNormalised(k.parts[k.knob == kCCut ? 1 : 0]);
                if (k.knob == kCCut) ends += (leadTop >= 0.999f && leadLow <= 0.001f) ? 0 : (p0[0] == 0.0f && p0[1] == 1.0f ? 1 : 0);
                else ends += std::fabs(leadTop - leadLow) >= 0.999f ? 0 : 1;   // the first part covers its whole range
                s->setNormalised(k.knob, k0);                               // and back: exactly where the preset had them
                for (size_t i = 0; i < p0.size(); ++i) if (std::fabs(parts()[i] - p0[i]) > 2e-6f) ++drift;
                std::vector<float> all1 = sound(*s);
                for (int i : k.parts) all1[(size_t)i] = all0[(size_t)i];
                stray += differ(all0, all1);                                // no other sound parameter was touched
                delete s;
            }
        check(jumps == 0 && drift == 0 && stray == 0 && ends == 0,
              "10 combined knobs x %d programs (%d cases): touching a knob moves nothing, a 1 %% turn moves a part at most along its line "
              "(largest move %.4f of its range; %d jumps), a full sweep and back returns every part exactly (%d off), the first part reaches both ends (%d short), "
              "and no other sound parameter moves (%d)", probe.numPrograms(), cases, worst, jumps, drift, ends, stray);
    }
    {   // offsets: a preset whose parts are apart stays apart; the knob follows a part moved elsewhere
        NoctoSynth* s = fresh(1);                                           // INI Pad: Spread 40 %, Uni Spread 70 %
        s->set(kCWide, 50.0f);
        const float sp = s->get(kSpread), us = s->get(kUnisonSpread);
        s->set(kUnisonSpread, 10.0f);                                       // as the FINE page would
        const float wideAfterFine = s->get(kCWide);
        s->set(kCWide, 60.0f);
        const float sp2 = s->get(kSpread), us2 = s->get(kUnisonSpread);
        s->set(kSpread, 80.0f);                                             // as a program or automation would
        const float wideAfterPart = s->get(kCWide);
        s->set(kReverbSize, 20.0f);
        const float space = s->get(kCRevSpace);
        s->set(kLowCut, 250.0f);
        const std::string lo = s->displayText(kCCut);
        const float cutLo = s->get(kCCut);
        s->set(kLowCut, 20.0f); s->set(kHighCut, 4000.0f);
        const std::string hi = s->displayText(kCCut);
        const float cutHi = s->get(kCCut);
        s->set(kHighCut, 20000.0f);
        check(std::fabs(sp - 50.0f) < 1e-3f && std::fabs(us - 80.0f) < 1e-3f && std::fabs(wideAfterFine - 50.0f) < 1e-3f &&
              std::fabs(sp2 - 60.0f) < 1e-3f && std::fabs(us2 - 20.0f) < 1e-3f && std::fabs(wideAfterPart - 80.0f) < 1e-3f && std::fabs(space - 20.0f) < 1e-3f,
              "INI Pad, Wide 40 to 50: Spread %.0f %%, Uni Spread %.0f %% (30 %% apart, as in the preset); Uni Spread set to 10 %% on its own, Wide stays %.0f; "
              "Wide to 60: Spread %.0f %%, Uni Spread %.0f %%; Spread set to 80 %% elsewhere: Wide reads %.0f; Rev Size set to 20 %%: Rev Space reads %.0f",
              sp, us, wideAfterFine, sp2, us2, wideAfterPart, space);
        check(cutLo > 0.0f && lo == "Lo 250 Hz" && cutHi < 0.0f && hi == "Hi 4.00 kHz" && s->displayText(kCCut) == "Off",
              "Cut reads the cut that is in: Low Cut at 250 Hz \"%s\" (right of centre, %+.0f), High Cut at 4 kHz \"%s\" (left, %+.0f), both out \"%s\"",
              lo.c_str(), cutLo, hi.c_str(), cutHi, s->displayText(kCCut).c_str());
        // a preset with both cuts in: the knob moves them from there; pushed against the stop, a project still loads exactly
        s->setNormalised(kLowCut, 0.35f); s->setNormalised(kHighCut, 0.83f);
        const float both = s->get(kCCut);
        const std::string bothText = s->displayText(kCCut);
        s->set(kCCut, 100.0f);
        const float lowTop = s->getNormalised(kLowCut), highTop = s->getNormalised(kHighCut);
        const std::vector<uint8_t> st = s->internalSaveState();
        NoctoSynth* t = fresh(0);
        t->internalLoadState(st.data(), st.size());
        int diff = 0;
        for (int i = 0; i < kNumParams; ++i) diff += (i < kNumProgramParams || (i >= kFirstHelper && i < kEndHelper)) && s->getNormalised(i) != t->getNormalised(i) ? 1 : 0;
        t->set(kCCut, both);
        check(std::fabs(both - 18.0f) < 0.01f && bothText == "Lo 78.6 Hz" &&
              lowTop == 1.0f && std::fabs(highTop - 0.83f) < 1e-6f && diff == 0 &&
              std::fabs(t->getNormalised(kLowCut) - 0.35f) < 2e-6f && std::fabs(t->getNormalised(kHighCut) - 0.83f) < 2e-6f,
              "both cuts in (Low Cut at 0.35, High Cut at 0.83 of their ranges): Cut reads %+.0f, \"%s\"; turned to +100 Low Cut stops at %.2f with High Cut still %.2f; "
              "that project loads with %d settings different, and Cut back at %+.0f puts both cuts back (%.2f, %.2f)",
              both, bothText.c_str(), lowTop, highTop, diff, both, t->getNormalised(kLowCut), t->getNormalised(kHighCut));
        delete t;
        delete s;
    }
    {   // projects: everything round-trips with no waiting, and the knobs still turn without a jump afterwards
        NoctoSynth* a = fresh(1);
        a->set(kCWide, 55.0f); a->set(kCCrush, 35.0f); a->set(kCCut, -30.0f); a->set(kCRevTone, 40.0f); a->set(kCVelFeel, 20.0f);
        a->set(kCTranspose, -19.0f); a->set(kCSubBlend, -40.0f);
        a->set(kEnv2Vel, 33.0f); a->set(kReverbDecay, 9.0f);                // parts moved on their own (the FINE page)
        a->set(kEdMacro, 2.0f); a->set(kEdMcAmtA, 55.0f); a->set(kEdSlot, 4.0f); a->set(kEdSlSrc, (float)kMsLfo2);
        a->set(kStepLane, 1.0f); a->setNormalised(kStepEd1 + 2, a->param(kStepPitch1).toNormalised(7.0f));
        const std::vector<uint8_t> st = a->internalSaveState();
        NoctoSynth* b = fresh(0);
        b->internalLoadState(st.data(), st.size());
        int diff = 0;
        for (int i = 0; i < kNumParams; ++i)
            if ((i < kNumProgramParams || (i >= kFirstHelper && i < kEndHelper)) && a->getNormalised(i) != b->getNormalised(i))
            { ++diff; std::printf("      %s: saved %.6f, loaded %.6f\n", a->param(i).name.c_str(), a->getNormalised(i), b->getNormalised(i)); }
        const float us = b->getNormalised(kUnisonSpread), rd = b->getNormalised(kReverbDecay);
        b->setNormalised(kCWide, b->getNormalised(kCWide) + 0.01f);
        b->setNormalised(kCRevSpace, b->getNormalised(kCRevSpace) + 0.01f);
        const float usStep = std::fabs(b->getNormalised(kUnisonSpread) - us), rdStep = std::fabs(b->getNormalised(kReverbDecay) - rd);
        check(diff == 0 && usStep < 0.0101f && usStep > 0.0099f && rdStep < 0.0071f && rdStep > 0.0069f,
              "a project saved after turning 7 combined knobs, 2 parts, the MOD editor and a step bar loads into a new instance: %d of the 218 sound "
              "and 39 helper settings differ; a 1 %% turn of Wide / Rev Space then moves Uni Spread %.4f / Rev Decay %.4f of their range (no jump)", diff, usStep, rdStep);
        // a project from before the helper settings (0.6.0): the same chunk without its last 39 entries
        std::vector<uint8_t> old(st.begin(), st.begin() + 12);
        size_t pos = 12;
        for (int i = 0; i < kNumParams; ++i)
        {
            const size_t len = 1 + (size_t)st[pos] + 8;
            if (i < kFirstHelper) old.insert(old.end(), st.begin() + (long long)pos, st.begin() + (long long)(pos + len));
            pos += len;
        }
        old.insert(old.end(), st.begin() + (long long)pos, st.end());       // the extra block
        const uint32_t n = (uint32_t)kFirstHelper;
        for (int i = 0; i < 4; ++i) old[8 + (size_t)i] = (uint8_t)(n >> (8 * i));
        NoctoSynth* c = fresh(3);
        c->set(kEdMacro, 2.0f); c->set(kEdSlot, 4.0f);
        const bool ok = c->internalLoadState(old.data(), old.size());
        int diffOld = 0, rows = 0;
        for (int i = 0; i < kNumProgramParams; ++i) diffOld += a->getNormalised(i) != c->getNormalised(i) ? 1 : 0;
        for (int f = 0; f < 4; ++f)
            rows += (c->getNormalised(kEdMcDstA + f) != c->getNormalised(kMc1DstA + 8 + f) ? 1 : 0) + (c->getNormalised(kEdSlSrc + f) != c->getNormalised(kM1Src + 16 + f) ? 1 : 0);
        check(ok && diffOld == 0 && rows == 0 && std::fabs(c->get(kCWide) - c->get(kSpread)) < 1e-3f && c->getInt(kCTranspose) == -19 && std::fabs(c->get(kCSubBlend) + 40.0f) < 1e-3f,
              "the same project without its helper settings (as 0.6.0 saved it) loads: %d sound settings differ, the knobs take their places from the sound "
              "(Wide %s, Transpose %s, Sub Blend %s) and the MOD editor shows its rows (%d differ)", diffOld, c->displayText(kCWide).c_str(),
              c->displayText(kCTranspose).c_str(), c->displayText(kCSubBlend).c_str(), rows);
        delete c;
        delete b;
        delete a;
    }
    {   // the MOD list editor: the four settings of the chosen row, in both directions
        NoctoSynth* s = fresh(1);
        const int mc3 = kMc1DstA + 8, sl5 = kM1Src + 16;                    // macro 3's route, matrix slot 5
        s->set(kEdMacro, 2.0f);
        bool shows = true;
        for (int f = 0; f < 4; ++f) shows = shows && s->getNormalised(kEdMcDstA + f) == s->getNormalised(mc3 + f) && s->displayText(kEdMcDstA + f) == s->displayText(mc3 + f);
        const std::string row = s->displayText(kEdMcDstA) + " " + s->displayText(kEdMcAmtA) + ", " + s->displayText(kEdMcDstB) + " " + s->displayText(kEdMcAmtB);
        s->set(kEdMcAmtA, 55.0f); s->set(kEdMcDstB, (float)kMdCutoff);
        const bool writes = std::fabs(s->get(mc3 + 1) - 55.0f) < 1e-3f && s->getInt(mc3 + 2) == kMdCutoff;
        s->set(mc3 + 3, -20.0f);                                            // the row changes elsewhere: the editor follows
        const bool follows = std::fabs(s->get(kEdMcAmtB) + 20.0f) < 1e-3f;
        const float keep = s->get(kEdMcAmtA);
        s->set(kMc1DstA + 4 + 1, 99.0f);                                    // another row changes: the editor stays
        const bool stays = s->get(kEdMcAmtA) == keep && std::fabs(s->get(kMc1DstA + 4 + 1) - 99.0f) < 1e-3f;
        s->set(kEdSlot, 4.0f);
        bool slotShows = true;
        for (int f = 0; f < 4; ++f) slotShows = slotShows && s->getNormalised(kEdSlSrc + f) == s->getNormalised(sl5 + f);
        s->set(kEdSlSrc, (float)kMsLfo2); s->set(kEdSlDst, (float)kMdBright); s->set(kEdSlAmt, -35.0f); s->set(kEdSlVia, (float)kMsMW);
        const bool slotWrites = s->getInt(sl5) == kMsLfo2 && s->getInt(sl5 + 1) == kMdBright && std::fabs(s->get(sl5 + 2) + 35.0f) < 1e-3f && s->getInt(sl5 + 3) == kMsMW;
        const std::string slotRow = s->displayText(sl5) + " > " + s->displayText(sl5 + 1) + " " + s->displayText(sl5 + 2) + " via " + s->displayText(sl5 + 3);
        s->set(kEdSlot, 0.0f);                                              // back to slot 1: INI Pad's Mod Wheel > Bright +50 %
        const bool slot1 = s->getInt(kEdSlSrc) == kMsMW && s->getInt(kEdSlDst) == kMdBright && std::fabs(s->get(kEdSlAmt) - 50.0f) < 1e-3f &&
                           s->getInt(sl5) == kMsLfo2;
        check(shows && writes && follows && stays && slotShows && slotWrites && slot1,
              "MOD list: Edit Macro 3 shows INI Pad's route (\"%s\"; %d); its knobs write macro 3 (%d), follow it (%d) and ignore macro 2 (%d); "
              "Edit Slot 5 shows slot 5 (%d), its knobs write it (\"%s\"; %d); back on slot 1 the editor shows slot 1 and slot 5 keeps its row (%d)",
              row.c_str(), shows, writes, follows, stays, slotShows, slotRow.c_str(), slotWrites, slot1);
        delete s;
    }
    {   // the STEPS bars: Level or Pitch of the 16 steps, in both directions
        NoctoSynth* s = fresh(2);                                           // INI Pattern
        int off = 0;
        for (int i = 0; i < 16; ++i) off += s->getNormalised(kStepEd1 + i) != s->getNormalised(kStepLevel1 + i) ? 1 : 0;
        s->setNormalised(kStepEd1 + 2, 0.25f);
        const bool level = std::fabs(s->get(kStepLevel1 + 2) - 25.0f) < 1e-3f && s->displayText(kStepEd1 + 2) == "25%";
        const float pitch3 = s->get(kStepPitch1 + 2);
        s->set(kStepLevel1 + 5, 40.0f);
        const bool levelBack = std::fabs(s->getNormalised(kStepEd1 + 5) - 0.4f) < 1e-6f;
        s->set(kStepLane, 1.0f);
        int offP = 0;
        for (int i = 0; i < 16; ++i) offP += s->getNormalised(kStepEd1 + i) != s->getNormalised(kStepPitch1 + i) ? 1 : 0;
        s->setNormalised(kStepEd1 + 2, s->param(kStepPitch1).toNormalised(7.0f));
        const bool pitch = s->getInt(kStepPitch1 + 2) == 7 && s->displayText(kStepEd1 + 2) == "+7 st" && std::fabs(s->get(kStepLevel1 + 2) - 25.0f) < 1e-3f;
        s->set(kStepPitch1 + 4, -12.0f);
        const bool pitchBack = s->displayText(kStepEd1 + 4) == "-12 st";
        s->set(kStepLevel1 + 7, 15.0f);                                     // the other lane changes: the bars stay
        const bool other = s->getNormalised(kStepEd1 + 7) == s->getNormalised(kStepPitch1 + 7);
        s->set(kStepLane, 0.0f);
        const bool again = std::fabs(s->getNormalised(kStepEd1 + 2) - 0.25f) < 1e-6f && s->displayText(kStepEd1 + 7) == "15%" && s->getInt(kStepPitch1 + 2) == 7;
        check(off == 0 && level && levelBack && offP == 0 && pitch && pitchBack && other && again,
              "STEPS bars on INI Pattern: on the Level lane they equal Level 1..16 (%d differ), bar 3 at 0.25 sets Level 3 to 25 %% and reads \"25%%\" "
              "(Pitch 3 stays %+.0f; %d), Level 6 set elsewhere moves bar 6 (%d); on the Pitch lane they equal Pitch 1..16 (%d differ), bar 3 sets Pitch 3 to +7 "
              "and reads \"+7 st\" with Level 3 kept (%d), Pitch 5 set elsewhere reads \"-12 st\" (%d), Level 8 set meanwhile leaves the bars (%d); "
              "back on Level the bars show the levels again (%d)", off, pitch3, level, levelBack, offP, pitch, pitchBack, other, again);
        delete s;
    }
    {   // a combined knob automated while notes sound (parameterChanged on the audio thread)
        NoctoSynth* s = fresh(1);
        std::vector<Ev> ev = {on(0.0, 60), on(0.0, 67), off(0.5, 60), off(0.5, 67)};
        std::vector<Auto> au;
        for (int i = 0; i <= 20; ++i) au.push_back({(int)((0.05 + 0.02 * i) * gSr), kCWide, 40.0f + 2.5f * (float)i});
        for (int i = 0; i <= 20; ++i) au.push_back({(int)((0.05 + 0.02 * i) * gSr) + 7, kCCrush, 2.0f * (float)i});
        const Stereo o = render(*s, 0.8, ev, au);
        float peak = 0.0f;
        for (float x : o.L) peak = std::max(peak, std::fabs(x));
        check(o.bad == 0 && peak > 0.01f && peak < 1.5f && std::fabs(s->get(kSpread) - 90.0f) < 1e-3f && std::fabs(s->get(kUnisonSpread) - 100.0f) < 1e-3f &&
              std::fabs(s->get(kCCrush) - 40.0f) < 1e-3f && s->getNormalised(kLofiRate) < 0.61f && s->getNormalised(kLofiRate) > 0.59f,
              "Wide and Crush automated during a chord: Spread ends at %.0f %% and Uni Spread at %.0f %% (Wide 90), Crush 40 puts Sample Rate at %.2f of its range; "
              "the output stays finite (%d bad samples, peak %.2f)", s->get(kSpread), s->get(kUnisonSpread), s->getNormalised(kLofiRate), o.bad, peak);
        delete s;
    }
}
