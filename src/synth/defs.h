// defs.h - NoctoSynth's parameter indices, constants and the plain data the engine passes around.
//
// SPDX-License-Identifier: MIT
//
// PARAMETER IDS AND ORDER ARE PERMANENT (saved in projects). DESIGN.md section 4:
//   0..217    sound parameters, set by programs. Volume first (parameter 0 is nudged by the MPC on
//             every load, so it must be harmless).
//   218..223  browse and setup: Category, Patch, Polyphony, Quality, CPU Test, Anim Rate. Saved with
//             the project, never set by a program, not automatable.
//   224..     display read-outs, written by the plugin. Their list is fixed in Phase 6; until then
//             they may still change. Nothing before 224 ever moves. New parameters are appended.

#ifndef NOCTO_SYNTH_DEFS_H
#define NOCTO_SYNTH_DEFS_H

#include "mpc_plugin.h"
#include "dsp/adsr.h"

#include "engine/simd.h"
#include "engine/waves.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ncs {

typedef uint32_t v4u __attribute__((vector_size(16)));   // noise generators (unsigned: wrap-around is defined)

enum ParamIndex
{
    kVolume = 0,                                          // master volume (dB). Parameter 0: harmless when nudged.
    // --- WAVE (1..16) ---------------------------------------------------------------------------
    kWaveA, kWaveB, kMorph, kScan, kBalance, kSub, kSubOct, kVoiceMode,
    kNoise, kNoiseTone, kNoiseFocus, kNoiseEnv, kOctave, kSemitone, kFine, kGlide,
    // --- SHAPE (17..32) -------------------------------------------------------------------------
    kBrightness, kOddEven, kStretch, kShift, kFormant, kFormantFollow, kBlur, kDecayTilt,
    kFilterMode, kCutoff, kResonance, kKeyTrack, kSpread, kDetune, kUnison, kUnisonSpread,
    // --- ENV (33..48) ---------------------------------------------------------------------------
    kAmpA, kAmpD, kAmpS, kAmpR, kEnv2A, kEnv2D, kEnv2S, kEnv2R,
    kAmpVel, kEnv2Vel, kVelBright, kBendRange, kPitchEnvAmt, kPitchEnvDecay, kBloom, kReleaseTilt,
    // --- MOTION (49..64) ------------------------------------------------------------------------
    kLfo1Rate, kLfo1Shape, kLfo1Sync, kLfo1Fade, kLfo2Rate, kLfo2Shape, kLfo2Sync, kLfo2Fade,
    kShimmer, kDrift, kSweepRate, kSweepDepth, kSwirl, kSwirlRate, kVibRate, kVibDepth,
    // --- MACROS (65..84): 4 macros, then per macro Dest A, Amt A, Dest B, Amt B ------------------
    kMacro1, kMacro2, kMacro3, kMacro4,
    kMc1DstA,
    // --- MATRIX (85..116): 8 slots of Source, Dest, Amount, Via -----------------------------------
    kM1Src = kMc1DstA + 16,
    // --- SEQ (117..158) -------------------------------------------------------------------------
    kPatMode = kM1Src + 32,
    kPatRate, kPatLength, kPatSwing, kPatOrder, kPatOctaves, kPatHold, kPatGate, kPatSmooth, kPatDepth,
    kStepLevel1,                                          // Level 1..16
    kStepPitch1 = kStepLevel1 + 16,                       // Pitch 1..16
    // --- COLOR (159..174) -----------------------------------------------------------------------
    kDrive = kStepPitch1 + 16,
    kDriveType, kDriveTone, kDriveMix, kLofiBits, kLofiRate, kLofiWow, kLofiNoise,
    kEnsMode, kEnsRate, kEnsDepth, kEnsMix, kLowCut, kHighCut, kWidth, kMonoBass,
    // --- SPACE (175..190) -----------------------------------------------------------------------
    kDelayTime, kDelayFeedback, kDelayTone, kDelayMix, kDelayMode, kDelayMod, kDelaySpread, kDelayDuck,
    kReverbDecay, kReverbPredelay, kReverbDamp, kReverbMix, kReverbSize, kReverbMod, kReverbShimmer, kReverbLowCut,
    // --- NOCTO (191..217): the signature layers -------------------------------------------------
    kWaveC, kWaveD, kMorphY, kOrbitShape, kOrbitRate, kOrbitSync, kOrbitSize, kStack, kStrum,
    kCloud, kGrainSize, kScatter, kCloudTilt, kAscend, kAscendRate, kAscendSync, kAscendWidth,
    kHaloMix, kHaloFeed, kHaloDecay, kHaloTone, kChord, kChordRoot, kChordLock, kHaloWidth, kMutate, kPatMutate,
    // --- browse and setup (218..223): not set by programs, not automatable -------------------------
    kCategory, kPatch, kPolyphony, kQuality, kCpuTest, kAnimRate,
    // --- display read-outs (224..): written by the plugin, read-only -------------------------------
    kDVoices,                                             // voices sounding
    kDLoad,                                               // audio-thread time / block time (%)
    kDPeak,                                               // worst block in the last 250 ms (%)
    kDCpu,                                                // all threads' time / block time (% of one core)
    kDPartials,                                           // partials actually rendered (all voices)
    kDOut,                                                // output level, -60..0 dB as 0..1
    kDLfo1, kDLfo2,                                       // LFO outputs (0..1)
    kDMorph, kDBright,                                    // morph / brightness as modulated (0..1)
    kDBand1,                                              // 16 spectrum bands
    kDTrace1 = kDBand1 + 16,                              // output trace: 16 history steps, oldest first
    kDStep = kDTrace1 + 16,                               // the pattern's playing step (1..16, 0 = idle)
    kDMorphY, kDScan,                                     // Morph Y and Scan as modulated (0..1); with Morph Now,
                                                          // the point among the four waves
    kDCloud, kDAscend, kDHalo,                            // Cloud activity, Ascend position, Halo ring level
    kDAmpEnv, kDEnv2,                                     // the newest voice's envelopes (0..1)
    kDDelay, kDReverb,                                    // the echoes' and the tail's level (like Out Level)
    kDMod1,                                               // Mod 1..8 Now: each slot's live amount (0.5 = none)
    kDSwirl = kDMod1 + 8,                                 // where Swirl's circle stands (0..1)
    // --- helper settings (285..323), added for the condensed screen (synth/helpers.h). None of them is
    // read by the sound engine: each one only writes other parameters. Not set by programs.
    kFirstHelper,                                         // The read-out list was fixed in Phase 6.
    // combined knobs: one knob that moves two or three sound parameters together
    kCTranspose = kFirstHelper, kCSubBlend, kCWide, kCTilt, kCVelFeel, kCVibrato, kCSweep, kCCrush,
    kCEnsemble, kCCut, kCRevSpace, kCRevTone,
    // the MOD page's list editor: which macro / slot is being edited, and that row's four settings
    kEdMacro, kEdSlot, kEdMcDstA, kEdMcAmtA, kEdMcDstB, kEdMcAmtB, kEdSlSrc, kEdSlDst, kEdSlAmt, kEdSlVia,
    // the STEPS page: which lane the 16 bars edit (Level / Pitch), and the 16 bars
    kStepLane, kStepEd1,
    kEndHelper = kStepEd1 + 16,
    // --- read-outs appended in 0.7.0 (the final look, Phase 7). Like 224..284: written by the plugin,
    // not set by programs, not automatable.
    kDStepGlow = kEndHelper,                              // the playing step and how far into it (step lights that fade)
    kNumParams
};

