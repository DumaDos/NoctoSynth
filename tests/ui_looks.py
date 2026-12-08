# The looks of the condensed screen: the images they need and their definitions in TUI.json.
#
#   card      a list, shown as the chosen name in a display window; drag up or down on it to step through
#   ring      a macro: a ring of LEDs with the value inside and the macro's name beside it
#   small     a small knob, for the secondary controls
#   pill      a small Sync button inside a rate's slot
#   pad       the XY pad's panel and puck
#   bars      the 16 step bars, as small vertical faders (Level from the bottom, Pitch from the centre)
#   rows      the MOD list's rows (lit while chosen)
#
# The drawings themselves are in tests/ui_draw.py (the hardware-look controls) and tests/ui_anim.py
# (the moving parts); the colours are in tests/ui_theme.py.
#
# The MPC draws film-strip frames and button images at their own size, never scaled, so every size
# here is the size on screen. A film strip is one tall PNG; the tallest the Live III has been seen to
# load is the kit knob's 11430 px, so no strip here is taller (MAX_STRIP).
import os
import shutil

import ui_theme as T
import ui_draw as D
from ui_json import (WHITE, MUTED, CENTRED, entry, def_label, image, knob_data, button_data, control_actions,
                     component_def, focus_child, defs_by_key, add_def, set_key, get, slot_cell, children_of, SLOT_X)
import make_ui as U

MAX_STRIP = 11430
SLOT_W, SLOT_H = 278, 107
CARD_FRAMES = 64                     # 64 x 90 px
RING_FRAMES = 127                    # 127 x 90 px
BAR_FRAMES = 49                      # one per semitone of Pitch (-24..+24); 49 x 233 px
BAR_W, BAR_H = 62, 233
PILL_W, PILL_H = 62, 30
ROW_W, ROW_H, ROW_STEP = 598, 38, 40
PAD_W, PAD_H = 278, 218
CELL_W, CELL_H = 135, 100
LANE_W, LANE_H = 120, 36
GLOW_SUB = 6                         # as kStepGlowSub in src/synth/defs.h
GLOW_FRAMES = 1 + 16 * GLOW_SUB


# ------------------------------------------------------------------------------------------------
# Images. Every image has a base file name. An image that carries the page's colour is drawn once
# per accent in use: the base name for the default accent (teal), "<accent>_<name>" for the others
# (postbuild.py's tint step swaps them in per page). Rendered files are cached in build/ui_images.
# ------------------------------------------------------------------------------------------------
VERSION = "7.6"                      # bump when a drawing changes: the cache is redrawn
TINTED = {}                          # base name -> function(accent) -> image, or list of frames
PLAIN = {}                           # base name -> function() -> image, or list of frames
_dirs = {}
_fresh = set()


def tinted(name, fn):
    TINTED[name] = fn


def setup(skins, cache):
    """Call first: where the images go. A cache from another version of the drawings is thrown away."""
    stamp = os.path.join(cache, "version.txt")
    if not (os.path.isfile(stamp) and open(stamp).read() == VERSION):
        shutil.rmtree(cache, ignore_errors=True)
        os.makedirs(cache)
        open(stamp, "w").write(VERSION)
    _dirs["skins"], _dirs["cache"] = skins, cache


def _save(result, path):
    if isinstance(result, list):
        T.film(result, path, MAX_STRIP)
    else:
        result.save(path, optimize=True)


def ensure(name, accent=T.DEFAULT):
    """The file name of image `name` in `accent`, drawn (or taken from the cache) and copied into Plugin Skins."""
    if name in PLAIN:
        out, fn = name, PLAIN[name]
    else:
        out, fn = (name if accent == T.DEFAULT else "%s_%s" % (accent, name)), (lambda: TINTED[name](accent))
    cached = os.path.join(_dirs["cache"], out)
    if not os.path.isfile(cached):
        _save(fn(), cached)
    target = os.path.join(_dirs["skins"], out)
    if out in _fresh or not os.path.isfile(target) or os.path.getsize(target) != os.path.getsize(cached):
        shutil.copyfile(cached, target)
    _fresh.discard(out)
    return out


def make_images():
    """Registers every image of the looks and writes them in the default accent (the SDK kit's own
    knob, fader and toggle files, which tools/gen_ui.py copied in, are replaced by these)."""
    register()
    _fresh.update(list(TINTED) + list(PLAIN))
    for name in list(PLAIN) + list(TINTED):
        ensure(name)
    return list(PLAIN) + list(TINTED)


