# Builds the page backgrounds in plugins/NoctoSynth/assets/ from the artwork in art/source/
# (the final look, DESIGN.md 5.5, Phase 7).
#
#   python plugins/NoctoSynth/art/make_art.py
#
# One background per page (bg_<page>.png, 1280 x 628, the tab area of the MPC screen):
#   - the artwork, cropped, muted (darker, less colour) so it stays behind everything;
#   - a header band across the top, for the page name, the patch name and the live display;
#   - a panel behind every column, so captions and values never sit on a bright part of the
#     artwork (text needs 4.5 : 1 contrast; tests/preview_ui.py measures it on the built pages);
#   - the DumaDos logo: small in MAIN's header, large on SETUP.
# NOCTO is the signature page and the only warm one: its header is the dusk sky running into an
# ember horizon with a crescent, its panels have ember edges that glow at the top, and the page
# has a faint ember rim. Every other page is cool and quiet.
#
# tests/make_ui.py says which artwork a page uses (ART) and which columns hold something;
# tools/build.py copies assets/ into Plugin Skins/.
import os
import sys

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tests"))
sys.path.insert(0, os.path.join(HERE, "..", "..", "..", "tools"))
import ui_theme as T                                   # noqa: E402
import make_ui as U                                    # noqa: E402
from gen_ui import SLOT_X, SLOT_Y, SLOT_W, SLOT_H      # noqa: E402

SRC = os.path.join(HERE, "source")
OUT = os.path.join(HERE, "..", "assets")
W, H = 1280, 628
LOGO = "MAIN LOGO FINAL.png"
HEADER_H = 32
PANEL_TOP, PANEL_BOTTOM = 34, 616
PANEL_PAD = 12
MUTE_BRIGHT, MUTE_COLOUR = 0.50, 0.70                  # the artwork behind a page


def artwork(name):
    im = Image.open(os.path.join(SRC, name)).convert("RGB")
    h = round(im.width * H / W)                        # centre crop to the tab's shape
    top = (im.height - h) // 2
    im = im.crop((0, top, im.width, top + h)).resize((W, H), Image.LANCZOS)
    im = ImageEnhance.Color(im).enhance(MUTE_COLOUR)
    return ImageEnhance.Brightness(im).enhance(MUTE_BRIGHT).convert("RGBA")


def logo(width):
    im = Image.open(os.path.join(SRC, LOGO)).convert("RGBA")
    im = im.crop(im.getbbox())
    return im.resize((width, round(im.height * width / im.width)), Image.LANCZOS)


def panel_spans(page):
    """[(first column, last column)] of the page's panels: one per column that holds something;
    display columns that belong together are one panel."""
    joined = {"MOD": [(0, 0), (1, 1), (2, 3)], "SETUP": [(0, 0), (1, 2), (3, 3)]}
    return joined.get(page, [(c, c) for c in range(4)])


