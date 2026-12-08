#!/usr/bin/env python3
"""NoctoSynth post-build step (the condensed screen of DESIGN.md section 5 in its final look, version 0.7.0).

tools/gen_ui.py (run by tools/build.py) turns ui.json, written by tests/make_ui.py, into a skin of 14
flat tabs of plain knobs, faders and switches. This script then edits
build/<folder>/Plugin Skins/TUI.json and Q-Links.json:

  Keys        the 14 pages go on 8 function keys with sub-tabs (press a key again for its next
              sub-tab), in the order of tests/make_ui.py KEYS. NOCTO_FLAT_TABS=1 puts the same pages
              on 14 flat tabs in the same order instead (DESIGN.md 5.2's fallback).
  Q-Links     one map entry per (Tab, SubTab), Bank Direction Column: the knob of column c, row r
              turns the parameter tests/make_ui.py names there; program-mode knobs as in DESIGN.md 5.1.
  Lists       Patch gets no fixed list of names (its text follows Category).
  Captions    every switch is a row of hardware push buttons with the captions printed on them (the
              MPC never draws gen_ui's caption labels, and labels on top of buttons swallow taps).
  Looks       the final look (DESIGN.md 5.5, Phase 7): hardware-look knobs, faders, buttons and
              switches (tests/ui_draw.py) in the palette of tests/ui_theme.py; name cards, macro
              rings and small knobs (tests/ui_looks.py).
  Animation   beads and glows under their controls, the pad's orbit crosshair, NOCTO's showpieces
              (tests/ui_anim.py), driven by the read-out parameters.
  Colours     every page in its key's colour; NOCTO, the signature page, alone is ember.
  Pieces      the sync pills, the XY pad, the envelope curves, the MOD list, the step bars, SEQ's
              pattern view, FINE's notes, the header band and SETUP's read-outs (tests/ui_pieces.py).
  Q badge     the Q-Link badge sits at the top-left of a column's rectangle; controls in a column's
              top slot whose name starts under it get the name moved right.
  Resting     Unison, Stack and Detune while Ascend is on; Orbit Rate, Orbit Sync and Orbit Size
              while Orbit Shape is Off: each such control gets a dimmed twin in the same place, and
              the UI format's conditional enabling (IndexedEnabling / RangedEnabling) shows one or
              the other. Both turn the same parameter, so the knobs and the sidebar never shift.
  Check       the build check of DESIGN.md 5.1 (below). A mismatch fails the build (exit code 1).

Run by build.ps1 after a successful build:   .\\build.ps1 plugins\\NoctoSynth
By hand (after python tools/build.py):        python plugins/NoctoSynth/postbuild.py
Running it twice changes nothing: the edits are made once (marker: the header), the check every time.
tests/preview_ui.py draws the built pages as PNGs, to look at them without an MPC.
"""

import copy
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(SDK, "tools"))
sys.path.insert(0, os.path.join(HERE, "tests"))

from gen_ui import Obj, dump_json, SLOT_X, SLOT_Y, SLOT_W, SLOT_H  # noqa: E402
import make_ui as U                                                # noqa: E402  (the layout, DESIGN.md 5.2)
from ui_json import (ACCENT, DIM_NAME, DIM_VALUE, OVERLAY_VERSIONS, get, set_key, handle, children_of, cname, ctype,  # noqa: E402
                     cdata, bounds_of, bound_param, slot_cell, defs_by_key, add_def, def_children, handles_in,
                     restore_overlay_versions, enabling)
import ui_theme as T                                               # noqa: E402  (the palette, DESIGN.md 5.5)
import ui_draw as D                                                # noqa: E402
import ui_looks as L                                               # noqa: E402
import ui_pieces as X                                              # noqa: E402
import ui_anim as A                                                # noqa: E402

ILLEGAL = '"#@,;:<>*^|?\\/'
FLAT = os.environ.get("NOCTO_FLAT_TABS", "0") == "1"
MARKER = X.MARKER
MAX_NAME = 12
TOUCH_TYPES = ("XYPad", "Envelope")                                # widgets that edit parameters without a definition


