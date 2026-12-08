# The controls of the final look, drawn with Pillow to look like hardware (your direction, Phase 7):
#
#   knob      a mixer knob seen from above: a fluted dark skirt, a cap in the page's colour with a
#             white pointer line, a drop shadow, and an LED ring around it that shows the value
#   fader     a console fader: a recessed slot with a printed scale, a ridged cap with a centre line,
#             the slot lit up to the cap
#   button    a hardware push button: raised and dark when off, pressed in and lit from inside when
#             on (switch segments, the SYNC buttons, the Level / Pitch buttons)
#   toggle    a rocker switch for on / off settings
#   ring      a macro: an encoder's ring of LEDs around a small round display for the value
#   card      a list: a small display window set into the panel
#
# Each function returns Pillow images at their size on screen (a list of frames for a film strip).
# The MPC draws film-strip frames and button images at their own size, never scaled, so the sizes
# are the kit sizes tools/gen_ui.py lays out: knob 90, small knob 56, fader 248 x 36, switch
# segments 122 / 80 / 58 x 40, toggle 64 x 32. Light comes from the top left on every piece.
import math

from PIL import Image, ImageDraw, ImageFilter

import ui_theme as T
from ui_theme import S

FRAMES = 127
SHADE = T.lerp(T.CONCRETE, T.TEXT, 0.20)                 # the lit side of dark plastic
DEEP = T.lerp(T.NIGHT, (0, 0, 0), 0.4)                   # a recess


def _polar(cx, cy, r, deg):
    return cx + r * math.cos(math.radians(deg)), cy + r * math.sin(math.radians(deg))


def _arc(d, box, a0, a1, colour, width):
    """An arc with round ends; angles in degrees, clockwise from 3 o'clock."""
    if a1 - a0 < 0.05:
        return
    d.arc(box, a0, a1, fill=colour, width=width)
    cx, cy = (box[0] + box[2]) / 2.0, (box[1] + box[3]) / 2.0
    r = (box[2] - box[0]) / 2.0 - width / 2.0
    for a in (a0, a1):
        x, y = _polar(cx, cy, r, a)
        d.ellipse([x - width / 2.0, y - width / 2.0, x + width / 2.0, y + width / 2.0], fill=colour)


def _value_arc(size, accent, box, width, t, bipolar):
    """The lit part of an LED ring as its own layer: lo -> hi along the sweep, in small steps."""
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    a0, a1 = (270.0, 135.0 + 270.0 * t) if bipolar else (135.0, 135.0 + 270.0 * t)
    lo, hi = min(a0, a1), max(a0, a1)
    if hi - lo < 0.6:
        return im
    a = lo
    while a < hi:
        b = min(hi, a + 6.0)
        u = ((a + b) / 2.0 - 135.0) / 270.0
        shade = abs(u - 0.5) * 2.0 if bipolar else u
        _arc(d, box, a, b + 0.8 if b < hi else b, T.ramp(accent, shade) + (255,), width)
        a = b
    return im


