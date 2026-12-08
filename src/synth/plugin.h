// plugin.h - the NoctoSynth plugin class: every method and every member in one place.
//
// SPDX-License-Identifier: MIT
//
// The methods are defined in the other headers of this folder, by subject:
//   params.h     the parameter list (permanent ids and order), value text, the built-in programs
//   lifecycle.h  constructor, prepare(), reset and fade-out, process(), state, per-block settings
//   notes.h      MIDI, voice allocation, Mono / Legato, the CPU Test chord
//   render.h     one sub-block: pitch, spectral settings and pan per voice, the voice mix, Sub
//   motion.h     modulation: the LFOs (Chaos and Turing too), the matrix and macro routes, note-start scalers
//   partials.h   the worker jobs: partial targets (spectral shaping) and the oscillator bank
//   noise.h      the noise layer: each voice's band levels and envelope, the 24-band stereo noise bank
//   layers.h     the signature layers per voice: the Orbit, the copies (Stack, Strum, Ascend), and when
//                each voice's spectrum is refreshed
//   chords.h     the chord and mode tables shared by Chord Lock and the Halo
//   halo.h       the Resonant Halo: 24 tuned resonators after the voices
//   pattern.h    the pattern engine: Arp, Seq and Gate on one 16-step clock, Pat Hold, Pat Mutate
//   fxstage.h    the FX chain after the voices
//   display.h    display read-outs and the helper thread
//   browse.h     Category / Patch browsing
//   helpers.h    the helper settings of the condensed screen: combined knobs, the MOD list editor, the step bars
//   profile.h    the on-device CPU profiler, compiled only into a test build (--define NCS_PROFILE=1)
// NoctoSynth.cpp includes them all; the signal flow is described there.

#ifndef NOCTO_SYNTH_PLUGIN_H
#define NOCTO_SYNTH_PLUGIN_H

#ifndef NCS_PROFILE
#define NCS_PROFILE 0                                    // 1 only in the Phase 15 test build (synth/profile.h)
#endif

#include "synth/defs.h"
#include "engine/worker_pool.h"
#include "engine/fx.h"
#include "engine/fx_ens.h"
#include "engine/fx_delay.h"
#include "engine/fx_reverb.h"
#include "engine/fx_out.h"
#include "synth/chords.h"

#include <atomic>
#include <complex>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace ncs {