# ------------------------------------------------------------------------------------------------
# Images (Pillow)
# ------------------------------------------------------------------------------------------------
def dim_image(skins, file):
    """A resting copy of a widget image: greyer, darker. Returns its file name."""
    from PIL import Image, ImageEnhance
    out = "dim_" + file
    path = os.path.join(skins, out)
    if not os.path.isfile(path):
        im = Image.open(os.path.join(skins, file)).convert("RGBA")
        r, g, b, a = im.split()
        rgb = ImageEnhance.Color(Image.merge("RGB", (r, g, b))).enhance(0.25)
        rgb = ImageEnhance.Brightness(rgb).enhance(0.45)
        Image.merge("RGBA", tuple(rgb.split()) + (a,)).save(path)
    return out


# ------------------------------------------------------------------------------------------------
# The edits
# ------------------------------------------------------------------------------------------------
def tab_slots():
    """Function key and sub-tab of each page, in ui.json page order: [(page, fnKeyIndex, fnKeySubIndex, key)]."""
    order = U.page_order()
    if FLAT:
        return [(page, i, 0, key) for i, (page, _ki, _si, key) in enumerate(order)]
    return order


def place_tabs(tabs, qlinks, P):
    """Keys and sub-tabs; the knob of every named cell; a column's rectangle around all its named cells."""
    slots = tab_slots()
    names = [get(t, "tabName") for t in tabs]
    if names != [s[0] for s in slots]:
        raise SystemExit("postbuild: TUI.json tabs %s do not follow tests/make_ui.py %s" % (names, [s[0] for s in slots]))
    entries = get(get(qlinks, "Screen Mode Q-Links"), "map")
    for i, (t, (page, ki, si, _key)) in enumerate(zip(tabs, slots)):
        set_key(t, "fnKeyIndex", ki)
        set_key(t, "fnKeySubIndex", si)
        e = entries[i]
        if get(e, "Tab") != i + 1:
            raise SystemExit("postbuild: Q-Links.json map entry %d is not the one gen_ui wrote for %s" % (i, page))
        set_key(e, "Tab", ki + 1)
        set_key(e, "SubTab", si + 1)
        set_key(e, "Bank Direction", "Column")
        grid = U.grid(page)
        rects = []                                       # one per knob bank in use, in bank order (as gen_ui writes them)
        for c in range(4):
            rows = [r for r in range(4) if grid[c][r] is not None]
            for r in rows:
                set_key(get(e, "Q-Links"), "Q-Link %d" % (13 + c - 4 * r), P(grid[c][r]))
            if rows:
                if len(rects) != c:
                    raise SystemExit("postbuild: %s: a display column must not come before a column of controls" % page)
                y0, y1 = SLOT_Y[rows[0]] - 10, SLOT_Y[rows[-1]] + SLOT_H + 10
                rects.append("%d %d %d %d" % (SLOT_X[c] - 10, y0, SLOT_W + 20, y1 - y0))
        set_key(t, "qlinkBoundsData", rects)
    print("postbuild: %d pages on %s" % (len(tabs), "%d flat tabs (NOCTO_FLAT_TABS=1)" % len(tabs) if FLAT
                                          else "%d keys with sub-tabs" % len(U.KEYS)))


def program_qlinks(qlinks, P):
    prog = get(qlinks, "Program Mode Q-Links")
    for c, bank in enumerate(U.PROGRAM_BANKS):
        for r, name in enumerate(bank):
            set_key(prog, "Q-Link %d" % (13 + c - 4 * r), P(name))


def fix_replacements(page_data, P):
    """Patch's names follow Category, so it gets no fixed list."""
    reps = get(page_data, "replacementStrings")
    patch = handle(P("Patch"))
    reps[:] = [r for r in reps if get(r, "key") != patch]


