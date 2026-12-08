// lifecycle.h - NoctoSynth's constructor, prepare(), reset and fade-out, process(), state, and the
// settings read once per block. Part of the NoctoSynth class (see synth/plugin.h).
//
// SPDX-License-Identifier: MIT

#ifndef NOCTO_SYNTH_LIFECYCLE_H
#define NOCTO_SYNTH_LIFECYCLE_H

#include "synth/plugin.h"

namespace ncs {

inline NoctoSynth::NoctoSynth() : mpc::Plugin(makeInfo())
{
    declareParams();
    declareFormats();
    for (int k = 0; k < kNumCombos; ++k)
        for (int i = 0; i < 3; ++i) comboOff_[k][i].store(0.0f, std::memory_order_relaxed);
    initHelpers();
    banks_.reset(new PartialBank[kMaxVoices * kMaxUnison]);
    aux_.reset(new PartialAux[kMaxVoices]);
    jobOut_.reset(new float[(size_t)kMaxJobs * kMaxSub * 2]);
    std::memset(jobOut_.get(), 0, sizeof(float) * (size_t)kMaxJobs * kMaxSub * 2);
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        PartialAux& a = aux_[vi];
        for (int g = 0; g < kGroups; ++g)
        {
            a.bAmp[g] = a.bRat[g] = a.shim[g] = a.d1[g] = a.d2[g] = vzero();
            a.gph[g] = a.gsc[g] = a.lr[g] = vzero();
            a.glen[g] = splat(1.0f);
            a.rEff[g] = harmonicRatio(g);
            for (int k = 0; k < 4; ++k) a.rng[g][k] = 0x9E3779B9u * (uint32_t)(vi * kMaxPartials + g * 4 + k + 1) + 777u;
        }
        voices_[vi].rng = 0x2545F491u * (uint32_t)(vi + 1);
    }
    for (int i = 0; i < 64; ++i)                      // start phases of unison copies 2..4
    {
        const float ph = 2.0f * kPi * std::fmod(0.6180339887f * (float)(i * 7 + 3), 1.0f);
        phaseRe_[i] = std::cos(ph);
        phaseIm_[i] = std::sin(ph);
    }
    for (int i = 0; i < kNumDisplay; ++i) lastNotified_[i] = -1.0f;
    for (int i = 0; i < kNumDisplay2; ++i) lastNotified2_[i] = -1.0f;
    declarePrograms();
    for (int i = 0; i < kMacros; ++i) params_[(size_t)(kMacro1 + i)].name.reserve(31);   // renamed in place (browse.h)
    for (int i = 0; i < 4; ++i) wave_[i] = &waves_.get(0);
    resetHalo();
    designNoiseBank();                                // again in prepare() for the real sample rate
    for (int ch = 0; ch < 2; ++ch)
        for (int g = 0; g < kBandGroups; ++g)
            nz1a_[ch][g] = nz2a_[ch][g] = nz1b_[ch][g] = nz2b_[ch][g] = noiseG_[ch][g] = vzero();
    for (int vi = 0; vi < kMaxVoices; ++vi)
    {
        std::memset(ctrl_[vi].noiseP, 0, sizeof(ctrl_[vi].noiseP));
        for (int g = 0; g < kBandGroups; ++g) voices_[vi].nw[g] = vzero();
    }
    initTuring();
    prepareFx();
    // A new instance starts as program 0 (INI Basic), the program the MPC's PRESET field names: the
    // framework does not load it by itself, so without this the sound would be the bare defaults.
    // A project load then replaces it with the saved sound.
    setProgram(0);
    helpersAdoptAll();                                // the combined knobs, the MOD editor and the step bars match it
    // No threads yet: a plugin scan only constructs and destroys the plugin. They start in prepare().
}

inline NoctoSynth::~NoctoSynth()
{
    notifierQuit_.store(true, std::memory_order_release);
    if (notifierStarted_) notifier_.join();
    if (threadsStarted_) ncs::SharedPool::release();  // the last instance stops the worker threads
}

