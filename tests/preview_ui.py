# Draws the built skin's pages as PNGs, to look at the layout on the computer.
#
#   python plugins/NoctoSynth/tests/preview_ui.py [--set "Step Lane=1" --set "Orbit Shape=0.2" ...] [--bank 1]
#
# It reads build/<folder>/Plugin Skins/TUI.json and build/params.json and writes build/preview/<PAGE>.png
# plus build/preview/all.png. Values are the plugin's defaults (INI Basic) unless --set gives a
# parameter another 0..1 position; --bank N also outlines Q-Link rectangle N with its badge.
#
# This is a sketch of what the MPC draws, not the MPC: it uses Pillow's built-in font instead of
# Titillium Web, and it only knows the widgets this skin uses (film strips, labels, buttons, meters,
# the XY pad, the envelope). It is for catching overlaps and cut-off text before installing.
#
# It also measures every caption and value against the pixels behind it (the page's background, its
# panel, any glow) and reports those under 4.5 : 1. Push the read-outs up to see the worst case:
#   --set "Cloud Now=1" --set "Halo Now=1" --set "Out Level=1" --set "Reverb Now=1" --set "Delay Now=1"
import argparse
import json
import os
import re
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import ui_theme as T  # noqa: E402

W, H = 1280, 628
MIN_CONTRAST = 4.5                                        # text against what lies behind it (DESIGN.md 5.5)
RESTING = {T.argb(T.DIM_LABEL), T.argb(T.DIM_TEXT)}       # a resting control's text is meant to be dim


def argb(c):
    v = int(c, 16)
    return ((v >> 16) & 255, (v >> 8) & 255, v & 255, (v >> 24) & 255)


def argb_text(c):
    return "%02x%02x%02x%02x" % (c[3], c[0], c[1], c[2])


