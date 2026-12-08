// pattern.h - the pattern engine: Arp, Seq and Gate on one 16-step clock, with Pat Hold, the Step
// source and Pat Mutate. Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT
//
// THE CLOCK
//   A step is Pat Rate long; Swing plays every second step late. While the MPC's transport plays, the
//   step is worked out from the song position in every block, so start, locate and loop land on the
//   grid and the pattern keeps its place in the bar whatever is played. While the transport is
//   stopped, the clock runs at the MPC's tempo from step 1, started by the first key.
//   process() cuts its rendering at every pattern event (a step, the end of a note, a ratchet
//   repeat), so each one lands on its own sample wherever the host's block edges are.
//
// THE KEYS
//   Arp and Seq do not sound the keys you play: the keys are what the pattern plays. A change of keys
//   is used from the next step on, so the pattern never restarts or stumbles. Pat Hold keeps the last
//   key or chord until a new one arrives (a key played while none of the older ones is still held
//   starts a new chord; one played while another is held joins it). In Gate the keys sound as usual
//   and a gate after the voices chops them; Pat Hold keeps them sounding there too.
//
// WHAT A STEP PLAYS
//   Level 1..16 is the step's accent (0 = a rest) and Pitch 1..16 is added to its notes. Pat Mutate is
//   the chance that a step plays a variation instead (an octave jump, an accent, a skipped hit or a
//   ratchet of 2 or 3). It is worked out from the pass number and the step number, never stored: the
//   Level and Pitch parameters are only ever read here.
//
// Nothing here allocates, locks or waits; it all runs on the audio thread at control rate.

#ifndef NOCTO_SYNTH_PATTERN_H
#define NOCTO_SYNTH_PATTERN_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// Clock
// =========================================================================================
inline bool NoctoSynth::patKeysMode() const { return patMode_ == kPmArp || patMode_ == kPmSeq; }
// The sustain pedal holds the keys of an Arp or Seq as Pat Hold does (in Gate it sustains the notes).
inline bool NoctoSynth::patLatching() const { return patHold_ || (sustain_ && patKeysMode()); }

// Where step k starts, in beats. Steps are counted from the start of the song (or of the free clock).
inline double NoctoSynth::patStepStart(long long k) const
{
    return ((double)k + ((k & 1) ? (double)patSwing_ : 0.0)) * patBeats_;
}
inline long long NoctoSynth::patStepAt(double ppq) const
{
    long long k = (long long)std::floor(ppq / patBeats_);
    if ((k & 1) && ppq < patStepStart(k)) --k;            // still in the step before: this one is swung late
    return k;
}
// The sample of this block at which step k starts (0 if that is behind us; may lie past the block).
inline int NoctoSynth::patStepSample(long long k) const
{
    const double x = (patStepStart(k) - patPpq_) * patSpb_;
    if (x <= 0.0) return 0;
    return x > 1.0e9 ? 1000000000 : (int)std::ceil(x - 1.0e-6);
}

inline void NoctoSynth::patReset()
{
    patMode_ = -1;                                        // read again in the next block; nothing is held
    patNumKeys_ = patNumNotes_ = 0;
    patKeysDirty_ = patFresh_ = false;
    patLocked_ = patRunning_ = patActive_ = patResync_ = false;
    patStep_ = -1;
    patSince_ = patPlayAt_ = 0;
    patPlayed_ = true;
    patRest_ = true;
    patFirst_ = patFirstPlay_ = false;
    patRatchLeft_ = 0;
    patStepCount_ = patPrevCount_ = 0;
    patLvl_ = patStepSm_ = patStepLvl_ = 0.0f;
    patIdx_ = 0;
    patArpPos_ = 0;
    patRng_ = 0x6D2B79F5u;
    patRandIdx_ = patRandPrev_ = -1;
    patGain_ = 1.0f;
    patOpen_ = patGateTimed_ = false;
    patGlideMs_ = 0.0f;
    patGlideFrom_ = -1.0f;
    patStarting_ = false;
    benchPat_ = false;
}

