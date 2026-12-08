# The larger pieces of the condensed screen, which tools/gen_ui.py cannot generate. Each function adds
# entries to one tab of TUI.json; tests/make_ui.py says where they go.
#
#   pills       the Sync buttons inside their rates' slots (touch only)
#   pads        the XY pad: Morph left to right, Morph Y bottom to top (MAIN, WAVE)
#   envelopes   ENV: one curve per envelope (drag its points), the four values in cells under it
#               (tap a cell for the Q-Link knob, double-tap it for the full-screen editor), and the
#               two envelopes' live levels
#   mod_list    MOD: the 4 macros and 8 matrix slots as rows; tapping a row chooses it for the
#               editor's knobs (Edit Macro / Edit Slot)
#   steps       STEPS: 16 bars with a Level / Pitch switch, the step cursor, both lanes in small
#   seq_view    SEQ: the pattern at a glance
#   fine_notes  FINE: which combined knob each control belongs to
#   header      the band above the grid on every page; setup: SETUP's read-outs and version
#
# What the Live III is known to do (SynthSike M1-M5, MPC OS 3.10.1.12): XYPad, Envelope (dragging a
# point edits its parameter), EnvelopeOverlay, Meter, film-strip Images, Name / Value / Text labels,
# Button groups, IndexedEnabling / RangedEnabling. A label drawn over a button swallows its taps, so
# here text always sits under the button or the knob that should take the touch, never over it.
import copy

from ui_json import (Obj, ACCENT, WHITE, MUTED, CENTRED, RIGHT, SLOT_X, SLOT_Y, SLOT_W, SLOT_H, handle, entry, def_entry,
                     label, image, strip, meter, envelope_data, children_of, cname, ctype, bound_param, slot_cell,
                     defs_by_key, add_def, set_key, get, enabling)
from ui_looks import bar_x, BAR_W, BAR_H, PILL_W, PILL_H, ROW_W, ROW_H, ROW_STEP, PAD_W, PAD_H, CELL_W, CELL_H, LANE_W, LANE_H, GLOW_FRAMES
import ui_theme as T
import ui_anim
import make_ui as U

MARKER = "nocto header key"
HEADER_Y = 4
DISPLAY_X = 985                      # the header's live display: x 985 .. 1258
PILL_AT = (208, 64)                  # in its rate's slot
BARS_Y = 130                         # STEPS: the bars' top (name 22, bar 233, value 26); low enough to clear the Q badge
BARS_RECT = "13 98 298 323"          # STEPS: the Q-Link rectangle of a column encloses its four bars and their lights
LIST_X = SLOT_X[2]                   # MOD: the list fills columns 3 and 4
MACRO_Y, SLOT_ROWS_Y = 70, 266

# The small live display in each page's header: "spectrum", "steps", or a list of (caption, read-out).
HEADER_DISPLAY = {
    "MAIN": "spectrum", "VOICE": "spectrum", "SHAPE": "spectrum",
    "WAVE": [("X", "Morph Now"), ("Y", "Morph Y Now"), ("SCAN", "Scan Now")],
    "NOCTO": [("CLOUD", "Cloud Now"), ("ASCEND", "Ascend Now"), ("HALO", "Halo Now")],
    "ENV": [("AMP", "Amp Env Now"), ("ENV 2", "Env2 Now")],
    "MOTION": [("LFO 1", "LFO1 Now"), ("LFO 2", "LFO2 Now"), ("SWIRL", "Swirl Now")],
    "MOD": [("M1", "Macro 1"), ("M2", "Macro 2"), ("M3", "Macro 3"), ("M4", "Macro 4")],
    "SEQ": "steps", "STEPS": "steps",
    "COLOR": [("OUT", "Out Level"), ("DELAY", "Delay Now"), ("REVERB", "Reverb Now")],
    "SPACE": [("OUT", "Out Level"), ("DELAY", "Delay Now"), ("REVERB", "Reverb Now")],
    "SETUP": [("OUT", "Out Level")],
    "FINE": [("OUT", "Out Level"), ("DELAY", "Delay Now"), ("REVERB", "Reverb Now")],
}
BIPOLAR_READOUTS = {"Mod %d Now" % n for n in range(1, 9)} | {"LFO1 Now", "LFO2 Now"}
# SETUP's display columns: (column, row, read-out); the version text and the logo fill the rest.
SETUP_READOUTS = [(1, 0, "Voices Now"), (1, 1, "DSP Load"), (1, 2, "DSP Peak"), (1, 3, "CPU Total"),
                  (2, 0, "Partials"), (2, 1, "Out Level")]
