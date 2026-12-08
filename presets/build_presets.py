#!/usr/bin/env python3
"""NoctoSynth preset tooling (DESIGN.md section 7), adapted from SynthSike's.

Presets are data: presets/<category>.json lists each preset's name, its four macro names, its signature,
and only the parameters that differ from their defaults. This script turns them into the plugin's
built-in program table (src/synth/presets_gen.h), writes presets/CATALOG.md and renders previews.

    python plugins/NoctoSynth/presets/build_presets.py            build: presets_gen.h, CATALOG.md
    python plugins/NoctoSynth/presets/build_presets.py check      validate only, write nothing
    python plugins/NoctoSynth/presets/build_presets.py render [--only TEXT] [--jobs N]
                                                              preview WAVs + index.html in build/previews/
    python plugins/NoctoSynth/presets/build_presets.py level [--only TEXT]
                                                              render, then set each preset's Volume so
                                                              presets play at one level (DESIGN 6.1)
    python plugins/NoctoSynth/presets/build_presets.py audit [--only TEXT]
                                                              wheel / aftertouch / velocity, movement,
                                                              signature, sameness, CPU score, level
    python plugins/NoctoSynth/presets/build_presets.py fmt        rewrite the category files in the standard layout
    python plugins/NoctoSynth/presets/build_presets.py m8check [--part clicks|state|load|auto|browse]
                                                              click, state, load, automation and browse
                                                              checks around the programs (m8check.cpp)

Program numbers are permanent: programs are appended, never reordered. presets/program-order.txt records
the order; a build that would move or drop a program stops with an error. --allow-rename renames a
program in place (its number stays). --allow-reorder lets a whole category land before programs that
already exist: only before release 1.0.0, while no project can hold those numbers (DESIGN 6.1).

JSON format (one file per category, listed in CATEGORY_FILES in program order):

    {
      "category": "PAD",
      "presets": [
        {"name": "Slow Bloom",                            # program name "PAD Slow Bloom"
         "macros": ["Bloom", "Air", "Width", "Dark"],     # 4 names, each at most 9 characters
         "signature": "Bloom + Chord Lock",               # the layer(s) it is built around (6.1)
         "mover": "Orbit",                                # optional: the main mover (else worked out)
         "mw": "Brightness", "at": "Swirl", "vel": "Env 2",    # the jobs, in words (catalog)
         "note": "optional text", "preview": "chords", "bpm": 100,     # optional
         "hold": "hold", "move": "note",                  # optional: the audit's held phrases
         "params": {"wave_a": "Soft Saw", "bloom": 40, "m1_src": "Mod Wheel", ...}}
      ]
    }

Parameter keys are the permanent ids (src/synth/params.h); the tool reads them, their ranges and choice
lists from the plugin itself (preview.cpp, "params"). Values are plain (dB, ms, %, Hz ...); choices also
take their text ("LP", "Mod Wheel", "Circle"). Matching ignores case, spaces and punctuation. Presets set
parameters 0..217 only.
"""
import argparse
import concurrent.futures
import glob
import json
import math
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.abspath(os.path.join(PROJECT, "..", ".."))
SRC = os.path.join(PROJECT, "src")
OUT_HEADER = os.path.join(SRC, "synth", "presets_gen.h")
CATALOG = os.path.join(HERE, "CATALOG.md")
ORDER_FILE = os.path.join(HERE, "program-order.txt")
PREVIEW_CPP = os.path.join(HERE, "preview.cpp")
M8CHECK_CPP = os.path.join(HERE, "m8check.cpp")
TOOL_DIR = os.path.join(PROJECT, "build", "presets")
PARAMS_JSON = os.path.join(TOOL_DIR, "params_table.json")
PREVIEW_DIR = os.path.join(PROJECT, "build", "previews")

# Program order: one file per category, appended wave by wave (Phase 8: INI; Phase 9: PAD, SCP; Phase 10: BAS, LED; Phase 11: KEY, PLK;
# Phase 12: BRS, STR; Phase 13: ARP, SEQ, RHY; Phase 14: FX, PRC, appended after RHY so no approved program moves;
# the browser's Category list keeps DESIGN's order whatever the numbers are).
# Never reorder a file that is already listed.
CATEGORY_FILES = ["ini.json", "pad.json", "scp.json", "bas.json", "led.json", "key.json", "plk.json",
                  "brs.json", "str.json", "arp.json", "seq.json", "rhy.json", "fx.json", "prc.json"]

# Code, Category choice text (browse_category in params.h, checked), default preview phrase.
CATEGORIES = [("INI", "Init", "chords"), ("PAD", "Pads", "slow"), ("SCP", "Scapes", "long"),
              ("BAS", "Bass", "bass"), ("LED", "Leads", "melody"), ("KEY", "Keys", "chords"),
              ("PLK", "Plucks", "melody"), ("BRS", "Brass", "stabs"), ("STR", "Strings", "chords"),
              ("FX", "FX", "swell"), ("ARP", "Arps", "arp"), ("SEQ", "Seqs", "seq"), ("RHY", "Rhythm", "chords"),
              ("PRC", "Perc", "drums")]