def _lit(n, light, dark):
    """An n x n fill lit from the top left."""
    big = T.vgrad(n * 2, n * 2, light + (255,), dark + (255,)).rotate(38, resample=Image.BILINEAR)
    return big.crop((n // 2, n // 2, n // 2 + n, n // 2 + n))


def _disc(n, cx, cy, r):
    m = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(m).ellipse([cx - r, cy - r, cx + r, cy + r], fill=(255, 255, 255, 255))
    return m


def knob(size, accent, bipolar=False, frames=FRAMES):
    n = size * S
    cx = cy = n / 2.0
    led_w = max(3.4, size * 0.052)
    margin = 4.0                                            # room for the LED ring's glow
    box = [margin * S, margin * S, n - margin * S, n - margin * S]
    skirt_r = (size / 2.0 - margin - led_w - max(3.0, size * 0.05)) * S
    cap_r = skirt_r * 0.70
    width = int(round(led_w * S))
    flutes = 20 if size >= 80 else 14

    under = Image.new("RGBA", (n, n), (0, 0, 0, 0))          # the unlit ring and the knob's shadow
    d = ImageDraw.Draw(under)
    _arc(d, box, 135, 405, T.TRACK + (255,), width)
    if bipolar:
        x0, y0 = _polar(cx, cy, n / 2.0 - margin * S - width - S, 270)
        d.line([(x0, margin * S - S), (x0, y0)], fill=T.TEXT + (255,), width=int(1.6 * S))
    shadow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse([cx - skirt_r + 2 * S, cy - skirt_r + 3.5 * S, cx + skirt_r + 2 * S, cy + skirt_r + 3.5 * S], fill=(0, 0, 0, 190))
    shadow = shadow.filter(ImageFilter.GaussianBlur(2.6 * S))

    skirt_fill = _lit(n, SHADE, DEEP)
    skirt_mask = _disc(n, cx, cy, skirt_r)
    cap = Image.new("RGBA", (n, n), (0, 0, 0, 0))            # the cap: lighting is fixed, so it is drawn once
    main = T.main(accent)
    cap.alpha_composite(T.masked(_lit(n, T.lerp(main, (255, 255, 255), 0.22), T.lerp(main, T.NIGHT, 0.62)), _disc(n, cx, cy, cap_r)))
    cd = ImageDraw.Draw(cap)
    cd.ellipse([cx - cap_r, cy - cap_r, cx + cap_r, cy + cap_r], outline=T.lerp(main, T.NIGHT, 0.72) + (255,), width=max(1, int(1.0 * S)))
    cd.arc([cx - cap_r + 2 * S, cy - cap_r + 2 * S, cx + cap_r - 2 * S, cy + cap_r - 2 * S], 195, 262, fill=(255, 255, 255, 95), width=max(1, int(1.2 * S)))
    strength = T.ACCENTS[accent][3]
    out = []
    for i in range(frames):
        t = i / (frames - 1.0)
        a = 135.0 + 270.0 * t
        im = under.copy()
        arc = _value_arc(n, accent, box, width, t, bipolar)
        im.alpha_composite(T.bloom(arc, size * 0.05, strength))
        im.alpha_composite(arc)
        im.alpha_composite(shadow)
        skirt = Image.new("RGBA", (n, n), (0, 0, 0, 0))      # the fluted skirt turns with the value
        sd = ImageDraw.Draw(skirt)
        fw = 2.0 * math.pi * skirt_r / flutes
        for k in range(flutes):
            ang = a + 360.0 * (k + 0.5) / flutes
            p0, p1 = _polar(cx, cy, cap_r - S, ang), _polar(cx, cy, skirt_r + S, ang)
            sd.line([p0, p1], fill=(0, 0, 0, 120), width=max(1, int(fw * 0.34)))
            q0, q1 = _polar(cx, cy, cap_r - S, ang + 360.0 / flutes * 0.30), _polar(cx, cy, skirt_r + S, ang + 360.0 / flutes * 0.30)
            sd.line([q0, q1], fill=(255, 255, 255, 30), width=max(1, int(fw * 0.14)))
        body = skirt_fill.copy()
        body.alpha_composite(skirt)
        body = T.masked(body, skirt_mask)
        bd = ImageDraw.Draw(body)
        bd.ellipse([cx - skirt_r, cy - skirt_r, cx + skirt_r, cy + skirt_r], outline=(0, 0, 0, 150), width=max(1, int(1.3 * S)))
        im.alpha_composite(body)
        im.alpha_composite(cap)
        pd = ImageDraw.Draw(im)                              # the pointer line: across the cap, down the skirt
        p0, p1 = _polar(cx, cy, cap_r * 0.30, a), _polar(cx, cy, skirt_r - 1.2 * S, a)
        w = int(round(max(2.2, size * 0.040) * S))
        pd.line([p0, p1], fill=(0, 0, 0, 140), width=w + int(1.6 * S))
        pd.line([p0, p1], fill=T.TEXT + (255,), width=w)
        for p in (p0, p1):
            pd.ellipse([p[0] - w / 2.0, p[1] - w / 2.0, p[0] + w / 2.0, p[1] + w / 2.0], fill=T.TEXT + (255,))
        out.append(T.down(im, size, size))
    return out


def _fader_cap(length, across, accent, vertical=False):
    """A console fader cap, `length` along the travel and `across` over the slot, with 4 px of room for its shadow."""
    w, h = length + 8, across + 8
    im, d = T.canvas(w, h)
    sh, sd = T.canvas(w, h)
    T.rr(sd, (5, 6.5, w - 3, h - 1.5), 3, fill=(0, 0, 0, 185))
    im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(1.8 * S)))
    m, md = T.canvas(w, h)
    T.rr(md, (4, 4, w - 4, h - 4), 3, fill=(255, 255, 255, 255))
    # a dished cap: bright at both ends of the travel, darker in the middle where the finger sits
    edge, dip = T.lerp(T.LABEL, T.TEXT, 0.25) + (255,), T.lerp(T.CONCRETE, T.LABEL, 0.30) + (255,)
    face = T.hgrad(w * S, h * S, [(0.0, edge), (0.16, T.lerp(T.CONCRETE, T.LABEL, 0.75) + (255,)), (0.5, dip), (0.84, T.lerp(T.CONCRETE, T.LABEL, 0.55) + (255,)), (1.0, T.lerp(T.CONCRETE, T.LABEL, 0.25) + (255,))])
    im.alpha_composite(T.masked(face, m))
    d = ImageDraw.Draw(im)
    for k in (-3, -2, -1, 1, 2, 3):                            # grip ridges across the travel
        x = (w / 2.0 + k * 3.0 + (0.9 if k > 0 else -0.9)) * S
        d.line([(x, 6.5 * S), (x, (h - 6.5) * S)], fill=(0, 0, 0, 120), width=max(1, int(0.9 * S)))
        d.line([(x + 0.9 * S, 6.5 * S), (x + 0.9 * S, (h - 6.5) * S)], fill=(255, 255, 255, 46), width=max(1, int(0.6 * S)))
    line, ld = T.canvas(w, h)                                  # the centre line, in the page's colour
    T.rr(ld, (w / 2.0 - 1.1, 5.2, w / 2.0 + 1.1, h - 5.2), 1, fill=T.ACCENTS[accent][2] + (255,))
    im.alpha_composite(T.bloom(line, 1.6, 0.8))
    im.alpha_composite(line)
    T.rr(ImageDraw.Draw(im), (4, 4, w - 4, h - 4), 3, outline=(0, 0, 0, 170), width=0.8)
    return im.rotate(90, expand=True) if vertical else im