def bake_switch_captions(page_data, tabs):
    """Each switch gets a copy of its radio definition whose buttons are hardware push buttons with their
    caption printed on them (tests/ui_draw.py). The lit button is drawn per page colour (the tint step)."""
    by_key = defs_by_key(page_data)
    count = 0
    for t in tabs:
        children = children_of(t)
        captions = {}
        for ch in children:
            if ctype(ch) == "Label" and " seg " in cname(ch):
                owner, k = cname(ch).rsplit(" seg ", 1)
                captions.setdefault(owner, {})[int(k)] = get(cdata(ch), "text")
        for ch in children:
            cd = get(ch, "componentData")
            base, name = get(cd, "type"), get(cd, "name")
            if not base.startswith("radio") or name not in captions or base not in by_key:
                continue
            key = "%s %s" % (base, name)
            if key not in by_key:
                clone = copy.deepcopy(by_key[base])
                set_key(clone, "key", key)
                slug = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
                buttons = [b for b in def_children(clone) if ctype(b) == "Button"]
                texts = captions[name]
                widths = [int(get(get(b, "bounds"), "bounds").split()[2]) for b in buttons]
                size = 20                                 # one text size for the whole switch
                while size > 12 and any(T.font(size * T.S).getlength(texts.get(get(cdata(b), "buttonId"), "")) > (w - 12) * T.S
                                        for b, w in zip(buttons, widths)):
                    size -= 1
                for b, w in zip(buttons, widths):
                    data = cdata(b)
                    k = get(data, "buttonId")
                    text = texts.get(k, "")
                    on, off = "sw_%s_%d_on.png" % (slug, k), "sw_%s_%d_off.png" % (slug, k)
                    L.tinted(on, lambda acc, w=w, text=text, size=size: D.button(w, 40, text, True, acc, size))
                    L.PLAIN[off] = lambda w=w, text=text, size=size: D.button(w, 40, text, False, T.DEFAULT, size)
                    set_key(data, "onImage", L.ensure(on))
                    set_key(data, "offImage", L.ensure(off))
                add_def(page_data, clone)
                by_key[key] = clone
            set_key(cd, "type", key)
            count += 1
        children[:] = [ch for ch in children
                       if not (ctype(ch) == "Label" and " seg " in cname(ch) and cname(ch).rsplit(" seg ", 1)[0] in captions)]
    print("postbuild: switches are push buttons with their captions printed on (%d switches)" % count)


def fix_qlink_badge(page_data, tabs):
    """Controls in a column's top slot whose name starts under the Q badge: the name moves right (from SynthSike, for columns)."""
    by_key = defs_by_key(page_data)
    moved = 0
    for t in tabs:
        slots = [(slot_cell(ch), ch) for ch in children_of(t) if slot_cell(ch) and bound_param(ch) is not None]
        top = {}
        for (c, r), _ch in slots:
            top[c] = min(r, top.get(c, 9))
        for (c, r), ch in slots:
            base = ctype(ch)
            if r != top[c] or base not in by_key or base.endswith(" q"):
                continue
            parts = {cname(x): get(x, "bounds") for x in def_children(by_key[base])}
            if "name" not in parts or int(get(parts["name"], "bounds").split()[0]) >= 36:
                continue
            key = base + " q"
            if key not in by_key:
                clone = copy.deepcopy(by_key[base])
                set_key(clone, "key", key)
                for x in def_children(clone):
                    n, b = cname(x), get(x, "bounds")
                    bx, by, bw, bh = [int(v) for v in get(b, "bounds").split()]
                    if n == "name" and base.startswith("fader"):
                        set_key(b, "bounds", "36 %d 124 %d" % (by, bh))
                    elif n == "name":
                        set_key(b, "bounds", "36 %d %d %d" % (by, bw - (36 - bx), bh))
                    elif n == "value" and base.startswith("fader"):
                        set_key(b, "bounds", "160 %d 103 %d" % (by, bh))
                add_def(page_data, clone)
                by_key[key] = clone
            set_key(get(ch, "componentData"), "type", key)
            moved += 1
    print("postbuild: Q badge: %d top-of-column controls have their name moved right" % moved)


def add_resting(page_data, tabs, params, skins):
    by_key = defs_by_key(page_data)
    by_tab = {get(t, "tabName"): t for t in tabs}
    for page, ctl, cond, rest in U.RESTING:
        cp = params[cond]
        n = len(cp["choices"])
        hname = handle(cp["index"])
        active = [i for i in range(n) if i not in rest]
        children = children_of(by_tab[page])
        hits = [i for i, ch in enumerate(children) if cname(ch) == ctl and bound_param(ch) is not None]
        if len(hits) != 1:
            raise SystemExit("postbuild: %s: expected one %r control for its resting twin, found %d" % (page, ctl, len(hits)))
        ch = children[hits[0]]
        base = ctype(ch)
        key = base + " dim"
        if key not in by_key:
            clone = copy.deepcopy(by_key[base])
            set_key(clone, "key", key)

            def walk(node):
                if isinstance(node, Obj):
                    for k, v in list(node):
                        if isinstance(v, str) and v.lower().endswith(".png"):
                            set_key(node, k, dim_image(skins, v))      # film strips and button images
                        else:
                            walk(v)
                elif isinstance(node, list):
                    for v in node:
                        walk(v)
            walk(get(clone, "value"))
            for x in def_children(clone):
                if ctype(x) == "Label":
                    set_key(get(cdata(x), "textStyle"), "colour", DIM_VALUE if cname(x) == "value" else DIM_NAME)
            add_def(page_data, clone)
            by_key[key] = clone
        b = get(ch, "bounds")
        set_key(b, "version", 2)
        if get(b, "additionalInvalidatingHandles", None) is None:
            b.append(("additionalInvalidatingHandles", []))
        set_key(b, "additionalInvalidatingHandles", [enabling(active, n, hname)])
        twin = copy.deepcopy(ch)
        set_key(get(twin, "componentData"), "type", key)
        set_key(get(twin, "bounds"), "additionalInvalidatingHandles", [enabling(list(rest), n, hname)])
        children.insert(hits[0] + 1, twin)
    print("postbuild: %d resting controls dim in place (Unison, Stack, Detune with Ascend on; Orbit Rate, Sync, "
          "Size with Orbit Shape Off)" % len(U.RESTING))