// Once per block (readBlockParams). The step values are only read, here and nowhere else.
inline void NoctoSynth::patReadParams()
{
    const double beats = kPatRateBeats[mpc::clamp(getInt(kPatRate), 0, kNumPatRates - 1)];
    const float swing = clampf(get(kPatSwing) * 0.01f, 0.0f, 0.75f);
    if (beats != patBeats_ || swing != patSwing_) { patBeats_ = beats; patSwing_ = swing; patResync_ = true; }
    patLen_ = mpc::clamp(getInt(kPatLength), 1, kPatSteps);
    patOrder_ = mpc::clamp(getInt(kPatOrder), 0, (int)kArpChord);
    patOct_ = mpc::clamp(getInt(kPatOctaves), 1, 4);
    patGateK_ = clampf(get(kPatGate) * 0.01f, 0.05f, 1.0f);
    patSmoothK_ = clampf(get(kPatSmooth) * 0.01f, 0.0f, 1.0f);
    patDepthK_ = clampf(get(kPatDepth) * 0.01f, 0.0f, 1.0f);
    patMutate_ = clampf(get(kPatMutate) * 0.01f, 0.0f, 1.0f);
    for (int i = 0; i < kPatSteps; ++i)
    {
        patLevel_[i] = clampf(get(kStepLevel1 + i) * 0.01f, 0.0f, 1.0f);
        patPitch_[i] = mpc::clamp(getInt(kStepPitch1 + i), -24, 24);
    }
    const bool hold = getBool(kPatHold);
    if (hold != patHold_)
    {
        patHold_ = hold;
        if (!hold && !patLatching())                      // Pat Hold switched off: what it was holding goes
            for (int i = patNumKeys_ - 1; i >= 0; --i) if (!patKeys_[i].down) patRemoveKey(i);
    }
    const int mode = mpc::clamp(getInt(kPatMode), 0, (int)kPmGate);
    if (mode != patMode_) patSetMode(mode);
}

// Pattern switched to another type. Nothing is left hanging: what the old type was sounding ends, and
// the keys that are held go to the new type (Off and Gate sound them as notes, Arp and Seq play them).
inline void NoctoSynth::patSetMode(int mode)
{
    const int old = patMode_;
    patMode_ = mode;
    if (old < 0) return;                                  // the first read after a reset: nothing is held
    const bool wasKeys = old == kPmArp || old == kPmSeq, isKeys = patKeysMode();
    if (wasKeys) patReleaseNotes();
    if (old == kPmOff)
    {
        // The keys held as plain notes become the pattern's keys, in the order they were played.
        patNumKeys_ = 0;
        if (voiceMode_ != kPoly)
        {
            const int vel = mpc::clamp((int)std::lround(voices_[0].vel01 * 127.0f), 1, 127);
            for (int i = 0; i < stackSize_ && patNumKeys_ < kPatMaxKeys; ++i)
                patKeys_[patNumKeys_++] = PatKey{(uint8_t)stack_[i], (uint8_t)vel, true, false};
        }
        else
        {
            uint32_t after = 0;
            for (int n = 0; n < kPatMaxKeys; ++n)
            {
                int best = -1;
                for (int i = 0; i < kMaxVoices; ++i)
                {
                    const Voice& v = voices_[i];
                    if (!v.active || v.bench || !v.held || v.midiNote < 0 || v.order <= after) continue;
                    if (best < 0 || v.order < voices_[best].order) best = i;
                }
                if (best < 0) break;
                const Voice& v = voices_[best];
                after = v.order;
                patKeys_[patNumKeys_++] = PatKey{(uint8_t)v.midiNote, (uint8_t)mpc::clamp((int)std::lround(v.vel01 * 127.0f), 1, 127), true, false};
            }
        }
    }
    if (!patLatching())                                   // keys only the old type was holding (the pedal) go
    {
        int n = 0;
        for (int i = 0; i < patNumKeys_; ++i) if (patKeys_[i].down) patKeys_[n++] = patKeys_[i];
        patNumKeys_ = n;
    }
    if (!wasKeys && isKeys)
    {
        for (Voice& v : voices_)                          // they stop sounding as plain notes
            if (v.active && !v.bench && v.held) { v.held = false; v.sustained = false; voiceOff(v); }
        stackSize_ = 0;
    }
    else if (wasKeys && !isKeys)
    {
        for (int i = 0; i < patNumKeys_; ++i)             // they sound as plain notes again
            if (mode == kPmGate || patKeys_[i].down) noteOn(patKeys_[i].note, patKeys_[i].vel);
    }
    else if (old == kPmGate && mode == kPmOff)
    {
        for (int i = 0; i < patNumKeys_; ++i)             // what Pat Hold was keeping ends
            if (!patKeys_[i].down) noteOff(patKeys_[i].note);
    }
    if (mode == kPmOff) patNumKeys_ = 0;
    patActive_ = patRunning_ = patLocked_ = false;        // the clock finds its place again in this block
    patKeysDirty_ = true;
    patPlayed_ = true;
    patLvl_ = 0.0f;
    patOpen_ = patGateTimed_ = false;
    patRatchLeft_ = 0;
}

