# The condensed functional UI (DESIGN.md section 5, version 0.6.1): 14 pages on 8 keys.
#
#   python plugins/NoctoSynth/tests/make_ui.py plugins/NoctoSynth/ui.json
#
# This file is the one place the layout is written down. It writes ui.json (which tools/gen_ui.py
# turns into a plain skin of knobs, faders and switches on a 4 x 4 grid), and postbuild.py imports it
# to put the pages on their keys, to give each control its look, to add the pieces gen_ui cannot make
# (the XY pad, the envelope curves, the MOD list, the step bars, the sync pills), and to check the
# built skin against it.
#
# Rules from the design and from the device (DESIGN.md 5.1-5.3):
#   - a column is one Q-Link bank, read top to bottom; every name below is an exact parameter name,
#     and that name is the caption on screen and in the Q-Link sidebar;
#   - a page shows a parameter once; a combined knob (Wide, Tilt, Crush ...) stands for two or three
#     sound parameters, listed in VIA (src/synth/helpers.h says what each one does);
#   - looks: lists are name cards (the MPC's pop-up menus draw no text), 2 to 4 choices are segment
#     switches, levels and mixes are faders, the four macros are rings, secondary controls are small
#     knobs, everything else is a knob;
#   - a column given over to a display is None: its knob bank stays unassigned.
import io
import json
import sys

K = lambda p: ("knob", p)          # knob
B = lambda p: ("bi", p)            # knob, centred on zero
k = lambda p: ("small", p)         # small knob: a secondary control
b = lambda p: ("smallbi", p)       # small knob, centred on zero
F = lambda p: ("fader", p)         # level or mix
S = lambda p: ("switch", p)        # 2 to 4 choices (a bool is a toggle)
C = lambda p: ("card", p)          # name card: a list, shown as the chosen name
R = lambda p: ("ring", p)          # macro ring
X = lambda p: ("part", p)          # drawn by a larger piece (XY pad, envelope curve, step bars)
E = "empty"

# What tools/gen_ui.py draws for each look before postbuild.py restyles it.
BASE = {"knob": ("knob", None), "bi": ("knob", "bipolar"), "small": ("knob", None), "smallbi": ("knob", "bipolar"),
        "fader": ("fader", None), "switch": ("switch", None), "card": ("knob", None), "ring": ("knob", None)}

# The 8 keys and their sub-tabs, in order (DESIGN.md 5.2). Tab names are at most 8 characters.
KEYS = [
    ("MAIN", ["MAIN"]),
    ("SOUND", ["WAVE", "VOICE", "SHAPE"]),
    ("NOCTO", ["NOCTO"]),
    ("ENV", ["ENV", "MOTION"]),
    ("MOD", ["MOD"]),
    ("PATTERN", ["SEQ", "STEPS"]),
    ("FX", ["COLOR", "SPACE"]),
    ("SETUP", ["SETUP", "FINE"]),
]

AMP = ["Amp Attack", "Amp Decay", "Amp Sustain", "Amp Release"]
ENV2 = ["Env2 Attack", "Env2 Decay", "Env2 Sustain", "Env2 Release"]