def tint_pages(page_data, tabs):
    """Every page gets its key's colour (tests/ui_theme.py PAGE_ACCENT): each image that carries the
    page colour is swapped for that colour's copy, in the page's own widgets and, through a copy of
    the definition, in the controls it uses. Pages in the default colour keep the base files."""
    by_key = defs_by_key(page_data)
    made = {}

    def swap(node, acc):
        n = 0
        if isinstance(node, Obj):
            for k, v in list(node):
                if isinstance(v, str) and v in L.TINTED:
                    set_key(node, k, L.ensure(v, acc))
                    n += 1
                else:
                    n += swap(v, acc)
        elif isinstance(node, list):
            for v in node:
                n += swap(v, acc)
        return n

    for t in tabs:
        acc = T.PAGE_ACCENT[get(t, "tabName")]
        if acc == T.DEFAULT:
            continue
        for ch in children_of(t):
            base = ctype(ch)
            if base not in by_key:
                swap(cdata(ch), acc)
                continue
            if (base, acc) not in made:
                clone = copy.deepcopy(by_key[base])
                key = "%s ~%s" % (base, acc)
                set_key(clone, "key", key)
                if swap(get(clone, "value"), acc):
                    add_def(page_data, clone)
                    by_key[key] = clone
                    made[(base, acc)] = key
                else:
                    made[(base, acc)] = base
            set_key(get(ch, "componentData"), "type", made[(base, acc)])
    used = sorted({a for a in T.PAGE_ACCENT.values()})
    print("postbuild: page colours: %s (NOCTO alone is ember)" % ", ".join(used))


def drop_unused_images(tui, skins):
    """Removes PNGs no page uses (the SDK kit's files that were replaced, colours no page needs)."""
    used = set()

    def walk(node):
        if isinstance(node, Obj):
            for _k, v in node:
                walk(v)
        elif isinstance(node, list):
            for v in node:
                walk(v)
        elif isinstance(node, str) and node.lower().endswith(".png"):
            used.add(node)

    walk(tui)
    gone = [f for f in os.listdir(skins) if f.lower().endswith(".png") and f not in used]
    for f in gone:
        os.remove(os.path.join(skins, f))
    print("postbuild: %d images in the skin (%d unused ones removed)" % (len(used), len(gone)))


# ------------------------------------------------------------------------------------------------
# The build check (DESIGN.md 5.1)
#
#   - every page is on its key and sub-tab, with a tab name of at most 8 characters;
#   - the knob of column c, row r turns the parameter tests/make_ui.py names there, and nothing else
#     (a display column's knobs stay unassigned);
#   - a control on a grid slot sits at column c, row r, is bound to that parameter, and its caption
#     is a "Name" label of its own parameter: the exact parameter name, at most 12 characters;
#   - a parameter drawn by a larger piece (XY pad, envelope, step bars) has, inside its column, a
#     control that edits it and a caption that is its own name;
#   - every sound and setup parameter is on a page, or is reached through the control tests/make_ui.py
#     names for it (VIA), which is on a page; every helper setting is on a page;
#   - no combined knob is treated as a list of fixed texts.
# ------------------------------------------------------------------------------------------------
def name_caption(d):
    """True if the definition's caption is a Name label of the control's own parameter."""
    caps = [x for x in def_children(d) if cname(x) == "name" and ctype(x) == "Label"]
    return len(caps) == 1 and get(cdata(caps[0]), "type") == "Name" and get(cdata(caps[0]), "handleName") == "Data"