// The start of a block: where the clock is. While the transport plays that is the song position.
inline void NoctoSynth::patBlockBegin()
{
    patSpb_ = (double)fs_ * 60.0 / (double)bpm_;
    if (patMode_ <= kPmOff) { patLocked_ = patRunning_ = patResync_ = false; return; }
    // Pat Gate, Pat Depth and Pat Smooth as the matrix has them now (a step at the block's first sample
    // must not wait for the first sub-block to be rendered).
    if (anyMatrix_)
    {
        instanceSources(lastSrc_, smooth_);
        std::memset(instMod_, 0, sizeof(instMod_));
        matrix(lastSrc_, instMod_);
    }
    if (ppqValid_)
    {
        // Started, located or looped: the song position is not where the last block left it.
        const bool jumped = !patLocked_ || std::fabs(ppq0_ - patExpect_) > 0.02;
        patLocked_ = true;
        patRunning_ = false;
        patPpq_ = ppq0_;
        const long long g0 = patStepAt(patPpq_);
        if (jumped)
        {
            patEndTies();
            patRatchLeft_ = 0;
            patArpPos_ = 0;                               // every pass of a loop plays the same
            patRng_ = 0x6D2B79F5u;
            patRandIdx_ = patRandPrev_ = -1;
            patPrevCount_ = 0;
            const double into = (patPpq_ - patStepStart(g0)) * patSpb_;
            if (into < 1.5) { patStep_ = g0 - 1; patPlayed_ = true; }   // right on a step: it plays at this block's first sample
            else { patStep_ = g0; patBeginStep(g0, (int)into); }        // inside one: it is taken up where it is
        }
        else if (patResync_) patStep_ = g0;               // Pat Rate or Swing moved: the next step is on the new grid
        else if (patStep_ < g0 - 1) patStep_ = g0 - 1;
    }
    else
    {
        if (patLocked_) patTransportStopped();
        patLocked_ = false;
        if (patMode_ == kPmGate)                         // the gate's own clock runs while anything sounds
        {
            bool sounding = patNumKeys_ > 0;
            for (const Voice& v : voices_) sounding = sounding || v.active;
            if (!sounding) patRunning_ = false;
            else if (!patRunning_) patStartFree(0);
        }
        if (patResync_ && patRunning_) patStep_ = patStepAt(patPpq_);
    }
    patResync_ = false;
}

inline void NoctoSynth::patBlockEnd(int n)
{
    if (patMode_ <= kPmOff) return;
    if (patLocked_) patExpect_ = ppq0_ + (double)n / patSpb_;
    else if (patRunning_) patPpq_ += (double)n / patSpb_;
}

// The transport stopped: what the pattern was playing ends with it, and Pat Hold lets go. Keys that
// are still held play on, from step 1, on the pattern's own clock.
inline void NoctoSynth::patTransportStopped()
{
    patReleaseNotes();
    for (int i = patNumKeys_ - 1; i >= 0; --i) if (!patKeys_[i].down) patRemoveKey(i);
    patActive_ = patRunning_ = false;
    patLvl_ = 0.0f;
    patOpen_ = patGateTimed_ = false;
    patPlayed_ = true;
    patKeysDirty_ = true;
}

// The pattern's own clock starts: it reads 0 at this sample of the block, so step 1 plays right now.
inline void NoctoSynth::patStartFree(int frame)
{
    patRunning_ = true;
    patPpq_ = -(double)frame / patSpb_;
    patStep_ = -1;
    patPlayed_ = true;
}

// What is due at this sample of the block: notes that end, a step that starts, a ratchet repeat.
// Returns the number of samples until the next pattern event (at least 1).
inline int NoctoSynth::patTick(int frame)
{
    if (patMode_ <= kPmOff) return 1 << 30;
    for (int i = patNumNotes_ - 1; i >= 0; --i)           // ends first: a step may play the same note again
        if (patNotes_[i].offIn <= 0)
        {
            const int note = patNotes_[i].note;
            patNotes_[i] = patNotes_[--patNumNotes_];
            patNoteOff(note);
        }
    if (patGateTimed_ && patGateOffIn_ <= 0) { patOpen_ = false; patGateTimed_ = false; }
    int next = 1 << 30;
    if (patLocked_ || patRunning_)
    {
        int s = patStepSample(patStep_ + 1);
        for (int guard = 0; s <= frame && guard < 4; ++guard)
        {
            ++patStep_;
            patBeginStep(patStep_, 0);
            s = patStepSample(patStep_ + 1);
        }
        next = s - frame;
    }
    if (patRatchLeft_ > 0 && patRatchIn_ <= 0)
    {
        --patRatchLeft_;
        patRatchIn_ += patRatchSub_;
        patRepeat();
    }
    if (patRatchLeft_ > 0 && patRatchIn_ < next) next = patRatchIn_;
    for (int i = 0; i < patNumNotes_; ++i) if (patNotes_[i].offIn < next) next = patNotes_[i].offIn;
    if (patGateTimed_ && patGateOffIn_ < next) next = patGateOffIn_;
    return next < 1 ? 1 : next;
}