class NoctoSynth : public mpc::Plugin
{
public:
    // --- synth/lifecycle.h
    NoctoSynth();
    ~NoctoSynth() override;
    void prepare(double sampleRate, int maxBlockSize) override;
    void reset() override;
    void process(mpc::ProcessContext& ctx) override;
    void parameterChanged(int index, float plainValue) override;
    void saveExtraState(std::vector<uint8_t>& out) override;
    void loadExtraState(const uint8_t* data, size_t size) override;
    // --- synth/params.h
    bool formatValue(int index, float plain, std::string& out) override;

private:
    // --- synth/lifecycle.h
    void hardReset();
    void startFade();
    void enterSilent();
    bool soundingNow() const;
    void queueMidi(const mpc::MidiEvent& e);
    static float dbToGain(float dB);
    static int divIndex(float norm);
    void readSmoothTargets();
    void readBlockParams();
    // --- synth/params.h
    static mpc::PluginInfo makeInfo();
    void declareParams();
    void declarePrograms();
    void declareFormats();
    static void formatHz(float hz, char* b, size_t n);
    static void formatTime(float ms, char* b, size_t n);
    void formatKind(uint8_t kind, int index, float v, char* b, size_t n) const;
    // --- synth/browse.h
    static int programCategory(const char* name);
    bool browseMatch(int prog, int cat) const;
    int browseCount(int cat) const;
    int browseProgramAt(int cat, int k) const;
    int browseResolve(int cat, int pv) const;
    std::string browseName(int pv) const;
    void browseTick();
    void applyProgram(int prog);
    struct MacroNames { char n[4][16]; };               // "M1 Bloom": at most 12 characters shown
    static MacroNames parseMacroNames(const char* list);
    void applyMacroNames(int prog);
    void macroNamesTick();
    void browseFollow(int prog);
#if NCS_PROFILE
    // --- synth/profile.h (only in the Phase 15 test build: build.py --define NCS_PROFILE=1)
    void profileTick();
    void profWrite(const char* text, bool truncate);
    void profSetCpuTest(int v);
    void profSummarise(char* out, size_t size);
#endif
    // --- synth/helpers.h
    static float comboCurve(const ComboPart& p, float u);
    float comboDerive(const ComboDef& c) const;
    float comboKnob(const ComboDef& c) const;
    void comboMeasure(int k, float u);
    void helperSet(int index, float norm);
    void helperSetPlain(int index, float plain);
    int transposeOfParts() const;
    float subBlendOfParts() const;
    void mirrorEditRow(int which);
    void mirrorStepLane();
    void initHelpers();
    void helpersAdoptAll();
    void helperChanged(int index);
    void helperNotifyTick();
    void cutText(float plain, char* buf, size_t n) const;
    // --- synth/notes.h
    float velocityGain(int velocity) const;
    void handleMidi(const mpc::MidiEvent& e);
    void noteOn(int note, int velocity);
    void noteOff(int note);
    void voiceOn(Voice& v);
    void voiceOff(Voice& v);
    static float voiceRand(Voice& v);
    void releaseVoice(Voice& v);
    void allNotesOff();
    int allocateVoice() const;
    void startVoice(int vi, float note, int midiNote, float velGain, float vel01, bool allowGlide, bool bench);
    void freeVoice(Voice& v);
    void pushNote(int note);
    void removeNote(int note);
    void updateBench();
    float glideNowMs() const { return patStarting_ && patGlideMs_ > glideMs_ ? patGlideMs_ : glideMs_; }
    // --- synth/pattern.h
    bool patKeysMode() const;
    bool patLatching() const;
    double patStepStart(long long k) const;
    long long patStepAt(double ppq) const;
    int patStepSample(long long k) const;
    void patReset();
    void patReadParams();
    void patSetMode(int mode);
    void patBlockBegin();
    void patBlockEnd(int n);
    void patTransportStopped();
    void patStartFree(int frame);
    int patTick(int frame);
    void patAdvance(int len);
    int patFindKey(int note) const;
    void patRemoveKey(int i);
    void patKeyOn(int note, int vel);
    void patKeyOff(int note);
    void patPedalUp();
    void patClearKeys();
    void patKeysSettled(int frame);
    int patVariation(long long loop, int idx) const;
    void patBeginStep(long long g, int elapsed);
    void patPlayStep();
    int patBuildNotes(int* notes, uint8_t* vels);
    void patStartNotes(const int* notes, const uint8_t* vels, int n, int len, bool tie);
    void patRepeat();
    void patRevoice(bool replace);
    void patRecord(int note, int len, bool tie);
    void patForget(int note);
    void patNoteOff(int note);
    void patEndTies();
    void patReleaseNotes();
    void patStepSource(int len);
    void patGate(float* l, float* r, int len);
    // --- synth/render.h
    void renderSub(float* outL, float* outR, int len);
    int frameLen(int f) const;
    float globalRand();
    void prepareVoice(int vi);
    // --- synth/layers.h
    static void orbitPoint(int shape, OrbitState& o);
    void orbitAdvance(OrbitState& o, float cycles) const;
    void globalOrbit(int f, int flen);
    void voiceOrbit(Voice& v, int f, float dt);
    void copyFrame(int vi, int f, Spec& s, const float* sm, const float* M, int flen);
    void startCopies(Voice& v, float levelBefore);
    static bool copiesAlive(const Voice& v);
    void setAmpEnv(Voice& v);
    static bool needsLr(const Spec& s);
    void scheduleVoice(int vi, bool force);
    void trackChordRoot();
    // --- synth/halo.h
    void resetHalo();
    void haloRetune();
    void haloCoefs(float decay, float tone, float width);
    void renderHalo(float* l, float* r, int len);
    // --- synth/motion.h
    static float lfoValue(int shape, const LfoState& s);
    static void chaosAdvance(LfoState& s, float cycles);
    static void chaosSeed(LfoState& s, float r1, float r2);
    void initTuring();
    void globalLfos(int f, int flen);
    float voiceLfo(Voice& v, int l, float cycles);
    void lfoRestart(Voice& v);
    void instanceSources(float* src, const float* sm) const;
    void matrix(const float* src, float* dst) const;
    void noteStartMods(Voice& v, bool newNote);
    static float catchUp(float k, int n);
    static void vowelFormants(Spec& s);
    // --- synth/fxstage.h
    void prepareFx();
    void fxStage(float* l, float* r, int len);
    template <typename F> void runStage(int i, bool want, float* l, float* r, int len, F&& proc);
    // --- synth/noise.h
    void designNoiseBank();
    bool noiseFrame(int vi, int f, const Spec& s, const float* M, float keyOct, float dt, float tEnd);
    void noiseWeights(Voice& v, const Spec& s, float tone, float focus, float centre);
    void renderNoise(int len, bool anyNoise);
    void addNoise(float* l, float* r, int len, float gain0, float gain1) const;
    // --- synth/partials.h
    static void jobEntry(void* self, int job);
    void runJob(int job);
    static v4f harmonicRatio(int g);
    void updateTargets(int vi, int job, int g0, int g1, int f);
    void updateRotations(int vi, int g0, int g1, int f);
    static int oscFrame(PartialBank& pb, int g0, int g1, int len, float rampInv, bool rampEnd, const PanW& w, const PanW* wEnd,
                        float* outL, float* outR);
    // --- synth/display.h
    void setDisplay(int index, float plain);
    void updateDisplays(int n, uint64_t elapsedNs);
    void initSpectrumBands();
    void updateSpectrum(float dt);
    void updateTrace(float dt);
    static void notifierMain(void* self);
    bool displayHeld() const;
    void notifierLoop();