def check_layout(tui, qlinks, by_index, P):
    errors = []
    page_data = get(tui, "pageData")
    tabs = get(page_data, "tabs")
    by_key = defs_by_key(page_data)
    slots = tab_slots()
    entries = {(get(e, "Tab"), get(e, "SubTab")): e for e in get(get(qlinks, "Screen Mode Q-Links"), "map")}
    if len(entries) != len(get(get(qlinks, "Screen Mode Q-Links"), "map")):
        errors.append("Q-Links.json has two map entries for the same (Tab, SubTab)")
    if len(tabs) > 32:
        errors.append("%d tabs; the MPC shows at most 32" % len(tabs))
    per_key = {}
    seen = set()
    parts = 0
    for t, (page, ki, si, _key) in zip(tabs, slots):
        where = "%s (key %d, sub-tab %d)" % (page, ki + 1, si + 1)
        if get(t, "tabName") != page or get(t, "fnKeyIndex") != ki or get(t, "fnKeySubIndex") != si:
            errors.append("%s: tab is %r on key %d sub-tab %d" % (where, get(t, "tabName"), get(t, "fnKeyIndex"), get(t, "fnKeySubIndex")))
        if len(page) > 8:
            errors.append("%s: tab name longer than 8 characters" % where)
        per_key[ki] = per_key.get(ki, 0) + 1
        cells = U.cells(page)
        drawn = {}
        editors, captions = {}, {}                       # parameter -> x positions of controls / own-name captions
        for ch in children_of(t):
            pi, wtype = bound_param(ch), ctype(ch)
            x = bounds_of(ch)[0]
            if pi is not None:                           # a control that uses a definition
                d = by_key.get(wtype)
                if d is None:
                    errors.append("%s: %r uses an unknown definition %r" % (where, cname(ch), wtype))
                    continue
                seen.add(pi)
                name = by_index[pi]["name"]
                if cname(ch) != name:
                    errors.append("%s: control %r is bound to parameter %d %r" % (where, cname(ch), pi, name))
                if len(name) > MAX_NAME:
                    errors.append("%s: %r is longer than %d characters" % (where, name, MAX_NAME))
                editors.setdefault(pi, []).append(x)
                if name_caption(d):
                    captions.setdefault(pi, []).append(x)
                cell = slot_cell(ch)
                if cell is not None:
                    if cell in drawn and drawn[cell] != pi:
                        errors.append("%s: column %d row %d draws two parameters (%d, %d)" % (where, cell[0] + 1, cell[1] + 1, drawn[cell], pi))
                    drawn[cell] = pi
                    if not name_caption(d):
                        errors.append("%s: %r has no caption that is its own name" % (where, name))
            elif wtype in TOUCH_TYPES:
                for h in handles_in(cdata(ch)):
                    seen.add(h)
                    editors.setdefault(h, []).append(x)
            elif wtype == "Label" and get(cdata(ch), "type") == "Name":
                for h in handles_in(cdata(ch)):
                    captions.setdefault(h, []).append(x)
        e = entries.get((ki + 1, si + 1))
        if e is None:
            errors.append("%s: no Q-Links.json map entry" % where)
            continue
        if get(e, "Bank Direction") != "Column":
            errors.append("%s: Bank Direction is %r, not Column" % (where, get(e, "Bank Direction")))
        ql = get(e, "Q-Links")
        for c in range(4):
            inside = lambda xs: any(SLOT_X[c] - 2 <= x <= SLOT_X[c] + SLOT_W for x in xs)
            for r in range(4):
                q = 13 + c - 4 * r
                cell = cells[c][r]
                want = P(cell[1]) if cell else -1
                knob = get(ql, "Q-Link %d" % q)
                if knob != want:
                    errors.append("%s: the knob at column %d row %d (Q-Link %d) turns %s; tests/make_ui.py says %s"
                                  % (where, c + 1, r + 1, q, by_index.get(knob, {}).get("name", "nothing"), cell[1] if cell else "nothing"))
                if cell and cell[0] == "part":
                    parts += 1
                    if (c, r) in drawn:
                        errors.append("%s: column %d row %d is a part of a larger piece but a plain control sits there" % (where, c + 1, r + 1))
                    if not inside(editors.get(want, [])):
                        errors.append("%s: nothing in column %d edits %s" % (where, c + 1, cell[1]))
                    if not inside(captions.get(want, [])):
                        errors.append("%s: column %d has no caption that is %s's own name" % (where, c + 1, cell[1]))
                elif drawn.get((c, r), -1) != want:
                    errors.append("%s: column %d row %d shows %s; tests/make_ui.py says %s"
                                  % (where, c + 1, r + 1, by_index.get(drawn.get((c, r), -1), {}).get("name", "nothing"), cell[1] if cell else "nothing"))
    for (tb, st) in entries:
        if not any(ki + 1 == tb and si + 1 == st for _p, ki, si, _k in slots):
            errors.append("Q-Links.json has an entry for Tab %d SubTab %d, which has no page" % (tb, st))
    for ki, n in per_key.items():
        if n > 8:
            errors.append("key %d has %d sub-tabs; the MPC allows 8" % (ki + 1, n))
    last_setup, first_helper = P("Anim Rate"), P("Transpose")
    via = 0
    for i in range(last_setup + 1):
        name = by_index[i]["name"]
        if i in seen:
            continue
        if name in U.VIA and P(U.VIA[name]) in seen:
            via += 1
        else:
            errors.append("%s is on no page and reached through no control (unreachable)" % name)
    last_helper = P("Step 16")                           # read-outs appended after the helper settings are not controls
    missing = [by_index[i]["name"] for i in range(first_helper, last_helper + 1) if i not in seen]
    if missing:
        errors.append("helper settings on no page: %s" % ", ".join(missing))
    fixed = {get(r, "key") for r in get(page_data, "replacementStrings")}
    for i in range(first_helper, P("Rev Tone") + 1):
        if handle(i) in fixed:
            errors.append("%s is treated as a list of fixed texts (params.json calls it a choice)" % by_index[i]["name"])
    prog = get(qlinks, "Program Mode Q-Links")
    for c, bank in enumerate(U.PROGRAM_BANKS):
        for r, name in enumerate(bank):
            if get(prog, "Q-Link %d" % (13 + c - 4 * r)) != P(name):
                errors.append("Program Mode Q-Link %d is not %s" % (13 + c - 4 * r, name))
    for e in errors:
        print("postbuild: CHECK FAILED " + e)
    if not errors:
        print("postbuild: build check passed: %d pages; every knob turns the control drawn in its place (%d of them parts of a pad, "
              "an envelope or the step bars, checked by column); every caption is its parameter's name; display columns unassigned; "
              "all %d sound and setup parameters reachable (%d on a page, %d through a combined knob, the MOD list or the step bars); "
              "all %d helper settings on a page" % (len(tabs), parts, last_setup + 1, last_setup + 1 - via, via, last_helper + 1 - first_helper))
    return len(errors)