CODES = [c for c, _, _ in CATEGORIES]
# The phrases the audit holds: "hold" for the signature check (a chord, unless the category plays single
# notes) and "move" for the movement check (one held note, DESIGN 7: "across a held note"). A sequence is
# played from one key (Phase 13: "seq" holds one key and moves it, as the MPC's own notes would).
HOLD_PHRASE = {"BAS": "low", "LED": "note", "FX": "swell", "ARP": "arp", "SEQ": "seq", "PRC": "drums"}
MOVE_PHRASE = {"BAS": "low", "FX": "swell", "ARP": "arp", "SEQ": "seq", "PRC": "drums"}
DEFAULT_BPM = 100

NUM_PROGRAM_PARAMS = 218            # parameters 0..217 (the sound)
MAX_PROGRAM_NAME = 24               # the MPC's preset list (VST program names)
MAX_MACRO_NAME = 9                  # "M1 " + 9 = 12 characters on the screen and the sidebar
# Never in a preset name: brands, products, trademarks (DESIGN 6.1 and 9). Lower-case words.
TRADEMARKS = ["rhodes", "wurli", "wurlitzer", "clavinet", "hammond", "leslie", "juno", "jupiter", "moog", "minimoog",
              "prophet", "oberheim", "korg", "roland", "yamaha", "dx7", "fender", "gibson", "hohner", "steinway",
              "nord", "mellotron", "solina", "omnisphere", "serum", "vital", "massive", "pigments", "nexus", "spire",
              "sylenth", "kontakt", "tr-808", "tr808", "akai", "mpc", "casio", "ensoniq", "kurzweil", "arp 2600",
              "sequential", "waldorf", "novation", "elektron", "native instruments", "arturia", "virus", "access",
              "moog", "buchla", "eurorack", "synthsike", "vangelis"]

MOD_SRC_ALIASES = {"mw": "Mod Wheel", "modwheel": "Mod Wheel", "wheel": "Mod Wheel", "at": "Aftertch",
                   "aftertouch": "Aftertch", "polyat": "Poly AT", "vel": "Velocity", "env2": "Env 2",
                   "lfo1": "LFO 1", "lfo2": "LFO 2", "ampenv": "Amp Env"}


class PresetError(Exception):
    pass


def norm(s):
    return re.sub(r"[^a-z0-9]", "", str(s).lower())


def read(path):
    with open(path, "r", encoding="utf-8") as f:
        return f.read()


def rel(path):
    return os.path.relpath(path, SDK)


# ---------------------------------------------------------------------------------------------
# The renderer: preview.cpp compiled twice, once with the preset table (renders) and once without
# (the parameter dump, which must not depend on the table this script writes)
# ---------------------------------------------------------------------------------------------
def _zig():
    sys.path.insert(0, os.path.join(SDK, "tools"))
    import build as B                                     # the SDK's build.py (zig lookup)
    os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", os.path.join(SDK, ".sdk-tools", "zig-cache"))
    os.environ.setdefault("ZIG_LOCAL_CACHE_DIR", os.path.join(SDK, ".sdk-tools", "zig-cache-local"))
    return B, B.find_zig(None)


def tool_exe(dump, source=None):
    """Compiles preview.cpp (or m8check.cpp) when a source changed. dump=True: the -DNCS_NO_PRESETS
    parameter dump."""
    source = source or PREVIEW_CPP
    stem = "m8check" if source == M8CHECK_CPP else ("paramdump" if dump else "preview")
    exe = os.path.join(TOOL_DIR, stem + (".exe" if os.name == "nt" else ""))
    deps = [source] + [p for p in glob.glob(os.path.join(SRC, "**", "*.*"), recursive=True)
                       if not (dump and os.path.basename(p) == "presets_gen.h")]
    if os.path.exists(exe) and all(os.path.getmtime(exe) >= os.path.getmtime(d) for d in deps):
        return exe
    os.makedirs(TOOL_DIR, exist_ok=True)
    B, zig = _zig()
    cmd = zig + ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra"] + B.native_target_flags_for_zig() + [
        "-I" + os.path.join(SDK, "framework"), "-I" + SRC] + (["-DNCS_NO_PRESETS"] if dump else []) + [
        source, "-o", exe]
    print("compiling the %s ..." % {"m8check": "checker", "paramdump": "parameter dump"}.get(stem, "preview renderer"),
          flush=True)
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise PresetError("%s failed to compile:\n%s%s" % (os.path.basename(source), r.stdout, r.stderr))
    return exe