# Each page: four columns, left to right, each read top to bottom (DESIGN.md 5.2, the column table).
PAGES = {
    "MAIN":   [[R("Macro 1"), R("Macro 2"), R("Macro 3"), R("Macro 4")],
               [C("Category"), C("Patch"), S("Pattern"), F("Volume")],
               [X("Morph"), X("Morph Y"), K("Scan"), K("Cutoff")],
               [F("Amp Attack"), F("Amp Release"), F("Halo Mix"), F("Rev Mix")]],
    "WAVE":   [[C("Wave A"), C("Wave B"), C("Wave C"), C("Wave D")],
               [X("Morph"), X("Morph Y"), K("Scan"), B("A/B Balance")],
               [C("Orbit Shape"), K("Orbit Rate"), K("Orbit Size"), E],
               [B("Transpose"), b("Fine"), k("Glide"), k("Bend Range")]],
    "VOICE":  [[S("Voice Mode"), S("Unison"), C("Stack"), b("Strum")],
               [K("Detune"), K("Wide"), K("Swirl"), k("Swirl Rate")],
               [F("Noise"), B("Noise Tone"), k("Noise Focus"), C("Noise Env")],
               [B("Sub Blend"), E, E, E]],
    "SHAPE":  [[B("Brightness"), B("Odd/Even"), B("Stretch"), B("Shift")],
               [B("Formant"), k("Fmt Follow"), K("Blur"), B("Tilt")],
               [C("Filter Mode"), K("Cutoff"), K("Resonance"), k("Key Track")],
               [B("Bloom"), E, E, E]],
    "NOCTO":  [[K("Cloud"), K("Grain Size"), K("Scatter"), B("Cloud Tilt")],
               [S("Ascend"), K("Ascend Rate"), S("Ascend Width"), E],
               [F("Halo Mix"), S("Halo Feed"), K("Halo Decay"), B("Halo Tone")],
               [C("Chord"), C("Chord Root"), K("Chord Lock"), k("Halo Width")]],
    "ENV":    [[X(n) for n in AMP],
               [X(n) for n in ENV2],
               [K("Vel Feel"), B("PitchEnv Amt"), K("PitchEnv Dec"), E],
               None],                                                    # the two envelopes' live levels
    "MOTION": [[K("LFO1 Rate"), C("LFO1 Shape"), k("LFO1 Fade"), E],
               [K("LFO2 Rate"), C("LFO2 Shape"), k("LFO2 Fade"), E],
               [K("Shimmer"), K("Drift"), K("Sweep"), K("Vibrato")],
               [K("Mutate"), E, E, E]],
    "MOD":    [[C("Macro Dest A"), B("Macro Amt A"), C("Macro Dest B"), B("Macro Amt B")],
               [C("Slot Source"), C("Slot Dest"), B("Slot Amount"), C("Slot Via")],
               None, None],                                              # the list of 4 macros and 8 slots
    "SEQ":    [[S("Pattern"), C("Pat Rate"), K("Pat Length"), K("Swing")],
               [C("Arp Order"), K("Arp Octaves"), S("Pat Hold"), K("Pat Mutate")],
               [K("Pat Gate"), k("Pat Smooth"), K("Pat Depth"), E],
               None],                                                    # the pattern at a glance
    "STEPS":  [[X("Step %d" % n) for n in range(a, a + 4)] for a in (1, 5, 9, 13)],
    "COLOR":  [[K("Drive"), S("Drive Type"), B("Drive Tone"), F("Drive Mix")],
               [K("Crush"), k("Wow/Flutter"), E, E],
               [S("Ens Mode"), K("Ensemble"), F("Ens Mix"), E],
               [B("Cut"), K("Width"), k("Mono Bass"), E]],
    "SPACE":  [[C("Delay Time"), K("Delay Fdbk"), F("Delay Mix"), k("Delay Duck")],
               [S("Delay Mode"), B("Delay Tone"), k("Delay Mod"), k("Delay Spread")],
               [K("Rev Space"), B("Rev Tone"), F("Rev Mix"), K("Rev Shimmer")],
               [k("Pre-delay"), k("Rev Mod"), E, E]],
    "SETUP":  [[K("Polyphony"), S("Quality"), S("CPU Test"), S("Anim Rate")],
               None, None, None],                                        # read-outs, the version and the logo
    # FINE: the second and third parts of the combined knobs, each on its own (the first part of each
    # is the combined knob itself). Column 1 Wide / Tilt / Vel Feel, 2 Vibrato / Sweep, 3 Crush /
    # Ensemble, 4 Cut / Rev Space / Rev Tone.
    "FINE":   [[K("Uni Spread"), B("Release Tilt"), K("Env2 Vel"), K("Vel>Bright")],
               [K("Vib Rate"), K("Sweep Rate"), E, E],
               [K("Bits"), K("Lofi Noise"), K("Ens Rate"), E],
               [K("Low Cut"), K("High Cut"), K("Rev Decay"), K("Rev Low Cut")]],
}

# The larger pieces. Their cells are the X(...) entries above.
#   PADS    one XY pad over two rows of a column: Morph left to right, Morph Y bottom to top
#   ENVS    one envelope curve (drag the points) over a column, the four values in cells under it
#   PILLS   a small Sync button inside the slot of the rate it belongs to (touch only)
PADS = {"MAIN": (2, 0, "Morph", "Morph Y"), "WAVE": (1, 0, "Morph", "Morph Y")}
ENVS = {"ENV": [(0, "AMP", AMP), (1, "ENV 2", ENV2)]}
PILLS = [("WAVE", "Orbit Rate", "Orbit Sync"), ("NOCTO", "Ascend Rate", "Ascend Sync"),
         ("MOTION", "LFO1 Rate", "LFO1 Sync"), ("MOTION", "LFO2 Rate", "LFO2 Sync")]

# Sound parameters with no control of their own: each is reached through the control named here
# (src/synth/helpers.h). The first part of a combined knob is fully reachable through that knob; the
# macro routes and matrix slots through the MOD list's editor; the step values through the bars.
VIA = {"Octave": "Transpose", "Semitone": "Transpose", "Sub": "Sub Blend", "Sub Octave": "Sub Blend",
       "Spread": "Wide", "Decay Tilt": "Tilt", "Amp Velocity": "Vel Feel", "Vib Depth": "Vibrato",
       "Sweep Depth": "Sweep", "Sample Rate": "Crush", "Ens Depth": "Ensemble", "Rev Size": "Rev Space",
       "Rev Damp": "Rev Tone"}
for _m in range(1, 5):
    for _f, _ed in (("Dest A", "Macro Dest A"), ("Amt A", "Macro Amt A"), ("Dest B", "Macro Dest B"), ("Amt B", "Macro Amt B")):
        VIA["M%d %s" % (_m, _f)] = _ed