// Not realtime. EVERYTHING that depends on the sample rate is computed here (and in the functions it
// calls) from the rate the host announces: nothing in this plugin assumes 44.1 kHz. The MPC runs at
// 44.1 kHz standalone; other rates are covered by the simulator tests.
// The first call also starts the threads: the shared worker pool and this instance's helper thread.
inline void NoctoSynth::prepare(double sampleRate, int maxBlockSize)
{
    (void)maxBlockSize;                              // everything is rendered in sub-blocks of <= 256
    fs_ = (float)(sampleRate > 8000.0 ? sampleRate : 44100.0);
    twoPiOverFs_ = 2.0f * kPi / fs_;
    frameSec_ = (float)kCtrl / fs_;
    smoothCoef_ = 1.0f - std::exp(-(float)kCtrl / (0.02f * fs_));
    gainCoef_ = 1.0f - std::exp(-1.0f / (0.01f * fs_));
    fadeStep_ = 1.0f / (kFadeSec * fs_);
    {   // Shimmer (1 pole at 6 Hz) and Drift (2 poles at 0.8 Hz) on uniform noise, normalised to unit deviation
        const float sigma = std::sqrt(kNoiseVar);
        shimK_ = 1.0f - std::exp(-2.0f * kPi * 6.0f * frameSec_);
        shimNorm_ = 1.0f / (sigma * std::sqrt(shimK_ / (2.0f - shimK_)));
        driftK_ = 1.0f - std::exp(-2.0f * kPi * 0.8f * frameSec_);
        const double c = driftK_, p = (1.0 - c) * (1.0 - c);
        driftNorm_ = (float)(1.0 / ((double)sigma * std::sqrt(c * c * c * c * (1.0 + p) / ((1.0 - p) * (1.0 - p) * (1.0 - p)))));
    }
    for (Voice& v : voices_)
    {
        v.env.setSampleRate(fs_);
        v.env2.setSampleRate(fs_);
        for (mpc::dsp::ADSR& e : v.envU) e.setSampleRate(fs_);
    }
    lastEnv_[0] = lastEnv2_[0] = -1.0f;              // force the envelope times to be re-applied
    initSpectrumBands();                             // before the helper thread starts (it reads them)
    if (!threadsStarted_)
    {
        threadsStarted_ = true;
        pool_ = ncs::SharedPool::acquire();          // one pool for every NoctoSynth in the project
        notifierStarted_ = notifier_.start(&NoctoSynth::notifierMain, this);
    }
    designNoiseBank();
    prepareFx();
    reset();
}

// A program change, BROWSE load or project / preset load used to free every voice and clear the
// FX at once, which clicked when notes or tails were sounding. Now, when the framework calls reset()
// on the audio thread (after a load) and something is audible, the audio thread first fades the
// output out over kFadeSec with the old settings frozen (process() skips readBlockParams), then
// does the hard reset. Notes that arrive meanwhile are kept and played right after. Called on any
// other thread (prepare, resume: no audio running) or with nothing audible, it resets at once.
inline void NoctoSynth::reset()
{
    if (fade_ == kFadeSilent || !tAudioThread || !soundingNow()) { hardReset(); return; }
    pendingReset_ = true;
    displayHold_ = (int)(0.5f * fs_);                // keep the restored display values during the fade too
    if (fade_ == kFadeNone) startFade();
}