static_assert(kGlide == 16 && kUnisonSpread == 32 && kReleaseTilt == 48 && kVibDepth == 64, "permanent parameter layout");
static_assert(kMacro1 == 65 && kMc1DstA == 69 && kM1Src == 85 && kPatMode == 117, "permanent parameter layout");
static_assert(kStepLevel1 == 127 && kStepPitch1 == 143 && kDrive == 159 && kMonoBass == 174, "permanent parameter layout");
static_assert(kDelayTime == 175 && kReverbDecay == 183 && kReverbLowCut == 190, "permanent parameter layout");
static_assert(kWaveC == 191 && kStrum == 199 && kAscendWidth == 207 && kPatMutate == 217, "permanent parameter layout");
static_assert(kCategory == 218 && kAnimRate == 223 && kDVoices == 224, "permanent parameter layout");
static_assert(kDBand1 == 234 && kDTrace1 == 250 && kDStep == 266 && kDMod1 == 276 && kDSwirl == 284, "read-out list (Phase 6)");
static_assert(kFirstHelper == 285 && kCRevTone == 296 && kEdMacro == 297 && kEdSlVia == 306, "helper settings (0.6.1)");
static_assert(kStepLane == 307 && kStepEd1 == 308 && kEndHelper == 324, "helper settings (0.6.1)");
static_assert(kDStepGlow == 324 && kNumParams == 325, "read-outs appended in 0.7.0");

constexpr int kNumProgramParams = kCategory;             // programs set the sound parameters 0..217
constexpr int kFirstDisplay = kDVoices;
constexpr int kNumDisplay = kFirstHelper - kFirstDisplay; // everything the helper thread reports
constexpr int kFirstDisplay2 = kDStepGlow;               // ... and the read-outs appended after the helper settings
constexpr int kNumDisplay2 = kNumParams - kFirstDisplay2;
// Step Glow: frame 0 = no pattern; then kStepGlowSub frames per step (the light of the playing step
// fades over them, and the step before it fades out).
constexpr int kStepGlowSub = 6;
constexpr int kStepGlowFrames = 1 + 16 * kStepGlowSub;
constexpr int kAscendFrames = 100;                     // the Ascend picture: frame 0 off, 1..99 one seamless cycle
constexpr int kTracePoints = kDStep - kDTrace1;
constexpr int kSpecBands = 16;                           // Band 1..16
constexpr float kSpecLoHz = 40.0f, kSpecHiHz = 16000.0f; // band edges, log-spaced (about 0.54 octave per band)
constexpr float kSpecRangeDb = 60.0f;                    // a band shows 60 dB (after the display tilt)...
constexpr float kSpecBoostDb = 12.0f;                    // ...from -72 to -12 dBFS: 16 bands share the power, so a
                                                         // full-scale saw chord lifts the bars to about 2/3
