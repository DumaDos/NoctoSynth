// notes.h - MIDI, voice allocation, Mono / Legato and the CPU Test chord.
// Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_NOTES_H
#define NOCTO_SYNTH_NOTES_H

#include "synth/plugin.h"

namespace ncs {

// =========================================================================================
// Notes and MIDI
// =========================================================================================
inline float NoctoSynth::velocityGain(int velocity) const
{
    const float v = (float)velocity / 127.0f;
    return (1.0f - ampVel_) + ampVel_ * v * v;
}

inline void NoctoSynth::handleMidi(const mpc::MidiEvent& e)
{
    if (e.isNoteOn())
    {
        // With a pattern on, the keys go to the pattern (pattern.h): an Arp or Seq plays them, a Gate
        // sounds them and remembers them for Pat Hold.
        if (benchMode_ != 0) return;
        if (patMode_ > kPmOff) patKeyOn(e.note(), e.velocity());
        else noteOn(e.note(), e.velocity());
    }
    else if (e.isNoteOff())
    {
        if (benchMode_ != 0) return;
        if (patMode_ > kPmOff) patKeyOff(e.note());
        else noteOff(e.note());
    }
    else if (e.isAllNotesOff())
    {
        allNotesOff();
    }
    else if (e.isController())
    {
        const int cc = e.controller();
        const float val = (float)e.controllerValue() / 127.0f;
        if (cc == 64)
        {
            const bool down = e.controllerValue() >= 64;
            if (sustain_ && !down)
                for (Voice& v : voices_)
                    if (v.active && v.sustained) { v.sustained = false; voiceOff(v); }
            const bool was = sustain_;
            sustain_ = down;
            if (was && !down) patPedalUp();              // an Arp or Seq lets go of the keys the pedal held
        }
        else if (cc == 1) mwRaw_ = val;
        else if (cc == 74) cc74Raw_ = val;
    }
    else if (e.isPitchBend())
    {
        bendRaw_ = (float)e.pitchBend() / 8192.0f;
    }
    else if (e.isAftertouch())
    {
        atRaw_ = (float)e.data[1] / 127.0f;
    }
    else if (e.status() == 0xA0)                     // polyphonic key pressure
    {
        const float p = (float)e.data[2] / 127.0f;
        for (Voice& v : voices_) if (v.active && v.midiNote == e.data[1]) v.polyAT = p;
    }
}

inline void NoctoSynth::noteOn(int note, int velocity)
{
    const float vg = velocityGain(velocity);
    const float v01 = (float)velocity / 127.0f;
    if (voiceMode_ == kPoly)
    {
        int vi = -1;
        for (int i = 0; i < kMaxVoices; ++i)                 // same key again: reuse its voice
            if (voices_[i].active && !voices_[i].bench && voices_[i].midiNote == note) { vi = i; break; }
        if (vi < 0) vi = allocateVoice();
        startVoice(vi, (float)note, note, vg, v01, true, false);
        return;
    }
    // Mono / Legato: one voice, last-note priority.
    const bool wasHeld = stackSize_ > 0;
    pushNote(note);
    Voice& v = voices_[0];
    if (!v.active || v.bench) { startVoice(0, (float)note, note, vg, v01, voiceMode_ == kMono, false); return; }
    const bool legato = voiceMode_ == kLegato && wasHeld;
    v.midiNote = note;
    v.targetNote = (float)note;
    v.held = true;
    v.sustained = false;
    if (!legato) { v.velGain = vg; v.vel01 = v01; v.order = ++noteCounter_; voiceOn(v); }
    else noteStartMods(v, false);                        // a legato slide: only Glide is read again
    const bool glide = glideNowMs() > 0.5f && (voiceMode_ == kMono || legato);
    if (!glide) v.curNote = (float)note;
    lastNote_ = (float)note;
}

inline void NoctoSynth::noteOff(int note)
{
    if (voiceMode_ == kPoly)
    {
        for (Voice& v : voices_)
            if (v.active && !v.bench && v.held && v.midiNote == note) releaseVoice(v);
        return;
    }
    removeNote(note);
    Voice& v = voices_[0];
    if (!v.active || v.bench || v.midiNote != note) return;
    if (stackSize_ > 0)
    {
        const int top = stack_[stackSize_ - 1];         // fall back to the previous held key, no retrigger
        v.midiNote = top;
        v.targetNote = (float)top;
        noteStartMods(v, false);
        if (glideMs_ <= 0.5f) v.curNote = (float)top;
        lastNote_ = (float)top;
    }
    else releaseVoice(v);
}

// A new note starts on this voice (not a legato slide): envelopes, per-note modulation.
inline void NoctoSynth::voiceOn(Voice& v)
{
    const float levelBefore = v.env.level();
    v.env.noteOn();
    v.env2.noteOn();
    v.tOn = 0.0;
    v.tRel = -1.0;
    lfoRestart(v);
    v.vibPh = 0.0f;
    v.rnd = voiceRand(v);
    v.polyAT = 0.0f;
    v.blurInit = true;
    v.drop = 0.0f;
    v.patVoice = patStarting_;                           // a pattern's note: its Step source is its own step's level
    if (patStarting_) v.stepLvl = patStepLvl_;
    noteStartMods(v, true);                              // Attack / Decay / Release / Bloom / Glide / Pitch Env / Strum scalers
    startCopies(v, levelBefore);                         // Strum
    // A free orbit starts every note at a random point; Ascend's layers start as an octave stack.
    v.orb.ph = 0.5f + 0.5f * voiceRand(v);
    v.orb.slow = 0.5f + 0.5f * voiceRand(v);
    for (int k = 0; k < 2; ++k) { v.orb.prev[k] = voiceRand(v); v.orb.held[k] = voiceRand(v); }
    v.orb.rng = v.rng ^ 0x5bd1e995u;
    v.ascPh = 0.5f / (float)ascendWidth_;
}
inline void NoctoSynth::voiceOff(Voice& v)
{
    for (int u = 0; u < kMaxUnison; ++u) v.envU[u].noteOff();   // Strum: copies that have not started never will
    v.env.noteOff();
    v.env2.noteOff();
    if (v.tRel < 0.0) v.tRel = 0.0;
}
inline float NoctoSynth::voiceRand(Voice& v)
{
    v.rng = v.rng * 1664525u + 1013904223u;
    return (float)(int32_t)v.rng * 4.656612873e-10f;
}

inline void NoctoSynth::releaseVoice(Voice& v)
{
    v.held = false;
    if (sustain_) v.sustained = true;
    else voiceOff(v);
}

inline void NoctoSynth::allNotesOff()
{
    stackSize_ = 0;
    patClearKeys();                                      // the pattern forgets its keys and its notes
    for (Voice& v : voices_)
        if (v.active && !v.bench) { v.held = false; v.sustained = false; voiceOff(v); }
}

inline int NoctoSynth::allocateVoice() const
{
    for (int i = 0; i < polyphony_; ++i) if (!voices_[i].active) return i;
    int best = -1;
    for (int i = 0; i < polyphony_; ++i)                 // steal the oldest released voice...
    {
        const Voice& v = voices_[i];
        if (v.held || v.sustained) continue;
        if (best < 0 || v.order < voices_[best].order) best = i;
    }
    if (best >= 0) return best;
    best = 0;
    for (int i = 1; i < polyphony_; ++i)                 // ...or else the oldest held one
        if (voices_[i].order < voices_[best].order) best = i;
    return best;
}

// A stolen voice keeps its phasors running: its pitch and spectrum change smoothly, so no click.
inline void NoctoSynth::startVoice(int vi, float note, int midiNote, float velGain, float vel01, bool allowGlide, bool bench)
{
    Voice& v = voices_[vi];
    const bool wasActive = v.active;
    if (!wasActive)
    {
        v.count = 0; v.copies = 0; v.env.reset(); v.env2.reset(); v.lastF0 = -1.0f;
        v.phaseR = bench ? 0.0f : 0.5f + 0.5f * globalRand();
        v.normCur = 1.0f; v.gainPrev = 0.0f; v.panKey[0] = -9.0f;
        v.subRe = 1.0f; v.subIm = 0.0f; v.subPrev = 0.0f;   // the Sub sine starts at its zero crossing
        v.nkey[0] = -9.0f; v.noisePrev = false;
        v.strum = false; v.cgSnap = true; v.cloudWas = false; v.rampLeft = 0; v.normTarget = 1.0f; v.normLeft = 0;
        v.lrKey[0] = v.lrKey[1] = -9.0f;
        for (int u = 0; u < kMaxUnison; ++u) { v.cgPrev[u] = 1.0f; v.envU[u].reset(); v.pitchNow[u] = -99.0f; }
    }
    v.active = true;
    v.held = true;
    v.sustained = false;
    v.bench = bench;
    v.midiNote = midiNote;
    v.targetNote = note;
    // Glide starts from the last note; a pattern step with Pat Smooth from the step before.
    const float from = patStarting_ && patGlideFrom_ >= 0.0f ? patGlideFrom_ : lastNote_;
    if (allowGlide && glideNowMs() > 0.5f && from >= 0.0f) { if (!wasActive || (patStarting_ && patGlideFrom_ >= 0.0f)) v.curNote = from; }
    else v.curNote = note;
    v.velGain = velGain;
    v.vel01 = vel01;
    v.order = ++noteCounter_;
    voiceOn(v);
    v.needTargets = true;
    if (!bench) lastNote_ = note;
}

inline void NoctoSynth::freeVoice(Voice& v)
{
    v.active = v.held = v.sustained = v.bench = false;
    v.midiNote = -1;
    v.count = 0;
    v.copies = 0;
    v.lastF0 = -1.0f;
    v.env.reset();
    v.env2.reset();
    v.strum = false;
    for (int u = 0; u < kMaxUnison; ++u) v.envU[u].reset();
}

inline void NoctoSynth::pushNote(int note)
{
    removeNote(note);
    if (stackSize_ == kStackSize) { for (int i = 1; i < kStackSize; ++i) stack_[i - 1] = stack_[i]; --stackSize_; }
    stack_[stackSize_++] = note;
}
inline void NoctoSynth::removeNote(int note)
{
    int j = 0;
    for (int i = 0; i < stackSize_; ++i) if (stack_[i] != note) stack_[j++] = stack_[i];
    stackSize_ = j;
}

// CPU Test: 16 held voices that ignore Polyphony / Voice Mode / transposition.
//   Low x16:   16 pitches between 20 and 39 Hz, so every partial of every Quality is below Nyquist
//              (the worst case: 16 voices x all partials).
//   Chord x16: a spread C major chord C2..C6, a realistic load (high partials culled).
// With Pattern on Arp or Seq, the 16 test notes become the pattern's held keys instead (Low x16: the
// keys C0..D#1, Chord x16: the chord), so the cost of a running pattern can be read on the device with
// nothing plugged in. They play through the sound as it is (Voice Mode, Polyphony, transposition).
inline void NoctoSynth::updateBench()
{
    static const int chord[16] = {36, 43, 48, 52, 55, 59, 60, 62, 64, 67, 69, 71, 72, 76, 79, 84};
    const int want = mpc::clamp(getInt(kCpuTest), 0, 2);
    const bool wantPat = want != 0 && patKeysMode();
    if (want == benchMode_ && wantPat == benchPat_) return;
    if (benchPat_) { patReleaseNotes(); patClearKeys(); }
    for (Voice& v : voices_) if (v.active && v.bench) { v.held = false; voiceOff(v); }
    benchPat_ = wantPat;
    if (wantPat)
    {
        allNotesOff();
        for (int i = 0; i < kPatMaxKeys; ++i) patKeyOn(want == 1 ? 12 + i : chord[i], 40);
    }
    else if (want != 0)
    {
        allNotesOff();
        for (int i = 0; i < kMaxVoices; ++i)
        {
            freeVoice(voices_[i]);
            float note;
            if (want == 1)
            {
                const float hz = 20.0f * std::pow(39.0f / 20.0f, (float)i / 15.0f);
                note = 69.0f + 12.0f * std::log2(hz / 440.0f);
            }
            else note = (float)chord[i];
            startVoice(i, note, -1, kBenchGain, 1.0f, false, true);
        }
    }
    benchMode_ = want;
}

} // namespace ncs

#endif // NOCTO_SYNTH_NOTES_H