for _s in range(1, 9):
    for _f, _ed in (("Source", "Slot Source"), ("Dest", "Slot Dest"), ("Amount", "Slot Amount"), ("Via", "Slot Via")):
        VIA["Mod %d %s" % (_s, _f)] = _ed
for _n in range(1, 17):
    VIA["Level %d" % _n] = "Step %d" % _n
    VIA["Pitch %d" % _n] = "Step %d" % _n

# Resting controls (DESIGN.md 5.2): dimmed, in place, while their layer does not use them.
# (page, control, condition parameter, the condition's choice indices that make it rest)
RESTING = [
    ("VOICE", "Unison", "Ascend", (1, 2)),         # Ascend Up / Down: the copies are its layers
    ("VOICE", "Stack", "Ascend", (1, 2)),
    ("VOICE", "Detune", "Ascend", (1, 2)),
    ("WAVE", "Orbit Rate", "Orbit Shape", (0,)),   # Orbit Shape Off
    ("WAVE", "Orbit Sync", "Orbit Shape", (0,)),
    ("WAVE", "Orbit Size", "Orbit Shape", (0,)),
]

# Program-mode Q-Links (DESIGN.md 5.1): the 16 most-used parameters, in four banks (columns).
PROGRAM_BANKS = [["Macro 1", "Macro 2", "Macro 3", "Macro 4"],
                 ["Morph", "Morph Y", "Scan", "Cutoff"],
                 ["Brightness", "Cloud", "Halo Mix", "Volume"],
                 ["Amp Attack", "Amp Release", "Delay Mix", "Rev Mix"]]

# Page backgrounds: one PNG per page in assets/, made by art/make_art.py from the artwork in
# art/source/ (ART says which artwork lies behind which page).
ART = {"MAIN": "background MAIN.jpg", "WAVE": "background MAIN.jpg", "VOICE": "background MAIN.jpg",
       "SHAPE": "background MAIN.jpg", "NOCTO": "background 2.jpg", "ENV": "background 4.jpg",
       "MOTION": "background 4.jpg", "MOD": "background 3.jpg", "SEQ": "background 4.jpg",
       "STEPS": "background 4.jpg", "COLOR": "background 2.jpg", "SPACE": "background 3.jpg",
       "SETUP": "background 4.jpg", "FINE": "background 4.jpg"}
BACKS = {page: "bg_%s.png" % page.lower() for page in ART}


def page_order():
    """The pages in key order: [(page name, key index, sub-tab index, key name)]."""
    return [(page, ki, si, key) for ki, (key, subs) in enumerate(KEYS) for si, page in enumerate(subs)]


def cells(page):
    """The page as cells: cells[c][r] = (look, parameter name) or None (empty slot or display column)."""
    return [[None] * 4 if col is None else [None if x == E else x for x in col] for col in PAGES[page]]


def grid(page):
    """The page as names: grid[c][r] = parameter name or None. The Q-Link knob at (c, r) turns it."""
    return [[None if x is None else x[1] for x in col] for col in cells(page)]


def main(path):
    order = page_order()
    assert sorted(p for p, _, _, _ in order) == sorted(PAGES), "every page sits on exactly one key"
    import ui_theme as T                                                 # the palette (DESIGN.md 5.5)
    out = {"kit": {"theme": "cyan", "accent": T.argb(T.main(T.DEFAULT))}, "qlinkGroups": "columns", "pages": [],
           "style": {"background": T.argb(T.NIGHT), "text": T.argb(T.TEXT), "muted": T.argb(T.LABEL)}}
    shown = 0
    for name, _ki, _si, _key in order:
        assert len(name) <= 8, "tab name %r is longer than 8 characters" % name
        cols = cells(name)
        assert len(cols) == 4 and all(len(c) == 4 for c in cols), name
        controls = []
        for r in range(4):                                               # reading order: row by row
            for c in range(4):
                cell = cols[c][r]
                shown += 0 if cell is None else 1
                if cell is None or cell[0] == "part":
                    controls.append(E)                                   # postbuild.py draws the parts
                    continue
                widget, polarity = BASE[cell[0]]
                ctl = {"param": cell[1], "widget": widget}
                if polarity:
                    ctl["polarity"] = polarity
                if widget == "switch":
                    ctl["overlay"] = "knob"                              # no menu (it draws no text on the device)
                controls.append(ctl)
        while controls and controls[-1] == E:
            controls.pop()
        out["pages"].append({"name": name, "background": BACKS[name], "controls": controls})
    io.open(path, "w", encoding="utf-8", newline="\n").write(json.dumps(out, indent=2) + "\n")
    print("pages: %d on %d keys, %d controls on the Q-Link grid, %d sync pills" % (len(out["pages"]), len(KEYS), shown, len(PILLS)))


if __name__ == "__main__":
    main(sys.argv[1])