constexpr float kSpecTiltDb = 3.0f;                      // + dB per octave above 1 kHz, so a saw reads level
constexpr float kTraceRangeDb = 48.0f;                   // the trace shows -48..0 dBFS
constexpr float kTraceStepSec = 0.1f;                    // one trace step every 100 ms: 16 steps = 1.6 s

// The helper thread reads a few values the audio thread and the workers write (the partials' levels
// and rotations, voice levels) to draw the spectrum. Display only: every value is an aligned 32-bit
// word, read once with a relaxed atomic load, so the worst case is a value one frame old.
template <typename T> inline T racyLoad(const T& x) { T v; __atomic_load(&x, &v, __ATOMIC_RELAXED); return v; }

constexpr int kMaxVoices = 16;
constexpr int kMaxUnison = 4;
constexpr int kMinChunkGroups = 4;                       // smallest job: 16 base partials (x 4 copies)
constexpr int kMaxJobs = kMaxVoices * (kGroups / kMinChunkGroups);
constexpr int kCtrl = 32;                                // control frame (samples), at any sample rate
constexpr int kMaxSub = 256;                             // sub-block rendered per dispatch
constexpr int kMaxFrames = kMaxSub / kCtrl;
constexpr float kAmpThreshold = 3e-6f;                   // about -110 dB: quieter partials are skipped
constexpr float kHeadroom = 0.5f;
constexpr float kPi = 3.14159265358979f;
constexpr float kGenRefHz = 130.81f;                     // Formant Follow reference (C3)
constexpr float kSubAmp = 0.42426f;                      // Sub at 100 %: a sine with the waves' RMS (0.3)

enum VoiceMode { kPoly = 0, kMono = 1, kLegato = 2 };
enum FilterMode { kFiltOff = 0, kFiltLP, kFiltHP, kFiltBP, kFiltComb, kFiltVowel, kFiltPhaser };

// Matrix sources and destinations: the order of the choice lists in declareParams() (DESIGN.md 4.3).
// PERMANENT: only ever append.
enum ModSrc { kMsOff = 0, kMsVel, kMsAT, kMsMW, kMsBend, kMsKey, kMsEnv2, kMsAmpEnv, kMsLfo1, kMsLfo2, kMsRand,
              kMsPolyAT, kMsCC74, kMsMacro1, kMsMacro2, kMsMacro3, kMsMacro4, kMsStep, kMsOrbitX, kMsOrbitY,
              kNumModSrc };
enum ModDst { kMdOff = 0, kMdMorph, kMdScan, kMdBalance, kMdSub, kMdBright, kMdOddEven, kMdStretch, kMdShift,
              kMdFormant, kMdBlur, kMdCutoff, kMdReso, kMdSpread, kMdDetune, kMdNoise, kMdNoiseTone, kMdPitch,
              kMdVolume, kMdLfo1Rate, kMdLfo2Rate, kMdVibDepth, kMdShimmer, kMdDrift, kMdSwirl, kMdDrive, kMdLofi,
              kMdEnsMix, kMdDelayMix, kMdDelayFb, kMdRevMix, kMdRevDecay, kMdPatGate, kMdPatDepth, kMdPatSmooth,
              kMdAttack, kMdDecay, kMdRelease, kMdBloom, kMdGlide, kMdPitchEnv, kMdMorphY, kMdOrbitRate,
              kMdOrbitSize, kMdCloud, kMdScatter, kMdAscendRate, kMdChordLock, kMdHaloMix, kMdHaloDecay,
              kMdHaloTone, kMdStrum, kNumModDst };
static_assert(kNumModSrc == 20 && kNumModDst == 52, "matrix lists (DESIGN.md 4.3)");
constexpr int kMatrixSlots = 8;
constexpr int kMacros = 4;
// The matrix runs 16 routes: the 8 slots of the MOD pages, then the 8 macro routes (Macro n ->
// Dest A / Dest B with their own amounts), which are slots whose source is fixed.
constexpr int kMatrixRoutes = kMatrixSlots + 2 * kMacros;