inline void NoctoSynth::patAdvance(int len)
{
    if (patMode_ <= kPmOff) return;
    patSince_ = patSince_ > (1 << 29) ? patSince_ : patSince_ + len;
    for (int i = 0; i < patNumNotes_; ++i) patNotes_[i].offIn -= len;
    if (patRatchLeft_ > 0) patRatchIn_ -= len;
    if (patGateTimed_) patGateOffIn_ -= len;
}

// =========================================================================================
// Keys
// =========================================================================================
inline int NoctoSynth::patFindKey(int note) const
{
    for (int i = 0; i < patNumKeys_; ++i) if (patKeys_[i].note == note) return i;
    return -1;
}

inline void NoctoSynth::patRemoveKey(int i)
{
    const int note = patKeys_[i].note;
    for (int k = i + 1; k < patNumKeys_; ++k) patKeys_[k - 1] = patKeys_[k];
    --patNumKeys_;
    patKeysDirty_ = true;
    if (patMode_ == kPmGate) noteOff(note);              // Gate: the keys sound as ordinary notes
}

inline void NoctoSynth::patKeyOn(int note, int vel)
{
    int i = patFindKey(note);
    if (i < 0)
    {
        if (patNumKeys_ == kPatMaxKeys)                   // full: the oldest key that is no longer held goes, or else the oldest
        {
            int drop = 0;
            for (int k = 0; k < patNumKeys_; ++k) if (!patKeys_[k].down) { drop = k; break; }
            patRemoveKey(drop);
        }
        i = patNumKeys_++;
    }
    patKeys_[i] = PatKey{(uint8_t)note, (uint8_t)mpc::clamp(vel, 1, 127), true, true};
    patFresh_ = patKeysDirty_ = true;
    if (patMode_ == kPmGate) noteOn(note, vel);
}

inline void NoctoSynth::patKeyOff(int note)
{
    const int i = patFindKey(note);
    if (i < 0) return;
    patKeys_[i].down = false;
    if (!patLatching()) patRemoveKey(i);
}

// The sustain pedal came up: the keys it was holding for an Arp or Seq go (unless Pat Hold keeps them).
inline void NoctoSynth::patPedalUp()
{
    if (!patKeysMode() || patHold_) return;
    for (int i = patNumKeys_ - 1; i >= 0; --i) if (!patKeys_[i].down) patRemoveKey(i);
}

inline void NoctoSynth::patClearKeys()
{
    patNumKeys_ = 0;
    patNumNotes_ = 0;
    patRatchLeft_ = 0;
    patStepCount_ = 0;
    patFresh_ = false;
    patKeysDirty_ = true;
}

// Called at a sample of the block once every MIDI event of that sample is in, so notes that arrive
// together count as one chord whatever order they come in.
inline void NoctoSynth::patKeysSettled(int frame)
{
    if (patFresh_)
    {
        patFresh_ = false;
        // A new key while none of the older ones is still held: it starts a new chord, and what
        // Pat Hold (or the pedal) was keeping goes.
        bool olderDown = false;
        for (int i = 0; i < patNumKeys_; ++i) olderDown = olderDown || (!patKeys_[i].fresh && patKeys_[i].down);
        if (!olderDown)
            for (int i = patNumKeys_ - 1; i >= 0; --i) if (!patKeys_[i].fresh) patRemoveKey(i);
        for (int i = 0; i < patNumKeys_; ++i) patKeys_[i].fresh = false;
    }
    if (!patKeysDirty_) return;
    patKeysDirty_ = false;
    const bool have = patNumKeys_ > 0;
    if (patMode_ == kPmGate)
    {
        if (have && !patActive_ && !patLocked_) patStartFree(frame);   // the first key: the gate starts at step 1
        patActive_ = have;
        return;
    }
    if (!patKeysMode()) return;
    if (!have)
    {
        patReleaseNotes();                                // the last key is up: what the pattern plays ends
        patActive_ = false;
        patLvl_ = 0.0f;
        if (!patLocked_) patRunning_ = false;             // the next key starts at step 1
        return;
    }
    if (!patActive_)
    {
        patActive_ = patFirst_ = true;
        patArpPos_ = 0;
        patPrevCount_ = 0;
        if (!patLocked_) { patStartFree(frame); return; }
        // Locked to the song: the key waits for the next step, unless the current one has only just begun.
        int late = (int)(kPatLateSec * fs_);
        if (late > patStepLen_ / 4) late = patStepLen_ / 4;
        if (!patPlayed_ && patSince_ <= late) { patLvl_ = patStepLvl_; patPlayStep(); }
        return;
    }
    // Running: the new keys are used from the next step on. Two exceptions keep hands and the MPC's own
    // sequence tight: a change within 3 ms of a step moves that step to the new keys (on the same
    // voices, so nothing sounds twice), and keys within 30 ms of the first one join its chord.
    if (!patPlayed_ || patRest_ || patStepCount_ == 0) return;
    const int since = patSince_ - patPlayAt_;
    if (since <= (int)(kPatGraceSec * fs_)) patRevoice(true);
    else if (patFirstPlay_ && since <= (int)(kPatChordSec * fs_) && (patMode_ == kPmSeq || patOrder_ == kArpChord)) patRevoice(false);
}