    // Value text formats (params.h). Units are written into the text because the MPC shows no unit label.
    enum : uint8_t { fmtDefault = 0, fmtDb, fmtPct, fmtSignedPct, fmtSigned, fmtBalance, fmtOddEven, fmtSignedHz,
                     fmtHz, fmtLfoRate, fmtTime, fmtTimeOff, fmtSignedMs, fmtSeconds, fmtSignedSt1, fmtSignedSt, fmtSt,
                     fmtSignedCt, fmtCt, fmtOct, fmtBits, fmtUnison, fmtVoices, fmtInt, fmtLofiRate, fmtCutOffLow,
                     fmtCutOffHigh, fmtMonoBass, fmtRevDecay, fmtOrbitRate, fmtAscendRate, fmtLayers };

    // Default Quality: 256 partials. SynthSike measured on the Live III (CPU Test Low x16 = 16 voices,
    // every partial audible): 64/128/256/512 = 4/9/17/32 % of one core in total, DSP load 2.6/3.6/4.7/7.0 %.
    static constexpr int kDefaultQualityIndex = 2;
    static constexpr int kStackSize = 32;
    static constexpr float kBenchGain = 0.2f;           // 16 voices start in phase: keep the test chord well below 0 dBFS

    // Browse: Patch is 0..1023 (permanent range), spread evenly over the programs of the Category.
    static constexpr int kPatchSteps = 1024;
    static constexpr int kBrowseSettleMs = 120;         // wait this long after the last touch before loading
    // A browse load asks the MPC to re-read every name and value (audioMasterUpdateDisplay) instead of
    // reporting each sound parameter (audioMasterAutomate), which the MPC would record while
    // Automation is in Write mode. Set to true to report them one by one again.
    static constexpr bool kReportLoadedParams = false;