// Globally smoothed parameters (one-pole, ~20 ms, per control frame), so turning a knob never clicks.
enum Smoothed { smMorph = 0, smScan, smBalance, smSub, smBright, smOddEven, smStretch, smShift, smFormant, smCutoff,
                smReso, smSpread, smUniSpread, smDetune, smSweep, smKeyTrack, smMW, smAT, smCC74,
                smNoise, smNoiseTone, smNoiseFocus, smSwirl, smMacro1, smMacro2, smMacro3, smMacro4,
                smMorphY, smOrbitSize, smCloud, smScatter, smCloudTilt, smLock, smHaloMix, smHaloTone, smHaloWidth,
                kNumSmoothed };

// Noise layer: 24 bands, 50 Hz .. 20 kHz, log spaced (the bank is designed for the host's sample rate).
constexpr int kBands = 24;
constexpr int kBandGroups = kBands / 4;
constexpr float kNoiseBandLo = 50.0f, kNoiseBandHi = 20000.0f;
constexpr float kNoiseVar = 1.0f / 3.0f;                 // variance of uniform white noise in [-1, 1]
constexpr float kNoiseBwFactor = 1.6f;                   // band-pass width / band width
constexpr float kNoiseAmp = 0.3f;                        // Noise at 100 %: the waves' RMS
constexpr float kNoiseCentreOct = 9.96578f;              // log2(1000 Hz): the Noise Focus band at Noise Tone 0
constexpr float kNoiseToneOct = 4.32193f;                // Noise Tone +-100 moves the band +-4.3 octaves (50 Hz .. 20 kHz)
constexpr float kNoiseTiltLog2 = 2.0f;                   // Noise Tone +-100, no Focus: +-6 dB per octave around pink
constexpr float kNoiseFocusSigma = 0.18f;                // Noise Focus 100 %: about a third of an octave wide
enum NoiseEnv { kNeAmp = 0, kNeEnv2, kNeClap, kNeRain, kNeDust, kNeLfo2 };
constexpr float kRainRate = 20.0f, kDustRate = 5.0f;     // droplets per second (one voice)
constexpr float kRainDecay = 0.012f, kDustDecay = 0.0025f;   // seconds
constexpr float kBloomMaxSec = 4.0f;                     // Bloom +-100: the last partials arrive this late
constexpr int kTuringSteps = 16;
enum LfoShape { kLfoSine = 0, kLfoTri, kLfoSawUp, kLfoSawDown, kLfoSquare, kLfoSH, kLfoSmooth, kLfoChaos, kLfoTuring,
                kNumLfoShapes };

// Tempo divisions for synced LFOs (slowest first; the Rate knob picks one) and the Delay Time list.
struct Div { const char* name; float beats; };
constexpr Div kLfoDivs[] = {
    {"8 Bars", 32.0f}, {"4 Bars", 16.0f}, {"2 Bars", 8.0f}, {"1 Bar", 4.0f}, {"1/2D", 3.0f}, {"1/2", 2.0f},
    {"1/4D", 1.5f}, {"1/2T", 1.333333f}, {"1/4", 1.0f}, {"1/8D", 0.75f}, {"1/4T", 0.666667f}, {"1/8", 0.5f},
    {"1/16D", 0.375f}, {"1/8T", 0.333333f}, {"1/16", 0.25f}, {"1/16T", 0.166667f}, {"1/32", 0.125f},
    {"1/32T", 0.083333f}, {"1/64", 0.0625f}};
constexpr int kNumLfoDivs = (int)(sizeof(kLfoDivs) / sizeof(kLfoDivs[0]));
constexpr float kDelayBeats[14] = {0.125f, 0.166667f, 0.25f, 0.375f, 0.333333f, 0.5f, 0.75f,
                                   0.666667f, 1.0f, 1.5f, 1.333333f, 2.0f, 3.0f, 4.0f};
// Orbit Rate and Ascend Rate when synced.
constexpr Div kOrbitDivs[] = {{"16 Bars", 64.0f}, {"8 Bars", 32.0f}, {"4 Bars", 16.0f}, {"2 Bars", 8.0f}, {"1 Bar", 4.0f},
                              {"1/2", 2.0f}, {"1/4", 1.0f}, {"1/8", 0.5f}, {"1/16", 0.25f}};
constexpr int kNumOrbitDivs = (int)(sizeof(kOrbitDivs) / sizeof(kOrbitDivs[0]));
constexpr Div kAscendDivs[] = {{"16 Bars", 64.0f}, {"8 Bars", 32.0f}, {"4 Bars", 16.0f}, {"2 Bars", 8.0f}, {"1 Bar", 4.0f},
                               {"1/2", 2.0f}, {"1/4", 1.0f}};
constexpr int kNumAscendDivs = (int)(sizeof(kAscendDivs) / sizeof(kAscendDivs[0]));

