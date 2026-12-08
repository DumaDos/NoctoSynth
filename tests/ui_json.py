# Building blocks for the skin files (TUI.json): entries, labels, images, meters, definitions.
# Used by postbuild.py, tests/ui_looks.py and tests/ui_pieces.py.
#
# The helpers marked "from SynthSike" are copied from plugins/SynthSike/postbuild.py (DumaDos, MIT).
# Key order and "version" numbers follow tools/gen_ui.py and docs/ui-reference.md: the MPC checks
# them, and a wrong one makes the whole skin fail.
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, os.path.join(SDK, "tools"))

from gen_ui import Obj, SLOT_X, SLOT_Y, SLOT_W, SLOT_H  # noqa: E402,F401

import ui_theme as T  # noqa: E402

ACCENT = T.argb(T.main(T.DEFAULT))   # the default accent (teal): focus frames, overlays
WHITE = T.argb(T.TEXT)               # values: warm white
MUTED = T.argb(T.LABEL)              # captions
DIM_NAME, DIM_VALUE = T.argb(T.DIM_LABEL), T.argb(T.DIM_TEXT)   # captions and values of a resting control
NIGHT = T.argb(T.NIGHT)
OVERLAY_VERSIONS = {"KnobOverlay": 2, "MenuOverlay": 1, "EnvelopeOverlay": 1}
CENTRED = "horizontallyCentred verticallyCentred"
LEFT, RIGHT = "left verticallyCentred", "right verticallyCentred"


def get(o, key, default=KeyError):
    for k, v in o:
        if k == key:
            return v
    if default is KeyError:
        raise KeyError(key)
    return default


def set_key(o, key, value):
    for idx, (k, v) in enumerate(o):
        if k == key:
            if v == value:
                return False
            o[idx] = (k, value)
            return True
    raise KeyError(key)


def handle(index):
    return "Parameter %d" % index


def text_style(height, colour, justification=LEFT, style="Regular"):
    return Obj([("version", 1),
                ("font", Obj([("version", 1), ("name", "Titillium Web"), ("style", style), ("height", float(height))])),
                ("colour", colour), ("justification", justification), ("case", "Original")])


def entry(name, wtype, data, bounds, invalidating=None, when="Always"):
    """A widget placed on a tab or inside a definition (no hardware focus of its own)."""
    b = [("version", 2 if invalidating else 1), ("acceptsHWFocus", "No"), ("showWhenDataModelInvalid", "Show"),
         ("whenVisible", when), ("boundsType", "Absolute"), ("bounds", bounds)]
    if invalidating:
        b.append(("additionalInvalidatingHandles", list(invalidating)))
    return Obj([("version", 2),
                ("componentData", Obj([("version", 1), ("name", name), ("type", wtype), ("data", data)])),
                ("handle remapping", Obj([("version", 1), ("map", [])])),
                ("bounds", Obj(b))])


def def_entry(name, key, index, bounds, invalidating=None, focus="Yes"):
    """A control on a tab that uses a definition, its "Data" handle bound to parameter `index` (as gen_ui's slots)."""
    b = [("version", 2 if invalidating else 1), ("acceptsHWFocus", focus), ("showWhenDataModelInvalid", "Hide"),
         ("whenVisible", "Always"), ("boundsType", "Absolute"), ("bounds", bounds)]
    if invalidating:
        b.append(("additionalInvalidatingHandles", list(invalidating)))
    return Obj([("version", 2),
                ("componentData", Obj([("version", 1), ("name", name), ("type", key),
                                       ("data", Obj([("version", 1), ("handleName", "Data")]))])),
                ("handle remapping", Obj([("version", 1), ("map", [Obj([("key", "Data"), ("value", handle(index))])])])),
                ("bounds", Obj(b))])


def label(name, kind, hname, bounds, height, colour, text=None, justification=LEFT, style="Regular"):
    """kind: "Name" / "Value" (of the handle's parameter) or "Text" (needs a real handle to draw: SynthSike M1)."""
    pairs = [("version", 1), ("textStyle", text_style(height, colour, justification, style)), ("type", kind), ("handleName", hname)]
    if text is not None:
        pairs.append(("text", text))
    return entry(name, "Label", Obj(pairs), bounds)


