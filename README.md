# NoctoSynth

**An additive synthesizer for Akai MPC standalone hardware, by DumaDos.** Version 1.0.0.

Every note is built from up to 512 pure sine tones. NoctoSynth blends, shapes, scatters and rings those
tones to make pads, basses, leads, keys, strings, drums and moving soundscapes, and it comes with 108
sounds ready to play.

![The MAIN page of NoctoSynth](images/page-main.png)

<!-- web-only -->

[![MPC Plugins](https://mpcplugins.github.io/badge/noctosynth.svg)](https://thediskking.com/plugins/noctosynth/)

https://github.com/user-attachments/assets/f92e01d0-c52f-4889-b9d3-ccc9feff3aa0

**Demo video (1 minute).** Best listened to with headphones.

This page is the manual. It is also in the download as a PDF: [NoctoSynth-Manual.pdf](NoctoSynth-Manual.pdf).
<!-- /web-only -->

## Contents

1. [What it is](#what-it-is)
2. [Which MPCs it runs on](#which-mpcs-it-runs-on)
3. [Install](#install)
4. [Quick start](#quick-start)
5. [How the sound is made](#how-the-sound-is-made)
6. [Getting around the screen](#getting-around-the-screen)
7. [The pages, control by control](#the-pages-control-by-control)
8. [The built-in sounds](#the-built-in-sounds)
9. [Keeping your sounds](#keeping-your-sounds)
10. [CPU and tips](#cpu-and-tips)
11. [Good to know](#good-to-know)
12. [Licence and credits](#licence-and-credits)

## What it is

NoctoSynth is an instrument plugin that runs inside the MPC itself, with no computer. You load it on a
track like any other plugin instrument and play it from the pads or a keyboard.

- **108 built-in sounds** in 13 categories, plus 4 starting templates.
- **Additive engine:** up to 512 sine partials per voice, 16 voices.
- **46 waves** to start from, four at a time, blended with one finger on a pad.
- **Signature layers** you will not find on a normal synth: Orbit, Cloud, Ascend, the Resonant Halo and
  Chord Lock.
- **Pattern engine:** an arpeggiator, a 16-step sequencer and a rhythmic gate, in time with the song.
- **Effects built in:** drive, lo-fi, ensemble, delay and reverb (with Freeze and Shimmer).
- **Four macros per sound** for quick changes, and an 8-slot modulation matrix for deep ones.
- **14 touch pages** where every control sits in the column of the Q-Link knob that turns it.

## Which MPCs it runs on

NoctoSynth is 64-bit only.

| MPC | Status |
|---|---|
| MPC Live III | **Tested.** NoctoSynth was built and tested on this model |
| MPC XL, MPC One G2, MPC Key 37 G2 | The other second-generation, 64-bit MPCs. Expected to work; not tested |
| MPC Sample | Not supported: it loads effects only, and NoctoSynth is an instrument |
| Older 32-bit MPCs (MPC X, X SE, Live, Live II, One, One+, Key 61, the first Key 37, Force) | Not supported |

**You need:**

- MPC OS **3.10.1 or later**.
- External plugins switched on: **Preferences → Enhancements (Beta) → Enable Enhancements**, and
  **External Plugin Support**.

## Install

1. Download [NoctoSynth-1.0.0-mpc-sdk.zip](https://github.com/DumaDos/NoctoSynth/releases/latest/download/NoctoSynth-1.0.0-mpc-sdk.zip)
   (it is also on the [Releases page](https://github.com/DumaDos/NoctoSynth/releases/latest)) and unzip it on a
   computer.
2. Connect a drive of the MPC to the computer (SD card, USB drive or the internal drive).
3. Make a folder named `VST2 Plugins` at the top of that drive, if it is not there yet.
4. Copy the whole folder `DumaDos - VST - NoctoSynth` into `VST2 Plugins`.
5. Eject the drive, put it back in the MPC and switch on external plugins (see above).
6. On a plugin track, open the plugin list and choose **NoctoSynth** (under DumaDos, with the external
   plugins).

**To update**, replace the whole folder with the new one. Your projects keep their sounds.
**To remove**, delete the folder.

## Quick start

1. Load NoctoSynth on a track. It opens on **MAIN** with the sound *INI Basic*.
2. Turn **Category** to pick a kind of sound and **Patch** to step through the sounds. A sound loads as
   soon as you land on it.
3. Play. Turn **Macro 1–4**: each sound gives them its own names and jobs, such as *M1 Bright* or
   *M3 Space*.
4. Drag a finger over the **Morph pad** to blend the sound's four waves, and turn **Cutoff** to open or
   close it.
5. Press another page key to go deeper. A key with more than one page shows sub-tabs: press it again.
6. Save the project. Everything you changed is saved with it.

## How the sound is made

```
keys or pattern
   ↓
up to 16 voices, each a bank of up to 512 sine partials
(four waves blended, then shaped, scattered and layered) + noise + sub
   ↓
Resonant Halo → Drive → Lo-fi → Ensemble → Delay → Reverb → Cut, Width → Volume
```

- **Partials.** A partial is one sine tone. A wave is a recipe that says how loud and how high each
  partial is. Everything NoctoSynth does to a sound, even its filter, is done by changing the partials.
- **Waves.** Each sound uses four waves, A to D, chosen from 46: 34 fixed waves (saws, squares, organ
  ladders, vowels, bells, bars, metal, FM, chords built into one wave) and 12 moving tables that **Scan**
  sweeps through. **Morph** and **Morph Y** blend the four.
- **Shaping.** Brightness, Odd/Even, Stretch, Shift, Formant, Blur and a filter with six modes change
  the partials directly.
- **Signature layers.**
  - **Orbit** moves the blend between the four waves by itself, in a circle or another path.
  - **Stack and Strum** tune the copies of a note to a chord and spread them in time.
  - **Cloud** breaks the sound into grains, each partial fading in and out on its own clock.
  - **Ascend** makes the sound rise or fall for ever without ever getting higher or lower.
  - **Resonant Halo** is a bank of 24 resonators tuned to a chord, which ring after the notes.
  - **Chord Lock** pulls every overtone towards the nearest tone of a chord.
- **Noise and Sub.** A noise layer (also as a click, clap, rain or dust) and a sine one or two octaves
  below the note.
- **Motion.** Two envelopes, a pitch envelope, two LFOs (with Chaos and Turing shapes), Shimmer, Drift,
  Sweep and Vibrato.
- **Modulation.** Four macros and an 8-slot matrix route sources such as velocity, the mod wheel,
  aftertouch, the envelopes and the LFOs to about 60 destinations.
- **Pattern engine.** Arp, Seq or Gate over 16 steps, locked to the MPC's tempo and song position.
- **Effects.** Drive, Lo-fi, Ensemble, Delay, Reverb, low and high cut, Width and Mono Bass.

## Getting around the screen

The MPC's 8 page keys open 14 pages. A key with more than one page has sub-tabs: press the key again.

| Key | Pages | What is there |
|---|---|---|
| MAIN | MAIN | The sound browser, the macros and the most-used controls |
| SOUND | WAVE, VOICE, SHAPE | The four waves; voices, copies, noise and sub; the spectral shaping and filter |
| NOCTO | NOCTO | The signature layers: Cloud, Ascend, the Halo, Chord Lock |
| ENV | ENV, MOTION | The envelopes; the LFOs and the movement inside the sound |
| MOD | MOD | The macros and the modulation matrix |
| PATTERN | SEQ, STEPS | Arp, Seq and Gate; the 16 steps |
| FX | COLOR, SPACE | Drive, lo-fi, ensemble, tone and width; delay and reverb |
| SETUP | SETUP, FINE | Voices, quality and the load meters; the finer settings |

- **Columns are Q-Link banks.** Every page has four columns. Each column is one bank of the four Q-Link
  knobs, top to bottom, and the names on the screen match the names beside the knobs.
- **Name cards** hold lists (waves, chords, modes): drag up or down on the card, or turn its knob.
- **Knobs, faders and switches** work by touch or by Q-Link.
- **SYNC pills** beside some rates lock that rate to the tempo; the rate then reads as a note length.
- **Dim controls** do nothing at the moment (for example Detune while Ascend is on). They keep their
  place and their value.
- **The top bar** shows the page, the name of the sound and a small live display.
- **Combined knobs.** A few knobs move two or three settings at once to keep the pages simple (for
  example **Rev Space** sets the reverb's size and its length). Their parts can be set one by one on the
  **FINE** page.

The pictures below show NoctoSynth's own part of the screen; the MPC adds its header and page keys around
it.

## The pages, control by control

### MAIN

![MAIN page](images/page-main.png)

| Column | Controls |
|---|---|
| 1 | **Macro 1–4**: four performance knobs. Each sound names them and decides what they change |
| 2 | **Category** narrows the list of sounds (All, or one category). **Patch** picks the sound. **Pattern** switches the pattern engine: Off, Arp, Seq or Gate. **Volume** is the output level |
| 3 | **The Morph pad** blends the four waves: left and right is Morph (A and C to B and D), up and down is Morph Y (A and B to C and D). **Scan** sweeps the wave tables. **Cutoff** opens and closes the filter |
| 4 | **Amp Attack** and **Amp Release**: how fast a note starts and fades. **Halo Mix**: how much the Resonant Halo rings. **Rev Mix**: how much reverb |

### WAVE (SOUND key)

![WAVE page](images/page-wave.png)

| Column | Controls |
|---|---|
| 1 | **Wave A, B, C, D**: the four waves, each from the list of 46 |
| 2 | **The Morph pad** (Morph and Morph Y, as on MAIN). **Scan** moves through the 16 frames of any wave that is a table. **A/B Balance** crosses the waves: the tuning of one with the levels of the other |
| 3 | **Orbit Shape**: Off, Circle, Figure 8, Diamond, Spiral or Wander. The blend point travels that path by itself. **Orbit Rate** is its speed (SYNC locks it to the tempo). **Orbit Size** is how far it travels |
| 4 | **Transpose** in semitones (−48 to +48). **Fine** tuning. **Glide**: the slide time between notes. **Bend Range** of the pitch wheel |

### VOICE (SOUND key)

![VOICE page](images/page-voice.png)

| Column | Controls |
|---|---|
| 1 | **Voice Mode**: Poly, Mono or Legato. **Unison**: 2, 3 or 4 copies of every note. **Stack** tunes those copies to a chord instead (Octaves, Fifths, Minor, Major, Sus2, Sus4, Min7, Maj7, Min9, Maj9, Quartal, Cluster); it needs Unison at 2 or more. **Strum** starts the copies one after another, upwards or downwards |
| 2 | **Detune** spreads the copies in pitch. **Wide** spreads the sound left and right. **Swirl** makes the partials circle between left and right, at **Swirl Rate**; it needs Wide above 0 |
| 3 | **Noise**: the level of the noise layer. **Noise Tone**: dark to bright. **Noise Focus** narrows the noise to one band. **Noise Env** picks its shape in time: Amp (like the note), Env 2, Clap, Rain, Dust or LFO 2 |
| 4 | **Sub Blend**: right of centre adds a sine one octave down, left of centre two octaves down; the centre is off |

### SHAPE (SOUND key)

![SHAPE page](images/page-shape.png)

| Column | Controls |
|---|---|
| 1 | **Brightness** tilts the sound darker or brighter. **Odd/Even** balances the odd and even partials (all odd sounds hollow). **Stretch** pulls the partials apart or together, away from a pure tone. **Shift** moves all partials by the same number of Hz, for metallic tones |
| 2 | **Formant** moves the wave's character up or down without changing the pitch. **Fmt Follow**: how far that character follows the key. **Blur** smooths changes in the spectrum over time (2 ms to 2 s). **Tilt** lets the high partials fade sooner or later than the low ones |
| 3 | **Filter Mode**: Off, LP, HP, BP, Comb, Vowel or Phaser. **Cutoff** and **Resonance**. **Key Track**: how far the filter follows the key |
| 4 | **Bloom**: the partials arrive octave by octave, lows first (up to 4 seconds). Below zero the highs come first |

### NOCTO

![NOCTO page](images/page-nocto.png)

| Column | Controls |
|---|---|
| 1 | **Cloud**: how deeply the sound breaks into grains. **Grain Size**: 10 ms to 1 s. **Scatter** gives every grain its own pitch. **Cloud Tilt** chooses which partials turn into grains: the highs or the lows |
| 2 | **Ascend**: Off, Up or Down, an endless rise or fall. **Ascend Rate**: the time for one octave (fully left stands still; SYNC locks it to the tempo). **Ascend Width**: 2, 3 or 4 layers |
| 3 | **Halo Mix**: how much the resonators ring (0 is off). **Halo Feed**: what goes in: Voices, Noise or Both. **Halo Decay**: the ring time, up to 20 s. **Halo Tone**: dark to bright |
| 4 | **Chord**: the chord for the Halo and Chord Lock: 12 chord shapes or 6 overtone sets (Harmonic, Odd, Bell, Bar, Plate, Glass). **Chord Root**: Follow (the newest note), Low (the lowest held note) or a fixed note. **Chord Lock** pulls the overtones onto the chord. **Halo Width** spreads the ring left and right |

While Ascend is on it uses the copies itself, so Unison, Stack, Strum and Detune rest.

### ENV

![ENV page](images/page-env.png)

| Column | Controls |
|---|---|
| 1 | **The Amp envelope**: Attack, Decay, Sustain, Release, the loudness of a note over time. Drag a point of the curve or turn the knobs |
| 2 | **Env 2**: a second envelope with the same four stages. It is a modulation source (see MOD) and can shape the noise |
| 3 | **Vel Feel**: how much playing harder makes the sound louder and brighter. **PitchEnv Amt** and **PitchEnv Dec**: a pitch drop or rise at the start of each note, and how long it lasts |
| 4 | Live levels of the two envelopes |

### MOTION (ENV key)

![MOTION page](images/page-motion.png)

| Column | Controls |
|---|---|
| 1 | **LFO1 Rate** (SYNC locks it to the tempo). **LFO1 Shape**: Sine, Triangle, Saw Up, Saw Down, Square, S&H, Smooth, Chaos or Turing. **LFO1 Fade**: the time the LFO takes to fade in |
| 2 | The same for **LFO 2** |
| 3 | **Shimmer**: every partial flickers in level on its own. **Drift**: every partial wanders a little in pitch. **Sweep**: a band of louder partials travels up and down the sound. **Vibrato** |
| 4 | **Mutate**: how often the Turing shape rewrites its steps. At 0 it repeats as a fixed loop |

An LFO changes nothing until MOD sends it somewhere.

### MOD

![MOD page](images/page-mod.png)

The right half lists the four macros and the eight matrix slots. Tap a row to choose it; the controls on
the left then show and edit that row.

| Column | Controls |
|---|---|
| 1 | For the chosen macro: **Macro Dest A** and **Macro Amt A**, **Macro Dest B** and **Macro Amt B**. A macro can change two things at once, each by its own amount |
| 2 | For the chosen slot: **Slot Source** (what drives it), **Slot Dest** (what it changes), **Slot Amount** (how far, up or down) and **Slot Via** (a second source that scales it, for example the mod wheel) |
| 3–4 | The list, with a small live meter on each row |

- **Sources:** Velocity, Aftertouch, Mod Wheel, Bend, Key, Env 2, Amp Env, LFO 1, LFO 2, Random, Poly
  Aftertouch, CC74, Macro 1–4, Orbit X, Orbit Y and Step (the level of the pattern step that is playing).
- **Destinations:** about 60, among them Morph, Scan, Cutoff, Brightness, Formant, Pitch, Volume, Noise,
  Cloud, Scatter, Halo Mix, Chord Lock, the LFO rates, the envelope times, Drive, and the delay and
  reverb mixes.

### SEQ (PATTERN key)

![SEQ page](images/page-seq.png)

**Pattern** chooses what the 16 steps do:

- **Arp** plays the keys you hold one after another.
- **Seq** plays every held key on each step, moved by the step's Pitch: one key plays the stored figure,
  a chord plays it as chords.
- **Gate** lets the keys sound as usual and chops them in rhythm. The Halo, the delay and the reverb
  ring on between the chops.

| Column | Controls |
|---|---|
| 1 | **Pattern**: Off, Arp, Seq or Gate. **Pat Rate**: the length of a step, 1/2 to 1/32, with dotted and triplet values. **Pat Length**: how many of the 16 steps are used. **Swing** |
| 2 | **Arp Order**: Up, Down, Up-Down, Down-Up, Played, Random or Chord. **Arp Octaves**: 1 to 4. **Pat Hold** keeps the pattern playing after you let go. **Pat Mutate**: the chance that a step plays a variation (an octave jump, an accent, a skip or a quick repeat); the stored steps never change |
| 3 | **Pat Gate**: the length of each note (in Gate mode, how long the gate stays open). **Pat Smooth**: a glide between steps (in Gate mode, softer edges). **Pat Depth**: how much the step Levels count (in Gate mode, how far the gate closes) |
| 4 | Both step lanes, with the playing step marked |

The pattern follows the song while the MPC plays, and runs at the MPC's tempo while it is stopped.

### STEPS (PATTERN key)

![STEPS page](images/page-steps.png)

Sixteen bars, one per step, in four columns of four. Drag a bar or turn its Q-Link. The **LEVEL / PITCH**
switch at the top chooses what the bars edit:

- **Level**: how hard the step plays, 0 to 100 %. A step at 0 is a rest.
- **Pitch**: semitones added to the step, −24 to +24 (Arp and Seq).

### COLOR (FX key)

![COLOR page](images/page-color.png)

| Column | Controls |
|---|---|
| 1 | **Drive**: the amount. **Drive Type**: Tape, Tube, Hard or Fold. **Drive Tone**. **Drive Mix** |
| 2 | **Crush**: lo-fi, with a lower sample rate, fewer bits and some noise. **Wow/Flutter**: the pitch wobble of a tape |
| 3 | **Ens Mode**: Chorus, Ensemble, Flanger or Dimension. **Ensemble**: the depth. **Ens Mix** |
| 4 | **Cut**: right of centre cuts the lows, left of centre cuts the highs; the centre is off. **Width**: 0 % is mono, 200 % is extra wide. **Mono Bass** keeps the lows in the middle |

### SPACE (FX key)

![SPACE page](images/page-space.png)

| Column | Controls |
|---|---|
| 1 | **Delay Time**. **Delay Fdbk**: how long the echoes repeat. **Delay Mix**. **Delay Duck** turns the echoes down while you play |
| 2 | **Delay Mode**: Ping-pong, Stereo, Tape or Diffuse. **Delay Tone**. **Delay Mod**. **Delay Spread** |
| 3 | **Rev Space**: the size and the length of the reverb together. **Rev Tone**: dark and full to bright and thin. **Rev Mix**. **Rev Shimmer** adds an octave above into the tail |
| 4 | **Pre-delay**: a gap before the reverb starts. **Rev Mod**: slow movement in the tail |

### SETUP

![SETUP page](images/page-setup.png)

| Column | Controls |
|---|---|
| 1 | **Polyphony**: the most voices at once (1 to 16). **Quality**: 64, 128, 256 or 512 partials per voice. **CPU Test** plays 16 test notes (Low x16 or Chord x16) so you can read the load. **Anim Rate**: how often the moving parts of the screen update (Off, 15, 30 or 60 times a second) |
| 2 | Read-outs: **Voices Now**, **DSP Load**, **DSP Peak**, **CPU Total** |
| 3 | Read-outs: **Partials**, **Out Level**, and the version |

### FINE (SETUP key)

![FINE page](images/page-fine.png)

The single parts of the combined knobs, each marked "part of …".

| Column | Controls |
|---|---|
| 1 | **Uni Spread** (part of Wide), **Release Tilt** (part of Tilt), **Env2 Vel** and **Vel>Bright** (parts of Vel Feel) |
| 2 | **Vib Rate** (part of Vibrato), **Sweep Rate** (part of Sweep) |
| 3 | **Bits** and **Lofi Noise** (parts of Crush), **Ens Rate** (part of Ensemble) |
| 4 | **Low Cut** and **High Cut** (parts of Cut), **Rev Decay** (part of Rev Space; the very top is **Freeze**, which holds the reverb for ever), **Rev Low Cut** (part of Rev Tone) |

## The built-in sounds

108 programs: 104 sounds in 13 categories and 4 Init templates to start your own from. Browse them with
**Category** and **Patch** on MAIN.

| Category | Sounds |
|---|---|
| Init (INI) | Basic, Pad, Pattern, Drum |
| Pads (PAD) | Slow Bloom, Midnight Haze, Cathedral Dust, Minor Drift, Velvet Static, Glass Ocean, Ember Field, Low Clouds |
| Soundscapes (SCP) | Night Tide, Deep Hull, Aurora, Underpass, Black Monolith, Rain on Neon, Frozen Lake, Distant City |
| Basses (BAS) | Undertow, Tar Pit, Low Orbit, Velvet Fist, Black Glass, Pulse Engine, Basalt, Fault Line |
| Leads (LED) | Neon Wire, Lantern, Smoke Signal, Mercury, Cold Halo, Razor Fog, Night Cry, Sine Ghost |
| Keys (KEY) | Afterglow, Felt Circuit, Night Bus, Chrome Rain, Sus Chords, Warm Static, Mirage, Iron Bloom |
| Plucks (PLK) | Glint, Thorn, Water Glass, Moth, Rubber Night, Shard, Comb Drop, Rain Code |
| Brass (BRS) | Dusk Brass, Sunken Fanfare, Muted Brass, Octave Swell, Iron Stabs, Night Horns, Distant Signal, Neon Section |
| Strings (STR) | Silk Section, Paper Strings, Breath Strings, Tension Rise, Low Ensemble, High Shimmer, Tremolo Fog, Short Bows |
| Arps (ARP) | Night Drive, Glass Stairs, Pulse Lattice, Falling Stars, Chord Ripples, Random Lights, Slow Motion, Tape Spiral |
| Sequences (SEQ) | Undercurrent, Countdown, Pulse Theory, Surveillance, Dark Ostinato, Glass Clock, Low Pulse, Engine Room |
| Rhythmic / Gate (RHY) | Strobe Pad, Shutter, Breathing Wall, Morse, Tremor, Stutter Haze, Pulse Drone, Scanner |
| FX | Riser, Downlifter, Impact Boom, Sweep Wash, Sonar, Data Stream, Reverse Swell, Signal Lost |
| Percussion (PRC) | Night Kick, Long Boom, Snare Crack, Clap Hall, Hat Tick, Metal Hit, Ritual Tom, Rim Spark |

Every sound has its four macros set up and named, and the sounds answer to the mod wheel, aftertouch and
velocity.
Arps and Rhythmic sounds want held keys; Sequences play their figure from one key.

## Keeping your sounds

- **The project saves everything**: every setting and the Patch shown on MAIN. Reopen the project and the
  sound is the same.
- **To use a sound in other projects**, save it as a plugin preset or keep it in an MPC program.
- **Browsing Category or Patch loads that sound** and replaces edits you have not saved.
- **The built-in sounds cannot be overwritten**, and their numbers never change, so projects stay safe
  after an update.

## CPU and tips

Additive sound takes more processor than a sample. On the MPC Live III a typical sound with 16 voices
playing reads about 8 % **DSP Load** on SETUP; the heaviest sound, with 16 very low notes held, reads
about 15 %. Three of the heaviest sounds ran together on three tracks without dropouts.

If a busy project struggles:

- Lower **Polyphony** (fewer voices) or **Quality** (fewer partials per voice) on SETUP. Both are saved
  with the project and change nothing in the built-in sounds.
- Copies cost the most: Unison, Stack and Ascend each multiply the work.
- Low notes cost more than high notes, because all of their partials can be heard.
- Quality 512 doubles the load of the default, 256.

## Good to know

- NoctoSynth was tested on the MPC Live III only. The screen was checked by touch; turning the pages'
  controls from the hardware Q-Link knobs was last checked on an earlier version.
- Plugins cannot send MIDI to the MPC, so the pattern engine plays NoctoSynth's own voices only.
- Not tried on hardware yet: entering notes with the MPC's step buttons, and Pat Hold from a sustain
  pedal.
- Dragging a point on an envelope curve is coarse; the knobs are finer.
- After an update over the network, switch the track to another plugin and back (or restart the MPC) so
  the new version loads.

## Licence and credits

NoctoSynth is released under the **MIT licence** (see [LICENSE](LICENSE)). © 2026 DumaDos.

**Who made it**

- **Code:** written by Claude, Anthropic's AI model, working in Claude Code. That covers the synth engine,
  the effects, the pattern engine, the screen and the tools.
- **Direction:** DumaDos, who had the idea, steered the work with suggestions along the way, supplied the
  background artwork and the logo, and judged the result by ear on an MPC Live III.

**What it is made from**

All the sound code was written for NoctoSynth from published, textbook descriptions. No third-party DSP
code is used, and nothing is taken from other products. The source code is at
[github.com/DumaDos/NoctoSynth](https://github.com/DumaDos/NoctoSynth), with build notes in `BUILDING.md`.

- **Framework:** built with the MPC Plugin SDK by inMusic Brands, Inc. (MIT licence).
- **Waves:** computed from textbook formulas: Fourier series of the classic waveforms, FM sidebands from
  Bessel functions, modes of ideal bars, membranes and strings. The vowel waves use the formant
  frequencies published by Peterson and Barney (1952).
- **Drive:** antiderivative antialiasing (the Fold wavefolder included), from its published description.
- **Reverb:** a feedback delay network with a Hadamard mixing matrix (Stautner and Puckette, 1982), decay
  and damping filters after Jot and Chaigne (1991) and Schroeder all-pass diffusers. Shimmer is a
  two-grain delay-line pitch shifter.
- **Ensemble and delay:** the textbook modulated-delay circuits. Low Cut, High Cut and Mono Bass use the
  trapezoidal state-variable filter (Zavalishin; Simper's arrangement).
- **LFOs:** the Chaos shape integrates the Lorenz equations (1963); the Turing shape is a loop of random
  steps rewritten by chance.
- **Signature layers:** Ascend is the Shepard–Risset glissando; the Halo is a bank of two-pole resonators;
  the overtone sets use the textbook mode ratios of ideal bars, plates and bells.
- **Pattern engine:** written for NoctoSynth, using the common arpeggiator, step-sequencer and gate
  techniques.
- **Loudness of the built-in sounds:** levelled with a measure that follows ITU-R BS.1770.
- **Artwork:** the backgrounds and the logo are DumaDos's own artwork. The knobs, faders, switches and
  other control graphics are drawn by NoctoSynth's own code, in a colour palette chosen by DumaDos.
- **Font:** text drawn into the images uses Aileron by Sora Sagano (CC0, public domain). Text drawn by the
  MPC uses the MPC's own fonts.