inline void NoctoSynth::hardReset()
{
    fade_ = kFadeNone;
    pendingReset_ = false;
    fadeGain_ = 1.0f;
    fadeDone_.store(true, std::memory_order_release);
    fxSnap_ = true;                                   // the next FX block switches stages at once (silent input)
    for (float& x : fxX_) x = 0.0f;
    for (int i = 0; i < kMaxVoices; ++i) freeVoice(voices_[i]);
    stackSize_ = 0;
    sustain_ = false;
    bendRaw_ = 0.0f;
    lastNote_ = -1.0f;
    benchMode_ = 0;
    patReset();
    for (int& w : waveIndex_) w = -1;                  // re-read the waves on the next block
    resetHalo();
    gOrb_ = OrbitState();
    rootValid_ = false;
    readSmoothTargets();
    for (int i = 0; i < kNumSmoothed; ++i) smooth_[i] = smoothT_[i];
    gain_ = dbToGain(get(kVolume));
    meterLevel_ = 0.0f;
    displayHold_ = (int)(0.5f * fs_);                // after a load, keep the restored display values briefly
    for (int ch = 0; ch < 2; ++ch)
        for (int g = 0; g < kBandGroups; ++g)
        {
            nz1a_[ch][g] = nz2a_[ch][g] = nz1b_[ch][g] = nz2b_[ch][g] = vzero();
            noiseG_[ch][g] = vzero();
        }
    noiseOn_ = false;
    noiseVoices_ = 0;
    initTuring();                                     // a loaded sound starts from the same Turing loops
    drive_.reset(); lofi_.reset(); ens_.reset(); delay_.reset(); reverb_.reset();
    lowCut_.reset(); highCut_.reset(); width_.reset();
    for (bool& b : fxOn_) b = false;
    for (float& m : lastSrc_) m = 0.0f;
    lastSrc_[kMsVel] = 1.0f;
    blockPeak_ = 0.0f;
}

inline void NoctoSynth::startFade()
{
    fade_ = kFadeOut;
    fadeGain_ = 1.0f;
    fadeStep_ = 1.0f / (kFadeSec * fs_);
}

inline void NoctoSynth::enterSilent()
{
    fade_ = kFadeSilent;
    silentSamples_ = 0;
    blockPeak_ = 0.0f;
    fadeDone_.store(true, std::memory_order_release);
}

// Anything audible: a voice, or the last block's output (FX tails).
inline bool NoctoSynth::soundingNow() const
{
    for (const Voice& v : voices_) if (v.active) return true;
    return blockPeak_ > 1e-5f;
}

inline void NoctoSynth::queueMidi(const mpc::MidiEvent& e)
{
    if (numQueued_ >= kMaxQueued) return;
    queued_[numQueued_] = e;
    queued_[numQueued_].sampleOffset = 0;
    ++numQueued_;
}

inline void NoctoSynth::process(mpc::ProcessContext& ctx)
{
    const uint64_t t0 = ncs::nowNs();
    tAudioThread = true;
    lastProcessNs_.store(t0, std::memory_order_release);
    if (!priorityCaptured_ && pool_) { pool_->captureCallerPriority(); priorityCaptured_ = true; }

    const int n = ctx.numFrames;
    float* outL = ctx.outputs[0];
    float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;

    // BROWSE (helper thread) asks for a fade before it changes the parameters (applyProgram).
    if (fadeReq_.exchange(false, std::memory_order_acq_rel) && fade_ == kFadeNone)
    {
        if (soundingNow()) startFade();
        else enterSilent();
    }
    if (fade_ == kFadeSilent)                         // faded out, waiting for the new program
    {
        silentSamples_ += n;
        if (silentSamples_ < (int)(kSilentTimeoutSec * fs_))
        {
            for (int i = 0; i < ctx.numMidiEvents; ++i) queueMidi(ctx.midi[i]);
            updateDisplays(n, ncs::nowNs() - t0);
            return;                                   // the framework cleared the outputs
        }
        hardReset();                                  // the switch never came: carry on
    }

    const mpc::Transport& tr = ctx.transport;
    bpm_ = (tr.tempoValid && tr.bpm > 20.0 && tr.bpm < 999.0) ? (float)tr.bpm : 120.0f;
    ppqValid_ = tr.playing && tr.ppqValid;
    ppq0_ = tr.ppqPos;
    blockPos_ = 0;

    const bool frozen = fade_ == kFadeOut;            // fading out: keep last block's settings
    if (!frozen)
    {
        readBlockParams();
        updateBench();
        for (int i = 0; i < numQueued_; ++i) handleMidi(queued_[i]);   // notes held back by a fade
        numQueued_ = 0;
    }
    blockPeak_ = 0.0f;

    // Rendering is cut at every MIDI event and at every pattern event (a step, the end of a pattern
    // note, a ratchet repeat), so each lands on its own sample whatever the block size is.
    if (!frozen) patBlockBegin();
    int frame = 0, mi = 0;
    while (frame < n)
    {
        while (mi < ctx.numMidiEvents && ctx.midi[mi].sampleOffset <= frame)
        {
            if (frozen) queueMidi(ctx.midi[mi++]);
            else handleMidi(ctx.midi[mi++]);
        }
        int end = mi < ctx.numMidiEvents ? mpc::clamp(ctx.midi[mi].sampleOffset, frame + 1, n) : n;
        if (!frozen)
        {
            patKeysSettled(frame);                    // the keys of this sample are all in: one chord
            const int next = patTick(frame);          // plays what is due now; samples until the next event
            if (next < end - frame) end = frame + next;
        }
        while (frame < end)
        {
            const int len = end - frame < kMaxSub ? end - frame : kMaxSub;
            renderSub(outL + frame, outR ? outR + frame : nullptr, len);
            frame += len;
            blockPos_ += len;
            if (!frozen) patAdvance(len);
        }
    }
    if (!frozen) patBlockEnd(n);

    if (frozen)
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = fadeGain_;
            fadeGain_ = fadeGain_ > fadeStep_ ? fadeGain_ - fadeStep_ : 0.0f;
            outL[i] *= g;
            if (outR) outR[i] *= g;
        }
        if (fadeGain_ <= 0.0f)
        {
            if (pendingReset_) hardReset();           // the load / program change is already in
            else enterSilent();                       // BROWSE: the helper thread switches now
        }
    }
    updateDisplays(n, ncs::nowNs() - t0);
}