// Spread: pan of each partial class (partial number k mod 8, k = 1, 2, ... 8) at Spread 100 %.
// Low partials stay near the centre; the higher ones fill the field evenly (the classes sum to 0).
constexpr float kClassPan[8] = {0.0f, 0.35f, -0.35f, 0.7f, -0.7f, 1.0f, -1.0f, 0.0f};
// Swirl: each class circles around the centre, as far out as Spread puts it; the two classes of a
// pair stay opposite each other and the three pairs are a third of a turn apart, so the picture
// turns as a whole and never folds into the centre. Phase offsets in turns:
constexpr float kSwirlTurn[8] = {0.0f, 0.0f, 0.5f, 0.3333f, 0.8333f, 0.6667f, 0.1667f, 0.0f};

// --- the signature layers (DESIGN.md 2.4) --------------------------------------------------------
enum OrbitShape { kOrbOff = 0, kOrbCircle, kOrbFigure8, kOrbDiamond, kOrbSpiral, kOrbWander };
enum AscendMode { kAscOff = 0, kAscUp, kAscDown };
enum HaloFeed { kFeedVoices = 0, kFeedNoise, kFeedBoth };
enum ChordRoot { kRootFollow = 0, kRootLow, kRootC };   // kRootC + n: a fixed key, C .. B
constexpr int kNumStacks = 13;
constexpr int kNumChords = 18;                           // 12 chord shapes, then 6 sets of modes
constexpr int kFirstModeSet = 12;
// Stack: the unison copies' pitches in semitones from the played note (DESIGN.md 2.4, item 12).
constexpr float kStackSemis[kNumStacks][kMaxUnison] = {
    {0, 0, 0, 0}, {0, 12, -12, 24}, {0, 7, 12, 19}, {0, 3, 7, 12}, {0, 4, 7, 12}, {0, 2, 7, 12}, {0, 5, 7, 12},
    {0, 3, 7, 10}, {0, 4, 7, 11}, {0, 3, 10, 14}, {0, 4, 11, 14}, {0, 5, 10, 15}, {0, 1, 2, 3}};
constexpr float kPitchNowOct = 0.00029f;                 // 0.35 cent: a pitch move this large retunes at once
constexpr float kPitchFullOct = 0.00833f;                // 10 cents of drift: the levels are worked out again too
constexpr float kPitchJumpOct = 0.04f;                   // half a semitone at once: everything, now
constexpr int kRefresh = 4;                              // control frames between two refreshes of a moving spectrum
constexpr float kCloudNorm = 1.569f;                     // grain window gain that keeps a clouded partial's power
constexpr int kHaloRes = 24;                             // the Halo's resonators
constexpr int kHaloGroups = kHaloRes / 4;
constexpr float kHaloGain = 0.35f;                        // resonator input gain (x sqrt(1 - pole radius))
constexpr float kHaloDuck = 0.35f, kHaloCeil = 0.7f;     // soft limiter: the feed is turned down above the first,
                                                         // the output is held at the second (voice bus units)
constexpr float kHaloMinGlideSec = 0.02f;

// --- the pattern engine (synth/pattern.h, DESIGN.md 2.3 item 9) -----------------------------------
enum PatMode { kPmOff = 0, kPmArp, kPmSeq, kPmGate };
enum ArpOrder { kArpUp = 0, kArpDown, kArpUpDown, kArpDownUp, kArpPlayed, kArpRandom, kArpChord };
constexpr int kPatSteps = 16;
constexpr int kPatMaxKeys = 16;                          // keys the pattern holds (the voices cannot play more)
constexpr int kPatMaxNotes = 32;                       // a 16-key chord tied into the next one                         // notes it can have sounding at once
constexpr int kNumPatRates = 11;                         // Pat Rate: the step length in beats (the order of its choice list)
constexpr double kPatRateBeats[kNumPatRates] = {2.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125};
// Pat Mutate: what a step may do instead of what is stored (the stored steps never change).
enum PatVar { kVarNone = 0, kVarOctUp, kVarOctDown, kVarAccent, kVarSkip, kVarRatchet2, kVarRatchet3 };
constexpr float kPatAccent = 1.3f;                       // an accent: the step at full level, its velocity x this
constexpr float kPatGraceSec = 0.003f;                   // a key change this soon after a step still moves that step
constexpr float kPatChordSec = 0.030f;                   // keys this soon after the first one belong to the same chord
constexpr float kPatLateSec = 0.060f;                    // a first key this soon after a step (at most 1/4 step) still plays it
constexpr float kPatMinRampSec = 0.0015f;                // the gate's fastest edge (no click)
struct PatKey { uint8_t note, vel; bool down, fresh; };  // a key the pattern plays; down = still held by the player
struct PatNote { int note, offIn; bool tie; uint32_t gen; };   // a sounding pattern note: samples until its note off

// An orbit's running state (a voice's own, or the instance's tempo-synced one).
struct OrbitState
{
    float ph = 0.0f, slow = 0.0f;                        // phase 0..1; Spiral's slow phase
    float held[2] = {0, 0}, prev[2] = {0, 0};            // Wander: the points it drifts between
    float x = 0.0f, y = 0.0f;                            // where it is now (-1..1)
    uint32_t rng = 0x1234567u;
};