def m8check(args):
    build(args, write=True)                              # the checker compiles the generated table
    exe = tool_exe(dump=False, source=M8CHECK_CPP)
    out = os.path.join(TOOL_DIR, "m8check_%s.txt" % args.part)
    r = subprocess.run([exe, args.part], capture_output=True, text=True)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(r.stdout + r.stderr)
    print(r.stdout + r.stderr)
    print("written to %s" % rel(out))
    return r.returncode


# ---------------------------------------------------------------------------------------------
# Parameter table, straight from the plugin
# ---------------------------------------------------------------------------------------------
def load_params():
    exe = tool_exe(dump=True)
    if not os.path.exists(PARAMS_JSON) or os.path.getmtime(PARAMS_JSON) < os.path.getmtime(exe):
        r = subprocess.run([exe, "params", PARAMS_JSON], capture_output=True, text=True)
        if r.returncode != 0:
            raise PresetError("parameter dump failed: " + r.stdout + r.stderr)
    data = json.loads(read(PARAMS_JSON))
    params = data["params"]
    if data.get("numProgramParams") != NUM_PROGRAM_PARAMS:
        raise PresetError("the plugin says programs set %s parameters, this script expects %d"
                          % (data.get("numProgramParams"), NUM_PROGRAM_PARAMS))
    by_id = {p["id"]: p for p in params}
    for pid, idx in (("volume", 0), ("wave_a", 1), ("macro1", 65), ("m1_src", 85), ("pat_mode", 117),
                     ("wave_c", 191), ("pat_mutate", 217), ("browse_category", 218)):
        if pid not in by_id or by_id[pid]["index"] != idx:
            raise PresetError("parameter %s should be index %d: the parameter layout moved" % (pid, idx))
    if by_id["browse_category"]["choices"] != ["All"] + [n for _, n, _ in CATEGORIES]:
        raise PresetError("CATEGORIES in this script do not match the Category choices in the plugin: %s"
                          % by_id["browse_category"]["choices"])
    for p in params:
        if p["kind"] == "choice":
            p["default"] = float(round(p["default"]))
    return params, by_id


def choices(by_id, pid):
    return by_id[pid]["choices"]


# ---------------------------------------------------------------------------------------------
# Presets
# ---------------------------------------------------------------------------------------------
def resolve_value(p, value, where):
    pid = p["id"]
    if p["kind"] == "choice":
        if isinstance(value, str):
            key = norm(value)
            if pid.endswith("_src") or pid.endswith("_via"):
                key = norm(MOD_SRC_ALIASES.get(key, value))
            hits = [i for i, c in enumerate(p["choices"]) if norm(c) == key]
            if not hits:
                raise PresetError("%s: %s: %r is not one of %s" % (where, pid, value, p["choices"]))
            return float(hits[0])
        v = float(value)
        if v != int(v) or not 0 <= v < len(p["choices"]):
            raise PresetError("%s: %s: choice index %r out of range" % (where, pid, value))
        return v
    if p["kind"] == "bool":
        if isinstance(value, bool):
            return 1.0 if value else 0.0
        if value in (0, 1):
            return float(value)
        raise PresetError("%s: %s: use true / false" % (where, pid))
    if isinstance(value, (bool, str)) or not isinstance(value, (int, float)):
        raise PresetError("%s: %s: %r is not a number" % (where, pid, value))
    v = float(value)
    lo, hi = p["min"], p["max"]
    if not min(lo, hi) - 1e-6 <= v <= max(lo, hi) + 1e-6:
        raise PresetError("%s: %s = %g is outside %g..%g" % (where, pid, v, lo, hi))
    if p["kind"] == "int" and v != int(v):
        raise PresetError("%s: %s takes whole numbers" % (where, pid))
    return v


def check_name(fname, full, name):
    if len(full) > MAX_PROGRAM_NAME:
        raise PresetError("%s: %r is %d characters (max %d)" % (fname, full, len(full), MAX_PROGRAM_NAME))
    if not all(32 <= ord(c) < 127 for c in full) or not name.strip():
        raise PresetError("%s: %r: use plain ASCII and a name" % (fname, full))
    low = full.lower()
    bad = [t for t in TRADEMARKS if re.search(r"(?<![a-z0-9])" + re.escape(t) + r"(?![a-z0-9])", low)]
    if bad:
        raise PresetError("%s: %r contains a brand or product name (%s)" % (fname, full, bad[0]))