// BROWSE: Category and Patch are saved with the project. Writing them is noticed here; the helper
// thread (browseTick) loads the chosen patch once the user has settled. A project load writes every
// parameter in index order, so it also writes CPU Test / Anim Rate right after the browse
// parameters: that, or loadExtraState(), marks the write as a load, and nothing is applied.
// Called from any thread: atomics only.
inline void NoctoSynth::parameterChanged(int index, float plainValue)
{
    (void)plainValue;
    if (index == kCategory || index == kPatch) browseTouchNs_.store(ncs::nowNs(), std::memory_order_release);
    else if (index == kCpuTest || index == kAnimRate) setupTouchNs_.store(ncs::nowNs(), std::memory_order_release);
    else if ((index >= kFirstDisplay && index < kFirstHelper) || index >= kFirstDisplay2)
    {
        if (!tOwnDisplayWrite) hostDisplayNs_.store(ncs::nowNs(), std::memory_order_release);   // a load wrote the display values
        return;                                       // read-outs: nothing for the helper settings (and many per block)
    }
    // A Sync switch changes how its rate reads (Hz, or a note length): the rate is flagged, and the
    // helper thread asks the MPC to read its text again (helperNotifyTick).
    const int rate = index == kLfo1Sync ? kLfo1Rate : index == kLfo2Sync ? kLfo2Rate
                   : index == kOrbitSync ? kOrbitRate : index == kAscendSync ? kAscendRate : -1;
    if (rate >= 0)
    {
        hostDirty_[rate].store(1, std::memory_order_release);
        textDirty_.store(true, std::memory_order_release);
    }
    helperChanged(index);                             // combined knobs, the MOD editor, the step bars (helpers.h)
}

// A small extra block in the project state, so a project load always calls loadExtraState():
// "NCS1" + the program the browse parameters were pointing at + the current program (the program
// the saved sound started from, so the MPC's PRESET field names it after a load).
inline void NoctoSynth::saveExtraState(std::vector<uint8_t>& out)
{
    const int prog = browseKnownProg_.load(std::memory_order_relaxed);
    const int cur = currentProgram_;
    const uint8_t b[12] = {'N', 'C', 'S', '1',
                           (uint8_t)(prog & 0xff), (uint8_t)((prog >> 8) & 0xff), (uint8_t)((prog >> 16) & 0xff), (uint8_t)((prog >> 24) & 0xff),
                           (uint8_t)(cur & 0xff), (uint8_t)((cur >> 8) & 0xff), (uint8_t)((cur >> 16) & 0xff), (uint8_t)((cur >> 24) & 0xff)};
    out.insert(out.end(), b, b + 12);
}

