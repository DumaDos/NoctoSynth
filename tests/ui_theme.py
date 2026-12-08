# The palette of the final look (DESIGN.md 5.5, Phase 7) and the small drawing tools every image uses.
#
# Idea: a night city. Everything around the controls is muted (night, wet tarmac, concrete, teal haze);
# the controls are the clean, glossy colours of the cars and lights; text is warm headlight white.
# Every page key has one cool or pale accent. NOCTO, the signature page, is the only warm one: an ember
# gradient (red -> amber -> gold, the dusk horizon) with a glow.
#
# Colours are (r, g, b) tuples here; skin JSON wants "aarrggbb" strings (argb()).
from PIL import Image, ImageDraw, ImageFilter, ImageFont

S = 3                                   # every image is drawn S times larger and scaled down (smooth edges)


def rgb(h):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def argb(c, a=255):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


def hexs(c):
    return "#%02X%02X%02X" % tuple(c[:3])


# ---- muted surroundings ------------------------------------------------------------------------
NIGHT = rgb("#0B0E0E")                  # page base, header band
TARMAC = rgb("#151A1C")                 # panels behind the columns
CONCRETE = rgb("#1E2423")               # control bodies, cards, cells
HAZE = rgb("#33474C")                   # panel edges, grid lines (teal haze)
DUSK = rgb("#27364A")                   # the header's cool end
TRACK = rgb("#2A3336")                  # unlit arcs, tracks, meter slots
# ---- text ------------------------------------------------------------------------------------------
TEXT = rgb("#F0EBE0")                   # values: warm headlight white
LABEL = rgb("#A3ABA5")                  # captions: concrete grey, lifted for 4.5 : 1 on the panels
DIM_TEXT, DIM_LABEL = rgb("#6C746F"), rgb("#59615D")   # a resting control
INK = rgb("#0E1110")                    # text on a lit (accent-filled) button
# ---- vibrant controls ------------------------------------------------------------------------------
# name: (lo, main, hi, glow strength). An arc or bar runs lo -> main -> hi along its length.
ACCENTS = {
    "teal":   (rgb("#3FA9B8"), rgb("#5FD0D8"), rgb("#9AE8EC"), 0.45),
    "sky":    (rgb("#4C86D0"), rgb("#6FA8E8"), rgb("#A5CBF5"), 0.45),
    "mint":   (rgb("#63BE58"), rgb("#8EE07C"), rgb("#B9F0A8"), 0.45),
    "yellow": (rgb("#CDB04A"), rgb("#E8CF6A"), rgb("#F6E59C"), 0.45),
    "ember":  (rgb("#E5533A"), rgb("#F09A4A"), rgb("#FFD27A"), 1.0),     # NOCTO only
}
RED = rgb("#E5483A")                    # the playing step, peaks: lights only, never small text
CORAL = rgb("#F2695C")
GOLD = rgb("#FFD27A")
DEFAULT = "teal"
# The accent of each page (pages of one key share it).
PAGE_ACCENT = {"MAIN": "teal", "WAVE": "sky", "VOICE": "sky", "SHAPE": "sky", "NOCTO": "ember",
               "ENV": "mint", "MOTION": "mint", "MOD": "sky", "SEQ": "yellow", "STEPS": "yellow",
               "COLOR": "teal", "SPACE": "teal", "SETUP": "teal", "FINE": "teal"}
SIGNATURE = "NOCTO"


def main(accent):
    return ACCENTS[accent][1]


def lerp(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(len(a)))


def ramp(accent, t):
    """The accent's gradient at t = 0..1 (lo -> main -> hi)."""
    lo, mid, hi, _g = ACCENTS[accent]
    t = max(0.0, min(1.0, t))
    return lerp(lo, mid, t * 2.0) if t < 0.5 else lerp(mid, hi, t * 2.0 - 1.0)


# ---- contrast (WCAG 2) -----------------------------------------------------------------------------
def luminance(c):
    def lin(v):
        v /= 255.0
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2])


def contrast(a, b):
    la, lb = luminance(a), luminance(b)
    return (max(la, lb) + 0.05) / (min(la, lb) + 0.05)


# ---- drawing ---------------------------------------------------------------------------------------
def canvas(w, h):
    im = Image.new("RGBA", (int(w * S), int(h * S)), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im)


def down(im, w, h):
    return im.resize((int(w), int(h)), Image.LANCZOS)


def font(size):
    return ImageFont.load_default(size=size)


def rr(d, box, r, fill=None, outline=None, width=1.0):
    """Rounded rectangle in screen pixels on a canvas drawn S times larger."""
    x0, y0, x1, y1 = box
    d.rounded_rectangle([x0 * S, y0 * S, x1 * S - 1, y1 * S - 1], radius=r * S, fill=fill, outline=outline,
                        width=max(1, int(round(width * S))))


def bloom(layer, radius, strength):
    """A soft glow of everything on `layer` (blurred, its alpha scaled by strength)."""
    g = layer.filter(ImageFilter.GaussianBlur(radius * S))
    if strength != 1.0:
        a = g.getchannel("A").point(lambda v: int(min(255, v * strength)))
        g.putalpha(a)
    return g


def vgrad(w, h, top, bottom):
    """A w x h image running from colour `top` to `bottom` (RGBA tuples)."""
    col = Image.new("RGBA", (1, 256))
    for y in range(256):
        col.putpixel((0, y), lerp(top, bottom, y / 255.0))
    return col.resize((int(w), int(h)), Image.BILINEAR)


def hgrad(w, h, stops):
    """A w x h image running left to right through `stops` [(t, rgba), ...]."""
    row = Image.new("RGBA", (256, 1))
    for x in range(256):
        t = x / 255.0
        for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
            if t0 <= t <= t1:
                row.putpixel((x, 0), lerp(c0, c1, (t - t0) / max(1e-9, t1 - t0)))
                break
    return row.resize((int(w), int(h)), Image.BILINEAR)


def masked(fill_im, mask_im):
    """fill_im with mask_im's alpha (both the same size)."""
    out = fill_im.copy()
    a = mask_im.getchannel("A")
    if fill_im.mode == "RGBA":
        from PIL import ImageChops
        a = ImageChops.multiply(a, fill_im.getchannel("A"))
    out.putalpha(a)
    return out


def film(frames, path, max_strip):
    w, h = frames[0].size
    assert h * len(frames) <= max_strip, "%s: %d px is taller than any strip seen to load (%d)" % (path, h * len(frames), max_strip)
    strip = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames):
        strip.paste(f, (0, i * h))
    strip.save(path, optimize=True)
