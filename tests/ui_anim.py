# The moving parts of the final look (DESIGN.md 5.5). Every one is an image the MPC already knows how
# to draw (a film strip, or a meter), bound to a read-out parameter the plugin writes; the helper
# thread tells the MPC about changes up to 60 times a second (SETUP's Anim Rate), so they move by
# themselves. Nothing here can be touched: each piece lies UNDER the control it belongs to.
#
#   bead      a point of light travelling around a knob: the value as it is being modulated
#             (Scan Now, Bright Now, Cloud Now), or going round and round (Swirl Now)
#   glow      a light behind a knob or a fader that breathes with an LFO, an echo, a tail, a level
#   orbit     the pad's crosshair: where the orbit holds the sound among the four waves
#   NOCTO     the signature page's showpieces, on that page only:
#             cloud   grains of light flickering around the Cloud column, once per grain
#             ascend  the layers rising (or falling) and fading, in the free slot of the Ascend column
#             halo    ember light climbing the Halo and Chord columns as the chord rings, and sinking
#                     as it dies away
#
# Sizes: a film strip is one PNG, at most 11430 px tall (the tallest the Live III has been seen to
# load), drawn at its own size.
import math
import random

from PIL import Image, ImageDraw, ImageFilter

import ui_theme as T
from ui_theme import S
from ui_json import Obj, SLOT_X, SLOT_Y, SLOT_W, SLOT_H, handle, entry, strip, meter, children_of, cname, bound_param, slot_cell, get
import ui_looks as L
import make_ui as U

BEAD = 114                           # frame of a bead / glow around a 90 px knob (the knob sits at 8, 8 in its slot)
BEAD_FRAMES = 64
GLOW_FRAMES = 32
FGLOW_W, FGLOW_H = 262, 50           # around a fader (which sits at 15, 54 in its slot)
COL_PAD = 10                         # a column's backdrop is exactly its Q-Link rectangle (inside the panel of art/make_art.py)
COL_W, COL_H, COL_Y = SLOT_W + 2 * COL_PAD, SLOT_Y[3] + SLOT_H + 2 * COL_PAD - SLOT_Y[0], SLOT_Y[0] - COL_PAD
CLOUD_FRAMES = 18
ASCEND_FRAMES = 100
ORBIT_X_LINE = True                  # the pad's vertical line uses a meter that fills to the right


def _bead(acc, full_circle):
    frames = []
    n = BEAD * S
    c = n / 2.0
    for i in range(BEAD_FRAMES):
        t = i / float(BEAD_FRAMES if full_circle else BEAD_FRAMES - 1)
        a = math.radians(-90.0 + 360.0 * t) if full_circle else math.radians(135.0 + 270.0 * t)
        im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for k, (back, alpha) in enumerate(((0.0, 255), (9.0, 120), (18.0, 60))):      # the bead and a short tail
            if k and not full_circle:
                break
            b = a - math.radians(back)
            x, y = c + math.cos(b) * 51.5 * S, c + math.sin(b) * 51.5 * S
            r = (3.2 - 0.6 * k) * S
            d.ellipse([x - r, y - r, x + r, y + r], fill=T.ACCENTS[acc][2] + (alpha,))
        out = T.bloom(im, 3.2, 1.0)
        out.alpha_composite(im)
        frames.append(T.down(out, BEAD, BEAD))
    return frames


def _glow(acc):
    frames = []
    n = BEAD * S
    c = n / 2.0
    base = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(base).ellipse([c - 44 * S, c - 44 * S, c + 44 * S, c + 44 * S], fill=T.main(acc) + (255,))
    base = base.filter(ImageFilter.GaussianBlur(6.5 * S))
    base = T.down(base, BEAD, BEAD)
    a = base.getchannel("A")
    for i in range(GLOW_FRAMES):
        t = i / (GLOW_FRAMES - 1.0)
        f = base.copy()
        f.putalpha(a.point(lambda v, t=t: int(v * 0.85 * t)))
        frames.append(f)
    return frames