inline void NoctoSynth::loadExtraState(const uint8_t* data, size_t size)
{
    // the parameters already hold the saved sound
    loadNs_.store(ncs::nowNs(), std::memory_order_release);
    if (size >= 12 && std::memcmp(data, "NCS1", 4) == 0)
    {
        const int cur = (int)((uint32_t)data[8] | ((uint32_t)data[9] << 8) | ((uint32_t)data[10] << 16) | ((uint32_t)data[11] << 24));
        if (cur >= 0 && cur < numPrograms()) currentProgram_ = cur;
    }
}

inline float NoctoSynth::dbToGain(float dB) { return std::pow(10.0f, dB / 20.0f); }
inline int NoctoSynth::divIndex(float norm) { return mpc::clamp((int)std::lround(norm * (float)(kNumLfoDivs - 1)), 0, kNumLfoDivs - 1); }

// =========================================================================================
// Block setup
// =========================================================================================
inline void NoctoSynth::readSmoothTargets()
{
    smoothT_[smMorph] = clampf(get(kMorph) * 0.01f, 0.0f, 1.0f);
    smoothT_[smScan] = clampf(get(kScan) * 0.01f, 0.0f, 1.0f);
    smoothT_[smBalance] = get(kBalance) * 0.01f;
    smoothT_[smSub] = clampf(get(kSub) * 0.01f, 0.0f, 1.0f);
    smoothT_[smBright] = get(kBrightness) * 0.01f;
    smoothT_[smOddEven] = get(kOddEven) * 0.01f;
    smoothT_[smStretch] = get(kStretch) * 0.01f;
    smoothT_[smShift] = get(kShift);
    smoothT_[smFormant] = get(kFormant);
    smoothT_[smCutoff] = std::log2(clampf(get(kCutoff), 20.0f, 20000.0f));
    smoothT_[smReso] = get(kResonance) * 0.01f;
    smoothT_[smSpread] = get(kSpread) * 0.01f;
    smoothT_[smUniSpread] = get(kUnisonSpread) * 0.01f;
    smoothT_[smDetune] = get(kDetune);
    smoothT_[smSweep] = get(kSweepDepth) * 0.01f;
    smoothT_[smKeyTrack] = get(kKeyTrack) * 0.01f;
    smoothT_[smMW] = mwRaw_;
    smoothT_[smAT] = atRaw_;
    smoothT_[smCC74] = cc74Raw_;
    smoothT_[smNoise] = clampf(get(kNoise) * 0.01f, 0.0f, 1.0f);
    smoothT_[smNoiseTone] = get(kNoiseTone) * 0.01f;
    smoothT_[smNoiseFocus] = clampf(get(kNoiseFocus) * 0.01f, 0.0f, 1.0f);
    smoothT_[smSwirl] = clampf(get(kSwirl) * 0.01f, 0.0f, 1.0f);
    for (int i = 0; i < kMacros; ++i) smoothT_[smMacro1 + i] = clampf(get(kMacro1 + i) * 0.01f, 0.0f, 1.0f);
    smoothT_[smMorphY] = clampf(get(kMorphY) * 0.01f, 0.0f, 1.0f);
    smoothT_[smOrbitSize] = clampf(get(kOrbitSize) * 0.01f, 0.0f, 1.0f);
    smoothT_[smCloud] = clampf(get(kCloud) * 0.01f, 0.0f, 1.0f);
    smoothT_[smScatter] = clampf(get(kScatter) * 0.01f, 0.0f, 1.0f);
    smoothT_[smCloudTilt] = get(kCloudTilt) * 0.01f;
    smoothT_[smLock] = clampf(get(kChordLock) * 0.01f, 0.0f, 1.0f);
    smoothT_[smHaloMix] = clampf(get(kHaloMix) * 0.01f, 0.0f, 1.0f);
    smoothT_[smHaloTone] = get(kHaloTone) * 0.01f;
    smoothT_[smHaloWidth] = clampf(get(kHaloWidth) * 0.01f, 0.0f, 1.0f);
}