    // Waves (engine/waves.h): one read-only bank shared by every instance.
    const WaveBank& waves_ = WaveBank::shared();
    const Wave* wave_[4] = {nullptr, nullptr, nullptr, nullptr};   // Wave A, B (bottom pair), C, D (top pair)
    int waveIndex_[4] = {-1, -1, -1, -1};
    bool waveChanged_ = true, waveDirty_ = false;
    bool ratiosSameAB_ = false, ratiosSameAll_ = false;  // the waves' partials sit at the same frequencies

    // Noise layer (noise.h). Two banks with their own noise: mid and side. Left = mid + side, right =
    // mid - side, so a voice's Spread decides how much of its noise is shared by both sides.
    float noiseAcc_[2][kMaxFrames][kBands] = {};         // [mid | side] summed band powers of all voices, per control frame
    float noiseNorm_[kBands] = {};
    v4f nb0_[kBandGroups], na1_[kBandGroups], na2_[kBandGroups];
    v4f nbOct_[kBandGroups], nbHz_[kBandGroups], nbOn_[kBandGroups];   // band centres (log2 Hz, Hz), 1 = band exists
    v4f nz1a_[2][kBandGroups], nz2a_[2][kBandGroups], nz1b_[2][kBandGroups], nz2b_[2][kBandGroups];
    v4f noiseG_[2][kBandGroups];
    v4u nrng_[2][kBandGroups];
    float noiseBus_[2][kMaxSub] = {};                    // [mid | side] this sub-block's noise (the Halo taps it in Phase 3)
    bool noiseBusOn_[2] = {false, false};
    bool noiseOn_ = false;
    int noiseEnv_ = kNeAmp, noiseVoices_ = 0;
    float rainK_ = 0.94f, dustK_ = 0.75f;                // droplet decay per control frame
    float noiseOctLo_ = 5.64f, noiseOctHi_ = 14.2f;      // where the Focus band may sit (log2 Hz)

    std::unique_ptr<PartialBank[]> banks_;               // [voice x unison copy]
    std::unique_ptr<PartialAux[]> aux_;                  // [voice]
    std::unique_ptr<float[]> jobOut_;                    // [job][L | R][kMaxSub]
    Voice voices_[kMaxVoices];
    VoiceCtrl ctrl_[kMaxVoices];
    Spec lastSpec_[kMaxVoices] = {};                     // each voice's last frame (dirty detection across sub-blocks)
    Job jobs_[kMaxJobs];
    float jobActive_[kMaxJobs] = {};
    float jobNorm_[kMaxJobs][kMaxFrames][2] = {};        // power before / after the loudness-kept stages
    float voiceL_[kMaxSub] = {}, voiceR_[kMaxSub] = {};
    float mixL_[kMaxSub] = {}, mixR_[kMaxSub] = {};      // stereo voice bus, input to fxStage()
    float phaseRe_[64] = {}, phaseIm_[64] = {};

    int subLen_ = 0, nFrames_ = 0, blockPos_ = 0;
    uint32_t ctrlFrame_ = 0;                             // control frames rendered (staggers the slow modulators)

    // Globally smoothed parameters and per-frame values
    float smooth_[kNumSmoothed] = {}, smoothT_[kNumSmoothed] = {};
    float fsm_[kMaxFrames][kNumSmoothed] = {};
    float smoothCoef_ = 0.03f;
    float fLfoG_[kMaxFrames][2] = {}, fSweepPos_[kMaxFrames] = {};
    // The instance's own two LFOs: tempo-synced voices read them, the screen shows them while no
    // note sounds, and their steps are the clock that rewrites Turing steps (Mutate).
    LfoState gLfo_[2];
    float gLfoOut_[2] = {0, 0};
    float turing_[2][kTuringSteps] = {};                 // the two Turing loops (one per LFO), -1..1
    float mutate_ = 0.2f;
    float sweepPh_ = 0.0f;
    float swirlPh_ = 0.0f, swirlRate_ = 0.1f, swirlSin_[8] = {};