# FINE: the combined knob each control is a part of.
FINE_NOTES = {"Uni Spread": "Wide", "Release Tilt": "Tilt", "Env2 Vel": "Vel Feel", "Vel>Bright": "Vel Feel",
              "Vib Rate": "Vibrato", "Sweep Rate": "Sweep", "Bits": "Crush", "Lofi Noise": "Crush", "Ens Rate": "Ensemble",
              "Low Cut": "Cut", "High Cut": "Cut", "Rev Decay": "Rev Space", "Rev Low Cut": "Rev Tone"}


def by_name(tabs):
    return {get(t, "tabName"): t for t in tabs}


def add_pills(tabs, P):
    """A Sync pill in the slot of its rate; the rate's value text makes room for it."""
    pages = by_name(tabs)
    for page, rate, sync in U.PILLS:
        ch = children_of(pages[page])
        hits = [i for i, e in enumerate(ch) if cname(e) == rate and bound_param(e) is not None and slot_cell(e)]
        if len(hits) != 1 or ctype(ch[hits[0]]) != "knobUni":
            raise SystemExit("postbuild: %s: the pill of %r needs exactly one plain knob for %r" % (page, sync, rate))
        slot = ch[hits[0]]
        set_key(get(slot, "componentData"), "type", "knobUni pill")
        c, r = slot_cell(slot)
        ch.insert(hits[0] + 1, def_entry(sync, "pill", P(sync), "%d %d %d %d" % (SLOT_X[c] + PILL_AT[0], SLOT_Y[r] + PILL_AT[1], PILL_W, PILL_H),
                                         focus="No"))
    print("postbuild: %d sync pills (%s)" % (len(U.PILLS), ", ".join(s for _p, _r, s in U.PILLS)))


def add_pads(tabs, P):
    """The XY pad over two rows of a column; its two captions and values in a strip under it."""
    pages = by_name(tabs)
    for page, (c, r, xname, yname) in U.PADS.items():
        ch = children_of(pages[page])
        x, y = SLOT_X[c], SLOT_Y[r]
        hx, hy = handle(P(xname)), handle(P(yname))
        ch.append(image("nocto pad panel", "nx_pad.png", "%d %d %d %d" % (x, y, PAD_W, PAD_H)))
        ty = y + PAD_H + 6                                             # the caption strip: 34 px, ending with the second slot
        ch.append(label("nocto pad x name", "Name", hx, "%d %d 62 34" % (x + 6, ty), 19, MUTED))
        ch.append(label("nocto pad x value", "Value", hx, "%d %d 62 34" % (x + 68, ty), 21, WHITE))
        ch.append(label("nocto pad y name", "Name", hy, "%d %d 80 34" % (x + 138, ty), 19, MUTED))
        ch.append(label("nocto pad y value", "Value", hy, "%d %d 58 34" % (x + 218, ty), 21, WHITE))
        ch.extend(ui_anim.orbit_lines(page, x, y, P))                 # the orbit's point, under the pad
        ch.append(entry("nocto pad", "XYPad", Obj([("version", 1), ("xPositionHandle", hx), ("yPositionHandle", hy),
                                                   ("image", "nx_puck.png")]), "%d %d %d %d" % (x, y, PAD_W, PAD_H)))
    print("postbuild: XY pad (Morph x Morph Y) on %s" % ", ".join(U.PADS))


