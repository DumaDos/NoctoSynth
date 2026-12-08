# Draws the palette sheet of the final look (DESIGN.md 5.5): art/palette.png.
#
#   python plugins/NoctoSynth/tests/make_swatches.py
#
# The sheet shows the muted surroundings, the text colours with their contrast, the accent of every
# page key, and two half pages drawn with the real (hardware-look) controls: a calm page (MAIN) and NOCTO, the
# signature page. It is a picture for deciding on colours; the built pages come from postbuild.py.
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "art"))
import ui_theme as T                                   # noqa: E402
import ui_draw as D                                    # noqa: E402
import make_art as A                                   # noqa: E402
import make_ui as U                                    # noqa: E402
from gen_ui import SLOT_X, SLOT_Y                      # noqa: E402

W = 1280


def text(d, xy, s, size, colour, anchor="lm"):
    d.text(xy, s, font=T.font(size), fill=colour + (255,), anchor=anchor)


def knob_slot(im, x, y, accent, name, value, t, bipolar=False, small=False):
    d = ImageDraw.Draw(im)
    if small:
        im.alpha_composite(D.knob(56, accent, bipolar, 2 if t in (0, 1) else 101)[int(round(t * 100)) if t not in (0, 1) else int(t)], (x + 20, y + 28))
        text(d, (x + 92, y + 33), name, 17, T.LABEL)
        text(d, (x + 92, y + 68), value, 20, T.TEXT)
    else:
        im.alpha_composite(D.knob(90, accent, bipolar, 101)[int(round(t * 100))], (x + 8, y + 8))
        text(d, (x + 110, y + 30), name, 19, T.LABEL)
        text(d, (x + 110, y + 73), value, 23, T.TEXT)


def fader_slot(im, x, y, accent, name, value, t):
    d = ImageDraw.Draw(im)
    text(d, (x + 15, y + 25), name, 18, T.LABEL)
    text(d, (x + 263, y + 25), value, 20, T.TEXT, "rm")
    im.alpha_composite(D.fader(accent, False, 101)[int(round(t * 100))], (x + 15, y + 54))


def switch_slot(im, x, y, accent, name, choices, chosen):
    d = ImageDraw.Draw(im)
    text(d, (x + 15, y + 25), name, 18, T.LABEL)
    n = len(choices)
    w = {2: 122, 3: 80, 4: 58}[n]
    for i, c in enumerate(choices):
        im.alpha_composite(D.button(w, 40, c, i == chosen, accent), (x + 15 + i * (w + 4), y + 54))


def card_slot(im, x, y, accent, name, value, t):
    d = ImageDraw.Draw(im)
    im.alpha_composite(D.card(accent), (x + 4, y + 4))
    text(d, (x + 30, y + 32), name, 15, T.LABEL)
    text(d, (x + 30, y + 69), value, 22, T.TEXT)
    d.rounded_rectangle([x + 26, y + 87, x + 244, y + 90], 1, fill=T.TRACK + (255,))
    mx = x + 26 + t * (218 - 34)
    d.rounded_rectangle([mx, y + 86, mx + 34, y + 91], 2, fill=T.TEXT + (255,))


def ring_slot(im, x, y, accent, name, value, t):
    d = ImageDraw.Draw(im)
    im.alpha_composite(D.ring(accent, 101)[int(round(t * 100))], (x + 8, y + 8))
    text(d, (x + 53, y + 53), value, 16, T.TEXT, "mm")
    text(d, (x + 110, y + 53), name, 20, T.TEXT)


def head(im, key, sub, accent, signature):
    d = ImageDraw.Draw(im)
    if signature:
        text(d, (50, 16), key, 21, T.GOLD)
        text(d, (150, 16), "SIGNATURE", 12, T.ACCENTS["ember"][2])
    else:
        text(d, (22, 16), key, 16, T.main(accent))
        text(d, (150, 16), sub, 15, T.TEXT)