def load_presets(params, by_id):
    out = []
    for fname in CATEGORY_FILES:
        path = os.path.join(HERE, fname)
        if not os.path.exists(path):
            raise PresetError("%s is listed in CATEGORY_FILES but missing" % fname)
        data = json.loads(read(path))
        code = data.get("category")
        if code not in CODES:
            raise PresetError("%s: unknown category %r (one of %s)" % (fname, code, ", ".join(CODES)))
        for n, pr in enumerate(data["presets"]):
            name = pr.get("name", "")
            full = "%s %s" % (code, name)
            check_name(fname, full, name)
            macros = pr.get("macros")
            if not isinstance(macros, list) or len(macros) != 4:
                raise PresetError("%s: %s: give exactly 4 macro names" % (fname, full))
            for m in macros:
                if not isinstance(m, str) or not 1 <= len(m) <= MAX_MACRO_NAME or "/" in m \
                        or not all(32 <= ord(c) < 127 for c in m):
                    raise PresetError("%s: %s: macro name %r: 1..%d plain characters, no '/'"
                                      % (fname, full, m, MAX_MACRO_NAME))
            changes = {}
            for pid, value in pr.get("params", {}).items():
                p = by_id.get(pid)
                if p is None:
                    raise PresetError("%s: %s: unknown parameter id %r" % (fname, full, pid))
                if p["index"] >= NUM_PROGRAM_PARAMS:
                    raise PresetError("%s: %s: %s is not a sound parameter (presets set 0..217)" % (fname, full, pid))
                changes[p["index"]] = resolve_value(p, value, "%s: %s" % (fname, full))
            out.append({"file": fname, "code": code, "name": name, "full": full, "macros": macros,
                        "changes": dict(sorted(changes.items())), "signature": pr.get("signature", ""),
                        "mover": pr.get("mover", ""), "jobs": {k: pr.get(k, "") for k in ("mw", "at", "vel")},
                        "note": pr.get("note", ""), "bpm": pr.get("bpm", DEFAULT_BPM),
                        "preview": pr.get("preview", dict((c, ph) for c, _, ph in CATEGORIES)[code]),
                        "hold": pr.get("hold", HOLD_PHRASE.get(code, "hold")),
                        "move": pr.get("move", MOVE_PHRASE.get(code, "note"))})
    names = [p["full"] for p in out]
    dup = sorted({x for x in names if names.count(x) > 1})
    if dup:
        raise PresetError("duplicate program names: %s" % ", ".join(dup))
    if not out or out[0]["full"] != "INI Basic":
        raise PresetError("program 0 must stay INI Basic")
    return out


def check_order(presets, args, write):
    names = [p["full"] for p in presets]
    if os.path.exists(ORDER_FILE):
        old = [l.split("\t", 1)[1] for l in read(ORDER_FILE).splitlines() if l.strip() and not l.startswith("#")]
        if not set(old) <= set(names) and not args.allow_rename:
            gone = [n for n in old if n not in names]
            raise PresetError("programs would be removed or renamed (%s); programs are append-only (rename in "
                              "place with --allow-rename)" % ", ".join(gone[:4]))
        if len(names) < len(old):
            raise PresetError("programs would be removed (%d before, %d now)" % (len(old), len(names)))
        moved = [(i, a, b) for i, (a, b) in enumerate(zip(old, names)) if a != b]
        if moved and set(old) <= set(names):
            if not args.allow_reorder:
                i, a, b = moved[0]
                raise PresetError("program %d was %r and would become %r: programs are append-only. Only before "
                                  "release 1.0.0 may a category land in front (--allow-reorder)" % (i, a, b))
            for i, a, b in moved:
                print("moved before release: program %d %r -> %r" % (i, a, b))
        elif moved:
            for i, a, b in moved:
                print("renamed program %d: %r -> %r" % (i, a, b))
    if write:
        with open(ORDER_FILE, "w", encoding="utf-8", newline="\n") as f:
            f.write("# NoctoSynth program numbers (generated by build_presets.py; append-only)\n")
            for i, n in enumerate(names):
                f.write("%d\t%s\n" % (i, n))


# ---------------------------------------------------------------------------------------------
# What a preset does, in words (catalog, lint, audit)
# ---------------------------------------------------------------------------------------------
def value_of(p, by_id, pid):
    d = by_id[pid]
    return p["changes"].get(d["index"], d["default"])


def routes(p, by_id):
    """Every active route: (source, via, dest, amount) for the 8 matrix slots and (Macro n, Off, dest,
    amount) for the macro routes."""
    src, dst = choices(by_id, "m1_src"), choices(by_id, "m1_dst")
    out = []
    for s in range(1, 9):
        a = value_of(p, by_id, "m%d_amt" % s)
        si, di = int(value_of(p, by_id, "m%d_src" % s)), int(value_of(p, by_id, "m%d_dst" % s))
        if a and si and di:
            out.append((src[si], src[int(value_of(p, by_id, "m%d_via" % s))], dst[di], a))
    for m in range(1, 5):
        for r in "ab":
            a = value_of(p, by_id, "mc%d_amt_%s" % (m, r))
            di = int(value_of(p, by_id, "mc%d_dst_%s" % (m, r)))
            if a and di:
                out.append(("Macro %d" % m, "Off", dst[di], a))
    return out