// One LFO's running state (a voice's own, or the instance's shared one).
struct LfoState
{
    float ph = 0.0f, held = 0.0f, prev = 0.0f;           // phase 0..1; S&H / Smooth / Turing values
    float cx = 1.0f, cy = 1.0f, cz = 20.0f;              // Chaos: the attractor's point
    int step = 0;                                        // Turing: step in the 16-step loop
};

struct PartialBank                                       // one voice's (one unison copy's) partials, 4 per v4f
{
    v4f re[kGroups], im[kGroups];                        // phasor (sine = im)
    v4f cr[kGroups], ci[kGroups];                        // rotation per sample: cos w, sin w
    v4f amp[kGroups], tgt[kGroups];                      // current amplitude, target at the end of the frame
};

struct PartialAux                                        // per voice, per base partial: spectral processing state
{
    v4f bAmp[kGroups], bRat[kGroups];                    // Blur: smoothed amplitude and frequency ratio
    v4f shim[kGroups];                                   // Shimmer: filtered noise (1 pole)
    v4f d1[kGroups], d2[kGroups];                        // Drift: filtered noise (2 poles)
    v4u rng[kGroups];
    v4f gph[kGroups], glen[kGroups], gsc[kGroups];       // Cloud: grain phase 0..1, speed factor, Scatter's frequency factor
    // Kept between refreshes, so a refresh only redoes what moved:
    v4f lr[kGroups];                                     // log2 of the morphed frequency ratio
    v4f rEff[kGroups];                                   // frequency / fundamental after Stretch, Chord Lock, Drift, Scatter
};

struct PanW { v4f lE, lO, rE, rO; };                     // per lane gains: even / odd groups, left / right

// Everything the jobs need to compute one voice's partial targets for one control frame. Filled on
// the audio thread with value-initialisation first, so two frames compare equal byte for byte when
// nothing changed (that is how "dirty" frames are found).
struct Spec
{
    // --- pitch part: compared apart, so a pure pitch move only refreshes the rotations ---
    float f0, lf0;                                       // fundamental (Hz) and log2 of it
    float detMul[kMaxUnison];                            // the copies' frequency multipliers (Detune, Stack, Ascend)
    float detOct[kMaxUnison];                            // the same in octaves
    float maxDet, minDet;                                // largest / smallest multiplier
    // --- shape part: everything else (from morphF to the end) ---
    float morphF, morphA, morphY;                        // Morph for frequency and for level (0..1), Morph Y (0..1)
    float scan;                                          // table position (0..1)
    float bright;                                        // tilt: log2 gain per octave above the fundamental (+-1)
    float oddG, evenG;                                   // gains of odd (k > 1) and even partials
    float stretch;                                       // log2 frequency += stretch x octave above the fundamental
    float shift;                                         // Hz added to every partial
    float fmtInv;                                        // 1 / formant shift ratio
    float fmtFac;                                        // numbered-harmonic waves: virtual partial number per partial number
    float blurK;                                         // Blur one-pole coefficient per frame (0 = off)
    float shimmer, drift;                                // depths: log2 gain, octaves
    float tiltG;                                         // Decay + Release Tilt: log2 gain per octave (time included)
    float atkK, tOn;                                     // Bloom: s per octave (< 0: low partials late), time since note on
    float lfc, reso, combInv;                            // filter: log2 cutoff, resonance 0..1, 1 / cutoff (Hz)
    float vf[3], vw[3];                                  // vowel filter: formant Hz, 1 / half width
    float sweepPos, sweepD;                              // Sweep: octaves above the fundamental, depth
    float uniGain;                                       // 1 / sqrt(copies)
    float lock, lockRoot;                                // Chord Lock 0..1; log2 of the chord root (Hz), < 0: the voice's own note
    float cloud, cloudTilt, scatter;                     // Cloud 0..1, Cloud Tilt -1..1, Scatter in octaves (largest grain offset)
    int32_t chord;                                       // Chord (0..17), used by Chord Lock
    int32_t filter;                                      // FilterMode
    int32_t warp;                                        // formant warp on
    int32_t init;                                        // first frame of a note: Blur starts from the sound itself
    int32_t wide;                                        // copies far apart (Stack, Ascend): each copy has its own Nyquist limit
};
constexpr size_t kSpecShapeOffset = offsetof(Spec, morphF);