// =========================================================================================
// Steps
// =========================================================================================
// Pat Mutate: what step idx does on pass `loop` of the pattern. A hash of the two numbers, so a
// pass always mutates the same way at the same place in the song, and nothing is stored.
inline int NoctoSynth::patVariation(long long loop, int idx) const
{
    if (patMutate_ <= 0.0f) return kVarNone;
    uint32_t h = (uint32_t)(unsigned long long)loop * 0x9E3779B1u + (uint32_t)(idx + 1) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    if ((float)(h & 0xFFFFu) * (1.0f / 65536.0f) >= patMutate_) return kVarNone;
    const uint32_t t = (h >> 16) % 100u;
    return t < 20 ? kVarOctUp : t < 30 ? kVarOctDown : t < 55 ? kVarAccent : t < 75 ? kVarSkip : t < 90 ? kVarRatchet2 : kVarRatchet3;
}

// Step g begins (elapsed = 0), or the clock landed `elapsed` samples inside it (locate, loop).
inline void NoctoSynth::patBeginStep(long long g, int elapsed)
{
    const long long L = patLen_;
    const long long loop = g >= 0 ? g / L : -((-g + L - 1) / L);
    patIdx_ = (int)(g - loop * L);
    const int len = (int)((patStepStart(g + 1) - patStepStart(g)) * patSpb_);
    patStepLen_ = len < 1 ? 1 : len;
    patSince_ = elapsed;
    patPlayed_ = false;
    patRatchLeft_ = 0;
    patStepCount_ = 0;

    int var = patVariation(loop, patIdx_);
    if (patMode_ == kPmGate && (var == kVarOctUp || var == kVarOctDown)) var = kVarAccent;   // a gate has no pitch
    float lvl = patLevel_[patIdx_];
    patRest_ = lvl <= 0.0f || var == kVarSkip;
    patAccent_ = var == kVarAccent && !patRest_;
    patJump_ = var == kVarOctUp ? 12 : (var == kVarOctDown ? -12 : 0);
    patRatch_ = var == kVarRatchet2 ? 2 : (var == kVarRatchet3 ? 3 : 1);
    patStepLvl_ = patRest_ ? 0.0f : (patAccent_ ? 1.0f : lvl);

    if (patMode_ == kPmGate)
    {
        patLvl_ = patStepLvl_;
        patPlayed_ = true;
        const int sub = patStepLen_ / patRatch_ > 0 ? patStepLen_ / patRatch_ : 1;
        const float gate = clampf(patGateK_ + instMod_[kMdPatGate], 0.05f, 1.0f);
        const bool tie = gate >= 0.995f;                  // 100 %: the gate stays open from step to step
        patGateLen_ = (int)(gate * (float)sub) > 0 ? (int)(gate * (float)sub) : 1;
        if (patRest_) { patOpen_ = patGateTimed_ = false; return; }
        int e = elapsed, left = patRatch_ - 1;
        while (left > 0 && e >= sub) { e -= sub; --left; }
        patOpen_ = tie || e < patGateLen_;
        patGateTimed_ = patOpen_ && !tie;
        patGateOffIn_ = patGateLen_ - e;
        patRatchLeft_ = tie ? 0 : left;
        patRatchIn_ = sub - e;
        patRatchSub_ = sub;
        return;
    }
    // Arp and Seq
    if (!patActive_) { patEndTies(); patLvl_ = 0.0f; return; }   // no keys: a first key may still play this step
    patLvl_ = patStepLvl_;
    int late = (int)(kPatLateSec * fs_);
    if (late > patStepLen_ / 4) late = patStepLen_ / 4;
    if (elapsed > late) { patEndTies(); patPlayed_ = true; return; }   // landed too far inside: the next step plays
    patPlayStep();
}