def ascend_art(w=278, h=107, phase=0.35):
    """What the empty slot under Ascend Rate shows on NOCTO: the layers rising and fading."""
    im, d = T.canvas(w, h)
    for k in range(6):
        u = (k / 6.0 + phase) % 1.0
        y = h - 10 - u * (h - 20)
        a = int(255 * (1.0 - abs(u - 0.5) * 2.0) ** 0.8)
        T.rr(d, (20 + 22 * abs(u - 0.5), y - 2.5, w - 20 - 22 * abs(u - 0.5), y + 2.5), 2.5, fill=T.ramp("ember", u) + (a,))
    glow = T.bloom(im, 4, 0.9)
    glow.alpha_composite(im)
    return T.down(glow, w, h)


def sample(page, cols):
    im = A.background(page).convert("RGBA")
    acc = T.PAGE_ACCENT[page]
    sig = page == T.SIGNATURE
    head(im, "NOCTO" if sig else page, page, acc, sig)
    x, y = SLOT_X, SLOT_Y
    if page == "MAIN":
        for r, (v, t) in enumerate((("38%", 0.38), ("72%", 0.72), ("0%", 0.0), ("100%", 1.0))):
            ring_slot(im, x[0], y[r], acc, "Macro %d" % (r + 1), v, t)
        card_slot(im, x[1], y[0], acc, "Category", "PAD", 0.1)
        card_slot(im, x[1], y[1], acc, "Patch", "INI Basic", 0.0)
        switch_slot(im, x[1], y[2], acc, "Pattern", ["Off", "Arp", "Seq", "Gate"], 1)
        fader_slot(im, x[1], y[3], acc, "Volume", "-6.0 dB", 0.78)
    else:
        knob_slot(im, x[0], y[0], acc, "Cloud", "64%", 0.64)
        knob_slot(im, x[0], y[1], acc, "Grain Size", "120 ms", 0.42)
        knob_slot(im, x[0], y[2], acc, "Scatter", "100%", 1.0)
        knob_slot(im, x[0], y[3], acc, "Cloud Tilt", "+30", 0.8, bipolar=True)
        switch_slot(im, x[1], y[0], acc, "Ascend", ["Off", "Up", "Down"], 1)
        knob_slot(im, x[1], y[1], acc, "Ascend Rate", "10.0 s", 0.3)
        im.alpha_composite(D.button(62, 30, "SYNC", True, acc, 14), (x[1] + 208, y[1] + 64))
        switch_slot(im, x[1], y[2], acc, "Ascend Width", ["2 layers", "3 layers", "4 layers"], 1)
        im.alpha_composite(ascend_art(), (x[1], y[3]))
    return im.crop((0, 0, cols, A.H))


