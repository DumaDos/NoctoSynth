# NoctoSynth preset tools

The built-in programs are data, not code. Each category has one JSON file here (`ini.json`, `pad.json`,
`scp.json`, `bas.json`, `led.json`, `key.json`, `plk.json`, `brs.json`, `str.json`, `arp.json`, `seq.json`,
`rhy.json`, `fx.json` and `prc.json`: all 108 programs since Phase 14). `build_presets.py` turns those files
into the plugin's program table (`src/synth/presets_gen.h`), writes the catalog (`CATALOG.md`), renders
previews, sets the levels and checks every preset. The tools are adapted from SynthSike's; they build the
renderers they need from the plugin's own source, so what they hear is exactly what the MPC plays.

Run everything from the SDK folder (the one that holds `tools/` and `plugins/`):

```
python plugins/NoctoSynth/presets/build_presets.py           # build: presets_gen.h + CATALOG.md
python plugins/NoctoSynth/presets/build_presets.py check     # validate only, write nothing
python plugins/NoctoSynth/presets/build_presets.py render    # preview WAVs + index.html in build/previews/
python plugins/NoctoSynth/presets/build_presets.py level     # set each preset's Volume to the common level
python plugins/NoctoSynth/presets/build_presets.py audit     # the checks of DESIGN 6.1, see below
python plugins/NoctoSynth/presets/build_presets.py fmt       # rewrite the JSON files in the standard layout
python plugins/NoctoSynth/presets/build_presets.py m8check   # clicks, state, loads, automation, browsing
```

Options: `--only TEXT` works on the programs whose name contains TEXT (or one program number);
`--jobs N` sets the number of parallel renders; `m8check --part clicks|state|load|auto|browse` runs one part.
After `build` or `level`, rebuild the plugin (`.\build.ps1 plugins\NoctoSynth`) so it holds the new table.

## Writing a preset

```json
{
  "category": "PAD",
  "presets": [
    {"name": "Slow Bloom",
     "macros": ["Bloom", "Air", "Width", "Dark"],
     "signature": "Bloom + Chord Lock",
     "mw": "Brightness", "at": "Swirl", "vel": "Env 2",
     "note": "What it is, in one line.",
     "params": {"wave_a": "Soft Saw", "bloom": 40, "m1_src": "Mod Wheel", "m1_dst": "Bright", "m1_amt": 50}}
  ]
}
```

- **name**: the program is called `<CODE> <name>` ("PAD Slow Bloom"), 24 characters at most. The code
  is the category's (INI, PAD, SCP, BAS, LED, KEY, PLK, BRS, STR, FX, ARP, SEQ, RHY, PRC); the plugin
  finds a program's category from it.
- **macros**: four names of at most 9 characters. On MAIN they read "M1 Bloom" and so on, and follow
  the program.
- **signature**: the layer or layers the preset is built around (Orbit, Vector, Stack, Strum, Cloud,
  Ascend, Halo, Chord Lock, Chaos, Turing, Rain, Dust, Bloom, Pat Mutate, or a DESIGN recipe such as
  "Melt" or "Endless Bloom"). The audit switches each one off to prove it matters.
- **mw / at / vel**: what the wheel, aftertouch and velocity do, in words, for the catalog.
- **params**: only the parameters that differ from their defaults, by their permanent ids
  (`src/synth/params.h`). Values are plain units (dB, ms, %, Hz); choices take their text ("LP",
  "Mod Wheel", "Circle"). Case, spaces and punctuation are ignored. Presets set parameters 0 to 217 only.
- Optional: `mover` (the main mover, else worked out), `preview` (phrase), `bpm` (default 100), and
  `hold` / `move` (the phrases the audit holds; each category has a sensible default).