def _fglow(acc):
    frames = []
    base, d = T.canvas(FGLOW_W, FGLOW_H)
    T.rr(d, (12, FGLOW_H / 2.0 - 5, FGLOW_W - 12, FGLOW_H / 2.0 + 5), 5, fill=T.main(acc) + (255,))
    base = T.down(base.filter(ImageFilter.GaussianBlur(5.5 * S)), FGLOW_W, FGLOW_H)
    a = base.getchannel("A")
    for i in range(GLOW_FRAMES):
        t = i / (GLOW_FRAMES - 1.0)
        f = base.copy()
        f.putalpha(a.point(lambda v, t=t: int(min(255, v * 1.5 * t))))
        frames.append(f)
    return frames


# ---- NOCTO's showpieces ------------------------------------------------------------------------
def _column_mask(page, col, margin=3):
    """White where a column's panel is free: not under a control's slot (so nothing bright ever lies under a caption or a value)."""
    m = Image.new("L", (COL_W, COL_H), 255)
    d = ImageDraw.Draw(m)
    cells = U.cells(page)
    for r in range(4):
        if cells[col][r] is not None:
            y = SLOT_Y[r] - COL_Y
            d.rectangle([COL_PAD - margin, y - margin, COL_PAD + SLOT_W + margin, y + SLOT_H + margin], fill=0)
    return m


def _cloud(_acc):
    """Grains of light in the free parts of NOCTO's Cloud column. Frame 0 is empty; a higher frame has
    more and brighter grains, and every frame scatters them differently, so the read-out's flicker
    (a new height once per grain) makes them dance."""
    mask = _column_mask("NOCTO", 0)
    frames = [Image.new("RGBA", (COL_W, COL_H), (0, 0, 0, 0))]
    # One fixed field of grains: each grain has a place, a size, a colour and the level at which it
    # appears. A higher frame adds grains and brightens the ones already there; none ever moves, so
    # the picture swells and thins smoothly instead of jumping.
    rnd = random.Random(7000)
    grains = []
    while len(grains) < 330:
        x, y = rnd.uniform(4, COL_W - 4), rnd.uniform(6, COL_H - 6)
        if mask.getpixel((int(x), int(y))) == 0:
            continue
        grains.append((x, y, rnd.choice((1.0, 1.3, 1.3, 1.8, 2.4)), T.ramp("ember", rnd.random()),
                       rnd.uniform(110, 255), rnd.uniform(0.0, 0.92)))
    for i in range(1, CLOUD_FRAMES):
        t = i / (CLOUD_FRAMES - 1.0)
        im = Image.new("RGBA", (COL_W * 2, COL_H * 2), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        for x, y, r, col, a, start in grains:
            if t <= start:
                continue
            grow = min(1.0, (t - start) / 0.25)                   # a grain fades in over a quarter of the range
            d.ellipse([(x - r) * 2, (y - r) * 2, (x + r) * 2, (y + r) * 2], fill=col + (int(a * grow),))
        soft = im.filter(ImageFilter.GaussianBlur(5))
        soft.alpha_composite(im)
        f = soft.resize((COL_W, COL_H), Image.LANCZOS)
        f.putalpha(Image.composite(f.getchannel("A"), Image.new("L", f.size, 0), mask.filter(ImageFilter.GaussianBlur(1.5))))
        frames.append(f)
    return frames


def _ascend(_acc):
    """The Ascend layers in a slot: six bars rise through the window, each brightest in the middle and
    fading out at the top while the next fades in at the bottom (what the ear hears). Frame 0 = Ascend
    off: the bars at rest, unlit."""
    w, h = SLOT_W, SLOT_H
    frames = []
    for f in range(ASCEND_FRAMES):
        im, d = T.canvas(w, h)
        T.rr(d, (4, 4, w - 4, h - 4), 9, fill=T.NIGHT + (120,), outline=T.lerp(T.ACCENTS["ember"][0], T.TARMAC, 0.55) + (255,), width=1.0)
        lit, ld = T.canvas(w, h)
        for k in range(6):
            u = (k / 6.0 + ((f - 1) / float(ASCEND_FRAMES - 1))) % 1.0 if f else (k + 0.5) / 6.0   # 1..99 loop seamlessly
            y = h - 14 - u * (h - 28)
            edge = abs(u - 0.5) * 2.0
            x0, x1 = 22 + 30 * edge, w - 22 - 30 * edge
            if f:
                T.rr(ld, (x0, y - 2.4, x1, y + 2.4), 2.4, fill=T.ramp("ember", u) + (int(255 * (1.0 - edge) ** 0.7),))
            else:
                T.rr(d, (x0, y - 2.0, x1, y + 2.0), 2.0, fill=T.TRACK + (255,))
        im.alpha_composite(T.bloom(lit, 4.0, 1.0))
        im.alpha_composite(lit)
        frames.append(T.down(im, w, h))
    return frames


def _halo_light(col):
    """The light a meter reveals from the bottom of a NOCTO column as the Halo rings: a soft ember
    wash, with rings spreading upward in the free parts of the column."""
    mask = _column_mask("NOCTO", col)
    im = Image.new("RGBA", (COL_W, COL_H), (0, 0, 0, 0))
    wash = T.vgrad(COL_W, COL_H, T.ACCENTS["ember"][1] + (22,), T.ACCENTS["ember"][0] + (46,))
    box = Image.new("L", (COL_W, COL_H), 0)
    ImageDraw.Draw(box).rounded_rectangle([1, 1, COL_W - 2, COL_H - 2], 12, fill=255)
    wash.putalpha(Image.composite(wash.getchannel("A"), Image.new("L", wash.size, 0), box))
    im.alpha_composite(wash)
    rings = Image.new("RGBA", (COL_W, COL_H), (0, 0, 0, 0))
    d = ImageDraw.Draw(rings)
    cx, cy = COL_W / 2.0, COL_H + 60.0                      # rings spreading up from below the column, like a struck bell
    for k, r in enumerate(range(70, COL_H + 140, 21)):
        u = min(1.0, r / float(COL_H + 60))
        d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=T.ramp("ember", u) + (int(210 - 90 * u),), width=2 if k % 2 else 1)
    glow = rings.filter(ImageFilter.GaussianBlur(3))
    glow.alpha_composite(rings)
    glow.putalpha(Image.composite(glow.getchannel("A"), Image.new("L", glow.size, 0), mask))
    im.alpha_composite(glow)
    return im