def crescent(size, colour):
    s = 4
    im = Image.new("RGBA", (size * s, size * s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.ellipse([2 * s, 2 * s, (size - 2) * s, (size - 2) * s], fill=colour + (255,))
    cut = Image.new("L", im.size, 255)
    ImageDraw.Draw(cut).ellipse([(size * 0.34) * s, (-size * 0.05) * s, (size * 1.12) * s, (size * 0.80) * s], fill=0)
    im.putalpha(Image.composite(im.getchannel("A"), Image.new("L", im.size, 0), cut))
    return im.resize((size, size), Image.LANCZOS)


def header(im, signature):
    band = Image.new("RGBA", (W, HEADER_H), T.NIGHT + (238,))
    if signature:                                      # dusk sky -> ember horizon -> night, left to right
        sky = T.hgrad(W, HEADER_H, [(0.0, T.lerp(T.DUSK, T.NIGHT, 0.2) + (255,)), (0.13, T.DUSK + (255,)),
                                    (0.30, T.lerp(T.DUSK, T.ACCENTS["ember"][0], 0.38) + (255,)),
                                    (0.46, T.lerp(T.NIGHT, T.DUSK, 0.5) + (255,)), (1.0, T.NIGHT + (255,))])
        band = sky
    im.alpha_composite(band, (0, 0))
    line = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(line)
    if signature:
        glow = T.hgrad(W, 3, [(0.0, T.ACCENTS["ember"][0] + (255,)), (0.35, T.ACCENTS["ember"][1] + (255,)),
                              (0.6, T.ACCENTS["ember"][2] + (255,)), (1.0, T.ACCENTS["ember"][1] + (255,))])
        line.alpha_composite(glow, (0, HEADER_H - 2))
        im.alpha_composite(line.filter(ImageFilter.GaussianBlur(7)))
        im.alpha_composite(line.filter(ImageFilter.GaussianBlur(2)))
        im.alpha_composite(line)
        im.alpha_composite(crescent(24, T.GOLD), (18, 3))
    else:
        d.line([(0, HEADER_H - 1), (W, HEADER_H - 1)], fill=T.HAZE + (200,), width=1)
        im.alpha_composite(line)


def panels(im, page, signature):
    for c0, c1 in panel_spans(page):
        box = [SLOT_X[c0] - PANEL_PAD, PANEL_TOP, SLOT_X[c1] + SLOT_W + PANEL_PAD - 1, PANEL_BOTTOM - 1]
        layer = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(layer)
        d.rounded_rectangle(box, 12, fill=T.TARMAC + (196,))
        im.alpha_composite(layer)
        edge = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        d = ImageDraw.Draw(edge)
        if signature:
            d.rounded_rectangle(box, 12, outline=T.lerp(T.ACCENTS["ember"][0], T.TARMAC, 0.45) + (255,), width=1)
            cap = Image.new("RGBA", (W, H), (0, 0, 0, 0))                # the lit top edge
            ImageDraw.Draw(cap).line([(box[0] + 14, box[1]), (box[2] - 14, box[1])], fill=T.ACCENTS["ember"][1] + (255,), width=2)
            im.alpha_composite(cap.filter(ImageFilter.GaussianBlur(6)))
            edge.alpha_composite(cap)
        else:
            d.rounded_rectangle(box, 12, outline=T.HAZE + (150,), width=1)
        im.alpha_composite(edge)


def ember_rim(im):
    """NOCTO only: a faint warm light along the page's edges."""
    rim = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(rim).rectangle([0, HEADER_H, W - 1, H - 1], outline=T.ACCENTS["ember"][1] + (255,), width=5)
    rim = rim.filter(ImageFilter.GaussianBlur(14))
    rim.putalpha(rim.getchannel("A").point(lambda v: int(v * 0.75)))
    im.alpha_composite(rim)


def background(page):
    signature = page == T.SIGNATURE
    im = artwork(U.ART[page])
    if signature:
        ember_rim(im)
    header(im, signature)
    panels(im, page, signature)
    if page == "MAIN":                                 # the brand, small, in the header's free middle
        lg = logo(96)
        im.alpha_composite(lg, (330, (HEADER_H - lg.height) // 2))
    if page == "SETUP":                                # and large, in SETUP's free fourth column
        lg = logo(250)
        x0 = SLOT_X[3] + (SLOT_W - lg.width) // 2
        im.alpha_composite(lg, (x0, SLOT_Y[2] + 20))
    return im.convert("RGB")


def main():
    os.makedirs(OUT, exist_ok=True)
    for old in os.listdir(OUT):                        # the Phase 3-6 backgrounds are replaced
        if old.startswith("bg_") and old.endswith(".png"):
            os.remove(os.path.join(OUT, old))
    for page in U.PAGES:
        path = os.path.join(OUT, U.BACKS[page])
        background(page).save(path, optimize=True)
        print("%-16s %4d kB" % (U.BACKS[page], os.path.getsize(path) // 1024))


if __name__ == "__main__":
    main()