    // MIDI controllers (raw; smoothed per frame)
    float mwRaw_ = 0.0f, atRaw_ = 0.0f, cc74Raw_ = 0.0f;

    // Everything that depends on the sample rate is set in prepare() from the rate the host announces.
    float fs_ = 44100.0f, twoPiOverFs_ = 2.0f * kPi / 44100.0f, frameSec_ = 32.0f / 44100.0f;
    // Parameters read per block
    float transpose_ = 0.0f, glideMs_ = 0.0f;
    int quality_ = 256, unison_ = 1, polyphony_ = kMaxVoices, voiceMode_ = kPoly;
    int copies_ = 1;                                     // copies per voice: Unison, or Ascend Width while Ascend is on

    // The signature layers (layers.h, halo.h), read per block
    int orbitShape_ = kOrbOff;
    bool orbitSync_ = false;
    float orbitRate_ = 0.1f, orbitBeats_ = 4.0f;
    OrbitState gOrb_;                                    // the tempo-synced orbit, shared by every voice
    float fOrbX_[kMaxFrames] = {}, fOrbY_[kMaxFrames] = {};
    int stackType_ = 0;
    float strumMs_ = 0.0f;
    float grainSec_ = 0.12f;
    int ascend_ = kAscOff, ascendWidth_ = 3;
    bool ascendSync_ = false;
    float ascendRate_ = 0.1f, ascendBeats_ = 4.0f;       // octaves per second (0 = Hold); beats per octave when synced
    int chord_ = 8, chordRootMode_ = kRootFollow;
    float rootNote_ = 60.0f;                             // the chord root as a MIDI note (Follow / Low / a fixed key)
    bool rootValid_ = false;
    float rootOct_ = 8.03f;                              // log2 Hz of that note
    const ChordTables& chords_ = ChordTables::shared();
    float instMod_[kNumModDst] = {};                     // the matrix for per-instance destinations (Halo, FX)

