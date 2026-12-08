// NoctoSynth - an additive synthesizer for the Akai MPC Live III (DumaDos).
//
// SPDX-License-Identifier: MIT
//
// Every voice is a bank of up to 512 sine partials. Nothing is filtered in the usual sense: the
// "filter", the brightness, the formants and the motion are all changes to the levels and
// frequencies of those sines, recomputed every 32 samples and only when something moved.
//
// SIGNAL FLOW (Phase 5: the engine, the voice additions, the signature layers, the pattern engine
// and the FX. DESIGN.md has the whole plan.)
//
//   MIDI notes -> Pattern (synth/pattern.h): Off passes them on; Arp and Seq play the held keys on a
//                 16-step clock locked to the MPC's song position (Level and Pitch per step, Swing,
//                 Pat Hold, Pat Mutate); Gate passes them on and chops the voice bus instead
//              -> up to 16 voices (Poly / Mono / Legato, glide)
//
//   per voice:
//     Waves A, B, C, D      46 waves made in code (engine/waves.h): 34 single spectra and 12 tables
//                           of 16 frames; Scan moves through a table
//       -> Morph, Morph Y   blend the four in frequency and level (A-B along Morph, C-D on top along
//                           Morph Y); A/B Balance offsets the level blend
//          Orbit            moves that point by itself: Circle, Figure 8, Diamond, Spiral, Wander
//       -> SHAPE            Formant, Blur, Stretch, Shift, Brightness, Odd/Even, Decay / Release Tilt,
//                           the spectral filter (LP, HP, BP, Comb, Vowel, Phaser), Sweep, Shimmer,
//                           Drift, Bloom (the partials arrive octave by octave, up to 4 s)
//       -> Chord Lock       pulls each overtone towards the nearest tone of the Chord on Chord Root
//       -> Cloud            every partial fades in and out as its own grain (Grain Size), each grain
//                           at its own pitch (Scatter); Cloud Tilt picks the highs or the lows
//       -> 1..4 copies      Unison with Detune, or Stack (the copies tuned to a chord, Strum starts
//                           them one after another), or Ascend (octave layers that rise or fall
//                           through a window for ever)
//       -> partial bank     the sines; Spread pans 8 classes of partials across the stereo field
//                           and Swirl turns them round the centre
//       + Sub               one sine 1 or 2 octaves below the note, centred
//       x Amp envelope, velocity
//     + what it asks of the noise layer: a level per band (Noise, Noise Tone, Noise Focus, the
//       voice's filter) and an envelope (Noise Env: Amp, Env 2, Clap, Rain, Dust, LFO 2)
//
//   voices summed
//     + noise layer         one 24-band stereo noise bank for all voices (synth/noise.h)
//     x Pattern Gate        the step gate (Pattern = Gate): the Halo and the FX ring on behind it
//     -> Resonant Halo      24 resonators tuned to the Chord, fed by the voices, the noise or both
//                           (synth/halo.h)
//     -> the FX chain (synth/fxstage.h; each stage is out of the path while its amount is 0, and
//        switches in and out over 6 ms):
//          Drive            Tape, Tube, Hard or Fold (a wavefolder), with Tone and Mix (engine/fx.h)
//       -> Lo-fi            Bits, Sample Rate, Wow/Flutter, Lofi Noise
//       -> Ensemble         Chorus, Ensemble (3 voices), Flanger or Dimension (engine/fx_ens.h)
//       -> Delay            tempo-synced: Ping-pong, Stereo, Tape or Diffuse, with Tone, Mod, Spread
//                           and Duck (engine/fx_delay.h)
//       -> Reverb           a modulated 8-line network with stereo input: Decay 0.3..30 s, Freeze,
//                           Pre-delay, Size, Damp, Mod, Low Cut, Shimmer (engine/fx_reverb.h)
//       -> Low Cut -> High Cut -> Width (+ Mono Bass)   (engine/fx_out.h)
//     -> Volume -> out
//
//   A voice's spectrum is worked out again only when something moved, and then at most every 4th
//   control frame (every frame while its tuning moves fast); between those the levels ramp and
//   only the pitch is followed (synth/layers.h, scheduleVoice). That keeps moving sounds cheap.
//
//   modulation (synth/motion.h): 2 LFOs (9 shapes; Chaos never repeats, Turing loops 16 random steps
//   that Mutate rewrites), Env 2, the amp envelope, velocity, aftertouch, wheel, bend, key, random,
//   CC74, Orbit X / Y and 4 macros, through an 8-slot matrix (Source x Via x Amount -> Dest). Each macro also has
//   two routes of its own (Dest A, Dest B).
//
// THREADS
//   The audio thread prepares each voice, hands the partial jobs to a worker pool that every
//   NoctoSynth in the project shares (engine/worker_pool.h), mixes the voices and runs the FX.
//   A small helper thread per instance updates the display read-outs and loads browsed patches.
//   process() itself never allocates, locks, logs or touches files.
//
// SAMPLE RATE
//   Everything that depends on it is computed in prepare() from the rate the host announces (the MPC
//   runs at 44.1 kHz standalone).
//
// PARAMETERS
//   325 in all, declared in synth/params.h. Ids, order and choice lists are permanent. 0..217 are the
//   sound (what programs set), 218..223 browse and setup, 224..284 display read-outs, 285..323 the
//   helper settings of the condensed screen (synth/helpers.h): combined knobs, the MOD page's list
//   editor and the step bars, and 324 one more read-out for the final look (Step Glow). The engine
//   reads none of the helper settings.
//
// The code is split by subject; synth/plugin.h lists what is where.

#include "synth/plugin.h"
#include "synth/params.h"
#include "synth/lifecycle.h"
#include "synth/notes.h"
#include "synth/render.h"
#include "synth/motion.h"
#include "synth/layers.h"
#include "synth/partials.h"
#include "synth/halo.h"
#include "synth/noise.h"
#include "synth/pattern.h"
#include "synth/fxstage.h"
#include "synth/display.h"
#include "synth/browse.h"
#include "synth/helpers.h"
#include "synth/profile.h"                            // empty unless built with --define NCS_PROFILE=1

MPC_PLUGIN_ENTRY(ncs::NoctoSynth)