def main():
    sheet = Image.new("RGBA", (W, 1240), T.NIGHT + (255,))
    d = ImageDraw.Draw(sheet)
    text(d, (24, 30), "NoctoSynth: the palette of the final look", 26, T.TEXT)
    text(d, (24, 62), "muted surroundings, vibrant controls, warm-white text; NOCTO is the only warm page", 16, T.LABEL)

    text(d, (24, 104), "MUTED SURROUNDINGS", 14, T.LABEL)
    for i, (name, c, use) in enumerate((("Night", T.NIGHT, "page base, header"), ("Tarmac", T.TARMAC, "panels behind columns"),
                                        ("Concrete", T.CONCRETE, "knob bodies, cards"), ("Teal haze", T.HAZE, "panel edges, lines"),
                                        ("Dusk", T.DUSK, "NOCTO header sky"), ("Track", T.TRACK, "unlit arcs, meters"))):
        x = 24 + i * 207
        d.rounded_rectangle([x, 120, x + 195, 180], 8, fill=c + (255,), outline=T.HAZE + (255,))
        text(d, (x, 196), "%s  %s" % (name, T.hexs(c)), 15, T.TEXT)
        text(d, (x, 216), use, 13, T.LABEL)

    text(d, (24, 256), "TEXT (needs 4.5 : 1 or better)", 14, T.LABEL)
    for i, (name, c, on, on_name) in enumerate((("Values", T.TEXT, T.TARMAC, "on a panel"), ("Captions", T.LABEL, T.TARMAC, "on a panel"),
                                                ("Captions", T.LABEL, T.CONCRETE, "on a card"), ("Lit button text", T.INK, T.ACCENTS["ember"][0], "on the deepest accent"))):
        x = 24 + i * 311
        d.rounded_rectangle([x, 272, x + 299, 326], 8, fill=on + (255,), outline=T.HAZE + (255,))
        text(d, (x + 14, 299), "%s %s" % (name, T.hexs(c)), 18, c)
        text(d, (x, 342), "%s: %.1f : 1" % (on_name, T.contrast(c, on)), 13, T.LABEL)

    text(d, (24, 380), "VIBRANT CONTROLS: one accent per page key (each arc runs from its deep tone to its light tone)", 14, T.LABEL)
    keys = [("MAIN", "MAIN"), ("SOUND", "WAVE"), ("NOCTO", "NOCTO"), ("ENV", "ENV"), ("MOD", "MOD"), ("PATTERN", "SEQ"), ("FX", "COLOR"), ("SETUP", "SETUP")]
    for i, (key, page) in enumerate(keys):
        acc = T.PAGE_ACCENT[page]
        x = 24 + i * 155
        sig = page == T.SIGNATURE
        bar = T.hgrad(143, 34, [(0.0, T.ACCENTS[acc][0] + (255,)), (0.5, T.ACCENTS[acc][1] + (255,)), (1.0, T.ACCENTS[acc][2] + (255,))])
        m = Image.new("RGBA", (143, 34), (0, 0, 0, 0))
        ImageDraw.Draw(m).rounded_rectangle([0, 0, 142, 33], 8, fill=(255, 255, 255, 255))
        if sig:
            g = Image.new("RGBA", (183, 74), (0, 0, 0, 0))
            g.alpha_composite(T.masked(bar, m), (20, 20))
            from PIL import ImageFilter
            sheet.alpha_composite(g.filter(ImageFilter.GaussianBlur(9)), (x - 20, 376))
        sheet.alpha_composite(T.masked(bar, m), (x, 396))
        text(d, (x + 71, 413), key, 16, T.INK, "mm")
        text(d, (x, 446), "%s %s" % (acc, T.hexs(T.main(acc))), 13, T.GOLD if sig else T.TEXT)
        sheet.alpha_composite(D.knob(56, acc, False, 11)[7], (x + 4, 458))
    text(d, (24, 530), "Red %s and coral %s are lights only (the playing step, peaks), never small text." % (T.hexs(T.RED), T.hexs(T.CORAL)), 13, T.LABEL)
    d.rounded_rectangle([700, 522, 730, 538], 4, fill=T.RED + (255,))
    d.rounded_rectangle([736, 522, 766, 538], 4, fill=T.CORAL + (255,))
    text(d, (800, 530), "Hardware look: mixer knobs, console faders, push buttons, rocker switches:", 13, T.LABEL)
    sheet.alpha_composite(D.toggle(False, "teal"), (1128, 514))
    sheet.alpha_composite(D.toggle(True, "teal"), (1200, 514))

    half = 628
    for i, (page, title) in enumerate((("MAIN", "A calm page: MAIN (teal). Left half of the page."), ("NOCTO", "The signature page: NOCTO (ember, with glow). Left half."))):
        x = 8 + i * 636
        text(d, (x + 4, 566), title, 15, T.GOLD if page == "NOCTO" else T.TEXT)
        im = sample(page, half)
        sheet.alpha_composite(im, (x, 584))
        d.rectangle([x, 584, x + half - 1, 584 + A.H - 1], outline=T.HAZE + (255,))
    out = os.path.join(HERE, "..", "art", "palette.png")
    sheet.crop((0, 0, W, 584 + A.H + 10)).convert("RGB").save(out)
    print("wrote %s" % os.path.normpath(out))


if __name__ == "__main__":
    main()