    // Resonant Halo (halo.h): 24 band-pass resonators, 4 per SIMD lane group
    int haloFeed_ = kFeedVoices;
    float haloDecay_ = 3.0f;
    bool haloOn_ = false;
    int haloTones_ = 0;                                  // resonators in use
    float haloOct_[kHaloRes] = {}, haloTgtOct_[kHaloRes] = {};   // each resonator's pitch now / where it glides to (log2 Hz)
    float haloRel_[kHaloRes] = {};                       // octaves above the lowest tone (for Halo Tone)
    float haloLevel_[kHaloRes] = {};                     // 1 = in use, fading to 0 when a chord has fewer tones
    float haloKey_[4] = {-1.0f, 0.0f, 0.0f, 0.0f};       // what the coefficients were made for
    int haloGlideLeft_ = 0;                              // control frames of retune glide left
    float haloBase_ = 36.0f, haloRootWas_ = -1.0f;       // chord shapes: the lowest root (MIDI note); the root tuned to
    int haloChordWas_ = -1;
    bool haloFresh_ = true;                              // nothing rings yet: the first tuning is set at once
    v4f hb0_[kHaloGroups], ha1_[kHaloGroups], ha2_[kHaloGroups];
    v4f hz1_[kHaloGroups], hz2_[kHaloGroups];
    v4f hPanL_[kHaloGroups], hPanR_[kHaloGroups];
    float haloEnv_ = 0.0f, haloFeedGain_ = 1.0f, haloOutGain_ = 1.0f, haloMixNow_ = 0.0f;
    float haloIn_[kMaxSub] = {}, haloWetL_[kMaxSub] = {}, haloWetR_[kMaxSub] = {};
    float ampVel_ = 0.7f, env2Vel_ = 0.0f, bendRange_ = 2.0f, bendRaw_ = 0.0f;
    float gain_ = 0.5f, gainTarget_ = 0.5f, gainCoef_ = 0.001f;
    float lastEnv_[4] = {-1.0f, -1.0f, -1.0f, -1.0f}, lastEnv2_[4] = {-1.0f, -1.0f, -1.0f, -1.0f};
    float follow_ = 0.0f, blur_ = 0.0f, decayTilt_ = 0.0f, bloom_ = 0.0f, releaseTilt_ = 0.0f;
    int filterMode_ = kFiltOff;
    float pitchEnvAmt_ = 0.0f, pitchEnvDecay_ = 100.0f, velBright_ = 0.0f;
    float shimmer_ = 0.0f, drift_ = 0.0f, sweepRate_ = 0.2f, vibRate_ = 5.0f, vibDepth_ = 0.0f;
    float subRatio_ = 0.5f;                              // Sub Octave: 0.5 (-1 Oct) or 0.25 (-2 Oct)
    float lfoRate_[2] = {0.5f, 0.25f}, lfoFade_[2] = {0, 0}, lfoBeats_[2] = {1, 1};
    int lfoShape_[2] = {0, 1};
    bool lfoSync_[2] = {false, false};
    int mSrc_[kMatrixRoutes] = {}, mDst_[kMatrixRoutes] = {}, mVia_[kMatrixRoutes] = {};   // 8 slots, then 8 macro routes
    float mAmt_[kMatrixRoutes] = {};
    bool mOn_[kMatrixRoutes] = {}, anyMatrix_ = false;
    float shimK_ = 0.03f, shimNorm_ = 10.0f, driftK_ = 0.004f, driftNorm_ = 40.0f;
    float lastSrc_[kNumModSrc] = {};
    float lfoShow_[2] = {0, 0};
    bool lfoShowValid_ = false;
    float morphShow_ = 0.0f, brightShow_ = 0.0f;         // newest voice's modulated Morph / Brightness
    float morphYShow_ = 0.0f, scanShow_ = 0.0f;          // ... Morph Y and Scan
    float cloudShow_ = 0.0f, ascShow_ = 0.0f;            // ... Cloud amount and Ascend position
    float haloPeak_ = 0.0f, delayPeak_ = 0.0f, revPeak_ = 0.0f;      // loudest wet sample this block
    float haloMeter_ = 0.0f, delayMeter_ = 0.0f, revMeter_ = 0.0f;   // the same with the meters' fall
    float cloudEase_ = 1.0f;                             // ... eased, so the grains swell instead of jumping
    float cloudClock_ = 0.0f, cloudFlicker_ = 1.0f;      // Cloud Now flickers once per grain
    uint32_t cloudRng_ = 12345u;                         // its own random numbers (display only)

    // Live spectrum and output trace: written by the helper thread only, except tracePeak_
    // (audio thread) and traceTaken_ (both).
    float specEdge_[kSpecBands + 1] = {};
    float specTilt_[kSpecBands] = {};
    float specShown_[kSpecBands] = {};
    float trace_[kTracePoints] = {};
    float traceClock_ = 0.0f;
    std::atomic<float> tracePeak_{0.0f};
    std::atomic<bool> traceTaken_{false};

    // Transport
    float bpm_ = 120.0f;
    bool ppqValid_ = false;
    double ppq0_ = 0.0;

    // FX
    ncs::Drive drive_;
    ncs::Lofi lofi_;
    ncs::Ensemble ens_;
    ncs::Delay delay_;
    ncs::Reverb reverb_;
    ncs::CutFilter lowCut_, highCut_;
    ncs::Width width_;
    bool fxOn_[kNumFx] = {};
    FxParams fxp_;
    static constexpr float kFxXfadeSec = 0.006f;         // stage on / off crossfade
    float fxX_[kNumFx] = {};                             // each stage's crossfade position (0 bypassed .. 1 in)
    float fxLast_[kNumFx] = {}, fxLastMix_ = 1.0f;       // last amount / mix / cutoff while on (used while fading out)
    int driveTypeNow_ = 0, ensModeNow_ = 0, delayModeNow_ = 0;   // a type / mode change waits for its stage's fade-out
    bool fxSnap_ = true;
    float fxDryL_[kMaxSub] = {}, fxDryR_[kMaxSub] = {};