// Starts the current step's notes (Arp, Seq). A late start still ends where the note would have.
inline void NoctoSynth::patPlayStep()
{
    patPlayed_ = true;
    patPlayAt_ = patSince_;
    patFirstPlay_ = patFirst_;
    patFirst_ = false;
    patStepCount_ = 0;
    if (patRest_) { patEndTies(); return; }
    const int minLen = (int)(0.001f * fs_);
    const int sub = patStepLen_ / patRatch_ > 0 ? patStepLen_ / patRatch_ : 1;
    const float gate = clampf(patGateK_ + instMod_[kMdPatGate], 0.05f, 1.0f);
    patTie_ = gate >= 0.995f && patRatch_ == 1;           // 100 %: the note lasts until the next step has started
    patNoteLen_ = (int)(gate * (float)sub);
    if (patNoteLen_ < minLen) patNoteLen_ = minLen;
    int len = patTie_ ? patStepLen_ + 5 * minLen - patSince_ : patNoteLen_ - patSince_;
    if (len < minLen) { patEndTies(); return; }           // too late for this step: the next one plays
    patStepPos_ = patArpPos_++;
    patRandPrev_ = patRandIdx_;
    patRng_ = patRng_ * 1664525u + 1013904223u;
    patDraw_ = patRng_ >> 8;
    int notes[kPatMaxKeys];
    uint8_t vels[kPatMaxKeys];
    const int n = patBuildNotes(notes, vels);
    patStartNotes(notes, vels, n, len, patTie_);
    patRatchLeft_ = patRatch_ - 1;
    patRatchIn_ = sub - patSince_;
    patRatchSub_ = sub;
}

// The notes of the current step, from the keys as they are now. Returns how many.
inline int NoctoSynth::patBuildNotes(int* notes, uint8_t* vels)
{
    const int nk = patNumKeys_;
    if (nk <= 0) return 0;
    const int add = patPitch_[patIdx_] + patJump_;
    // Pat Depth is how much the step levels count: at 0 every step plays at the key's own velocity.
    const float depth = clampf(patDepthK_ + instMod_[kMdPatDepth], 0.0f, 1.0f);
    const float vf = (1.0f - depth * (1.0f - patStepLvl_)) * (patAccent_ ? kPatAccent : 1.0f);
    auto put = [&](int slot, const PatKey& k, int oct)
    {
        int n = (int)k.note + 12 * oct + add;
        while (n > 127) n -= 12;
        while (n < 0) n += 12;
        notes[slot] = n;
        vels[slot] = (uint8_t)mpc::clamp((int)std::lround((float)k.vel * vf), 1, 127);
    };
    if (patMode_ == kPmSeq || patOrder_ == kArpChord)    // every key on every step
    {
        const int oct = patMode_ == kPmSeq ? 0 : (int)(patStepPos_ % (uint32_t)patOct_);
        for (int i = 0; i < nk; ++i) put(i, patKeys_[i], oct);
        return nk;
    }
    int order[kPatMaxKeys];                               // the keys from low to high (Played: as they came)
    for (int i = 0; i < nk; ++i) order[i] = i;
    if (patOrder_ != kArpPlayed)
        for (int a = 1; a < nk; ++a)
            for (int c = a; c > 0 && patKeys_[order[c]].note < patKeys_[order[c - 1]].note; --c)
            { const int t = order[c]; order[c] = order[c - 1]; order[c - 1] = t; }
    const int N = nk * patOct_;                           // the run: the keys, then the keys an octave up, ...
    const uint32_t pos = patStepPos_;
    int i = 0;
    switch (patOrder_)
    {
        case kArpDown:   i = N - 1 - (int)(pos % (uint32_t)N); break;
        case kArpUpDown:
        case kArpDownUp:
        {
            const int P = N > 1 ? 2 * N - 2 : 1, j = (int)(pos % (uint32_t)P);
            i = j < N ? j : P - j;                        // up and back, the ends played once
            if (patOrder_ == kArpDownUp) i = N - 1 - i;
            break;
        }
        case kArpRandom:
            i = (int)(patDraw_ % (uint32_t)N);
            if (N > 1 && i == patRandPrev_) i = (i + 1 + (int)((patDraw_ >> 12) % (uint32_t)(N - 1))) % N;   // never the same twice
            patRandIdx_ = i;
            break;
        default:         i = (int)(pos % (uint32_t)N); break;   // Up, Played
    }
    put(0, patKeys_[order[i % nk]], i / nk);
    return 1;
}