def check_skin(tui, skins):
    """Images present, film strips whole and no taller than seen to load, overlays intact, no HaloDisplay / Plotter."""
    from PIL import Image
    errors, sizes = [], {}

    def walk(node, where):
        if isinstance(node, Obj):
            d = dict(node)
            name = d.get("name") if isinstance(d.get("name"), str) else where
            for _k, v in node:
                if isinstance(v, str) and v.lower().endswith((".png", ".jpg", ".jpeg")):
                    if v not in sizes:
                        path = os.path.join(skins, v)
                        sizes[v] = Image.open(path).size if os.path.isfile(path) else None
                    if sizes[v] is None:
                        errors.append("%s: image %s is not in Plugin Skins" % (name, v))
                    elif isinstance(d.get("numFrames"), int) and d["numFrames"] > 0 and sizes[v][1] % d["numFrames"]:
                        errors.append("%s: %s is not a whole number of its %d frames" % (name, v, d["numFrames"]))
                    elif sizes[v][1] > L.MAX_STRIP and not v.startswith("bg_"):
                        errors.append("%s: %s is %d px tall; no strip taller than %d px has been seen to load" % (name, v, sizes[v][1], L.MAX_STRIP))
            wtype = d.get("type")
            if wtype in ("HaloDisplay", "Plotter"):
                errors.append("%s: %s does not work on the Live III" % (name, wtype))
            elif isinstance(wtype, str) and wtype in OVERLAY_VERSIONS and isinstance(d.get("data"), Obj) \
                    and [k for k, _ in d["data"][:2]] != ["version", "version"]:
                errors.append("%s: %s data needs two \"version\" keys" % (name, wtype))
            for _k, v in node:
                walk(v, name)
        elif isinstance(node, list):
            for v in node:
                walk(v, where)

    walk(tui, "TUI.json")
    for e in errors:
        print("postbuild: ERROR " + e)
    if not errors:
        print("postbuild: skin check: %d images present, film strips whole, overlays intact" % len(sizes))
    return len(errors)