    // Fade-out before a reset (program change, browse load, project / preset load).
    enum { kFadeNone = 0, kFadeOut, kFadeSilent };
    static constexpr float kFadeSec = 0.010f;            // 10 ms linear fade
    static constexpr float kSilentTimeoutSec = 0.25f;    // browse: resume if the helper never switches
    static constexpr int kMaxQueued = 64;
    int fade_ = kFadeNone;
    float fadeGain_ = 1.0f, fadeStep_ = 1.0f / 441.0f;
    bool pendingReset_ = false;
    int silentSamples_ = 0;
    mpc::MidiEvent queued_[kMaxQueued];                  // MIDI that arrived during a fade, played after it
    int numQueued_ = 0;
    std::atomic<bool> fadeReq_{false}, fadeDone_{true};  // helper thread <-> audio thread (applyProgram)
    std::atomic<uint64_t> lastProcessNs_{0};

    // The pattern engine (pattern.h). Everything is counted in samples or in beats of the clock.
    int patMode_ = -1;                                   // Off / Arp / Seq / Gate; -1 = not read yet
    double patBeats_ = 0.25;                             // Pat Rate: one step in beats
    float patSwing_ = 0.0f;                              // every second step is this share of a step late
    int patLen_ = 16, patOrder_ = 0, patOct_ = 1;
    float patGateK_ = 0.5f, patSmoothK_ = 0.0f, patDepthK_ = 1.0f, patMutate_ = 0.0f;   // the knobs, 0..1
    bool patHold_ = false;
    float patLevel_[kPatSteps] = {};                     // Level 1..16 (0..1) and Pitch 1..16 (semitones): read only
    int patPitch_[kPatSteps] = {};
    PatKey patKeys_[kPatMaxKeys] = {};                   // the keys the pattern plays, in the order they were played
    int patNumKeys_ = 0;
    bool patKeysDirty_ = false, patFresh_ = false;
    PatNote patNotes_[kPatMaxNotes] = {};                // the notes the pattern has sounding, each with its end
    int patNumNotes_ = 0;
    uint32_t patGen_ = 0;
    // the clock
    bool patLocked_ = false;                             // following the song position
    bool patRunning_ = false;                            // on its own clock (transport stopped)
    bool patActive_ = false;                             // Arp / Seq: there are keys to play
    bool patResync_ = false;
    double patPpq_ = 0.0, patSpb_ = 22050.0, patExpect_ = 0.0;   // clock at the block start (beats), samples per beat
    long long patStep_ = -1;                             // the step that is playing, counted from the clock's zero
    int patSince_ = 0, patStepLen_ = 5512, patPlayAt_ = 0;       // samples since the step began; its length
    bool patPlayed_ = true, patFirst_ = false, patFirstPlay_ = false;
    // the step that is playing
    int patIdx_ = 0;                                     // 0..15
    float patLvl_ = 0.0f, patStepLvl_ = 0.0f, patStepSm_ = 0.0f;  // the Step source: now, of this step, smoothed
    bool patRest_ = true, patAccent_ = false, patTie_ = false;
    int patJump_ = 0, patRatch_ = 1, patNoteLen_ = 1;
    uint32_t patArpPos_ = 0, patStepPos_ = 0, patRng_ = 0x6D2B79F5u, patDraw_ = 0;
    int patRandIdx_ = -1, patRandPrev_ = -1;
    int patRatchLeft_ = 0, patRatchIn_ = 0, patRatchSub_ = 1;
    int patStepNotes_[kPatMaxKeys] = {}, patPrev_[kPatMaxKeys] = {};
    uint8_t patStepVels_[kPatMaxKeys] = {};
    int patStepCount_ = 0, patPrevCount_ = 0;
    // Pat Smooth as a glide, handed to the note that is being started
    float patGlideMs_ = 0.0f, patGlideFrom_ = -1.0f;
    bool patStarting_ = false;
    // Gate
    float patGain_ = 1.0f;
    bool patOpen_ = false, patGateTimed_ = false;
    int patGateOffIn_ = 0, patGateLen_ = 1;
    bool benchPat_ = false;                              // CPU Test: its 16 notes are the pattern's keys