def _scale(d, x0, x1, y_top, y_bot, n=10):
    """The printed scale along a fader's slot: a tick every tenth, longer at the ends and the middle."""
    for k in range(n + 1):
        x = (x0 + (x1 - x0) * k / float(n)) * S
        long = k in (0, n // 2, n)
        for y, sgn in ((y_top, 1), (y_bot, -1)):
            d.line([(x, y * S), (x, (y + sgn * (5.0 if long else 3.0)) * S)], fill=T.LABEL + ((230,) if long else (120,)), width=max(1, int(0.9 * S)))


def fader(accent, bipolar=False, frames=FRAMES, w=248, h=36):
    cap_len, cap_across = 24, 28
    x0, x1 = 3 + cap_len / 2.0, w - 3 - cap_len / 2.0       # the cap's centre travels x0 .. x1
    mid = h / 2.0
    static, d = T.canvas(w, h)
    _scale(d, x0, x1, 2.0, h - 2.0)
    T.rr(d, (x0 - 5, mid - 3.5, x1 + 5, mid + 3.5), 3.5, fill=DEEP + (255,))                 # the slot
    T.rr(d, (x0 - 5, mid - 3.5, x1 + 5, mid + 3.5), 3.5, outline=T.lerp(T.CONCRETE, T.TEXT, 0.12) + (255,), width=0.7)
    stops = [(0.0, T.ACCENTS[accent][0] + (255,)), (0.5, T.ACCENTS[accent][1] + (255,)), (1.0, T.ACCENTS[accent][2] + (255,))]
    if bipolar:
        stops = [(0.0, T.ACCENTS[accent][2] + (255,)), (0.5, T.ACCENTS[accent][0] + (255,)), (1.0, T.ACCENTS[accent][2] + (255,))]
    grad = T.hgrad(w * S, h * S, stops)
    cap = _fader_cap(cap_len, cap_across, accent)
    strength = T.ACCENTS[accent][3]
    out = []
    for i in range(frames):
        t = i / (frames - 1.0)
        x = x0 + (x1 - x0) * t
        a, b = (min(x, w / 2.0), max(x, w / 2.0)) if bipolar else (x0 - 3.5, x)
        im = static.copy()
        if b - a > 0.8:
            m, md = T.canvas(w, h)
            T.rr(md, (a, mid - 1.6, b, mid + 1.6), 1.6, fill=(255, 255, 255, 255))
            bar = T.masked(grad, m)
            im.alpha_composite(T.bloom(bar, 3.0, strength))
            im.alpha_composite(bar)
        im.alpha_composite(cap, (int(round((x - cap_len / 2.0 - 4) * S)), int(round((mid - cap_across / 2.0 - 4) * S))))
        out.append(T.down(im, w, h))
    return out


def vfader(accent, frames, w, h, bipolar=False):
    """A step's bar as a small vertical fader (frame 0 = bottom)."""
    cap_len, cap_across = 16, 34
    y0, y1 = h - 4 - cap_len / 2.0, 4 + cap_len / 2.0       # the cap's centre travels y0 (bottom) .. y1 (top)
    mid = w / 2.0
    static, d = T.canvas(w, h)
    for k in range(9):
        y = (y0 + (y1 - y0) * k / 8.0) * S
        long = k in (0, 4, 8)
        for x, sgn in ((mid - 19, 1), (mid + 19, -1)):
            d.line([(x * S, y), ((x + sgn * (5.0 if long else 3.0)) * S, y)], fill=T.LABEL + ((230,) if long else (120,)), width=max(1, int(0.9 * S)))
    T.rr(d, (mid - 3.5, y1 - 5, mid + 3.5, y0 + 5), 3.5, fill=DEEP + (255,))
    T.rr(d, (mid - 3.5, y1 - 5, mid + 3.5, y0 + 5), 3.5, outline=T.lerp(T.CONCRETE, T.TEXT, 0.12) + (255,), width=0.7)
    grad = T.vgrad(w * S, h * S, T.ACCENTS[accent][2] + (255,), T.ACCENTS[accent][0] + (255,))
    cap = _fader_cap(cap_len, cap_across, accent, vertical=True)
    strength = T.ACCENTS[accent][3]
    out = []
    for i in range(frames):
        t = i / (frames - 1.0)
        y = y0 + (y1 - y0) * t
        a, b = (min(y, (y0 + y1) / 2.0), max(y, (y0 + y1) / 2.0)) if bipolar else (y, y0 + 3.5)
        im = static.copy()
        if b - a > 0.8:
            m, md = T.canvas(w, h)
            T.rr(md, (mid - 1.6, a, mid + 1.6, b), 1.6, fill=(255, 255, 255, 255))
            bar = T.masked(grad, m)
            im.alpha_composite(T.bloom(bar, 3.0, strength))
            im.alpha_composite(bar)
        im.alpha_composite(cap, (int(round((mid - cap_across / 2.0 - 4) * S)), int(round((y - cap_len / 2.0 - 4) * S))))
        out.append(T.down(im, w, h))
    return out


def button(w, h, text, on, accent, size=20, radius=6):
    """A hardware push button with its caption printed on it (labels over buttons swallow taps).
    Off: raised, dark. On: pressed in and lit from inside in the page's colour."""
    im, d = T.canvas(w, h)
    T.rr(d, (0.5, 0.5, w - 0.5, h - 0.5), radius + 1.5, fill=DEEP + (245,))            # the hole it sits in
    if on:
        m, md = T.canvas(w, h)
        T.rr(md, (2.5, 4, w - 2.5, h - 2), radius, fill=(255, 255, 255, 255))
        fill = T.vgrad(w * S, h * S, T.ACCENTS[accent][2] + (255,), T.ACCENTS[accent][1 if accent != "ember" else 0] + (255,))
        lit = T.masked(fill, m)
        im.alpha_composite(T.bloom(lit, 2.4, 0.5 * T.ACCENTS[accent][3] + 0.25))
        im.alpha_composite(lit)
        d = ImageDraw.Draw(im)
        d.line([((2.5 + radius) * S, 4.6 * S), ((w - 2.5 - radius) * S, 4.6 * S)], fill=(0, 0, 0, 70), width=max(1, int(1.2 * S)))   # pressed: its top edge is in shadow
        colour, ty = T.INK, (h + 2.0) / 2.0
    else:
        T.rr(d, (2.5, 4.5, w - 2.5, h - 2), radius, fill=T.lerp(T.CONCRETE, T.NIGHT, 0.65) + (255,))     # the button's side
        m, md = T.canvas(w, h)
        T.rr(md, (2.5, 2, w - 2.5, h - 4.5), radius, fill=(255, 255, 255, 255))
        im.alpha_composite(T.masked(T.vgrad(w * S, h * S, T.lerp(T.CONCRETE, T.TEXT, 0.20) + (255,), T.CONCRETE + (255,)), m))
        d = ImageDraw.Draw(im)
        d.line([((2.5 + radius) * S, 2.7 * S), ((w - 2.5 - radius) * S, 2.7 * S)], fill=(255, 255, 255, 70), width=max(1, int(0.9 * S)))   # raised: its top edge catches the light
        colour, ty = T.TEXT, (h - 2.5) / 2.0
    if text:
        f = T.font(size * S)
        while size > 11 and f.getlength(text) > (w - 12) * S:
            size -= 1
            f = T.font(size * S)
        ImageDraw.Draw(im).text((w * S / 2.0, ty * S), text, font=f, fill=colour + (255,), anchor="mm")
    return T.down(im, w, h)


def toggle(on, accent, w=64, h=32):
    """A rocker switch: the pressed half sits lower and darker; on, its mark is lit."""
    im, d = T.canvas(w, h)
    T.rr(d, (0.5, 0.5, w - 0.5, h - 0.5), 6, fill=DEEP + (250,))
    T.rr(d, (0.5, 0.5, w - 0.5, h - 0.5), 6, outline=T.lerp(T.CONCRETE, T.TEXT, 0.18) + (255,), width=0.8)
    half = w / 2.0
    for side in (0, 1):                                        # 0 = the O half (left), 1 = the I half (right)
        down = (side == 1) == on
        x0, x1 = (3, half) if side == 0 else (half, w - 3)
        m, md = T.canvas(w, h)
        T.rr(md, (x0, 3, x1, h - 3), 3, fill=(255, 255, 255, 255))
        top = T.lerp(T.CONCRETE, T.NIGHT, 0.35) if down else T.lerp(T.CONCRETE, T.TEXT, 0.30)
        bot = T.lerp(T.CONCRETE, T.NIGHT, 0.60) if down else T.lerp(T.CONCRETE, T.TEXT, 0.06)
        im.alpha_composite(T.masked(T.vgrad(w * S, h * S, top + (255,), bot + (255,)), m))
    d = ImageDraw.Draw(im)
    d.line([(half * S, 3 * S), (half * S, (h - 3) * S)], fill=(0, 0, 0, 150), width=max(1, int(1.0 * S)))
    d.ellipse([(half / 2.0 + 1.5 - 5) * S, (h / 2.0 - 5) * S, (half / 2.0 + 1.5 + 5) * S, (h / 2.0 + 5) * S],
              outline=(T.LABEL if on else T.TEXT) + (255,), width=max(1, int(1.6 * S)))
    mark, md = T.canvas(w, h)
    T.rr(md, (half * 1.5 - 1.5 - 1.6, h / 2.0 - 6, half * 1.5 - 1.5 + 1.6, h / 2.0 + 6), 1.6,
         fill=(T.ACCENTS[accent][2] if on else T.lerp(T.LABEL, T.NIGHT, 0.35)) + (255,))
    if on:
        im.alpha_composite(T.bloom(mark, 3.0, 1.0))
    im.alpha_composite(mark)
    return T.down(im, w, h)


def ring_window(size=90):
    """The small round display inside a macro's ring (its own image: the value's text lies over it, the ring over both)."""
    n = size * S
    cx = cy = n / 2.0
    im = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    r = n / 2.0 - 16 * S
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=DEEP + (235,), outline=T.lerp(T.CONCRETE, T.TEXT, 0.16) + (255,), width=max(1, int(1.0 * S)))
    d.arc([cx - r + 2.5 * S, cy - r + 2.5 * S, cx + r - 2.5 * S, cy + r - 2.5 * S], 200, 255, fill=(255, 255, 255, 46), width=max(1, int(1.2 * S)))
    return T.down(im, size, size)