def register():
    L.tinted("na_bead.png", lambda acc: _bead(acc, False))
    L.tinted("na_orbit.png", lambda acc: _bead(acc, True))
    L.tinted("na_glow.png", _glow)
    L.tinted("na_fglow.png", _fglow)
    L.PLAIN["na_clear_pad.png"] = lambda: Image.new("RGBA", (L.PAD_W - 16, L.PAD_H - 16), (0, 0, 0, 0))
    L.PLAIN["na_clear_col.png"] = lambda: Image.new("RGBA", (COL_W, COL_H), (0, 0, 0, 0))
    L.PLAIN["na_cloud.png"] = lambda: _cloud(None)
    L.PLAIN["na_ascend.png"] = lambda: _ascend(None)
    for col in (2, 3):
        L.PLAIN["na_halo_%d.png" % col] = lambda col=col: _halo_light(col)


# ---- placing them ------------------------------------------------------------------------------
# (page, control, read-out, kind). kind: "bead" / "orbit" / "glow" around a large knob, "fglow" behind a fader.
BEHIND = [
    ("MAIN", "Scan", "Scan Now", "bead"), ("WAVE", "Scan", "Scan Now", "bead"),
    ("SHAPE", "Brightness", "Bright Now", "bead"), ("NOCTO", "Cloud", "Cloud Now", "bead"),
    ("VOICE", "Swirl", "Swirl Now", "orbit"),
    ("MOTION", "LFO1 Rate", "LFO1 Now", "glow"), ("MOTION", "LFO2 Rate", "LFO2 Now", "glow"),
    ("NOCTO", "Halo Decay", "Halo Now", "glow"),
    ("SPACE", "Delay Fdbk", "Delay Now", "glow"), ("SPACE", "Rev Space", "Reverb Now", "glow"),
    ("MAIN", "Volume", "Out Level", "fglow"), ("MAIN", "Halo Mix", "Halo Now", "fglow"), ("MAIN", "Rev Mix", "Reverb Now", "fglow"),
    ("NOCTO", "Halo Mix", "Halo Now", "fglow"),
    ("SPACE", "Delay Mix", "Delay Now", "fglow"), ("SPACE", "Rev Mix", "Reverb Now", "fglow"),
]
KINDS = {"bead": ("na_bead.png", BEAD_FRAMES, (8 - (BEAD - 90) // 2, 8 - (BEAD - 90) // 2, BEAD, BEAD)),
         "orbit": ("na_orbit.png", BEAD_FRAMES, (8 - (BEAD - 90) // 2, 8 - (BEAD - 90) // 2, BEAD, BEAD)),
         "glow": ("na_glow.png", GLOW_FRAMES, (8 - (BEAD - 90) // 2, 8 - (BEAD - 90) // 2, BEAD, BEAD)),
         "fglow": ("na_fglow.png", GLOW_FRAMES, (15 - (FGLOW_W - 248) // 2, 54 - (FGLOW_H - 36) // 2, FGLOW_W, FGLOW_H))}


def hold_line(name, bounds, hname, direction, colour, size=2, clear="na_clear_pad.png"):
    """A line that sits at a read-out's value: a meter with clear images, of which only the hold bar shows."""
    return entry(name, "Meter", Obj([
        ("version", 3), ("direction", direction), ("invert", False),
        ("inactiveImage", clear), ("peakImage", clear), ("rmsImage", clear),
        ("peakHandle", hname), ("rmsHandle", hname), ("peakHoldHandle", hname),
        ("peakHoldSize", size), ("peakHoldColour", colour)]), bounds)


def add_behind(tabs, P):
    """The beads and glows: each goes into its tab just before the control it lies under."""
    pages = {get(t, "tabName"): t for t in tabs}
    for page, ctl, readout, kind in BEHIND:
        ch = children_of(pages[page])
        hits = [i for i, e in enumerate(ch) if cname(e) == ctl and bound_param(e) is not None and slot_cell(e)]
        if not hits:
            raise SystemExit("postbuild: %s: no control %r for its %s" % (page, ctl, kind))
        c, r = slot_cell(ch[hits[0]])
        file, frames, (dx, dy, w, h) = KINDS[kind]
        ch.insert(hits[0], strip("nocto %s %s" % (kind, ctl), file, frames, handle(P(readout)),
                                 "%d %d %d %d" % (SLOT_X[c] + dx, SLOT_Y[r] + dy, w, h)))
    print("postbuild: animation: %d beads and glows lie under their controls" % len(BEHIND))


def orbit_lines(page, x, y, P):
    """The pad's crosshair (under the pad, over its panel): where Morph Now and Morph Y Now are."""
    box = "%d %d %d %d" % (x + 8, y + 8, L.PAD_W - 16, L.PAD_H - 16)
    colour = T.argb(T.ACCENTS[T.PAGE_ACCENT[page]][2], 235)
    out = [hold_line("nocto orbit y", box, handle(P("Morph Y Now")), "Up", colour)]
    if ORBIT_X_LINE:
        out.append(hold_line("nocto orbit x", box, handle(P("Morph Now")), "Right", colour))
    return out


def add_nocto(tabs, P):
    """The signature page's showpieces."""
    t = next(t for t in tabs if get(t, "tabName") == "NOCTO")
    ch = children_of(t)
    col_box = lambda c: "%d %d %d %d" % (SLOT_X[c] - COL_PAD, COL_Y, COL_W, COL_H)
    under = [strip("nocto cloud grains", "na_cloud.png", CLOUD_FRAMES, handle(P("Cloud Now")), col_box(0))]
    for c in (2, 3):
        under.append(meter("nocto halo light %d" % c, col_box(c), handle(P("Halo Now")), "na_clear_col.png", "na_halo_%d.png" % c))
    ch[0:0] = under                                           # under everything on the page
    ch.append(strip("nocto ascend layers", "na_ascend.png", ASCEND_FRAMES, handle(P("Ascend Now")),
                    "%d %d %d %d" % (SLOT_X[1], SLOT_Y[3], SLOT_W, SLOT_H)))
    print("postbuild: NOCTO: grain cloud, rising layers and halo light")