// Plays notes for `len` samples. Tied notes of the step before end once these have started, unless
// they are played again (in Voice Mode Legato that makes a slide instead of a new attack).
inline void NoctoSynth::patStartNotes(const int* notes, const uint8_t* vels, int n, int len, bool tie)
{
    ++patGen_;
    const float smooth = clampf(patSmoothK_ + instMod_[kMdPatSmooth], 0.0f, 1.0f);
    patGlideMs_ = smooth * (float)patStepLen_ * 1000.0f / fs_;   // Pat Smooth: glide for this share of the step
    patStarting_ = true;
    for (int i = 0; i < n; ++i)
    {
        patGlideFrom_ = (patGlideMs_ > 0.5f && patPrevCount_ > 0) ? (float)patPrev_[i < patPrevCount_ ? i : patPrevCount_ - 1] : -1.0f;
        noteOn(notes[i], vels[i]);
        patRecord(notes[i], len, tie);
    }
    patStarting_ = false;
    patGlideMs_ = 0.0f;
    patGlideFrom_ = -1.0f;
    for (int i = patNumNotes_ - 1; i >= 0; --i)
        if (patNotes_[i].tie && patNotes_[i].gen != patGen_)
        {
            const int note = patNotes_[i].note;
            patNotes_[i] = patNotes_[--patNumNotes_];
            patNoteOff(note);
        }
    for (int i = 0; i < n; ++i) { patStepNotes_[i] = notes[i]; patStepVels_[i] = vels[i]; patPrev_[i] = notes[i]; }
    patStepCount_ = patPrevCount_ = n;
}

// A ratchet's next repeat.
inline void NoctoSynth::patRepeat()
{
    if (patMode_ == kPmGate) { patOpen_ = patGateTimed_ = true; patGateOffIn_ = patGateLen_; return; }
    if (!patActive_ || patStepCount_ == 0) return;
    int notes[kPatMaxKeys];
    uint8_t vels[kPatMaxKeys];
    const int n = patStepCount_;
    for (int i = 0; i < n; ++i) { notes[i] = patStepNotes_[i]; vels[i] = patStepVels_[i]; }
    patStartNotes(notes, vels, n, patNoteLen_, false);
}

// The keys changed just after the step started. replace: the step's notes move to the new keys, on
// the same voices where that is possible, so nothing is heard twice. Otherwise: more keys of the same
// chord arrived, and only the notes that are not sounding yet start.
inline void NoctoSynth::patRevoice(bool replace)
{
    int notes[kPatMaxKeys];
    uint8_t vels[kPatMaxKeys];
    const int n = patBuildNotes(notes, vels);
    const int minLen = (int)(0.001f * fs_);
    int len = (patTie_ ? patStepLen_ + 5 * minLen : patNoteLen_) - patSince_;
    if (len < minLen) len = minLen;
    auto in = [](const int* list, int count, int note) { for (int i = 0; i < count; ++i) if (list[i] == note) return true; return false; };
    int gone[kPatMaxKeys], ng = 0;
    if (replace)
        for (int i = 0; i < patStepCount_; ++i) if (!in(notes, n, patStepNotes_[i])) gone[ng++] = patStepNotes_[i];
    const float smooth = clampf(patSmoothK_ + instMod_[kMdPatSmooth], 0.0f, 1.0f);
    patStarting_ = true;
    int used = 0;
    for (int i = 0; i < n; ++i)
    {
        if (in(patStepNotes_, patStepCount_, notes[i])) continue;
        const int old = used < ng ? gone[used++] : -1;
        int vi = -1;
        if (old >= 0)
        {
            patForget(old);
            if (voiceMode_ == kPoly)
                for (int k = 0; k < kMaxVoices && vi < 0; ++k)
                    if (voices_[k].active && voices_[k].held && !voices_[k].bench && voices_[k].midiNote == old) vi = k;
        }
        if (vi >= 0) startVoice(vi, (float)notes[i], notes[i], velocityGain(vels[i]), (float)vels[i] / 127.0f, false, false);
        else
        {
            patGlideMs_ = old >= 0 ? 0.0f : smooth * (float)patStepLen_ * 1000.0f / fs_;
            noteOn(notes[i], vels[i]);
            patGlideMs_ = 0.0f;
            if (old >= 0) patNoteOff(old);
        }
        patRecord(notes[i], len, patTie_);
    }
    patStarting_ = false;
    for (; used < ng; ++used) { patForget(gone[used]); patNoteOff(gone[used]); }
    if (replace) patStepCount_ = 0;
    for (int i = 0; i < n; ++i)
        if (!in(patStepNotes_, patStepCount_, notes[i]) && patStepCount_ < kPatMaxKeys)
        {
            patStepNotes_[patStepCount_] = notes[i];
            patStepVels_[patStepCount_] = vels[i];
            ++patStepCount_;
        }
    for (int i = 0; i < patStepCount_; ++i) patPrev_[i] = patStepNotes_[i];
    patPrevCount_ = patStepCount_;
}

