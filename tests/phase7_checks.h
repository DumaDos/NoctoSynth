// phase7_checks.h - the final look (Phase 7): the one read-out it appended, and the rate texts.
// Included by engine_check.cpp.
//
// SPDX-License-Identifier: MIT

void lookReadouts()
{
    using namespace ncs;
    std::printf("\n== Phase 7: the final look's read-out ==\n");
    {   // identity: one read-out after the 39 helper settings, nothing before it moved
        NoctoSynth s;
        const bool last = s.numParams() == 325 && kDStepGlow == 324 && s.param(kDStepGlow).name == "Step Glow" && s.param(kDStepGlow).id == "disp_step_glow";
        check(last && !s.param(kDStepGlow).automatable && s.param(kStepEd1 + 15).name == "Step 16" && kStepEd1 + 15 == 323,
              "parameter 324 is the read-out Step Glow (not automatable), appended after Step 16 (323); %d parameters in all", s.numParams());
    }
    {   // Step Glow names the same step as Step Now, walks through its 6 places inside every step, and rests at 0
        NoctoSynth* s = blank({{kPatMode, (float)kPmGate}, {kAmpR, 30.0f}});
        render(*s, 0.7, {});
        const float idle = s->getNormalised(kDStepGlow);
        std::vector<float> glow, step;
        gTrack = &glow; gTrackIndex = kDStepGlow;
        render(*s, 0.05, {{0, mpc::MidiEvent::noteOn(0, 60, 100)}});
        std::vector<float> first = glow;
        glow.clear();
        int wrong = 0, places = 0, blocks = 0;
        bool seen[kStepGlowSub] = {};
        for (int b = 0; b < 600; ++b)                       // about 1.7 s in blocks of 128: more than a bar of sixteenths
        {
            render(*s, 128.0 / gSr, {});
            const int frame = (int)std::lround(s->getNormalised(kDStepGlow) * (float)(kStepGlowFrames - 1));
            const int now = (int)std::lround(s->get(kDStep));
            if (now == 0 || frame == 0) { wrong += (now == 0) != (frame == 0) ? 1 : 0; continue; }
            ++blocks;
            if ((frame - 1) / kStepGlowSub != now - 1) ++wrong;
            seen[(frame - 1) % kStepGlowSub] = true;
        }
        gTrack = nullptr;
        for (bool b : seen) places += b ? 1 : 0;
        check(idle == 0.0f && wrong == 0 && places == kStepGlowSub && blocks > 100,
              "Step Glow is 0 while no pattern runs; with Gate running it names the step Step Now names in every block (%d of %d differ) "
              "and passes through all %d places inside a step (%d seen)", wrong, blocks, (int)kStepGlowSub, places);
        delete s;
    }
    {   // a rate's text follows its Sync switch (the screen is told to read it again: helpers.h, helperNotifyTick)
        NoctoSynth* s = blank({});
        std::string hz, synced;
        s->formatValue(kLfo1Rate, s->get(kLfo1Rate), hz);
        s->set(kLfo1Sync, 1.0f);
        s->formatValue(kLfo1Rate, s->get(kLfo1Rate), synced);
        check(hz != synced && hz.find("Hz") != std::string::npos && synced.find("Hz") == std::string::npos,
              "LFO1 Rate reads \"%s\" free and \"%s\" with LFO1 Sync on", hz.c_str(), synced.c_str());
        delete s;
    }
}
