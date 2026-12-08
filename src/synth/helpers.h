// helpers.h - the helper settings of the condensed screen (parameters 285..323).
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT
//
// None of these parameters is read by the sound engine. Each one only writes other parameters, the
// way a hand on the screen would, so the engine, the programs (parameters 0..217) and old projects
// are untouched. There are three kinds:
//
//   Combined knobs (Transpose .. Rev Tone)
//     One knob that moves two or three sound parameters ("parts") together.
//     - Transpose and Sub Blend are exact: Transpose = 12 x Octave + Semitone; Sub Blend is Sub with
//       its octave folded in (left of centre = -2 Oct, right = -1 Oct). Nothing is lost.
//     - The others move their parts along a line each ("curve"), and remember how far each part sat
//       from its line when the knob was last matched to the sound ("offset"). Turning the knob keeps
//       those offsets, so a preset whose parts are not on the lines does not jump when the knob is
//       touched; it moves from where it is. When a part is changed by anything else (a program, a
//       project, the FINE page, automation), the knob takes the position its first part ("lead")
//       stands for, and the offsets are measured again.
//     - A knob written with the position its parts already stand for moves nothing. A project load
//       writes the parts first and then the knob they were saved with, so loads are exact.
//
//   The MOD page's list editor (Edit Macro, Edit Slot and the eight row settings)
//     Edit Macro / Edit Slot choose a row; Macro Dest A .. Slot Via always equal that row's four
//     parameters, in both directions.
//
//   The STEPS page (Step Lane and Step 1..16)
//     Step Lane chooses what the 16 bars edit, Level 1..16 or Pitch 1..16; each bar equals that
//     parameter (as a 0..1 position), in both directions.
//
// Everything here runs inside parameterChanged(), which any thread may call (the audio thread too):
// atomics and plain arithmetic only. The writes it makes itself are marked (tOwnHelperWrite) so they
// are not taken for the user's, and flagged (hostDirty_) so the helper thread tells the MPC about
// them (display.h, notifierLoop).

#ifndef NOCTO_SYNTH_HELPERS_H
#define NOCTO_SYNTH_HELPERS_H

#include "synth/plugin.h"