// =========================================================================================
// The pattern's own notes: every one is on record until its note off has been sent
// =========================================================================================
inline void NoctoSynth::patRecord(int note, int len, bool tie)
{
    for (int i = 0; i < patNumNotes_; ++i)
        if (patNotes_[i].note == note) { patNotes_[i] = PatNote{note, len, tie, patGen_}; return; }
    if (patNumNotes_ == kPatMaxNotes)                     // full (it never should be): the oldest ends
    {
        const int old = patNotes_[0].note;
        for (int i = 1; i < patNumNotes_; ++i) patNotes_[i - 1] = patNotes_[i];
        --patNumNotes_;
        patNoteOff(old);
    }
    patNotes_[patNumNotes_++] = PatNote{note, len, tie, patGen_};
}

inline void NoctoSynth::patForget(int note)
{
    for (int i = 0; i < patNumNotes_; ++i)
        if (patNotes_[i].note == note) { patNotes_[i] = patNotes_[--patNumNotes_]; return; }
}

// A pattern note ends. The sustain pedal holds the pattern's keys, not its notes.
inline void NoctoSynth::patNoteOff(int note)
{
    const bool pedal = sustain_;
    sustain_ = false;
    noteOff(note);
    sustain_ = pedal;
}

inline void NoctoSynth::patEndTies()
{
    for (int i = patNumNotes_ - 1; i >= 0; --i)
        if (patNotes_[i].tie)
        {
            const int note = patNotes_[i].note;
            patNotes_[i] = patNotes_[--patNumNotes_];
            patNoteOff(note);
        }
}

inline void NoctoSynth::patReleaseNotes()
{
    while (patNumNotes_ > 0) patNoteOff(patNotes_[--patNumNotes_].note);
    patRatchLeft_ = 0;
    patStepCount_ = 0;
}

// The Step source: the level of the step that is playing (0 on a rest and while no pattern runs, 1 on
// an accent). Pat Smooth rounds its steps, up to a time constant of half a step. Once per sub-block.
inline void NoctoSynth::patStepSource(int len)
{
    const float target = (patMode_ > kPmOff && (patLocked_ || patRunning_)) ? patLvl_ : 0.0f;
    if (patStepSm_ == target) return;
    const float tau = 0.5f * clampf(patSmoothK_ + instMod_[kMdPatSmooth], 0.0f, 1.0f) * (float)patStepLen_;
    if (tau < 1.0f) { patStepSm_ = target; return; }
    patStepSm_ += (target - patStepSm_) * (1.0f - std::exp(-(float)len / tau));
    if (std::fabs(target - patStepSm_) < 1e-4f) patStepSm_ = target;
}

// =========================================================================================
// Gate: a gain on the voice bus and the noise layer, before the Halo and the FX
// =========================================================================================
// Open, a step's gain is 1 - Pat Depth x (1 - its Level); closed it is 1 - Pat Depth. The gain moves
// in a straight line, over 1.5 ms at Pat Smooth 0 (no click) and over half a step at 100 %.
inline void NoctoSynth::patGate(float* l, float* r, int len)
{
    float target = 1.0f;
    if (patMode_ == kPmGate && (patLocked_ || patRunning_))
    {
        const float depth = clampf(patDepthK_ + instMod_[kMdPatDepth], 0.0f, 1.0f);
        target = 1.0f - depth * (patOpen_ ? 1.0f - patLvl_ : 1.0f);
    }
    if (patGain_ == 1.0f && target == 1.0f) return;
    const float smooth = clampf(patSmoothK_ + instMod_[kMdPatSmooth], 0.0f, 1.0f);
    float ramp = 0.5f * smooth * (float)patStepLen_;
    if (ramp < kPatMinRampSec * fs_) ramp = kPatMinRampSec * fs_;
    const float slew = 1.0f / ramp;
    float* nm = noiseBusOn_[0] ? noiseBus_[0] : nullptr;
    float* ns = noiseBusOn_[1] ? noiseBus_[1] : nullptr;
    float g = patGain_;
    for (int i = 0; i < len; ++i)
    {
        const float d = target - g;
        g += d > slew ? slew : (d < -slew ? -slew : d);
        l[i] *= g;
        r[i] *= g;
        if (nm) nm[i] *= g;
        if (ns) ns[i] *= g;
    }
    patGain_ = g;
}

} // namespace ncs

#endif // NOCTO_SYNTH_PATTERN_H