inline void NoctoSynth::readBlockParams()
{
    static const int kWaveParam[4] = {kWaveA, kWaveB, kWaveC, kWaveD};
    bool newWave = false;
    for (int i = 0; i < 4; ++i)
    {
        const int w = mpc::clamp(getInt(kWaveParam[i]), 0, kNumWaves - 1);
        if (w == waveIndex_[i]) continue;
        waveIndex_[i] = w;
        wave_[i] = &waves_.get(w);
        newWave = true;
    }
    if (newWave)
    {
        waveChanged_ = true;
        auto same = [this](int a, int b) { return std::memcmp(wave_[a]->ratio, wave_[b]->ratio, sizeof(wave_[a]->ratio)) == 0; };
        ratiosSameAB_ = same(0, 1);
        ratiosSameAll_ = ratiosSameAB_ && same(0, 2) && same(0, 3);
    }
    // The signature layers
    orbitShape_ = mpc::clamp(getInt(kOrbitShape), 0, (int)kOrbWander);
    orbitSync_ = getBool(kOrbitSync);
    orbitRate_ = get(kOrbitRate);
    orbitBeats_ = kOrbitDivs[mpc::clamp((int)std::lround(getNormalised(kOrbitRate) * (float)(kNumOrbitDivs - 1)), 0, kNumOrbitDivs - 1)].beats;
    stackType_ = mpc::clamp(getInt(kStack), 0, kNumStacks - 1);
    strumMs_ = get(kStrum);
    grainSec_ = clampf(get(kGrainSize), 10.0f, 1000.0f) * 0.001f;
    ascend_ = mpc::clamp(getInt(kAscend), 0, (int)kAscDown);
    ascendWidth_ = mpc::clamp(getInt(kAscendWidth), 2, kMaxUnison);
    ascendSync_ = getBool(kAscendSync);
    {   // Ascend Rate is stored in octaves per minute; below 1 it is Hold
        const float opm = get(kAscendRate);
        ascendRate_ = opm < 1.0f ? 0.0f : opm / 60.0f;
        const float t = opm < 1.0f ? 0.0f : std::log(opm) / std::log(240.0f);
        ascendBeats_ = kAscendDivs[mpc::clamp((int)std::lround(t * (float)(kNumAscendDivs - 1)), 0, kNumAscendDivs - 1)].beats;
    }
    chord_ = mpc::clamp(getInt(kChord), 0, kNumChords - 1);
    chordRootMode_ = mpc::clamp(getInt(kChordRoot), 0, (int)kRootC + 11);
    haloFeed_ = mpc::clamp(getInt(kHaloFeed), 0, (int)kFeedBoth);
    haloDecay_ = clampf(get(kHaloDecay), 0.2f, 20.0f);
    subRatio_ = getInt(kSubOct) == 0 ? 0.5f : 0.25f;
    noiseEnv_ = mpc::clamp(getInt(kNoiseEnv), 0, (int)kNeLfo2);
    swirlRate_ = get(kSwirlRate);
    mutate_ = clampf(get(kMutate) * 0.01f, 0.0f, 1.0f);

    transpose_ = 12.0f * (float)getInt(kOctave) + (float)getInt(kSemitone) + get(kFine) * 0.01f;
    glideMs_ = get(kGlide);                           // each note works out its own glide (noteStartMods)
    quality_ = 64 << mpc::clamp(getInt(kQuality), 0, 3);
    unison_ = mpc::clamp(getInt(kUnison), 1, kMaxUnison);
    copies_ = ascend_ != kAscOff ? ascendWidth_ : unison_;   // while Ascend is on, the copies are its layers
    polyphony_ = mpc::clamp(getInt(kPolyphony), 1, kMaxVoices);
    ampVel_ = get(kAmpVel) * 0.01f;
    env2Vel_ = get(kEnv2Vel) * 0.01f;
    bendRange_ = (float)getInt(kBendRange);
    gainTarget_ = dbToGain(get(kVolume));

    // SHAPE page (the continuous ones are smoothed per control frame in renderSub)
    readSmoothTargets();
    follow_ = clampf(get(kFormantFollow) * 0.01f, 0.0f, 1.0f);
    blur_ = clampf(get(kBlur) * 0.01f, 0.0f, 1.0f);
    decayTilt_ = get(kDecayTilt) * 0.01f;
    filterMode_ = mpc::clamp(getInt(kFilterMode), 0, 6);
    bloom_ = get(kBloom) * 0.01f;
    releaseTilt_ = get(kReleaseTilt) * 0.01f;
    pitchEnvAmt_ = get(kPitchEnvAmt);
    pitchEnvDecay_ = get(kPitchEnvDecay);
    velBright_ = get(kVelBright) * 0.01f;
    shimmer_ = get(kShimmer) * 0.01f;
    drift_ = get(kDrift) * 0.01f;
    sweepRate_ = get(kSweepRate);
    vibRate_ = get(kVibRate);
    vibDepth_ = get(kVibDepth);
    for (int l = 0; l < 2; ++l)
    {
        const int base = l == 0 ? kLfo1Rate : kLfo2Rate;
        lfoRate_[l] = get(base);
        lfoShape_[l] = mpc::clamp(getInt(base + 1), 0, kNumLfoShapes - 1);
        lfoSync_[l] = getBool(base + 2);
        lfoFade_[l] = get(base + 3);
        lfoBeats_[l] = kLfoDivs[divIndex(getNormalised(base))].beats;
    }
    anyMatrix_ = false;
    for (int s = 0; s < kMatrixSlots; ++s)
    {
        const int p = kM1Src + 4 * s;
        mSrc_[s] = mpc::clamp(getInt(p), 0, kNumModSrc - 1);
        mDst_[s] = mpc::clamp(getInt(p + 1), 0, kNumModDst - 1);
        mAmt_[s] = get(p + 2) * 0.01f;
        mVia_[s] = mpc::clamp(getInt(p + 3), 0, kNumModSrc - 1);
        mOn_[s] = mSrc_[s] != kMsOff && mDst_[s] != kMdOff && mAmt_[s] != 0.0f;
        anyMatrix_ = anyMatrix_ || mOn_[s];
    }
    for (int r = 0; r < 2 * kMacros; ++r)             // the macro routes: Macro n -> Dest A, Dest B
    {
        const int s = kMatrixSlots + r, p = kMc1DstA + 2 * r;
        mSrc_[s] = kMsMacro1 + r / 2;
        mDst_[s] = mpc::clamp(getInt(p), 0, kNumModDst - 1);
        mAmt_[s] = get(p + 1) * 0.01f;
        mVia_[s] = kMsOff;
        mOn_[s] = mDst_[s] != kMdOff && mAmt_[s] != 0.0f;
        anyMatrix_ = anyMatrix_ || mOn_[s];
    }

    // FX settings (read here so a fade-out can freeze them with everything else)
    fxp_.drive = get(kDrive) * 0.01f;
    fxp_.driveMix = clampf(get(kDriveMix) * 0.01f, 0.0f, 1.0f);
    fxp_.driveType = mpc::clamp(getInt(kDriveType), 0, 3);       // Tape / Tube / Hard / Fold
    fxp_.driveTone = get(kDriveTone) * 0.01f;
    fxp_.bits = (float)getInt(kLofiBits);
    {   // Sample Rate: the top of the knob (48 kHz) is off, and so is anything at or above the host's rate
        const float r = get(kLofiRate);
        fxp_.rate = (r >= 47990.0f || r >= fs_) ? fs_ : r;
    }
    fxp_.wow = clampf(get(kLofiWow) * 0.01f, 0.0f, 1.0f);
    fxp_.lnoise = clampf(get(kLofiNoise) * 0.01f, 0.0f, 1.0f);
    fxp_.ensMode = mpc::clamp(getInt(kEnsMode), 0, (int)ncs::Ensemble::kNumModes - 1);
    fxp_.ensRate = clampf(get(kEnsRate), 0.05f, 5.0f);
    fxp_.ensDepth = clampf(get(kEnsDepth) * 0.01f, 0.0f, 1.0f);
    fxp_.ensMix = clampf(get(kEnsMix) * 0.01f, 0.0f, 1.0f);
    fxp_.lowCut = get(kLowCut);                                  // 20 Hz = off
    fxp_.highCut = get(kHighCut);                                // 20 kHz = off
    fxp_.width = clampf(get(kWidth) * 0.01f, 0.0f, 2.0f);
    fxp_.monoBass = get(kMonoBass);                              // below 40 Hz = off
    fxp_.delayMode = mpc::clamp(getInt(kDelayMode), 0, (int)ncs::Delay::kNumModes - 1);
    fxp_.delayBeats = kDelayBeats[mpc::clamp(getInt(kDelayTime), 0, 13)];
    fxp_.delayFb = clampf(get(kDelayFeedback) * 0.01f, 0.0f, 0.95f);
    fxp_.delayTone = clampf(get(kDelayTone) * 0.01f, -1.0f, 1.0f);
    fxp_.delayMix = get(kDelayMix) * 0.01f;
    fxp_.delayMod = clampf(get(kDelayMod) * 0.01f, 0.0f, 1.0f);
    fxp_.delaySpread = clampf(get(kDelaySpread) * 0.01f, 0.0f, 1.0f);
    fxp_.delayDuck = clampf(get(kDelayDuck) * 0.01f, 0.0f, 1.0f);
    fxp_.revSize = clampf(get(kReverbSize) * 0.01f, 0.0f, 1.0f);
    fxp_.revFreeze = get(kReverbDecay) > 30.0f;                  // the top of the knob
    fxp_.revDecay = clampf(get(kReverbDecay), 0.3f, 30.0f);
    fxp_.revDamp = clampf(get(kReverbDamp) * 0.01f, 0.0f, 1.0f);
    fxp_.revMix = get(kReverbMix) * 0.01f;
    fxp_.revPre = clampf(get(kReverbPredelay) * 0.001f, 0.0f, ncs::Reverb::kMaxPredelay);
    fxp_.revMod = clampf(get(kReverbMod) * 0.01f, 0.0f, 1.0f);
    fxp_.revShimmer = clampf(get(kReverbShimmer) * 0.01f, 0.0f, 1.0f);
    fxp_.revLowCut = get(kReverbLowCut);

    const int mode = mpc::clamp(getInt(kVoiceMode), 0, 2);
    if (mode != voiceMode_) { allNotesOff(); voiceMode_ = mode; }
    patReadParams();                                  // the pattern's settings; a change of Pattern type is handled there

    const float env[4] = {get(kAmpA), get(kAmpD), get(kAmpS) * 0.01f, get(kAmpR)};
    if (env[0] != lastEnv_[0] || env[1] != lastEnv_[1] || env[2] != lastEnv_[2] || env[3] != lastEnv_[3])
    {
        for (int i = 0; i < 4; ++i) lastEnv_[i] = env[i];
        for (Voice& v : voices_) setAmpEnv(v);
    }
    const float e2[4] = {get(kEnv2A), get(kEnv2D), get(kEnv2S) * 0.01f, get(kEnv2R)};
    if (e2[0] != lastEnv2_[0] || e2[1] != lastEnv2_[1] || e2[2] != lastEnv2_[2] || e2[3] != lastEnv2_[3])
    {
        for (int i = 0; i < 4; ++i) lastEnv2_[i] = e2[i];
        for (Voice& v : voices_) v.env2.set(e2[0], e2[1], e2[2], e2[3]);
    }
}

} // namespace ncs

#endif // NOCTO_SYNTH_LIFECYCLE_H