    int stack_[kStackSize] = {};
    int stackSize_ = 0;
    bool sustain_ = false;
    float lastNote_ = -1.0f;
    uint32_t noteCounter_ = 0;
    int benchMode_ = 0;

    // Threads: the worker pool is shared by every instance (engine/worker_pool.h); each instance has
    // its own small helper thread for the display read-outs and browse loads.
    ncs::WorkerPool* pool_ = nullptr;
    bool threadsStarted_ = false, priorityCaptured_ = false;
    std::atomic<uint64_t> workerBusyNs_{0};              // time the workers spent on THIS instance's jobs
    ncs::Thread notifier_;
    bool notifierStarted_ = false;
    std::atomic<bool> notifierQuit_{false};
    float lastNotified_[kNumDisplay];
    float lastNotified2_[kNumDisplay2];

    // Value text format per parameter
    uint8_t fmt_[kNumParams] = {};

    // Helper settings (helpers.h). The roles are fixed in the constructor; the rest is atomics, because
    // parameterChanged() runs on whatever thread writes a parameter.
    uint8_t helperRole_[kNumParams] = {}, helperArg_[kNumParams] = {};
    std::atomic<uint8_t> hostDirty_[kNumParams];         // written by the helper settings: the MPC is told
    std::atomic<bool> textDirty_{false};                 // a value text changed without its value (Sync switched)
    std::atomic<float> comboOff_[kNumCombos][3];         // each part's distance from its line

    // Browse: last writes to Category / Patch and to the setup parameters, last state load (ns);
    // what the browse parameters pointed at when last applied or loaded (helper thread only, except
    // browseKnownProg_, which saveExtraState reads).
    std::atomic<uint64_t> browseTouchNs_{0}, setupTouchNs_{0}, loadNs_{0};
    std::atomic<uint64_t> hostDisplayNs_{0};             // when the host last wrote a display parameter
    int knownCat_ = 0, knownPv_ = 0;
    std::atomic<int> browseKnownProg_{0};
    // Macro names (DESIGN.md 5.1): each program names its four macros, and the Macro 1..4 parameters
    // take those names ("M1 Bloom") whenever the current program changes. Helper thread only.
    std::vector<MacroNames> progMacros_;                 // one per program, in program order
    int namedProg_ = -1;                                 // the program the macro names belong to

    float blockPeak_ = 0.0f, meterLevel_ = 0.0f;
    uint32_t rng_ = 22222u;
    int displayHold_ = 0;
    double winTime_ = 0.0, winBusy_ = 0.0, winPeak_ = 0.0, partialAccum_ = 0.0;
    long partialSamples_ = 0;
    uint64_t lastWorkerBusy_ = 0;
    float loadShown_ = 0.0f, peakShown_ = 0.0f, cpuShown_ = 0.0f, partialsShown_ = 0.0f;
#if NCS_PROFILE
    struct Prof
    {
        enum Phase { kIdle, kLoad, kChordWarm, kChordMeasure, kLowWarm, kLowMeasure };
        static constexpr int kMaxSamples = 64;
        int phase = kIdle, prog = 0, startProg = 0, expect = 0, lastSeen = 0, n = 0;
        uint64_t t0 = 0, tLast = 0;
        float dsp[kMaxSamples] = {}, cpu[kMaxSamples] = {}, peak[kMaxSamples] = {}, parts[kMaxSamples] = {};
        char chord[128] = {};
    } prof_;                                             // helper thread only
#endif
};

} // namespace ncs

#endif // NOCTO_SYNTH_PLUGIN_H