struct VoiceCtrl                                         // per sub-block, written by the audio thread, read by jobs
{
    int count = 0;                                       // base partials to render
    int countTarget = 0;                                 // partials at or above this fade to silence
    int copies = 1, copiesTarget = 1;                    // unison copies rendered / wanted
    int chunkGroups = 16;
    // What the jobs redo in each frame: nothing, everything (targets and rotations), or the rotations only.
    enum : uint8_t { kKeep = 0, kFull = 1, kFreq = 2 };
    uint8_t dirty[kMaxFrames];
    float rampInv[kMaxFrames];                           // 1 / samples until the partials' levels reach their targets
    uint8_t rampEnd[kMaxFrames];                         // ... which is at the end of this frame
    uint8_t span[kMaxFrames];                            // a full refresh: frames its level ramp takes (1 = at once)
    uint8_t lrSame[kMaxFrames];                          // a full refresh may reuse PartialAux::lr
    float cloudStep[kMaxFrames];                         // Cloud: grain phase advance since the last refresh
    uint8_t cloudInit[kMaxFrames];                       // Cloud just came on: the grain clocks start afresh
    bool copyGains = false;                              // the copies have gains of their own (Ascend, Strum)
    bool ownEnv = false;                                 // ... which include their amp envelopes (Strum)
    float cg0[kMaxUnison];                               // copy gains at the start of the sub-block
    float cg[kMaxFrames][kMaxUnison];                    // ... and at the end of each frame
    bool hasNoise = false;                               // this voice feeds the noise bank
    bool noiseAmp = true;                                // the amp envelope shapes the noise (not Env 2 / Clap)
    bool panMoving = false;                              // pan gains change in this sub-block (ramp per sample)
    bool norm = false;                                   // loudness-kept stages active: jobs report power sums
    Spec spec[kMaxFrames];
    float vol[kMaxFrames];                               // matrix Volume (x 0..2)
    PanW pan0[kMaxUnison], pan1[kMaxUnison];             // pan gains at the start / end of the sub-block
    float noiseP[kMaxFrames][kBands];                    // this voice's noise band powers, before the envelope
    float noiseEnv[kMaxFrames];                          // Noise Env factor per frame (Env 2, Clap, droplets, LFO 2)
    float noiseSide[kMaxFrames];                         // share of the power that goes to the side (Spread)
    // Sub: one sine below the note, rendered on the audio thread (amplitude at the end of each frame,
    // rotation per sample).
    float subAmp[kMaxFrames], subCr[kMaxFrames], subCi[kMaxFrames];
    // Per full refresh: the slow modulators (Blur, Shimmer, Drift) catch up on every frame since the
    // last update (n frames: coefficient 1 - (1 - k)^n, noise input scaled by 1 / sqrt(n)), and
    // whether the partials' frequencies are unchanged since then (rotations kept).
    float kBlur[kMaxFrames], kShim[kMaxFrames], kDrift[kMaxFrames], auxScale[kMaxFrames];
    uint8_t freqSame[kMaxFrames];
};

struct Job { int voice, g0, g1; };

struct Voice
{
    bool active = false, held = false, sustained = false, bench = false;
    int midiNote = -1;
    float curNote = 60.0f, targetNote = 60.0f;           // fractional MIDI notes (glide moves curNote)
    float velGain = 1.0f, vel01 = 1.0f;
    uint32_t order = 0;
    mpc::dsp::ADSR env, env2;
    float lastF0 = -1.0f;                                // (kept: set when partials are added)
    int count = 0;                                       // base partials initialised in the banks
    int copies = 0;                                      // unison copies initialised
    bool needTargets = true;
    int firstJob = 0, numJobs = 0;
    float phaseR = 0.0f;                                 // start phase of copy 0, in periods (0..1)
    // modulation state
    double tOn = 0.0, tRel = -1.0;                       // seconds since note on / since release (-1: held)
    LfoState lfo[2];
    float lfoOut[2] = {0, 0};
    float vibPh = 0.0f;
    float rnd = 0.0f;                                    // Random source: one value per note (-1..1)
    float polyAT = 0.0f;
    uint32_t rng = 1u;
    bool blurInit = true;
    int auxAge = 0;                                      // control frames since the last full refresh
    // Refresh bookkeeping (render.h, scheduleVoice): what the rotations and the frequency shaping were
    // last worked out for.
    float pitchNow[1 + kMaxUnison] = {};                 // lf0 and the copies' octaves at the last rotation update
    float shapeKey[8] = {};                              // the frequency shaping the rotations were made for
    float lrKey[2] = {-9.0f, -9.0f};                     // what PartialAux::lr was made for (Morph, Morph Y), -9 = nothing
    float moveKey[5] = {};                               // last frame's Morph, Morph Y, Stretch, Shift, Chord Lock
    int rampLeft = 1;                                    // frames until the levels reach their targets
    float normTarget = 1.0f;                             // loudness compensation being ramped to
    int normLeft = 1;
    OrbitState orb;                                      // Orbit (layers.h): free orbits are per note
    bool cloudWas = false;                               // Cloud was on at the last full refresh
    // Copies: Stack, Strum, Ascend (layers.h)
    float ascPh = 0.0f;                                  // Ascend: where the layers are in their window (0..1)
    bool strum = false;                                  // this note's copies have their own amp envelopes
    mpc::dsp::ADSR envU[kMaxUnison];
    float strumAt[kMaxUnison] = {};                      // when each copy starts (s after note on)
    bool copyStarted[kMaxUnison] = {};
    float cgPrev[kMaxUnison] = {1.0f, 1.0f, 1.0f, 1.0f}; // the copies' gains at the end of the last frame
    bool cgSnap = true;                                  // a new voice: the gains start where they belong
    float strumScale = 1.0f;                             // note-start scaler (matrix destination Strum)
    bool patVoice = false;                               // started by the pattern: its Step source is its own step's level
    float stepLvl = 0.0f;