def _led(w, h, colour_at, seg=4, gap=2, lit=True):
    """A ladder of LED segments, w x h; colour_at(0..1 from the bottom) gives each one's colour."""
    from PIL import Image, ImageDraw
    im = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    n = max(1, (h + gap) // (seg + gap))
    y = (h - (n * (seg + gap) - gap)) // 2
    for k in range(n):
        u = 1.0 - k / max(1.0, n - 1.0)
        d.rectangle([0, y, w - 1, y + seg - 1], fill=(colour_at(u) if lit else T.TRACK) + (255,))
        y += seg + gap
    return im


def led_pair(base, w, h, seg=4, gap=2):
    """Registers <base>_off.png (unlit) and <base>_on.png (lit in the page's colour)."""
    PLAIN[base + "_off.png"] = lambda: _led(w, h, None, seg, gap, False)
    TINTED[base + "_on.png"] = lambda acc: _led(w, h, lambda u: T.ramp(acc, u), seg, gap)


def _card_pos():
    frames = []
    for i in range(CARD_FRAMES):
        t = i / (CARD_FRAMES - 1.0)
        im, d = T.canvas(262, 90)
        T.rr(d, (18, 79, 236, 82), 1.5, fill=T.TRACK + (255,))
        x = 18 + t * (218 - 34)
        T.rr(d, (x, 78, x + 34, 83), 2.5, fill=T.TEXT + (255,))
        frames.append(T.down(im, 262, 90))
    return frames


def _pad():
    from PIL import ImageDraw
    im = D.window(PAD_W, PAD_H, 9)
    d = ImageDraw.Draw(im)
    s = T.S
    for k in (1, 2, 3):
        x, y = PAD_W * k / 4.0, PAD_H * k / 4.0
        col = T.HAZE + ((200,) if k == 2 else (95,))
        d.line([(x * s, 10 * s), (x * s, (PAD_H - 10) * s)], fill=col, width=s)
        d.line([(10 * s, y * s), ((PAD_W - 10) * s, y * s)], fill=col, width=s)
    for text, x, y in (("C", 22, 30), ("D", PAD_W - 22, 30), ("A", 22, PAD_H - 24), ("B", PAD_W - 22, PAD_H - 24)):
        d.text((x * s, y * s), text, font=T.font(20 * s), fill=T.LABEL + (255,), anchor="mm")
    return T.down(im, PAD_W, PAD_H)


def _puck(acc):
    """The pad's puck: a small cap in the page's colour with a lit rim."""
    from PIL import ImageDraw
    im, d = T.canvas(40, 40)
    s = T.S
    rim, rd = T.canvas(40, 40)
    rd.ellipse([5 * s, 5 * s, 35 * s, 35 * s], outline=T.ACCENTS[acc][2] + (255,), width=int(2.4 * s))
    im.alpha_composite(T.bloom(rim, 3.0, 1.0))
    ImageDraw.Draw(im).ellipse([8 * s, 8 * s, 32 * s, 32 * s], fill=T.lerp(T.main(acc), T.NIGHT, 0.45) + (235,))
    im.alpha_composite(rim)
    ImageDraw.Draw(im).ellipse([16 * s, 16 * s, 24 * s, 24 * s], fill=T.TEXT + (255,))
    return T.down(im, 40, 40)


def _row(acc, on):
    """A MOD list row: nearly clear, so the row's text (drawn under the button) shows through; lit when chosen."""
    im, d = T.canvas(ROW_W, ROW_H)
    if on:
        T.rr(d, (0, 0, ROW_W, ROW_H), 6, fill=T.main(acc) + (46,), outline=T.main(acc) + (235,), width=1.3)
        led, ld = T.canvas(ROW_W, ROW_H)
        T.rr(ld, (4, 8, 8, ROW_H - 8), 2, fill=T.ACCENTS[acc][2] + (255,))
        im.alpha_composite(T.bloom(led, 3.0, 1.0))
        im.alpha_composite(led)
    else:
        T.rr(d, (0, 0, ROW_W, ROW_H), 6, fill=(255, 255, 255, 7), outline=T.HAZE + (150,), width=1.0)
    return T.down(im, ROW_W, ROW_H)


def _fade_cursor(col, slots, pitch, x0, width, height=8, lamp_w=34, lamp_h=6):
    """A row of step lights (steps col*slots+1 ...) as a film strip driven by Step Glow: frame 0 = no
    pattern; then GLOW_SUB frames per step. The playing step's light dims a little while it plays,
    and the step before it fades out."""
    from PIL import Image
    frames = []
    for f in range(GLOW_FRAMES):
        step, sub = ((f - 1) // GLOW_SUB, ((f - 1) % GLOW_SUB) / float(GLOW_SUB)) if f else (-1, 0.0)
        im = Image.new("RGBA", (width, height), (0, 0, 0, 0))
        for i in range(slots):
            k = col * slots + i
            b = 0.0
            if f and k == step:
                b = 1.0 - 0.35 * sub
            elif f and k == (step - 1) % 16:
                b = 0.55 * (1.0 - sub)
            c = T.lerp(T.TRACK, T.lerp(T.CORAL, T.TEXT, 0.35 * b), b)
            y = (height - lamp_h) // 2
            im.paste(c + (255,), (x0 + i * pitch, y, x0 + i * pitch + lamp_w, y + lamp_h))
        frames.append(im)
    return frames


def register():
    if TINTED:
        return
    # --- the kit's pieces, in the hardware look ---
    tinted("knob_uni.png", lambda acc: D.knob(90, acc, False))
    tinted("knob_bi.png", lambda acc: D.knob(90, acc, True))
    tinted("knob_small_uni.png", lambda acc: D.knob(56, acc, False))
    tinted("knob_small_bi.png", lambda acc: D.knob(56, acc, True))
    tinted("fader_h_uni.png", lambda acc: D.fader(acc, False))
    tinted("fader_h_bi.png", lambda acc: D.fader(acc, True))
    tinted("toggle_on.png", lambda acc: D.toggle(True, acc))
    PLAIN["toggle_off.png"] = lambda: D.toggle(False, T.DEFAULT)
    # --- card, ring, pill, pad, cell ---
    tinted("nx_card.png", lambda acc: D.card(acc))
    PLAIN["nx_card_pos.png"] = _card_pos
    tinted("nx_ring.png", lambda acc: D.ring(acc, RING_FRAMES))
    PLAIN["nx_ring_window.png"] = D.ring_window
    tinted("nx_pill_on.png", lambda acc: D.button(PILL_W, PILL_H, "SYNC", True, acc, 14, 5))
    PLAIN["nx_pill_off.png"] = lambda: D.button(PILL_W, PILL_H, "SYNC", False, T.DEFAULT, 14, 5)
    PLAIN["nx_pad.png"] = _pad
    tinted("nx_puck.png", _puck)
    PLAIN["nx_cell.png"] = lambda: T.down(D.window(CELL_W, CELL_H, 8), CELL_W, CELL_H)
    # --- step bars: small vertical faders ---
    tinted("nx_bar_level.png", lambda acc: D.vfader(acc, BAR_FRAMES, BAR_W, BAR_H, False))
    tinted("nx_bar_pitch.png", lambda acc: D.vfader(acc, BAR_FRAMES, BAR_W, BAR_H, True))
    # --- MOD rows, the Level / Pitch buttons ---
    tinted("nx_row_on.png", lambda acc: _row(acc, True))
    PLAIN["nx_row_off.png"] = lambda: _row(T.DEFAULT, False)
    for word in ("level", "pitch"):
        tinted("nx_lane_%s_on.png" % word, lambda acc, word=word: D.button(LANE_W, LANE_H, word.upper(), True, acc, 17))
        PLAIN["nx_lane_%s_off.png" % word] = lambda word=word: D.button(LANE_W, LANE_H, word.upper(), False, T.DEFAULT, 17)
    # --- step lights that fade (Step Glow) ---
    for c in range(4):
        PLAIN["nx_cursor_%d.png" % c] = lambda c=c: _fade_cursor(c, 4, 72, 14, SLOT_W)
    PLAIN["nm_step_cursor.png"] = lambda: _fade_cursor(0, 16, 16, 0, 256, 10, 12, 6)
    # --- LED ladders: the meters ---
    led_pair("nx_mini", 34, 40, 4, 2)
    led_pair("nx_minip", 34, 56, 4, 2)
    led_pair("nx_tall", 54, 380, 8, 2)
    led_pair("nx_lv", 12, 100, 4, 2)
    led_pair("nm_bar", 12, 26, 3, 1)
    led_pair("nm_step", 12, 16, 3, 1)
    import ui_anim
    ui_anim.register()


def bar_x(i):
    """Left edge of step bar i (0..15) on the STEPS page: four bars to a column."""
    return SLOT_X[i // 4] + (i % 4) * 72


# ------------------------------------------------------------------------------------------------
# Definitions
# ------------------------------------------------------------------------------------------------
def add_look_defs(page_data):
    """card, ring, small / smallbi, pill, the knob with room for a pill, bars, rows, the lane switch."""
    have = defs_by_key(page_data)

    def put(d):
        if get(d, "key") not in have:
            add_def(page_data, d)
            have[get(d, "key")] = d

    full = "0 0 %d %d" % (SLOT_W, SLOT_H)
    # card: panel, caption, the chosen name; the strip on top takes the drag (labels under it stay visible)
    put(component_def("card", control_actions("knob overlay"), [
        focus_child(SLOT_W, SLOT_H),
        image("panel", "nx_card.png", "4 4 270 99"),
        def_label("name", "Name", "22 9 218 30", 20, MUTED),
        def_label("value", "Value", "22 40 222 42", 29, WHITE),
        entry("knob", "Knob", knob_data("nx_card_pos.png", CARD_FRAMES), "8 8 262 90")]))
    # ring: the value sits inside the ring (under it, so a drag on the ring still reaches the knob)
    put(component_def("ring", control_actions("knob overlay"), [
        focus_child(SLOT_W, SLOT_H),
        image("window", "nx_ring_window.png", "8 8 90 90"),
        def_label("value", "Value", "8 36 90 34", 21, WHITE, CENTRED),
        entry("knob", "Knob", knob_data("nx_ring.png", RING_FRAMES), "8 8 90 90"),
        def_label("name", "Name", "110 33 160 40", 27, WHITE)]))
    for key, file, overlay in (("small", "knob_small_uni.png", "knob overlay"), ("smallbi", "knob_small_bi.png", "knob overlay bipolar")):
        put(component_def(key, control_actions(overlay), [
            focus_child(SLOT_W, SLOT_H),
            entry("knob", "Knob", knob_data(file, 127), "20 28 56 56"),
            def_label("name", "Name", "92 18 178 30", 22, MUTED),
            def_label("value", "Value", "92 50 178 36", 26, WHITE)]))
    put(component_def("pill", [], [entry("pill", "Button", button_data("nx_pill_on.png", "nx_pill_off.png", 1, 1),
                                         "0 0 %d %d" % (PILL_W, PILL_H))]))
    # a knob whose value leaves room for the pill at the slot's lower right
    if "knobUni pill" not in have:
        import copy
        clone = copy.deepcopy(have["knobUni"])
        set_key(clone, "key", "knobUni pill")
        for x in get(get(clone, "value"), "componentsData"):
            if get(get(x, "componentData"), "name") == "value":
                set_key(get(x, "bounds"), "bounds", "110 52 94 42")
        put(clone)
    for key, file, overlay in (("bar level", "nx_bar_level.png", "knob overlay"), ("bar pitch", "nx_bar_pitch.png", "knob overlay bipolar")):
        put(component_def(key, control_actions(overlay), [
            focus_child(BAR_W, 22 + BAR_H + 26),
            def_label("name", "Name", "0 0 %d 22" % BAR_W, 15, MUTED, CENTRED),
            entry("knob", "Knob", knob_data(file, BAR_FRAMES), "0 22 %d %d" % (BAR_W, BAR_H)),
            def_label("value", "Value", "0 %d %d 26" % (22 + BAR_H, BAR_W), 17, WHITE, CENTRED)]))
    for n in (4, 8):
        put(component_def("mod rows %d" % n, [], [
            entry("row %d" % i, "Button", button_data("nx_row_on.png", "nx_row_off.png", i, n), "0 %d %d %d" % (i * ROW_STEP, ROW_W, ROW_H))
            for i in range(n)]))
    put(component_def("lane switch", [], [
        entry("lane %d" % i, "Button", button_data("nx_lane_%s_on.png" % w, "nx_lane_%s_off.png" % w, i, 2),
              "%d 0 %d %d" % (i * (LANE_W + 4), LANE_W, LANE_H))
        for i, w in enumerate(("level", "pitch"))]))
    for which in ("amp", "env2"):
        put(component_def("env cell %s" % which, control_actions("env overlay %s" % which), [
            focus_child(CELL_W, CELL_H),
            image("panel", "nx_cell.png", "0 0 %d %d" % (CELL_W, CELL_H)),
            def_label("name", "Name", "12 12 118 28", 19, MUTED),
            def_label("value", "Value", "12 44 118 42", 27, WHITE)]))
    return full


LOOK_DEFS = {"card": "card", "ring": "ring", "small": "small", "smallbi": "smallbi"}


def restyle(tabs):
    """Every slot control whose look gen_ui cannot draw gets that look's definition."""
    count = {}
    for t in tabs:
        cells = U.cells(get(t, "tabName"))
        for ch in children_of(t):
            cell = slot_cell(ch)
            if cell is None or cells[cell[0]][cell[1]] is None:
                continue
            look = cells[cell[0]][cell[1]][0]
            if look in LOOK_DEFS:
                set_key(get(ch, "componentData"), "type", LOOK_DEFS[look])
                count[look] = count.get(look, 0) + 1
    print("postbuild: looks: %s" % ", ".join("%d %s" % (n, k) for k, n in sorted(count.items())))


__all__ = ["setup", "ensure", "tinted", "led_pair", "TINTED", "PLAIN", "make_images", "add_look_defs", "GLOW_FRAMES", "restyle", "bar_x", "BAR_W", "BAR_H", "PILL_W", "PILL_H", "ROW_W", "ROW_H", "ROW_STEP",
           "PAD_W", "PAD_H", "CELL_W", "CELL_H", "LANE_W", "LANE_H", "MAX_STRIP"]