class Preview:
    def __init__(self, skins, params, overrides):
        self.skins = skins
        self.params = {p["index"]: p for p in params}
        self.norm = {p["index"]: p["default"] for p in params}
        self.text = {p["index"]: p["display"] for p in params}
        by_name = {p["name"]: p for p in params}
        for name, v in overrides.items():
            p = by_name[name]
            self.norm[p["index"]] = v
            if p.get("choices"):
                self.text[p["index"]] = p["choices"][int(round(v * (len(p["choices"]) - 1)))]
            else:
                self.text[p["index"]] = "(%.2f)" % v
        self.images = {}
        self.cut = []                                     # texts wider than their box
        self.low = []                                     # texts with less than MIN_CONTRAST against what is behind them

    def measure(self, canvas, box, colour, text):
        """The contrast of a text against the pixels behind it (the 5 % worst pixels are left out: a thin line)."""
        x0, y0, x1, y1 = [int(v) for v in box]
        x0, y0, x1, y1 = max(0, x0), max(0, y0), min(W, x1), min(H, y1)
        if x1 - x0 < 2 or y1 - y0 < 2 or argb_text(colour) in RESTING:
            return
        crop = canvas.crop((x0, y0, x1, y1)).convert("RGB")
        px = [crop.getpixel((i, j)) for j in range(0, crop.height, 2) for i in range(0, crop.width, 2)]
        ratios = sorted(T.contrast(colour[:3], p) for p in px)
        worst = ratios[len(ratios) // 20]
        if worst < MIN_CONTRAST:
            self.low.append((text, round(worst, 1)))

    def img(self, file):
        if file not in self.images:
            self.images[file] = Image.open(os.path.join(self.skins, file)).convert("RGBA")
        return self.images[file]

    @staticmethod
    def index(hname, remap):
        hname = remap.get(hname, hname)
        hit = re.search(r"Parameter (\d+)$", hname or "")
        return int(hit.group(1)) if hit else None

    def visible(self, bounds):
        for h in bounds.get("additionalInvalidatingHandles", []):
            a = h.split("/")
            pi = self.index(h, {})
            if pi is None:
                continue
            if a[0] == "IndexedEnabling":
                if int(round(self.norm[pi] * (int(a[2]) - 1))) != int(a[1]):
                    return False
            elif a[0] == "RangedEnabling":
                if not int(a[1]) <= int(round(self.norm[pi] * (int(a[3]) - 1))) <= int(a[2]):
                    return False
        return True

    def frame(self, file, frames, t):
        im = self.img(file)
        fh = im.height // frames
        i = max(0, min(frames - 1, int(round(t * (frames - 1)))))
        return im.crop((0, i * fh, im.width, (i + 1) * fh))

    def draw(self, canvas, node, ox, oy, remap, defs):
        cd, b = node["componentData"], node["bounds"]
        if b.get("whenVisible") == "WhenFocussed" or not self.visible(b):
            return
        x, y, w, h = [int(float(v)) for v in b["bounds"].split()]
        x, y = x + ox, y + oy
        wtype, data = cd["type"], cd["data"]
        if wtype in defs:
            sub = {m["key"]: m["value"] for m in node["handle remapping"]["map"]}
            for ch in defs[wtype]["componentsData"]:
                self.draw(canvas, ch, x, y, sub, defs)
            return
        d = ImageDraw.Draw(canvas)
        if wtype == "Image":
            if data.get("imageType") == "FilmStrip":
                pi = self.index(data["handleName"], remap)
                canvas.alpha_composite(self.frame(data["image"], data["numFrames"], self.norm.get(pi, 0.0)), (x, y))
            else:
                canvas.alpha_composite(self.img(data["image"]), (x, y))
        elif wtype == "Knob":
            pi = self.index(data["handleName"], remap)
            canvas.alpha_composite(self.frame(data["filmStrip"], data["numFrames"], self.norm.get(pi, 0.0)), (x, y))
        elif wtype == "Button":
            pi = self.index(data["handleName"], remap)
            n, v = data["numButtonsInGroup"], self.norm.get(pi, 0.0)
            on = v >= 0.5 if n == 1 else int(round(v * (n - 1))) == data["buttonId"]
            canvas.alpha_composite(self.img(data["onImage"] if on else data["offImage"]), (x, y))
        elif wtype == "Label":
            pi = self.index(data["handleName"], remap)
            kind = data["type"]
            text = data.get("text", "") if kind == "Text" else (self.params[pi]["name"] if kind == "Name" else self.text.get(pi, "?")) if pi is not None else "?"
            st = data["textStyle"]
            font = ImageFont.load_default(size=max(8, int(round(st["font"]["height"] * 0.74))))
            tw = d.textlength(text, font=font)
            if tw > w + 1:
                self.cut.append((text, int(tw), w))
            just = st["justification"]
            tx = x + w - tw if "right" in just else (x + (w - tw) / 2 if "horizontallyCentred" in just else x)
            ty = y + h / 2 if "verticallyCentred" in just or True else y
            if text.strip():
                self.measure(canvas, d.textbbox((tx, ty), text, font=font, anchor="lm"), argb(st["colour"]), text)
            d.text((tx, ty), text, font=font, fill=argb(st["colour"]), anchor="lm")
        elif wtype == "Meter":
            pi = self.index(data["peakHandle"], remap)
            v = self.norm.get(pi, 0.0)
            off, on = self.img(data["inactiveImage"]), self.img(data["peakImage"])
            canvas.alpha_composite(off, (x, y))
            hold = argb(data.get("peakHoldColour", "00000000"))
            size = data.get("peakHoldSize", 1)
            if data["direction"] == "Right":
                if v * off.width >= 1:
                    canvas.alpha_composite(on.crop((0, 0, int(v * off.width), on.height)), (x, y))
                if hold[3]:
                    hx = x + int(v * (off.width - size))
                    ImageDraw.Draw(canvas).rectangle([hx, y, hx + size - 1, y + off.height - 1], fill=hold)
                return
            if data["direction"] == "UpDown":
                mid = off.height / 2.0
                y0, y1 = (mid - (v - 0.5) * off.height, mid) if v >= 0.5 else (mid, mid + (0.5 - v) * off.height)
            else:
                y0, y1 = off.height * (1.0 - v), off.height
            if y1 - y0 >= 1:
                canvas.alpha_composite(on.crop((0, int(y0), on.width, int(y1))), (x, y + int(y0)))
            if hold[3]:
                hy = y + int((1.0 - v) * (off.height - size))
                ImageDraw.Draw(canvas).rectangle([x, hy, x + off.width - 1, hy + size - 1], fill=hold)
        elif wtype == "XYPad":
            px, py = self.index(data["xPositionHandle"], remap), self.index(data["yPositionHandle"], remap)
            puck = self.img(data["image"])
            cx = x + self.norm[px] * w - puck.width / 2
            cy = y + (1.0 - self.norm[py]) * h - puck.height / 2
            canvas.alpha_composite(puck, (int(max(x, min(x + w - puck.width, cx))), int(max(y, min(y + h - puck.height, cy)))))
        elif wtype == "Envelope":
            a, dd, s, r = [self.norm[self.index(data[k], remap)] for k in ("attackHandle", "decayHandle", "sustainHandle", "releaseHandle")]
            d.rounded_rectangle([x, y, x + w - 1, y + h - 1], 8, fill=argb(data["backgroundColour"]), outline=argb(data["scaleColour"]))
            d.text((x + 12, y + 18), data["envelopeName"], font=ImageFont.load_default(size=18), fill=T.TEXT + (255,), anchor="lm")
            x0, x1, top, bot = x + 14, x + w - 14, y + 44, y + h - 14
            seg = (x1 - x0) / 4.0
            pts = [(x0, bot), (x0 + a * seg, top), (x0 + a * seg + dd * seg, bot - s * (bot - top)),
                   (x0 + 3 * seg, bot - s * (bot - top)), (x0 + 3 * seg + r * seg, bot)]
            d.line(pts, fill=argb(data["lineColour"]), width=3)
            for px, py in pts[1:]:
                d.ellipse([px - 7, py - 5, px + 7, py + 5], outline=T.TEXT + (255,), fill=T.NIGHT + (255,), width=2)

    def page(self, tab, defs, bank):
        canvas = Image.new("RGBA", (W, H), T.NIGHT + (255,))
        bg = tab["componentDefinition"]["backgroundData"]["unfocussed"].get("image")
        if bg:
            canvas.alpha_composite(self.img(bg).resize((W, H)), (0, 0))
        for ch in tab["componentDefinition"]["componentsData"]:
            self.draw(canvas, ch, 0, 0, {}, defs)
        rects = tab.get("qlinkBoundsData", [])
        if bank and bank <= len(rects):
            x, y, w, h = [int(v) for v in rects[bank - 1].split()]
            d = ImageDraw.Draw(canvas)
            d.rounded_rectangle([x, y, x + w - 1, y + h - 1], 8, outline=(255, 255, 255, 255), width=2)
            d.rounded_rectangle([x, y, x + 26, y + 26], 6, fill=(255, 255, 255, 255))     # about where the Q badge sits
            d.text((x + 13, y + 13), "Q", font=ImageFont.load_default(size=16), fill=(0, 0, 0, 255), anchor="mm")
        return canvas


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--set", action="append", default=[], help='"Parameter name=0..1"')
    ap.add_argument("--bank", type=int, default=0)
    ap.add_argument("--out", default=os.path.join(PROJECT, "build", "preview"))
    args = ap.parse_args()
    with open(os.path.join(PROJECT, "plugin.json"), encoding="utf-8") as f:
        m = json.load(f)
    skins = os.path.join(PROJECT, "build", "%s - VST - %s" % (m["manufacturer"], m["name"]), "Plugin Skins")
    with open(os.path.join(skins, "TUI.json"), encoding="utf-8") as f:
        tui = json.load(f)
    with open(os.path.join(PROJECT, "build", "params.json"), encoding="utf-8") as f:
        params = json.load(f)["params"]
    over = {}
    for s in args.set:
        name, v = s.rsplit("=", 1)
        over[name] = float(v)
    pv = Preview(skins, params, over)
    pd = tui["pageData"]
    defs = {d["key"]: d["value"] for d in pd["componentDefinitions"]["localComponentDefinitions"]}
    os.makedirs(args.out, exist_ok=True)
    fails = 0
    sheet = Image.new("RGB", (2 * W // 2, ((len(pd["tabs"]) + 1) // 2) * (H // 2)), (0, 0, 0))
    for i, tab in enumerate(pd["tabs"]):
        pv.cut, pv.low = [], []
        im = pv.page(tab, defs, args.bank).convert("RGB")
        im.save(os.path.join(args.out, "%02d_%s.png" % (i + 1, tab["tabName"].replace(" ", "_"))))
        sheet.paste(im.resize((W // 2, H // 2)), ((i % 2) * (W // 2), (i // 2) * (H // 2)))
        wide = sorted(set(pv.cut))
        low = sorted(set(pv.low))
        fails += len(low)
        print("%-7s key %d sub %d%s%s" % (tab["tabName"], tab["fnKeyIndex"] + 1, tab["fnKeySubIndex"] + 1,
                                        "".join("\n    wider than its box here (the MPC's font differs): %r %d > %d px" % c for c in wide),
                                        "".join("\n    LOW CONTRAST: %r is %.1f : 1 against what is behind it" % c for c in low)))
    sheet.save(os.path.join(args.out, "all.png"))
    print("contrast: %s" % ("every caption and value is at least %.1f : 1 against what is behind it" % MIN_CONTRAST if not fails
                            else "%d texts are below %.1f : 1" % (fails, MIN_CONTRAST)))
    print("wrote %s" % args.out)


if __name__ == "__main__":
    main()