    float normCur = 1.0f, gainPrev = 1.0f;               // loudness compensation; last frame's total gain
    float subRe = 1.0f, subIm = 0.0f, subPrev = 0.0f;    // Sub: phasor, last frame's amplitude x gain
    float level = 0.0f;                                  // envelope x gain at the end of the last frame (spectrum display)
    float src[kNumModSrc] = {};                          // latest matrix source values
    float mod[kNumModDst] = {};                          // latest matrix destination sums
    float panKey[5] = {-9.0f, -9.0f, -9.0f, 0.0f, 0.0f}; // spread, uni spread, copies, swirl, swirl phase of the pan gains
    PanW pan[kMaxUnison];
    // Note-start scalers (matrix destinations Attack, Decay, Release, Bloom, Glide, Pitch Env): read once
    // when the note starts, so they cost nothing while it plays.
    float envScale[3] = {1.0f, 1.0f, 1.0f};              // Amp Attack / Decay / Release time factors
    float bloomScale = 1.0f, pitchEnvScale = 1.0f;
    float glideCoef = 1.0f;                              // this note's glide coefficient per control frame
    // Noise layer
    v4f nw[kBandGroups];                                 // band powers at Noise 100 % (tone, focus, filter)
    float nkey[12] = {-9.0f};                            // what nw was made for
    float drop = 0.0f, dropShift = 0.0f;                 // Rain / Dust: droplet level, its band offset (octaves)
    bool noisePrev = false;                              // fed the noise bank in the last sub-block
};

// Browse and setup parameters are not automatable: a recorded Patch move would reload whole programs
// on every pass of a loop. Screen knobs and Q-Links still set them.
inline mpc::Param noAuto(mpc::Param p)
{
    p.automatable = false;
    return p;
}

inline mpc::Param display(const char* id, const char* name, float max, const char* unit, int decimals)
{
    mpc::Param p = mpc::floatParam(id, name, 0.0f, max, 0.0f, unit, decimals);
    p.automatable = false;
    return p;
}

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }

// True on a thread that has run process() (the host's audio thread). reset() fades out only there.
inline thread_local bool tAudioThread = false;
// True while the plugin itself writes a display parameter (setDisplay), on any thread.
inline thread_local bool tOwnDisplayWrite = false;
// Above 0 while the helper settings write another parameter themselves (synth/helpers.h), on any thread:
// such a write must not be taken for the user's.
inline thread_local int tOwnHelperWrite = 0;

// A combined knob (synth/helpers.h): its parameter, whether it is centred on zero, and its parts
// (each part's place on its line is a + pos * u for u >= 0, a + neg * u below).
struct ComboPart { int index; float a, pos, neg; };
struct ComboDef { int index; bool bipolar; int numParts; ComboPart part[3]; };
constexpr int kNumCombos = 10;                           // the combined knobs with offsets: Wide .. Rev Tone

// The FX stages, in the order they run (synth/fxstage.h).
enum { kFxDrive = 0, kFxLofi, kFxEns, kFxDelay, kFxReverb, kFxLowCut, kFxHighCut, kFxWidth, kNumFx };

struct FxParams                                          // FX pages, read once per block (frozen during a fade-out)
{
    float drive = 0, driveMix = 1, driveTone = 0;
    int driveType = 0;
    float bits = 24, rate = 48000, wow = 0, lnoise = 0;
    int ensMode = 0;
    float ensRate = 0.5f, ensDepth = 0.5f, ensMix = 0;
    float lowCut = 20, highCut = 20000, width = 1, monoBass = 0;   // Hz, Hz, 0..2, Hz (below 40 = off)
    int delayMode = 0;
    float delayBeats = 0.75f, delayFb = 0.3f, delayTone = 0, delayMix = 0, delayMod = 0, delaySpread = 0.5f, delayDuck = 0;
    float revSize = 0.5f, revDecay = 2.5f, revDamp = 0.5f, revMix = 0;
    float revPre = 0, revMod = 0.3f, revShimmer = 0, revLowCut = 20;   // seconds, 0..1, 0..1, Hz
    bool revFreeze = false;
};

} // namespace ncs

#endif // NOCTO_SYNTH_DEFS_H