Preview phrases: `chords`, `stabs`, `melody`, `bass`, `arp`, `drums`, `swell`, `hold`, `note`, `low`, `repeat`
(the same key 12 times, half a beat apart: shows how one pluck differs from the next; the audit's
held-note movement test says little about a sound that is over in half a second), `slow`
(two chords of 7 s each, the Pads' default) and `long` (one chord held 24 s, the Soundscapes' default, so a
slow sound has time to evolve and is levelled at its loudest moment), `seq` (one key held and moved, C3 for
8 beats, A-flat 2 for 4 and B-flat 2 for 4: a sequence played from one key, the Sequences' default) and
`seqlow` (the same an octave down, for bass lines). The song transport runs at the
preset's tempo, so patterns and synced LFOs play as on the MPC.

## Program numbers are permanent

`program-order.txt` records the order. A build that would move or drop a program stops with an error.
`--allow-rename` renames a program in place (its number stays). `--allow-reorder` lets a whole category
land in front of programs that already exist; use it only before release 1.0.0, while no project can
hold those numbers. DESIGN's category order puts FX before ARP, SEQ and RHY, but the FX came in Phase 14,
after them; they were appended (FX 92 to 99, PRC 100 to 107), so no approved program moved. The
Category list on MAIN keeps DESIGN's order whatever the numbers are. The 4 Init programs are 0 to 3 for
ever, and program 0 must be INI Basic.

## Drums and one-shots

A drum hit on the MPC is usually a short note, and when the note ends the release takes over. Give a
drum (and any one-shot FX) a release as long as its decay, so it sounds the same whatever the note
length (Phase 14). A falling pitch is a positive Pitch Env amount: the note starts that many semitones
above the key and falls back to it.

## The level

`level` renders each preset and sets its Volume so it plays at −20.5 to −18.8 LUFS (ITU-R BS.1770,
momentary maximum) with the peak under −1 dBFS. Volume tops out at +6 dB, so a very quiet sound needs
more level inside the sound itself.

## The audit

`audit` writes `build/previews/audit.txt`. For each preset:

- **MW / AT / Vel**: how much the wheel at 127, aftertouch at 127 and velocity 40 against 127 change the
  sound (mean spectral difference in dB) and the loudness. WEAK under 1.5 dB; LOUD over 6 LU.
- **Move**: on one held note, slow change (the shape between quarter-second windows), fast flicker,
  stereo movement and level swing. STATIC when all four are small.
- **Sig**: the change when the signature layers are switched off. SIG when under 1 dB or unknown.
- **CPU**: an estimate of the Live III's DSP Load and CPU Total with 16 voices, scaled from INI Basic
  (measured 6.0 % / 12 % on the device) by this computer's timing. CPU HIGH over 12 % DSP; OVER over 16 %
  DSP or 70 % total. The estimate errs high: three layers stacked predicted about 15.6 % where the
  device read 12.9 to 14.5 %.
  The audit uses the chord. For the 16 low notes (every partial sounding, the dearest case), run
  `build/presets/preview.exe cpu program=N test=1` and scale from INI Basic the same way (the device
  read 7.5 % / 23 % for a plain saw there).
  With Pattern on, the CPU Test's 16 notes become the pattern's keys: an Arp plays one of them per step
  (so arpeggios measure low, as they play), while the Chord order and Seq play all 16 on every step (the
  dearest case). For a pattern the held note plays the pattern, so the movement figures mostly measure
  its steps; the Phase 13 waves were also measured step by step (level and brightness of every step).
- **LEVEL**: outside the level range or peaking over −1 dBFS.
- **SAME**: two presets of one category with the same main wave, main mover and signature; and pairs
  whose long-term spectra are within 2 dB.

The Init templates get the signature, movement and sameness checks as notes, not flags.

## m8check

`m8check` drives the plugin through its VST entry point like the MPC does and writes
`build/presets/m8check_<part>.txt`:

- **clicks**: changing program mid-chord, a program change cutting its own sound, a Patch load while
  playing, a project load, the pattern started and stopped with the song and switched on and off, a
  program change during a running pattern, Freeze on and off, and a program change while frozen. A
  program with its Pattern on, held through a program change, is judged against its own steps' attacks
  (one may start on the very sample of the change), not only the quiet moment before it.
- **state**: every program saved and restored exactly (parameters 0 to 223); a project load keeping its
  edits and macro names instead of loading the browsed program again; a saved sound loaded into a
  running instance just after Patch was turned (the browse load must not win).
- **load**: construct, prepare and program-change times.
- **auto**: which parameters the MPC can automate, and what a Patch load reports to it.
- **browse**: every category reaches its programs in order with the right Patch text and macro names;
  an empty category shows "(none yet)" and loads nothing; the PRESET field moves Patch and the macro
  names without loading anything again.

## Files

| File | What it is |
|---|---|
| `build_presets.py` | the command line: build, check, render, level, fmt, m8check |
| `audit.py` | the audit |
| `preview.cpp` | the renderer: `preview out.wav program=N phrase= vel= mw= at= bpm= block= sr= p<i>=v`, plus `params`, `programs` and `cpu program=N` (the CPU Test chord; `test=1` plays the 16 low notes instead) |
| `m8check.cpp` | the checks above |
| `*.json` | the presets, one file per category |
| `program-order.txt` | the permanent program numbers (written by the tool) |
| `CATALOG.md` | every preset with its signature, wave, mover, jobs and macros (written by the tool) |