namespace ncs {

// What each parameter means to the helper settings (helperRole_ / helperArg_).
enum : uint8_t { hrNone = 0, hrPart, hrCombo, hrTransPart, hrTranspose, hrSubPart, hrSubBlend,
                 hrEdSel, hrEdProxy, hrMacroRoute, hrSlot, hrLane, hrStepProxy, hrLevel, hrPitch };

// The combined knobs with offsets, in parameter order from kCWide. A part's place on its line, as a
// 0..1 position of that parameter: a + pos * u for u >= 0, a + neg * u for u < 0, where u is the knob
// (0..1, or -1..+1 for the knobs centred on zero). The first part is the lead: its line covers its
// whole range, so the knob alone reaches every value of it.
static const ComboDef kCombos[kNumCombos] = {
    // Wide: partial spread and the pan of the unison copies
    {kCWide, false, 2, {{kSpread, 0.0f, 1.0f, 1.0f}, {kUnisonSpread, 0.0f, 1.0f, 1.0f}, {0, 0, 0, 0}}},
    // Tilt: how fast the highs die away, while held and after release
    {kCTilt, true, 2, {{kDecayTilt, 0.5f, 0.5f, 0.5f}, {kReleaseTilt, 0.5f, 0.5f, 0.5f}, {0, 0, 0, 0}}},
    // Vel Feel: how much playing harder adds level, Env 2 depth and brightness
    {kCVelFeel, false, 3, {{kAmpVel, 0.0f, 1.0f, 1.0f}, {kEnv2Vel, 0.0f, 1.0f, 1.0f}, {kVelBright, 0.0f, 1.0f, 1.0f}}},
    // Vibrato: depth, and a little faster as it deepens (4.1 Hz .. 6.3 Hz on the line)
    {kCVibrato, false, 2, {{kVibDepth, 0.0f, 1.0f, 1.0f}, {kVibRate, 0.70f, 0.08f, 0.08f}, {0, 0, 0, 0}}},
    // Sweep: depth, and faster as it deepens (0.19 Hz .. 0.61 Hz on the line)
    {kCSweep, false, 2, {{kSweepDepth, 0.0f, 1.0f, 1.0f}, {kSweepRate, 0.39f, 0.15f, 0.15f}, {0, 0, 0, 0}}},
    // Crush: sample rate down from off to 1 kHz, bits from 24 to 8, lo-fi noise up to 30 %
    {kCCrush, false, 3, {{kLofiRate, 1.0f, -1.0f, -1.0f}, {kLofiBits, 1.0f, -0.8f, -0.8f}, {kLofiNoise, 0.0f, 0.3f, 0.3f}}},
    // Ensemble: depth, and faster as it deepens (0.32 Hz .. 0.79 Hz on the line)
    {kCEnsemble, false, 2, {{kEnsDepth, 0.0f, 1.0f, 1.0f}, {kEnsRate, 0.40f, 0.20f, 0.20f}, {0, 0, 0, 0}}},
    // Cut: right of centre raises Low Cut, left of centre lowers High Cut; centre = both off
    {kCCut, true, 2, {{kLowCut, 0.0f, 1.0f, 0.0f}, {kHighCut, 1.0f, 0.0f, 1.0f}, {0, 0, 0, 0}}},
    // Rev Space: room size, and the tail from 0.6 s to about 16 s
    {kCRevSpace, false, 2, {{kReverbSize, 0.0f, 1.0f, 1.0f}, {kReverbDecay, 0.15f, 0.70f, 0.70f}, {0, 0, 0, 0}}},
    // Rev Tone: left = dark and full (damping up), right = bright and thin (damping down, low cut up to 460 Hz)
    {kCRevTone, true, 2, {{kReverbDamp, 0.5f, -0.5f, -0.5f}, {kReverbLowCut, 0.0f, 0.8f, 0.0f}, {0, 0, 0, 0}}},
};

struct OwnHelperWrite
{
    OwnHelperWrite() { ++tOwnHelperWrite; }
    ~OwnHelperWrite() { --tOwnHelperWrite; }
};

inline float NoctoSynth::comboCurve(const ComboPart& p, float u) { return p.a + (u >= 0.0f ? p.pos : p.neg) * u; }

// Where the knob stands for the parts as they are: the lead part's place on its line. Cut has a
// lead on each side: Low Cut's rise less High Cut's fall.
inline float NoctoSynth::comboDerive(const ComboDef& c) const
{
    float u;
    if (c.index == kCCut) u = getNormalised(kLowCut) - (1.0f - getNormalised(kHighCut));
    else u = (getNormalised(c.part[0].index) - c.part[0].a) / c.part[0].pos;
    return clampf(u, c.bipolar ? -1.0f : 0.0f, 1.0f);
}

inline float NoctoSynth::comboKnob(const ComboDef& c) const
{
    const float n = getNormalised(c.index);
    return c.bipolar ? 2.0f * n - 1.0f : n;
}

inline void NoctoSynth::comboMeasure(int k, float u)
{
    const ComboDef& c = kCombos[k];
    for (int i = 0; i < c.numParts; ++i)
        comboOff_[k][i].store(getNormalised(c.part[i].index) - comboCurve(c.part[i], u), std::memory_order_relaxed);
}

// A write the helper settings make themselves: skipped when nothing changes, flagged for the MPC.
inline void NoctoSynth::helperSet(int index, float norm)
{
    norm = clampf(norm, 0.0f, 1.0f);
    if (std::fabs(getNormalised(index) - norm) <= 1e-6f) return;
    setNormalised(index, norm);
    hostDirty_[index].store(1, std::memory_order_release);
}

inline void NoctoSynth::helperSetPlain(int index, float plain) { helperSet(index, param(index).toNormalised(plain)); }

inline int NoctoSynth::transposeOfParts() const { return mpc::clamp(12 * getInt(kOctave) + getInt(kSemitone), -48, 48); }
inline float NoctoSynth::subBlendOfParts() const { return getInt(kSubOct) == 1 ? -get(kSub) : get(kSub); }

inline void NoctoSynth::mirrorEditRow(int which)
{
    const int first = which == 0 ? kMc1DstA + 4 * getInt(kEdMacro) : kM1Src + 4 * getInt(kEdSlot);
    const int proxy = which == 0 ? kEdMcDstA : kEdSlSrc;
    for (int f = 0; f < 4; ++f) helperSet(proxy + f, getNormalised(first + f));
}

inline void NoctoSynth::mirrorStepLane()
{
    const int first = getInt(kStepLane) == 1 ? kStepPitch1 : kStepLevel1;
    for (int i = 0; i < kPatSteps; ++i) helperSet(kStepEd1 + i, getNormalised(first + i));
}

// Which parameters the helper settings watch. Constructor only.
inline void NoctoSynth::initHelpers()
{
    for (int i = 0; i < kNumParams; ++i)
    {
        helperRole_[i] = hrNone;
        helperArg_[i] = 0;
        hostDirty_[i].store(0, std::memory_order_relaxed);
    }
    auto role = [this](int index, uint8_t r, int arg) { helperRole_[index] = r; helperArg_[index] = (uint8_t)arg; };
    for (int k = 0; k < kNumCombos; ++k)
    {
        const ComboDef& c = kCombos[k];
        role(c.index, hrCombo, k);
        for (int i = 0; i < c.numParts; ++i) role(c.part[i].index, hrPart, k);
    }
    role(kOctave, hrTransPart, 0);
    role(kSemitone, hrTransPart, 0);
    role(kCTranspose, hrTranspose, 0);
    role(kSub, hrSubPart, 0);
    role(kSubOct, hrSubPart, 0);
    role(kCSubBlend, hrSubBlend, 0);
    role(kEdMacro, hrEdSel, 0);
    role(kEdSlot, hrEdSel, 1);
    for (int f = 0; f < 8; ++f) role(kEdMcDstA + f, hrEdProxy, f);
    for (int f = 0; f < 4 * kMacros; ++f) role(kMc1DstA + f, hrMacroRoute, f);
    for (int f = 0; f < 4 * kMatrixSlots; ++f) role(kM1Src + f, hrSlot, f);
    role(kStepLane, hrLane, 0);
    for (int i = 0; i < kPatSteps; ++i)
    {
        role(kStepEd1 + i, hrStepProxy, i);
        role(kStepLevel1 + i, hrLevel, i);
        role(kStepPitch1 + i, hrPitch, i);
    }
}

// Matches every helper setting to the sound as it is. Constructor (after the first program).
inline void NoctoSynth::helpersAdoptAll()
{
    OwnHelperWrite own;
    for (int k = 0; k < kNumCombos; ++k)
    {
        const ComboDef& c = kCombos[k];
        const float u = comboDerive(c);
        helperSet(c.index, c.bipolar ? 0.5f + 0.5f * u : u);
        comboMeasure(k, u);
    }
    helperSetPlain(kCTranspose, (float)transposeOfParts());
    helperSetPlain(kCSubBlend, subBlendOfParts());
    mirrorEditRow(0);
    mirrorEditRow(1);
    mirrorStepLane();
    for (int i = 0; i < kNumParams; ++i) hostDirty_[i].store(0, std::memory_order_relaxed);   // no host yet
}

// Called by parameterChanged() for every write that the helper settings did not make themselves.
inline void NoctoSynth::helperChanged(int index)
{
    if (index < 0 || index >= kNumParams) return;
    const uint8_t r = helperRole_[index];
    if (r == hrNone || tOwnHelperWrite > 0) return;
    OwnHelperWrite own;
    const int a = helperArg_[index];
    switch (r)
    {
        case hrPart:
        {   // a part moved: the knob follows it, and the offsets are measured again
            const ComboDef& c = kCombos[a];
            const float knob = comboKnob(c);
            bool same = true;                        // the value the knob itself last wrote, written again?
            for (int i = 0; i < c.numParts && same; ++i)
            {
                const float want = clampf(comboCurve(c.part[i], knob) + comboOff_[a][i].load(std::memory_order_relaxed), 0.0f, 1.0f);
                same = std::fabs(getNormalised(c.part[i].index) - want) <= 1e-6f;
            }
            if (same) break;
            const float u = comboDerive(c);
            helperSet(c.index, c.bipolar ? 0.5f + 0.5f * u : u);
            comboMeasure(a, u);
            break;
        }
        case hrCombo:
        {
            // the knob moved: its parts follow along their lines, each keeping its distance from its
            // line. A knob that already stands where its parts say (a load, or the same value again)
            // moves nothing.
            const ComboDef& c = kCombos[a];
            const float u = comboKnob(c);
            if (std::fabs(u - comboDerive(c)) <= 1e-6f) break;
            for (int i = 0; i < c.numParts; ++i)
                helperSet(c.part[i].index, comboCurve(c.part[i], u) + comboOff_[a][i].load(std::memory_order_relaxed));
            break;
        }
        case hrTransPart:
            helperSetPlain(kCTranspose, (float)transposeOfParts());
            break;
        case hrTranspose:
        {
            const int t = getInt(kCTranspose);
            if (t == transposeOfParts()) break;      // already what the parts say (a load: keep them)
            const int oct = mpc::clamp(t / 12, -3, 3);            // towards zero: +7 is 0 oct +7 st
            helperSetPlain(kOctave, (float)oct);
            helperSetPlain(kSemitone, (float)(t - 12 * oct));
            break;
        }
        case hrSubPart:
            helperSetPlain(kCSubBlend, subBlendOfParts());
            break;
        case hrSubBlend:
        {
            const float b = get(kCSubBlend);
            if (std::fabs(b - subBlendOfParts()) <= 0.005f) break;
            if (b < 0.0f) helperSetPlain(kSubOct, 1.0f);
            else if (b > 0.0f) helperSetPlain(kSubOct, 0.0f);
            helperSetPlain(kSub, std::fabs(b));
            break;
        }
        case hrEdSel:
            mirrorEditRow(a);
            break;
        case hrEdProxy:
        {   // the row's setting, written through to the macro route / matrix slot it shows
            const int target = a < 4 ? kMc1DstA + 4 * getInt(kEdMacro) + a : kM1Src + 4 * getInt(kEdSlot) + (a - 4);
            helperSet(target, getNormalised(index));
            break;
        }
        case hrMacroRoute:
            if (a / 4 == getInt(kEdMacro)) helperSet(kEdMcDstA + a % 4, getNormalised(index));
            break;
        case hrSlot:
            if (a / 4 == getInt(kEdSlot)) helperSet(kEdSlSrc + a % 4, getNormalised(index));
            break;
        case hrLane:
            mirrorStepLane();
            break;
        case hrStepProxy:
        {   // the bar, written through to Level / Pitch of its step (only when that changes its value)
            const int target = (getInt(kStepLane) == 1 ? kStepPitch1 : kStepLevel1) + a;
            const float n = getNormalised(index);
            if (param(target).toPlain(n) != get(target)) helperSet(target, n);
            break;
        }
        case hrLevel:
        case hrPitch:
            if ((getInt(kStepLane) == 1) == (r == hrPitch) &&
                param(index).toPlain(getNormalised(kStepEd1 + a)) != get(index))
                helperSet(kStepEd1 + a, getNormalised(index));
            break;
        default:
            break;
    }
}

// Cut's value text: the cut that is in, at the frequency this knob position stands for ("Lo 250 Hz"
// right of centre, "Hi 4.00 kHz" left of it). At the centre it names a cut a preset left in, or "Off".
inline void NoctoSynth::cutText(float plain, char* buf, size_t n) const
{
    int k = 0;
    while (kCombos[k].index != kCCut) ++k;
    const ComboDef& c = kCombos[k];
    const float u = clampf(plain / 100.0f, -1.0f, 1.0f);
    float part[2];
    for (int i = 0; i < 2; ++i)
        part[i] = clampf(comboCurve(c.part[i], u) + comboOff_[k][i].load(std::memory_order_relaxed), 0.0f, 1.0f);
    const bool low = std::lround(plain) > 0 || (std::lround(plain) == 0 && part[0] > 0.001f);
    const bool high = !low && (std::lround(plain) < 0 || part[1] < 0.999f);
    if (!low && !high) { std::snprintf(buf, n, "Off"); return; }
    char hz[24];
    formatHz(param(low ? kLowCut : kHighCut).toPlain(part[low ? 0 : 1]), hz, sizeof(hz));
    std::snprintf(buf, n, "%s %s", low ? "Lo" : "Hi", hz);
}

// Helper thread, every tick: tells the MPC which parameters the helper settings wrote, so the
// controls on screen and the Q-Link sidebar follow.
inline void NoctoSynth::helperNotifyTick()
{
    for (int i = 0; i < kNumParams; ++i)
        if (hostDirty_[i].load(std::memory_order_relaxed) && hostDirty_[i].exchange(0, std::memory_order_acq_rel))
            notifyHostParameterChanged(i);
    // a value text changed without its value (a rate whose Sync was switched): read the texts again
    if (textDirty_.exchange(false, std::memory_order_acq_rel)) requestDisplayUpdate();
}

} // namespace ncs

#endif // NOCTO_SYNTH_HELPERS_H