def describe_jobs(p, by_id):
    """What the mod wheel, aftertouch and velocity are routed to (catalog and lint)."""
    jobs = {"mw": [], "at": [], "vel": []}
    roles = {"Mod Wheel": "mw", "Aftertch": "at", "Poly AT": "at", "Velocity": "vel"}
    for s, v, d, a in routes(p, by_id):
        txt = "%s %+d%%" % (d, round(a))
        if s in roles:
            jobs[roles[s]].append(txt + ("" if v == "Off" else " (x %s)" % v))
        if v in roles:
            jobs[roles[v]].append("%s > %s depth" % (s, txt))
    for pid, label in (("amp_velocity", "Level"), ("env2_velocity", "Env 2"), ("vel_bright", "Bright")):
        x = value_of(p, by_id, pid)
        if x:
            jobs["vel"].append("%s %d%%" % (label, round(x)))
    return {k: ", ".join(v) or "-" for k, v in jobs.items()}


def macro_routes(p, by_id):
    """Per macro, its routes in words."""
    dst = choices(by_id, "m1_dst")
    out = []
    for m in range(1, 5):
        r = []
        for x in "ab":
            a = value_of(p, by_id, "mc%d_amt_%s" % (m, x))
            d = int(value_of(p, by_id, "mc%d_dst_%s" % (m, x)))
            if a and d:
                r.append("%s %+d%%" % (dst[d], round(a)))
        out.append(", ".join(r))
    return out


def main_wave(p, by_id):
    w = choices(by_id, "wave_a")
    my = value_of(p, by_id, "morph_y")
    mx = value_of(p, by_id, "morph")
    pair = ("wave_c", "wave_d") if my >= 50 else ("wave_a", "wave_b")
    return w[int(value_of(p, by_id, pair[1] if mx >= 50 else pair[0]))]


def main_mover(p, by_id):
    if p["mover"]:
        return p["mover"]
    pat = choices(by_id, "pat_mode")[int(value_of(p, by_id, "pat_mode"))]
    if pat != "Off":
        return "Pattern " + pat
    if value_of(p, by_id, "ascend"):
        return "Ascend"
    if value_of(p, by_id, "orbit_shape") and value_of(p, by_id, "orbit_size"):
        return "Orbit " + choices(by_id, "orbit_shape")[int(value_of(p, by_id, "orbit_shape"))]
    if value_of(p, by_id, "cloud"):
        return "Cloud"
    shapes = choices(by_id, "lfo1_shape")
    for s, v, d, a in routes(p, by_id):
        if s in ("LFO 1", "LFO 2"):
            sh = shapes[int(value_of(p, by_id, "lfo%s_shape" % s[-1]))]
            return "%s %s > %s" % (s, sh, d)
    for pid, label in (("sweep_depth", "Sweep"), ("swirl", "Swirl"), ("shimmer", "Shimmer"), ("drift", "Drift"),
                       ("bloom", "Bloom")):
        if value_of(p, by_id, pid):
            return label
    for s, v, d, a in routes(p, by_id):
        if s in ("Env 2", "Amp Env", "Random", "Step", "Orbit X", "Orbit Y"):
            return "%s > %s" % (s, d)
    return "none"


# ---------------------------------------------------------------------------------------------
# Outputs
# ---------------------------------------------------------------------------------------------
def cfloat(v):
    f32 = struct.unpack("<f", struct.pack("<f", v))[0]
    r = repr(float(v))
    if struct.unpack("<f", struct.pack("<f", float(r)))[0] != f32:
        r = "%.9g" % f32
    if "." not in r and "e" not in r and "inf" not in r:
        r += ".0"
    return r + "f"