# ------------------------------------------------------------------------------------------------
def main():
    with open(os.path.join(HERE, "plugin.json"), "r", encoding="utf-8") as f:
        manifest = json.load(f)
    folder = "".join(ch for ch in "%s - VST - %s" % (manifest["manufacturer"], manifest["name"]) if ch not in ILLEGAL)
    out_dir = os.path.join(HERE, "build", folder)
    skins = os.path.join(out_dir, "Plugin Skins")
    tui_path, ql_path = os.path.join(skins, "TUI.json"), os.path.join(skins, "Q-Links.json")
    params_json = os.path.join(HERE, "build", "params.json")
    if not (os.path.isfile(tui_path) and os.path.isfile(ql_path) and os.path.isfile(params_json)):
        print("postbuild: no TUI.json / Q-Links.json / params.json; nothing to do (native-only build?)")
        return 0
    with open(params_json, "r", encoding="utf-8") as f:
        plist = json.load(f)["params"]
    params = {p["name"]: p for p in plist}
    by_index = {p["index"]: p for p in plist}

    def P(name):
        if name not in params:
            raise SystemExit("postbuild: parameter %r not found in params.json" % name)
        return params[name]["index"]

    with open(tui_path, "r", encoding="utf-8") as f:
        tui = json.load(f, object_pairs_hook=Obj)
    with open(ql_path, "r", encoding="utf-8") as f:
        qlinks = json.load(f, object_pairs_hook=Obj)
    page_data = get(tui, "pageData")
    tabs = get(page_data, "tabs")
    restore_overlay_versions(tui)
    done = any(cname(ch) == MARKER for t in tabs for ch in children_of(t))
    if done:
        print("postbuild: the skin was already edited; checking only")
    else:
        place_tabs(tabs, qlinks, P)
        program_qlinks(qlinks, P)
        fix_replacements(page_data, P)
        L.setup(skins, os.path.join(HERE, "build", "ui_images"))
        L.make_images()
        bake_switch_captions(page_data, tabs)           # before the looks, the badge fix and the twins: they copy definitions
        L.add_look_defs(page_data)
        L.restyle(tabs)
        X.add_pills(tabs, P)
        fix_qlink_badge(page_data, tabs)
        add_resting(page_data, tabs, params, skins)
        A.add_behind(tabs, P)                           # the beads and glows under their controls
        X.add_pads(tabs, P)
        X.add_envelopes(page_data, tabs, P)
        X.add_mod_list(tabs, P)
        X.add_steps(tabs, P)
        X.add_seq_view(tabs, P)
        X.add_fine_notes(tabs, P)
        subs = {page: next(s for _k, s in U.KEYS if page in s) for page, _ki, _si, _key in U.page_order()}
        for t, (page, _ki, _si, key) in zip(tabs, U.page_order()):
            X.add_header(t, page, key, subs[page], P)
            if page == "SETUP":
                X.add_setup(t, P, manifest["version"])
        print("postbuild: headers on %d pages, read-outs and version on SETUP" % len(tabs))
        A.add_nocto(tabs, P)
        tint_pages(page_data, tabs)                     # last: every page in its key's colour
        drop_unused_images(tui, skins)
        with open(tui_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(tui) + "\n")
        with open(ql_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(dump_json(qlinks) + "\n")
    errors = check_layout(tui, qlinks, by_index, P) + check_skin(tui, skins)
    r = subprocess.run([sys.executable, os.path.join(SDK, "tools", "validate.py"), out_dir, "--params", params_json],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    for line in r.stdout.decode("utf-8", errors="replace").splitlines():
        if line.startswith(("ERROR", "WARN")) or "error" in line.lower():
            print("postbuild: validate: " + line)
    if r.returncode:
        print("postbuild: tools/validate.py failed (exit %d)" % r.returncode)
    return 1 if (errors or r.returncode) else 0


if __name__ == "__main__":
    sys.exit(main())