def image(name, file, bounds):
    return entry(name, "Image", Obj([("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)]), bounds)


def strip(name, file, frames, hname, bounds):
    return entry(name, "Image", Obj([("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", file),
                                     ("numFrames", frames), ("handleName", hname)]), bounds)


def meter(name, bounds, hname, off, on, direction="Up"):
    """Meter v3, the form that worked on the Live III (SynthSike M1); the hold bar is the value itself, drawn clear."""
    return entry(name, "Meter", Obj([
        ("version", 3), ("direction", direction), ("invert", False),
        ("inactiveImage", off), ("peakImage", on), ("rmsImage", on),
        ("peakHandle", hname), ("rmsHandle", hname), ("peakHoldHandle", hname),
        ("peakHoldSize", 1), ("peakHoldColour", "00000000")]), bounds)


def knob_data(file, frames, hname="Data"):
    return Obj([("version", 2), ("knobType", "FilmStrip"), ("filmStrip", file), ("numFrames", frames),
                ("invert", False), ("handleName", hname)])


def button_data(on, off, button_id, group, hname="Data"):
    return Obj([("version", 2), ("onImage", on), ("offImage", off), ("buttonId", button_id),
                ("numButtonsInGroup", group), ("handleName", hname), ("gestureBehaviour", "Instant")])


def def_label(name, kind, bounds, height, colour, justification=LEFT, style="Regular"):
    """The caption ("Name") or value ("Value") of the definition's own parameter."""
    return label(name, kind, "Data", bounds, height, colour, None, justification, style)


def envelope_data(title, handles, overlay=False, accent=T.DEFAULT):
    """Envelope (ADSR) bound to [attack, decay, sustain, release] (from SynthSike). As an EnvelopeOverlay
    it starts with the two version keys and the Focus Lost action (docs/ui-reference.md 6.9)."""
    a, d, s, r = handles
    acc = T.argb(T.main(accent))
    head = [("version", 1)]
    if overlay:
        head += [("version", 1), ("actions", [Obj([("version", 1), ("onAction", "Focus Lost"), ("handler", "Focus Lost"),
                                                   ("handleName", "Focus Lost"), ("additionalData", "")])])]
    return Obj(head + [
        ("envelopeType", "ADSR"), ("envelopeStyle", "WithHeader"), ("envelopeName", title),
        ("backgroundColour", T.argb(T.NIGHT, 0xd8)), ("scaleColour", T.argb(T.TRACK)),
        ("lineColour", acc), ("fillColour", T.argb(T.main(accent), 0x38)), ("highlightColour", T.argb(T.ACCENTS[accent][2])),
        ("lineWidth", 3), ("handleWidth", 15), ("handleHeight", 10), ("handleShape", "Circle"),
        ("handleLineWidth", 2), ("handleLineColour", WHITE), ("handleFillColour", NIGHT), ("handleTextColour", WHITE),
        ("handleLineWidthOnPressed", 2), ("handleLineColourOnPressed", WHITE), ("handleFillColourOnPressed", acc),
        ("handleTextColourOnPressed", WHITE), ("handleArrowLineColourOnPressed", WHITE),
        ("handleArrowFillColourOnPressed", acc),
        ("attackHandle", a), ("decayHandle", d), ("sustainHandle", s), ("releaseHandle", r),
        ("attackShapeHandle", "Invalid"), ("decayShapeHandle", "Invalid"), ("releaseShapeHandle", "Invalid"),
        ("forceHideShapeHandles", True), ("forceCurveShape", 0.5), ("curveType", "Quadratic")])


def action(on, handler, extra=""):
    return Obj([("version", 1), ("onAction", on), ("handler", handler), ("handleName", "Data"), ("additionalData", extra)])


def control_actions(overlay=None):
    """A tap selects the control for the Q-Link knob and the data wheel; a double tap opens the big view."""
    acts = [action("Mouse Down", "Q-Link")]
    if overlay:
        acts += [action("Double Click", "Show Overlay", overlay), action("Enter Pressed", "Show Overlay", overlay)]
    return acts


def component_def(key, actions, children):
    clear = lambda: Obj([("version", 1), ("colour", "00000000"), ("image", "")])
    return Obj([("key", key), ("value", Obj([
        ("version", 2), ("actions", list(actions)),
        ("backgroundData", Obj([("version", 1), ("focussed", clear()), ("unfocussed", clear())])),
        ("ignoreMousePresses", False), ("disableCoarseDataWheel", False),
        ("componentsData", list(children))]))])


def focus_child(w, h):
    """The frame a control shows while it has the hardware focus (as gen_ui draws it)."""
    return entry("focus", "Focus", Obj([("version", 1), ("backgroundColour", "19ffffff"), ("outlineColour", ACCENT),
                                        ("backgroundInset", 4.0), ("outlineThickness", 1.0)]),
                 "0 0 %d %d" % (w, h), when="WhenFocussed")


def children_of(tab):
    return get(get(tab, "componentDefinition"), "componentsData")


def cname(ch):
    return get(get(ch, "componentData"), "name")


def ctype(ch):
    return get(get(ch, "componentData"), "type")


def cdata(ch):
    return get(get(ch, "componentData"), "data")


def bounds_of(ch):
    return [int(float(v)) for v in get(get(ch, "bounds"), "bounds").split()]


def bound_param(ch):
    """The parameter index an entry is bound to (its Data remap), or None."""
    for m in get(get(ch, "handle remapping"), "map"):
        if get(m, "key") == "Data":
            hit = re.match(r"^Parameter (\d+)$", get(m, "value"))
            if hit:
                return int(hit.group(1))
    return None


def slot_cell(ch):
    """(column, row) of an entry placed exactly on a grid slot, else None."""
    x, y, w, h = bounds_of(ch)
    return (SLOT_X.index(x), SLOT_Y.index(y)) if x in SLOT_X and y in SLOT_Y and (w, h) == (SLOT_W, SLOT_H) else None


def defs_by_key(page_data):
    return {get(d, "key"): d for d in get(get(page_data, "componentDefinitions"), "localComponentDefinitions")}


def add_def(page_data, value_def):
    get(get(page_data, "componentDefinitions"), "localComponentDefinitions").append(value_def)


def def_children(d):
    return get(get(d, "value"), "componentsData")


def handles_in(node, found=None):
    """Every "Parameter N" a widget's data names (XY pads, envelopes, labels, meters, film strips)."""
    found = set() if found is None else found
    if isinstance(node, Obj):
        for _k, v in node:
            handles_in(v, found)
    elif isinstance(node, list):
        for v in node:
            handles_in(v, found)
    elif isinstance(node, str):
        hit = re.search(r"Parameter (\d+)$", node)
        if hit:
            found.add(int(hit.group(1)))
    return found


def restore_overlay_versions(node):
    """Overlay widgets need two "version" keys in their data (docs/ui-reference.md 1.8). From SynthSike."""
    fixed = 0
    if isinstance(node, Obj):
        keys = [k for k, _ in node]
        if "type" in keys and "data" in keys:
            wtype, data = get(node, "type"), get(node, "data")
            if isinstance(wtype, str) and wtype in OVERLAY_VERSIONS and isinstance(data, Obj) \
                    and [k for k, _ in data[:2]] != ["version", "version"]:
                rest = [(k, v) for k, v in data if k != "version"]
                data[:] = [("version", OVERLAY_VERSIONS[wtype]), ("version", 1)] + rest
                fixed += 1
        for _k, v in node:
            fixed += restore_overlay_versions(v)
    elif isinstance(node, list):
        for v in node:
            fixed += restore_overlay_versions(v)
    return fixed


def enabling(choices, n, hname):
    """IndexedEnabling / RangedEnabling for a contiguous set of choice indices (shown while the choice is one of them)."""
    lo, hi = min(choices), max(choices)
    if sorted(choices) != list(range(lo, hi + 1)):
        raise SystemExit("postbuild: choices %s are not contiguous" % (choices,))
    return ("IndexedEnabling/%d/%d/%s" % (lo, n, hname)) if lo == hi else ("RangedEnabling/%d/%d/%d/%s" % (lo, hi, n, hname))