def ring(accent, frames=FRAMES, size=90, leds=25):
    """A macro: an encoder's ring of LEDs, lit up to the value, around a small round display (ring_window)."""
    n = size * S
    cx = cy = n / 2.0
    width = int(7 * S)
    box = [6 * S, 6 * S, n - 6 * S, n - 6 * S]
    step = 270.0 / leds
    static = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(static)
    for k in range(leds):
        d.arc(box, 135 + k * step + step * 0.19, 135 + (k + 1) * step - step * 0.19, fill=T.TRACK + (255,), width=width)
    out = []
    for i in range(frames):
        t = i / (frames - 1.0)
        lit = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        ld = ImageDraw.Draw(lit)
        for k in range(leds):
            b = max(0.0, min(1.0, t * leds - k))
            if b > 0.0:
                ld.arc(box, 135 + k * step + step * 0.19, 135 + (k + 1) * step - step * 0.19,
                       fill=T.ramp(accent, k / (leds - 1.0)) + (int(255 * b),), width=width)
        im = static.copy()
        im.alpha_composite(T.bloom(lit, 4.0, T.ACCENTS[accent][3] + 0.2))
        im.alpha_composite(lit)
        out.append(T.down(im, size, size))
    return out


def window(w, h, radius=8, accent=None):
    """A display window set into the panel: dark glass, a shadowed top edge, a lit bottom edge."""
    im, d = T.canvas(w, h)
    T.rr(d, (0, 0, w, h), radius, fill=T.lerp(T.CONCRETE, T.TEXT, 0.14) + (255,))               # the bezel
    m, md = T.canvas(w, h)
    T.rr(md, (1.5, 1.5, w - 1.5, h - 1.5), radius - 1, fill=(255, 255, 255, 255))
    im.alpha_composite(T.masked(T.vgrad(w * S, h * S, DEEP + (255,), T.lerp(T.NIGHT, T.DUSK, 0.22) + (255,)), m))
    d = ImageDraw.Draw(im)
    d.line([((radius + 1) * S, 2.6 * S), ((w - radius - 1) * S, 2.6 * S)], fill=(0, 0, 0, 150), width=max(1, int(1.6 * S)))
    if accent:
        bar, bd = T.canvas(w, h)
        T.rr(bd, (7, 14, 10.5, h - 14), 1.7, fill=(255, 255, 255, 255))
        bar = T.masked(T.vgrad(w * S, h * S, T.ACCENTS[accent][2] + (255,), T.ACCENTS[accent][0] + (255,)), bar)
        im.alpha_composite(T.bloom(bar, 3.0, T.ACCENTS[accent][3]))
        im.alpha_composite(bar)
    return im


def card(accent, w=270, h=99):
    """A name card: a display window with the page's colour as a lit bar at its left, two arrows at its right."""
    im = window(w, h, 9, accent)
    d = ImageDraw.Draw(im)
    for cy, up in ((38, True), (60, False)):
        k = 5 if up else -5
        d.polygon([(248 * S, (cy + k) * S), (256 * S, (cy + k) * S), (252 * S, (cy - k * 0.8) * S)], fill=T.LABEL + (255,))
    return T.down(im, w, h)