def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def write_header(presets):
    lines = ["// GENERATED by presets/build_presets.py from presets/*.json. Do not edit by hand:",
             "// change the JSON and run  python plugins/NoctoSynth/presets/build_presets.py",
             "//",
             "// SPDX-License-Identifier: MIT",
             "#pragma once",
             "#include <cstdint>",
             "",
             "namespace ncs { namespace presets {",
             "",
             "struct Change { uint8_t index; float value; };               // parameter index (0..217), plain value",
             "struct Preset { const char* name; const char* macros; uint8_t category; uint16_t first, count; };",
             "",
             "static const Change kChanges[] = {"]
    first, rows = 0, []
    for i, p in enumerate(presets):
        ch = p["changes"]
        if ch:
            lines.append("    // %d %s" % (i, p["full"]))
            items = ["{%d, %s}" % (k, cfloat(v)) for k, v in ch.items()]
            for j in range(0, len(items), 8):
                lines.append("    " + ", ".join(items[j:j + 8]) + ",")
        rows.append((p, first, len(ch)))
        first += len(ch)
    if first == 0:
        lines.append("    {0, 0.0f},")
    lines += ["};", "", "// category: 1 + the position in the category list (the Category choice; 0 is All)",
              "static const Preset kPresets[] = {"]
    for i, (p, f0, n) in enumerate(rows):
        entry = "{%s, %s, %d, %d, %d}," % (cstr(p["full"]), cstr("/".join(p["macros"])), CODES.index(p["code"]) + 1, f0, n)
        lines.append("    %s // %d" % (entry.ljust(72), i))
    lines += ["};", "", "static constexpr int kNumPresets = %d;" % len(presets),
              "static constexpr int kNumChanges = %d;" % first, "", "} }  // namespace ncs::presets", ""]
    text = "\n".join(lines)
    if not os.path.exists(OUT_HEADER) or read(OUT_HEADER) != text:
        with open(OUT_HEADER, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote %s (%d programs, %d values)" % (rel(OUT_HEADER), len(presets), first))
    else:
        print("%s is up to date" % rel(OUT_HEADER))


def write_catalog(presets, by_id):
    out = ["# NoctoSynth preset catalog", "",
           "Generated by `presets/build_presets.py` from `presets/*.json`; do not edit by hand.",
           "Program numbers are permanent (append-only). MW = mod wheel, AT = aftertouch, Vel = velocity.",
           "Previews: `python plugins/NoctoSynth/presets/build_presets.py render` (into `build/previews/`); "
           "checks: `... audit`.", ""]
    for code, cname, _ in CATEGORIES:
        lst = [p for p in presets if p["code"] == code]
        if not lst:
            continue
        out += ["## %s: %s (%d)" % (code, cname, len(lst)), "",
                "| # | Program | Signature | Wave / mover | MW | AT | Vel | Macros | Notes |",
                "|---:|---|---|---|---|---|---|---|---|"]
        for p in lst:
            i = presets.index(p)
            j = describe_jobs(p, by_id)
            mr = macro_routes(p, by_id)
            macros = "; ".join("%s (%s)" % (m, r or "no route") for m, r in zip(p["macros"], mr))
            cell = lambda s: str(s).replace("|", "/")
            out.append("| %d | %s | %s | %s / %s | %s | %s | %s | %s | %s |" % (
                i, p["full"], cell(p["signature"] or "-"), main_wave(p, by_id), cell(main_mover(p, by_id)),
                cell(j["mw"]), cell(j["at"]), cell(j["vel"]), cell(macros), cell(p["note"])))
        out.append("")
    with open(CATALOG, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print("wrote %s" % rel(CATALOG))


def lint(presets, by_id):
    """Rules of DESIGN 6.1 that need no render (warnings). The Init templates need no signature."""
    warns = []
    for i, p in enumerate(presets):
        j = describe_jobs(p, by_id)
        for k, what in (("mw", "the mod wheel"), ("at", "aftertouch"), ("vel", "velocity")):
            if j[k] == "-":
                warns.append("%d %s: nothing on %s" % (i, p["full"], what))
        for m, r in zip(p["macros"], macro_routes(p, by_id)):
            if not r:
                warns.append("%d %s: macro %s has no route" % (i, p["full"], m))
        if p["code"] != "INI" and not p["signature"]:
            warns.append("%d %s: no signature named" % (i, p["full"]))
        for idx, v in p["changes"].items():
            d = next(x for x in by_id.values() if x["index"] == idx)
            if abs(v - d["default"]) < 1e-6:
                warns.append("%d %s: %s = %g is the default (leave it out)" % (i, p["full"], d["id"], v))
        root = choices(by_id, "chord_root")[int(value_of(p, by_id, "chord_root"))]
        if root not in ("Follow", "Low"):
            warns.append("%d %s: Chord Root is %s (presets use Follow or Low)" % (i, p["full"], root))
    for w in warns:
        print("  lint: " + w)
    return warns


def build(args, write=True):
    params, by_id = load_params()
    presets = load_presets(params, by_id)
    check_order(presets, args, write)
    lint(presets, by_id)
    if write:
        write_header(presets)
        write_catalog(presets, by_id)
    counts = {}
    for p in presets:
        counts[p["code"]] = counts.get(p["code"], 0) + 1
    print("%d programs: %s" % (len(presets), ", ".join("%s %d" % kv for kv in counts.items())))
    return presets, by_id


# ---------------------------------------------------------------------------------------------
# Renders
# ---------------------------------------------------------------------------------------------
def safe_file(s):
    return re.sub(r"[^A-Za-z0-9 _+\-]", "_", s)


STATS = re.compile(r"peak ([\-\d.]+) dBFS, rms ([\-\d.]+) dBFS, loudness ([\-\d.]+) LUFS.*cpu ([\d.]+)%.*NaN/Inf (\d+)")


def run_jobs(jobs, n_jobs):
    """jobs: (key, argv). Returns {key: (code, stdout)}; renders in parallel."""
    exe = tool_exe(dump=False)

    def one(job):
        key, argv = job
        r = subprocess.run([exe] + argv, capture_output=True, text=True)
        return key, r.returncode, (r.stdout + r.stderr).strip()
    out = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=n_jobs) as ex:
        for key, code, txt in ex.map(one, jobs):
            out[key] = (code, txt)
    return out


def phrase_args(p, i, phrase=None):
    return ["program=%d" % i, "phrase=%s" % (phrase or p["preview"]), "bpm=%g" % p["bpm"]]


def selected(presets, args):
    return [(i, p) for i, p in enumerate(presets)
            if not args.only or args.only.lower() in p["full"].lower() or args.only == str(i)]


def render(args, quiet=False):
    presets, by_id = build(args, write=True)            # the renderer compiles the generated table
    os.makedirs(PREVIEW_DIR, exist_ok=True)
    jobs = []
    for i, p in selected(presets, args):
        out = os.path.join(PREVIEW_DIR, "%03d %s.wav" % (i, safe_file(p["full"])))
        jobs.append((i, [out] + phrase_args(p, i)))
    print("rendering %d previews into %s" % (len(jobs), rel(PREVIEW_DIR)), flush=True)
    rows = []
    for i, (code, txt) in sorted(run_jobs(jobs, args.jobs).items()):
        m = STATS.search(txt)
        if code != 0 or not m:
            print("  %3d %-24s FAILED: %s" % (i, presets[i]["full"], txt))
            continue
        rows.append((i, presets[i]["full"], float(m.group(1)), float(m.group(3)), float(m.group(4))))
    write_preview_index(presets, by_id)
    if not quiet and rows:
        print("  #   program                   peak dBFS  LUFS (M max)  cpu (audio thread, this computer)")
        for i, full, pk, lufs, cpu in rows:
            flag = "  CLIPS" if pk > -0.3 else ("  LEVEL" if not LEVEL_LO <= lufs <= LEVEL_HI else "")
            print("  %3d %-24s  %6.1f     %6.1f        %5.1f%%%s" % (i, full, pk, lufs, cpu, flag))
    return presets, rows


def write_preview_index(presets, by_id):
    """build/previews/index.html: every program with its preview, macros and jobs."""
    import html
    wavs = set(os.listdir(PREVIEW_DIR))
    out = ["<!DOCTYPE html><html><head><meta charset='utf-8'><title>NoctoSynth preset previews</title>",
           "<style>body{font:14px system-ui,sans-serif;margin:24px;background:#0B0E0E;color:#F0EBE0}"
           "h2{font-size:16px;color:#5FD0D8;margin-top:26px}table{border-collapse:collapse}"
           "td{padding:3px 8px;border-bottom:1px solid #1E2423;vertical-align:middle}td.n{font-family:monospace}"
           "audio{height:28px;width:260px}.d{color:#A3ABA5;font-size:12px}</style></head><body>",
           "<h1>NoctoSynth preset previews</h1>",
           "<p>Rendered by presets/build_presets.py render: each preset plays the phrase for its category at "
           "velocity 100 with the song transport running, no wheel or aftertouch.</p>"]
    group = None
    for i, p in enumerate(presets):
        if p["code"] != group:
            if group is not None:
                out.append("</table>")
            out.append("<h2>%s</h2><table>" % html.escape(dict((c, n) for c, n, _ in CATEGORIES)[p["code"]]))
            group = p["code"]
        f = "%03d %s.wav" % (i, safe_file(p["full"]))
        j = describe_jobs(p, by_id)
        player = "<audio controls preload='none' src='%s'></audio>" % html.escape(f) if f in wavs else ""
        out.append("<tr><td class='n'>%d</td><td><b>%s</b><div class='d'>%s</div></td><td>%s</td>"
                   "<td class='d'>Signature: %s<br>MW: %s<br>AT: %s<br>Vel: %s<br>Macros: %s</td></tr>" % (
                       i, html.escape(p["full"]), html.escape(p["note"]), player, html.escape(p["signature"] or "-"),
                       html.escape(j["mw"]), html.escape(j["at"]), html.escape(j["vel"]),
                       html.escape(" / ".join(p["macros"]))))
    out.append("</table></body></html>")
    with open(os.path.join(PREVIEW_DIR, "index.html"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(out))


# Levels (DESIGN 6.1, as SynthSike): BS.1770 momentary max of the preview between LEVEL_LO and LEVEL_HI,
# peaks under PEAK_CEILING. A little less for single lines than for chords. Volume works after the FX,
# so changing it scales the output exactly.
LEVEL_LO, LEVEL_HI = -20.5, -18.8
LEVEL_TARGETS = {"chords": -19.0, "stabs": -19.0, "hold": -19.0, "swell": -19.5, "melody": -20.0, "bass": -19.0,
                 "arp": -19.5, "drums": -19.5, "note": -20.0, "low": -19.0, "slow": -19.0, "long": -19.0,
                 "seq": -19.5, "seqlow": -19.0}
PEAK_CEILING = -1.0


def level(args):
    presets, rows = render(args, quiet=True)
    changes = {}
    for i, full, pk, lufs, _cpu in rows:
        p = presets[i]
        target = LEVEL_TARGETS.get(p["preview"], -19.0) - lufs
        headroom = PEAK_CEILING - pk
        delta = min(target, headroom)
        old = p["changes"].get(0, -6.0)
        steps = (old + delta) * 2.0                       # 0.5 dB steps; round down when the peak limits
        steps = math.floor(steps + 1e-9) if headroom < target else round(steps)
        new = max(-60.0, min(6.0, steps / 2.0))
        if abs(new - old) >= 0.5:
            changes[p["full"]] = new
        print("  %3d %-24s %6.1f LUFS  peak %6.1f  volume %+5.1f -> %+5.1f dB%s" % (
            i, full, lufs, pk, old, new, "" if abs(new - old) >= 0.5 else "  (kept)"))
    for fname in CATEGORY_FILES:
        path = os.path.join(HERE, fname)
        data = json.loads(read(path))
        hit = False
        for pr in data["presets"]:
            full = "%s %s" % (data["category"], pr["name"])
            if full in changes:
                v = changes[full]
                pr["params"] = dict([("volume", int(v) if v == int(v) else v)] +
                                    [(k, x) for k, x in pr.get("params", {}).items() if k != "volume"])
                hit = True
        if hit:
            write_category(path, data)
            print("updated %s" % fname)
    if changes:
        build(args, write=True)


def dump_value(v):
    return json.dumps(v, ensure_ascii=False)


def wrap(items, first, indent, width=110):
    lines, cur = [], ""
    for it in items:
        if cur and len(cur) + len(it) + 2 + (len(first) if not lines else indent) > width:
            lines.append(cur + ",")
            cur = it
        else:
            cur = it if not cur else cur + ", " + it
    if cur:
        lines.append(cur)
    return lines


def write_category(path, data):
    """The standard layout: one preset per entry, fields and parameters wrapped at ~110 columns."""
    out = ["{"]
    for k in [k for k in data if k != "presets"]:
        out.append("  %s: %s," % (dump_value(k), dump_value(data[k])))
    out.append('  "presets": [')
    prs = data["presets"]
    for j, pr in enumerate(prs):
        head = ["%s: %s" % (dump_value(k), dump_value(pr[k])) for k in pr if k != "params"]
        hl = wrap(head, "    {", 5)
        out.append("    {" + hl[0])
        out += ["     " + l for l in hl[1:]]
        out[-1] += ","
        items = ["%s: %s" % (dump_value(k), dump_value(v)) for k, v in pr.get("params", {}).items()]
        end = "}" + ("," if j < len(prs) - 1 else "")
        if not items:
            out.append('     "params": {}' + end)
            continue
        lines = wrap(items, '     "params": {', 16)
        out.append('     "params": {' + lines[0])
        out += ["                " + l for l in lines[1:]]
        out[-1] += "}" + end
    out += ["  ]", "}", ""]
    text = "\n".join(out)
    json.loads(text)                                      # must still parse
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def fmt(args):
    for fname in CATEGORY_FILES:
        path = os.path.join(HERE, fname)
        write_category(path, json.loads(read(path)))
        print("formatted %s" % fname)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("command", nargs="?", default="build",
                    choices=["build", "check", "render", "level", "fmt", "audit", "m8check"])
    ap.add_argument("--part", default="all", choices=["all", "clicks", "state", "load", "auto", "browse"],
                    help="m8check: which checks")
    ap.add_argument("--allow-rename", action="store_true", help="allow renaming programs in place")
    ap.add_argument("--allow-reorder", action="store_true", help="before 1.0.0 only: a category may land in front")
    ap.add_argument("--only", help="programs whose name contains this text (or a program number)")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 1), help="parallel renders")
    args = ap.parse_args()
    try:
        if args.command == "render":
            render(args)
        elif args.command == "level":
            level(args)
        elif args.command == "fmt":
            fmt(args)
        elif args.command == "m8check":
            return m8check(args)
        elif args.command == "audit":
            import audit as A                             # presets/audit.py
            return A.audit(args, sys.modules[__name__])
        else:
            build(args, write=args.command == "build")
    except PresetError as e:
        print("build_presets: ERROR: %s" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