def add_envelopes(page_data, tabs, P):
    """ENV: per envelope a curve, four value cells, and the full-screen editor behind a double tap."""
    pages = by_name(tabs)
    have = defs_by_key(page_data)
    for page, envs in U.ENVS.items():
        ch = children_of(pages[page])
        for c, title, names in envs:
            which = "amp" if title == "AMP" else "env2"
            handles = [handle(P(n)) for n in names]
            key = "env overlay %s" % which
            if key not in have:                                       # as SynthSike: the knob overlay with the widget swapped
                ov = copy.deepcopy(have["knob overlay"])
                set_key(ov, "key", key)
                cd = get(get(get(ov, "value"), "componentsData")[0], "componentData")
                set_key(cd, "type", "EnvelopeOverlay")
                set_key(cd, "data", envelope_data(title, handles, overlay=True, accent=T.PAGE_ACCENT[page]))
                add_def(page_data, ov)
                have[key] = ov
            x = SLOT_X[c]
            ch.append(entry("nocto envelope %s" % which, "Envelope", envelope_data(title, handles, accent=T.PAGE_ACCENT[page]), "%d %d %d 330" % (x, SLOT_Y[0], SLOT_W)))
            for i, n in enumerate(names):                              # A D over S R
                cx, cy = x + (i % 2) * (CELL_W + 8), 392 + (i // 2) * (CELL_H + 8)
                ch.append(def_entry(n, "env cell %s" % which, P(n), "%d %d %d %d" % (cx, cy, CELL_W, CELL_H)))
        # the two envelopes as they move, in the display column
        x = SLOT_X[3]
        for i, (cap, ro) in enumerate((("AMP", "Amp Env Now"), ("ENV 2", "Env2 Now"))):
            mx = x + 50 + i * 124
            ch.append(label("nocto env live cap %d" % i, "Text", handle(P(ro)), "%d 60 114 30" % (mx - 30, ), 18, MUTED, cap, CENTRED))
            ch.append(meter("nocto env live %d" % i, "%d 100 54 380" % mx, handle(P(ro)), "nx_tall_off.png", "nx_tall_on.png"))
            ch.append(label("nocto env live value %d" % i, "Value", handle(P(ro)), "%d 490 114 30" % (mx - 30, ), 18, MUTED, None, CENTRED))
    print("postbuild: envelope curves, value cells and live levels on ENV")


def add_mod_list(tabs, P):
    """MOD: 4 macro rows and 8 slot rows. The text lies under the row buttons, which are nearly clear."""
    ch = children_of(by_name(tabs)["MOD"])
    x = LIST_X
    any_h = handle(P("Edit Macro"))
    head = lambda name, text, lx, ly, w: label(name, "Text", any_h, "%d %d %d 22" % (lx, ly, w), 14, MUTED, text)
    for text, dx, w in (("MACRO", 14, 120), ("DEST A", 152, 120), ("AMOUNT", 276, 70), ("DEST B", 356, 120), ("AMOUNT", 480, 70)):
        ch.append(head("nocto list head m %d" % dx, text, x + dx, MACRO_Y - 24, w))
    for m in range(4):
        y = MACRO_Y + m * ROW_STEP
        base = P("M%d Dest A" % (m + 1))
        ch.append(label("nocto macro %d name" % m, "Name", handle(P("Macro %d" % (m + 1))), "%d %d 134 %d" % (x + 14, y, ROW_H), 19, WHITE))
        for f, (dx, w, col, just) in enumerate(((152, 120, WHITE, "left verticallyCentred"), (276, 62, MUTED, RIGHT),
                                                (356, 120, WHITE, "left verticallyCentred"), (480, 62, MUTED, RIGHT))):
            ch.append(label("nocto macro %d field %d" % (m, f), "Value", handle(base + f), "%d %d %d %d" % (x + dx, y, w, ROW_H), 19, col, None, just))
        ch.append(meter("nocto macro %d level" % m, "%d %d 12 26" % (x + 572, y + 6), handle(P("Macro %d" % (m + 1))), "nm_bar_off.png", "nm_bar_on.png"))
    ch.append(def_entry("Edit Macro", "mod rows 4", P("Edit Macro"), "%d %d %d %d" % (x, MACRO_Y, ROW_W, 4 * ROW_STEP), focus="No"))
    for text, dx, w in (("SLOT", 14, 40), ("SOURCE", 44, 110), ("DEST", 186, 120), ("AMOUNT", 310, 70), ("VIA", 432, 110)):
        ch.append(head("nocto list head s %d" % dx, text, x + dx, SLOT_ROWS_Y - 24, w))
    for s in range(8):
        y = SLOT_ROWS_Y + s * ROW_STEP
        base = P("Mod %d Source" % (s + 1))
        ch.append(label("nocto slot %d number" % s, "Text", any_h, "%d %d 24 %d" % (x + 14, y, ROW_H), 19, MUTED, str(s + 1)))
        ch.append(label("nocto slot %d source" % s, "Value", handle(base), "%d %d 116 %d" % (x + 44, y, ROW_H), 19, WHITE))
        ch.append(label("nocto slot %d arrow" % s, "Text", any_h, "%d %d 18 %d" % (x + 164, y, ROW_H), 19, MUTED, ">"))
        ch.append(label("nocto slot %d dest" % s, "Value", handle(base + 1), "%d %d 120 %d" % (x + 186, y, ROW_H), 19, WHITE))
        ch.append(label("nocto slot %d amount" % s, "Value", handle(base + 2), "%d %d 62 %d" % (x + 310, y, ROW_H), 19, MUTED, None, RIGHT))
        ch.append(label("nocto slot %d via word" % s, "Text", any_h, "%d %d 30 %d" % (x + 394, y, ROW_H), 16, MUTED, "via"))
        ch.append(label("nocto slot %d via" % s, "Value", handle(base + 3), "%d %d 118 %d" % (x + 432, y, ROW_H), 19, WHITE))
        ch.append(meter("nocto slot %d now" % s, "%d %d 12 26" % (x + 572, y + 6), handle(P("Mod %d Now" % (s + 1))),
                        "nm_bar_off.png", "nm_bar_on.png", "UpDown"))
    ch.append(def_entry("Edit Slot", "mod rows 8", P("Edit Slot"), "%d %d %d %d" % (x, SLOT_ROWS_Y, ROW_W, 8 * ROW_STEP), focus="No"))
    print("postbuild: MOD list: 4 macro rows and 8 slot rows choose what the editor's 8 knobs edit")


def add_steps(tabs, P):
    """STEPS: the lane switch, the cursor, 16 bars (a Level set and a Pitch set, one shown), both lanes in small."""
    t = by_name(tabs)["STEPS"]
    ch = children_of(t)
    lane = P("Step Lane")
    any_h = handle(lane)
    ch.append(def_entry("Step Lane", "lane switch", lane, "%d 40 %d %d" % (SLOT_X[0], 2 * LANE_W + 4, LANE_H), focus="No"))
    ch.append(label("nocto steps hint", "Text", any_h, "%d 40 520 %d" % (SLOT_X[0] + 2 * LANE_W + 24, LANE_H), 17, MUTED,
                    "the bars edit this lane; both lanes show below"))
    for c in range(4):                                                 # one strip per column, so each stays inside its rectangle
        ch.append(strip("nocto steps cursor %d" % c, "nx_cursor_%d.png" % c, GLOW_FRAMES, handle(P("Step Glow")), "%d 108 %d 8" % (SLOT_X[c], SLOT_W)))
    h = 22 + BAR_H + 26
    for i in range(16):
        p = P("Step %d" % (i + 1))
        for key, choice in (("bar level", 0), ("bar pitch", 1)):
            ch.append(def_entry("Step %d" % (i + 1), key, p, "%d %d %d %d" % (bar_x(i), BARS_Y, BAR_W, h),
                                invalidating=[enabling([choice], 2, any_h)]))
    for cap, y in (("LEVEL", 424), ("PITCH", 488)):
        ch.append(label("nocto steps cap %s" % cap, "Text", any_h, "%d %d 120 20" % (SLOT_X[0], y), 14, MUTED, cap))
    for i in range(16):
        x = bar_x(i) + 14
        ch.append(meter("nocto steps level %d" % (i + 1), "%d 444 34 40" % x, handle(P("Level %d" % (i + 1))), "nx_mini_off.png", "nx_mini_on.png"))
        ch.append(meter("nocto steps pitch %d" % (i + 1), "%d 508 34 56" % x, handle(P("Pitch %d" % (i + 1))), "nx_minip_off.png", "nx_minip_on.png", "UpDown"))
        ch.append(label("nocto steps pitch text %d" % (i + 1), "Value", handle(P("Pitch %d" % (i + 1))), "%d 566 %d 24" % (bar_x(i), BAR_W), 15, MUTED, None, CENTRED))
    set_key(t, "qlinkBoundsData", [BARS_RECT.replace("13 ", "%d " % (SLOT_X[c] - 10), 1) for c in range(4)])
    print("postbuild: STEPS: 16 bars with a Level / Pitch switch, the step cursor and both lanes in small")


def add_seq_view(tabs, P):
    """SEQ's display column: the running step, the 16 levels and the 16 pitches."""
    ch = children_of(by_name(tabs)["SEQ"])
    x = SLOT_X[3] + 11
    any_h = handle(P("Step Now"))
    ch.append(label("nocto seq cap level", "Text", any_h, "%d 48 200 22" % x, 15, MUTED, "LEVEL  1 - 16"))
    ch.append(strip("nocto seq cursor", "nm_step_cursor.png", GLOW_FRAMES, handle(P("Step Glow")), "%d 76 256 10" % x))
    for i in range(16):
        ch.append(meter("nocto seq level %d" % (i + 1), "%d 92 12 100" % (x + 16 * i), handle(P("Level %d" % (i + 1))), "nx_lv_off.png", "nx_lv_on.png"))
    ch.append(label("nocto seq cap pitch", "Text", any_h, "%d 212 200 22" % x, 15, MUTED, "PITCH"))
    for i in range(16):
        ch.append(meter("nocto seq pitch %d" % (i + 1), "%d 240 12 100" % (x + 16 * i), handle(P("Pitch %d" % (i + 1))), "nx_lv_off.png", "nx_lv_on.png", "UpDown"))
    ch.append(label("nocto seq hint", "Text", any_h, "%d 356 256 44" % x, 16, MUTED, "edit the steps on the STEPS page"))


def add_fine_notes(tabs, P):
    """FINE: under each control, the combined knob it is a part of."""
    t = by_name(tabs)["FINE"]
    ch = children_of(t)
    any_h = handle(P("Volume"))
    grid = U.grid("FINE")
    for c in range(4):
        for r in range(4):
            name = grid[c][r]
            if name in FINE_NOTES:
                ch.append(label("nocto fine note %d %d" % (c, r), "Text", any_h, "%d %d 160 18" % (SLOT_X[c] + 110, SLOT_Y[r] + 89),
                                15, MUTED, "part of %s" % FINE_NOTES[name]))


def add_header(tab, page, key, subs, P):
    """The band above the grid: key, sub-tabs, patch name, live display."""
    ch = children_of(tab)
    any_h = handle(P("Volume"))                       # a Text label needs a real handle to draw (SynthSike M1)
    if page == T.SIGNATURE:                           # the signature page: its name large and gold, beside the crescent
        ch.append(label(MARKER, "Text", any_h, "50 1 104 30", 27, T.argb(T.GOLD), key, style="SemiBold"))
        ch.append(label("nocto header sub 0", "Text", any_h, "166 %d 300 28" % HEADER_Y, 16, T.argb(T.ACCENTS["ember"][2]),
                        "THE SIGNATURE LAYERS", style="SemiBold"))
    else:
        ch.append(label(MARKER, "Text", any_h, "22 %d 128 28" % HEADER_Y, 21, T.argb(T.main(T.PAGE_ACCENT[page])), key, style="SemiBold"))
        for i, s in enumerate(subs):
            here = s == page
            ch.append(label("nocto header sub %d" % i, "Text", any_h, "%d %d 112 28" % (150 + 118 * i, HEADER_Y),
                            20, WHITE if here else MUTED, s, style="SemiBold" if here else "Regular"))
    ch.append(label("nocto header patch", "Value", handle(P("Patch")), "520 %d 440 28" % HEADER_Y, 20, WHITE, justification=RIGHT))
    disp = HEADER_DISPLAY[page]
    if disp == "spectrum":
        if page == "MAIN":
            ch.append(meter("nocto header out", "985 5 8 26", handle(P("Out Level")), "nm_bar_off.png", "nm_bar_on.png"))
        for b in range(16):
            ch.append(meter("nocto header band %d" % (b + 1), "%d 5 12 26" % (1004 + 16 * b),
                            handle(P("Band %d" % (b + 1))), "nm_bar_off.png", "nm_bar_on.png"))
    elif disp == "steps":
        ch.append(strip("nocto header step", "nm_step_cursor.png", GLOW_FRAMES, handle(P("Step Glow")), "1002 3 256 10"))
        for k in range(16):
            ch.append(meter("nocto header level %d" % (k + 1), "%d 15 12 16" % (1002 + 16 * k),
                            handle(P("Level %d" % (k + 1))), "nm_step_off.png", "nm_step_on.png"))
    else:
        w = 270 // len(disp)
        for i, (cap, ro) in enumerate(disp):
            x = DISPLAY_X + w * i
            h = handle(P(ro))
            ch.append(label("nocto header cap %d" % i, "Text", h, "%d %d %d 28" % (x, HEADER_Y, w - 20), 15, MUTED, cap, justification=RIGHT))
            ch.append(meter("nocto header meter %d" % i, "%d 5 12 26" % (x + w - 16, ), h, "nm_bar_off.png", "nm_bar_on.png",
                            "UpDown" if ro in BIPOLAR_READOUTS else "Up"))


def add_setup(tab, P, version):
    ch = children_of(tab)
    for c, r, name in SETUP_READOUTS:
        h = handle(P(name))
        x, y = SLOT_X[c], SLOT_Y[r]
        ch.append(label("nocto readout name %d %d" % (c, r), "Name", h, "%d %d %d 36" % (x + 15, y + 12, SLOT_W - 30), 24, MUTED))
        ch.append(label("nocto readout value %d %d" % (c, r), "Value", h, "%d %d %d 42" % (x + 15, y + 52, SLOT_W - 30), 30, WHITE,
                        style="SemiBold"))
    h = handle(P("Volume"))
    x, y = SLOT_X[2] + 15, SLOT_Y[2]
    ch.append(label("nocto version", "Text", h, "%d %d %d 36" % (x, y + 12, SLOT_W - 30), 24, MUTED, "NoctoSynth %s" % version))
    ch.append(label("nocto version by", "Text", h, "%d %d %d 42" % (x, y + 52, SLOT_W - 30), 26, WHITE, "by DumaDos"))
    ch.append(label("nocto engine", "Text", h, "%d %d %d 36" % (x, SLOT_Y[3] + 12, SLOT_W - 30), 22, MUTED, "noctosynthesis"))
