#!/usr/bin/env python3
"""NoctoSynth preset audit (DESIGN.md sections 6.1 and 7). Run through build_presets.py:

    python plugins/NoctoSynth/presets/build_presets.py audit [--only TEXT] [--jobs N]

For every preset it renders, with preview.cpp at 44.1 kHz and the song transport at the preset's tempo:

    plain        the preview phrase, velocity 100
    mw, at       the same with the mod wheel / aftertouch (channel and poly) held at 127
    vlo, vhi     the same at velocity 40 and 127
    move         one held note for 6 s (C3; C2 for bass; the held chord for arps and sequences)
    hold         a held chord or note for 6 s (the category's hold phrase)
    nosig        the hold phrase with the signature layer(s) switched off
    cpu          the CPU Test chord (16 voices) through the sound; INI Basic is the yardstick

and checks:

    MW / AT / Vel   each must change the render measurably (mean spectral change >= WEAK_DB, level
                    included); MW / AT should not mostly make it louder (LOUD) or clip (CLIPS)
    movement        across the held note (0.5 to 5.8 s), at least one of: the spectrum's shape changes from
                    one quarter second to another (slow >= MOVE_SLOW_DB: a sweep, an orbit, a scan); the partials
                    flicker from frame to frame (fast >= MOVE_FAST_DB: shimmer, drift, cloud, vibrato, unison);
                    the sound moves in the stereo field (stereo >= MOVE_STEREO_DB: swirl, ensemble); the level
                    pulses (swing >= PULSE_DB: a gate, a pattern). A plain saw reads about 0.3 / 0.02 / 0 / 0.6.
                    Percussion is exempt (it moves by its envelopes)
    signature       every layer named in "signature" (recipe names count as their layers) is on in the plain
                    sound, and switching them off changes the held render by >= SIG_DB (sig_change: the mean,
                    or the busiest frames for sparse layers such as Dust)
    sameness        no two presets in a category share main wave, main mover and signature; look-alike long-
                    term spectra are listed too
    CPU score       an estimate for the Live III: DSP Load = 6.0 % x (audio-thread time / INI Basic's), CPU
                    Total = 12 % x (all threads / INI Basic's). The device read 6.0 % and 12 % for INI Basic
                    with the Chord x16 test (Phase 7). HIGH over 12 %, OVER over 16 % DSP or 70 % total
                    (DESIGN 2.6). Calibrated with the device's Cloud 60 % + Ascend Up + Halo Mix 53 % reading
                    (12.9-14.5 %, peaks 17.6 %): this estimate errs high
    level           BS.1770 momentary max between -20.5 and -18.8 LUFS, peaks under -1 dBFS (build_presets.py
                    level sets Volume)

The Init templates are clean starting points: they get every check, but signature, movement and
sameness are reported for them without counting as problems. Results go to build/previews/audit.txt.
"""
import os

WEAK_DB = 1.5         # mean spectral change below this (dB) = the control barely does anything
LOUD_DB = 6.0         # MW / AT loudness change above this = it mostly makes the sound louder or quieter
MOVE_SLOW_DB = 1.0    # shape change between quarter seconds of the held note (a plain saw: about 0.3)
MOVE_FAST_DB = 0.5    # frame-to-frame flicker of the partials (a plain saw: about 0.02)
MOVE_STEREO_DB = 1.0  # change of the left / right balance between quarter seconds (a plain saw: 0)
PULSE_DB = 3.0        # level swing (0.1 s windows) at or above this counts as movement (gates, patterns)
SIG_DB = 1.0          # switching the signature off must change the held render by at least this
TWIN_DB = 2.0         # two presets of a category closer than this (long-term shape) sound alike
DEVICE_DSP_BASE, DEVICE_TOTAL_BASE = 6.0, 12.0    # INI Basic, CPU Test Chord x16, on the Live III (Phase 7)
CPU_HIGH, CPU_OVER, TOTAL_OVER = 12.0, 16.0, 70.0

# Signature layers: the words looked for in "signature", how "on" is read from the parameters, what
# switching them off means (parameter overrides, plus zeroing every route to these destinations), and
# the destinations that can bring them in by modulation.
LAYERS = [
    ("Pat Mutate", lambda v: v("pat_mutate") > 0 and v("pat_mode") > 0, {"pat_mutate": 0}, []),
    ("Chord Lock", lambda v: v("chord_lock") > 0, {"chord_lock": 0}, ["Chord Lock"]),
    ("Orbit", lambda v: v("orbit_shape") > 0 and v("orbit_size") > 0, {"orbit_shape": 0}, ["Orbit Rate", "Orbit Size"]),
    ("Vector", lambda v: True, {"morph_y": 0, "wave_c": "=wave_a", "wave_d": "=wave_b"}, ["Morph Y"]),
    ("Stack", lambda v: v("stack") > 0 and v("unison") >= 2, {"stack": 0}, []),
    ("Strum", lambda v: v("strum") != 0 and v("unison") >= 2, {"strum": 0}, ["Strum"]),
    ("Cloud", lambda v: v("cloud") > 0, {"cloud": 0}, ["Cloud", "Scatter"]),
    ("Ascend", lambda v: v("ascend") > 0, {"ascend": 0}, ["Ascend Rate"]),
    ("Halo", lambda v: v("halo_mix") > 0, {"halo_mix": 0}, ["Halo Mix", "Halo Decay", "Halo Tone"]),
    ("Chaos", None, {}, []),                              # an LFO on Chaos driving a route (special-cased)
    ("Turing", None, {}, []),
    ("Rain", lambda v: v("noise_env") == 3 and v("noise") > 0, {"noise": 0}, ["Noise"]),
    ("Dust", lambda v: v("noise_env") == 4 and v("noise") > 0, {"noise": 0}, ["Noise"]),
    ("Bloom", lambda v: v("bloom") != 0, {"bloom": 0}, ["Bloom"]),
]
PERFORMANCE = ("Mod Wheel", "Aftertch", "Poly AT", "Macro 1", "Macro 2", "Macro 3", "Macro 4", "Bend", "CC74")


# The signature recipes of DESIGN 2.0, by name, and the layers each is made of.
RECIPES = {"melt": ["Orbit"], "rain halo": ["Rain", "Halo"], "endless bloom": ["Ascend", "Bloom"],
           "tuned cloud": ["Cloud", "Chord Lock"], "strummed halo": ["Stack", "Strum", "Halo"],
           "living pattern": ["Pat Mutate", "Turing"], "locked vector": ["Orbit", "Chord Lock"]}


def parse_signature(text):
    """Layer names in a signature text. A recipe name (DESIGN 2.0) stands for its layers; other words in
    brackets and anything after a colon only describe ("Halo (Glass modes)", "Bloom: harmonics ...").
    "Rain -> Halo (Rain Halo)" -> Rain, Halo."""
    import re
    low = (text or "").lower().split(":")[0]
    extra = []
    for name, layers in RECIPES.items():
        if name in low:
            extra += layers
            low = low.replace(name, " ")
    low = re.sub(r"\([^)]*\)", " ", low)
    found = []
    for name, *_ in LAYERS:
        i = low.find(name.lower())
        if i >= 0:
            found.append((i, name))
            low = low[:i] + " " * len(name) + low[i + len(name):]
    out = [n for _, n in sorted(found)]
    return out + [n for n in extra if n not in out]


def lfo_layer(BP, p, by_id, shape):
    """Slots driven by an LFO on this shape (Chaos / Turing): their indices (the ones to switch off)."""
    src, shapes = BP.choices(by_id, "m1_src"), BP.choices(by_id, "lfo1_shape")
    slots = []
    for s in range(1, 9):
        if not BP.value_of(p, by_id, "m%d_amt" % s) or not BP.value_of(p, by_id, "m%d_dst" % s):
            continue
        for k in ("src", "via"):
            name = src[int(BP.value_of(p, by_id, "m%d_%s" % (s, k)))]
            if name in ("LFO 1", "LFO 2") and shapes[int(BP.value_of(p, by_id, "lfo%s_shape" % name[-1]))] == shape:
                slots.append(s)
    noise_lfo2 = BP.value_of(p, by_id, "noise_env") == 5 and BP.value_of(p, by_id, "noise") > 0 and \
        shapes[int(BP.value_of(p, by_id, "lfo2_shape"))] == shape
    return sorted(set(slots)), noise_lfo2


def signature_plan(BP, p, by_id):
    """(layers, problems, overrides {index: plain}) for switching the preset's signature off."""
    v = lambda pid: BP.value_of(p, by_id, pid)
    dst = BP.choices(by_id, "m1_dst")
    layers, problems, over = parse_signature(p["signature"]), [], {}
    if p["signature"] and not layers:
        problems.append("signature %r names no known layer" % p["signature"])
    rts = BP.routes(p, by_id)
    for name in layers:
        _, on, off, dests = next(x for x in LAYERS if x[0] == name)
        if name in ("Chaos", "Turing"):
            slots, noise = lfo_layer(BP, p, by_id, name)
            if not slots and not noise:
                problems.append("%s: no LFO on %s drives anything" % (name, name))
            for s in slots:
                over[by_id["m%d_amt" % s]["index"]] = 0.0
            if noise:
                over[by_id["noise"]["index"]] = 0.0
            continue
        routed = [r for r in rts if r[2] in dests and r[0] not in PERFORMANCE]
        if name == "Vector":
            on_now = v("morph_y") > 0 or any(r[2] == "Morph Y" for r in rts) or (v("orbit_shape") and v("orbit_size"))
        else:
            on_now = on(v) or bool(routed)
        if not on_now:
            problems.append("%s is not on in the plain sound" % name)
        for pid, val in off.items():
            if isinstance(val, str) and val.startswith("="):
                val = v(val[1:])
            over[by_id[pid]["index"]] = float(val)
        for s in range(1, 9):                                # routes into the layer, matrix and macros
            if dst[int(v("m%d_dst" % s))] in dests:
                over[by_id["m%d_amt" % s]["index"]] = 0.0
        for m in range(1, 5):
            for r in "ab":
                if dst[int(v("mc%d_dst_%s" % (m, r)))] in dests:
                    over[by_id["mc%d_amt_%s" % (m, r)]["index"]] = 0.0
    return layers, problems, over


# ---------------------------------------------------------------------------------------------
# Measures
# ---------------------------------------------------------------------------------------------
def read_wav16(path):
    import numpy as np
    import struct
    with open(path, "rb") as f:
        raw = f.read()
    i = raw.find(b"data")
    n = struct.unpack("<I", raw[i + 4:i + 8])[0]
    x = np.frombuffer(raw[i + 8:i + 8 + n], dtype="<i2").astype(np.float32) / 32768.0
    return x.reshape(-1, 2).mean(axis=1)


def spectrogram_db(x):
    import numpy as np
    N, H = 2048, 1024
    if len(x) < N:
        x = np.pad(x, (0, N - len(x)))
    w = np.hanning(N).astype(np.float32)
    frames = np.lib.stride_tricks.sliding_window_view(x, N)[::H] * w
    return 20.0 * np.log10(np.abs(np.fft.rfft(frames, axis=1))[:, 1:700] + 1e-9)   # up to ~15 kHz


def spectral_change(a, b, floor_below=60.0):
    """Mean absolute dB difference between two spectrograms where either is within floor_below dB of the
    louder one's peak. Level differences count too."""
    import numpy as np
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    floor = max(a.max(), b.max()) - floor_below
    a, b = np.maximum(a, floor), np.maximum(b, floor)
    m = (a > floor) | (b > floor)
    return float(np.abs(a - b)[m].mean()) if m.any() else 0.0


def sig_change(a, b, floor_below=60.0):
    """How much switching the signature off changes a render: the largest of the mean change, the 90th
    percentile of the per-frame changes and half the 99th (so sparse layers such as Dust's crackle,
    which a mean over the whole render hides, still count)."""
    import numpy as np
    n = min(len(a), len(b))
    a, b = a[:n], b[:n]
    floor = max(a.max(), b.max()) - floor_below
    a, b = np.maximum(a, floor), np.maximum(b, floor)
    m = (a > floor) | (b > floor)
    per = np.array([np.abs(a[i] - b[i])[m[i]].mean() if m[i].any() else 0.0 for i in range(n)])
    if not len(per):
        return 0.0
    return float(max(spectral_change(a, b, floor_below), np.percentile(per, 90), 0.5 * np.percentile(per, 99)))


def bands_db(S):
    """1/6-octave bands from 40 Hz of the power in spectrogram rows S (dB): small tuning moves do not count."""
    import numpy as np
    lin = (10.0 ** (S / 10.0)).mean(axis=0)
    f = np.arange(1, 700) * 44100.0 / 2048
    edges = 40.0 * 2.0 ** (np.arange(0, 54) / 6.0)
    b = np.array([lin[(f >= lo) & (f < hi)].sum() for lo, hi in zip(edges[:-1], edges[1:])])
    return 10.0 * np.log10(b + 1e-12)


def read_stereo(path):
    import numpy as np
    import struct
    with open(path, "rb") as f:
        raw = f.read()
    i = raw.find(b"data")
    n = struct.unpack("<I", raw[i + 4:i + 8])[0]
    return np.frombuffer(raw[i + 8:i + 8 + n], dtype="<i2").astype(np.float32).reshape(-1, 2) / 32768.0


def _power(x):
    import numpy as np
    N, H = 2048, 1024
    if len(x) < N:
        x = np.pad(x, (0, N - len(x)))
    frames = np.lib.stride_tricks.sliding_window_view(x, N)[::H] * np.hanning(N)
    return np.abs(np.fft.rfft(frames, axis=1))[:, 1:700] ** 2


def movement(st, t0=0.5, t1=5.8):
    """(slow, fast, stereo, swing) in dB across the held part of a stereo render (44.1 kHz).
    slow: the spectrum of quarter-second windows, level removed; the largest mean difference between two.
    fast: each partial's frame-to-frame spread (46 ms frames), level removed, averaged over the partials.
    stereo: the left / right balance per partial in quarter-second windows; the largest mean change.
    swing: the spread (90th - 10th percentile) of 0.1 s RMS levels."""
    import numpy as np
    PL, PR = _power(st[:, 0]), _power(st[:, 1])
    hop = 1024 / 44100.0
    a, b = int(t0 / hop), min(len(PL), int(t1 / hop))
    if b - a < 8:
        return 0.0, 0.0, 0.0, 0.0
    D = 10.0 * np.log10(PL[a:b] + PR[a:b] + 1e-12)
    top = D.max() - 40.0
    m = (D > top).mean(axis=0) > 0.5
    fast = 0.0
    if m.any():
        sh = np.maximum(D, top)[:, m]
        fast = float((sh - sh.mean(axis=1, keepdims=True)).std(axis=0).mean())
    step = max(1, int(0.25 / hop))
    WL = np.array([PL[k:k + step].mean(axis=0) for k in range(a, b - step + 1, step)])
    WR = np.array([PR[k:k + step].mean(axis=0) for k in range(a, b - step + 1, step)])
    W = 10.0 * np.log10(WL + WR + 1e-12)
    top = W.max() - 50.0
    m = (W > top).any(axis=0)
    slow = stereo = 0.0
    if m.any():
        sh = np.maximum(W, top)[:, m]
        sh = sh - sh.mean(axis=1, keepdims=True)
        ild = np.clip(10.0 * np.log10((WL[:, m] + 1e-12) / (WR[:, m] + 1e-12)), -20.0, 20.0)
        for i in range(len(sh)):
            slow = max(slow, float(np.abs(sh - sh[i]).mean(axis=1).max()))
            stereo = max(stereo, float(np.abs(ild - ild[i]).mean(axis=1).max()))
    seg = st[int(t0 * 44100):int(t1 * 44100)].mean(axis=1)
    n = 4410
    lv = [10 * np.log10((seg[k:k + n] ** 2).mean() + 1e-12) for k in range(0, len(seg) - n, n)]
    lv = [l for l in lv if l > max(lv) - 60] if lv else []
    swing = float(np.percentile(lv, 90) - np.percentile(lv, 10)) if len(lv) > 2 else 0.0
    return slow, fast, stereo, swing


def shape_distance(A, B):
    import numpy as np
    top = max(A.max(), B.max()) - 50.0
    m = (A > top) | (B > top)
    dA, dB = np.maximum(A, top), np.maximum(B, top)
    return float(np.abs((dA - dA[m].mean()) - (dB - dB[m].mean()))[m].mean())


# ---------------------------------------------------------------------------------------------
# The audit
# ---------------------------------------------------------------------------------------------
def audit(args, BP):
    import re
    presets, by_id = BP.build(args, write=True)
    adir = os.path.join(BP.PREVIEW_DIR, "audit")
    os.makedirs(adir, exist_ok=True)
    chosen = BP.selected(presets, args)
    plans = {i: signature_plan(BP, p, by_id) for i, p in chosen}
    jobs, cpu_jobs = [], [(("cpu", 0), ["cpu", "program=0"])]     # the yardstick: INI Basic
    for i, p in chosen:
        f = lambda tag: os.path.join(adir, "%03d %s.wav" % (i, tag))
        base = BP.phrase_args(p, i)
        jobs += [((tag, i), [f(tag)] + base + extra) for tag, extra in
                 (("plain", []), ("mw", ["mw=127"]), ("at", ["at=127"]), ("vlo", ["vel=40"]), ("vhi", ["vel=127"]))]
        jobs.append((("move", i), [f("move")] + BP.phrase_args(p, i, p["move"])))
        hold = BP.phrase_args(p, i, p["hold"])
        jobs.append((("hold", i), [f("hold")] + hold))
        layers, _probs, over = plans[i]
        if layers:
            jobs.append((("nosig", i), [f("nosig")] + hold + ["p%d=%.9g" % kv for kv in sorted(over.items())]))
        if i != 0:
            cpu_jobs.append((("cpu", i), ["cpu", "program=%d" % i]))
    print("audit: %d renders for %d presets into %s, then %d CPU runs one at a time"
          % (len(jobs), len(chosen), BP.rel(adir), len(cpu_jobs)), flush=True)
    res = BP.run_jobs(jobs, args.jobs)
    res.update(BP.run_jobs(cpu_jobs, 1))                     # alone, so the timings are not disturbed
    stats, cpu, failed = {}, {}, []
    cpu_re = re.compile(r"audio ([\d.]+)%, total ([\d.]+)%")
    for key, (code, txt) in res.items():
        if key[0] == "cpu":
            m = cpu_re.search(txt)
            if code or not m:
                failed.append("%s %d: %s" % (key[0], key[1], txt))
            else:
                cpu[key[1]] = (float(m.group(1)), float(m.group(2)))
            continue
        m = BP.STATS.search(txt)
        if code or not m or int(m.group(5)):
            failed.append("%s %d: %s" % (key[0], key[1], txt))
        else:
            stats[key] = (float(m.group(1)), float(m.group(3)))      # peak, LUFS
    wav = lambda i, tag: read_wav16(os.path.join(adir, "%03d %s.wav" % (i, tag)))

    rows, longterm, problems = [], {}, []
    a0, t0 = cpu.get(0, (None, None))
    for i, p in chosen:
        if any((t, i) not in stats for t in ("plain", "mw", "at", "vlo", "vhi", "move", "hold")):
            continue
        tmpl = p["code"] == "INI"
        x0 = wav(i, "plain")
        S0 = spectrogram_db(x0)
        longterm[i] = bands_db(S0)
        r = {"i": i, "p": p, "flags": [], "notes": []}
        pk, lufs = stats[("plain", i)]
        r["level"] = (pk, lufs)
        if not BP.LEVEL_LO <= lufs <= BP.LEVEL_HI or pk > BP.PEAK_CEILING:
            r["flags"].append("LEVEL")
        for tag in ("mw", "at"):
            ch = spectral_change(S0, spectrogram_db(wav(i, tag)))
            dl, pkt = stats[(tag, i)][1] - lufs, stats[(tag, i)][0]
            r[tag] = (ch, dl)
            if ch < WEAK_DB:
                r["flags"].append("%s WEAK" % tag.upper())
            if abs(dl) > LOUD_DB:
                r["flags"].append("%s LOUD" % tag.upper())
            if pkt > -0.3:
                r["flags"].append("%s CLIPS" % tag.upper())
        vch = spectral_change(spectrogram_db(wav(i, "vlo")), spectrogram_db(wav(i, "vhi")))
        r["vel"] = (vch, stats[("vhi", i)][1] - stats[("vlo", i)][1])
        if vch < WEAK_DB:
            r["flags"].append("VEL WEAK")
        if stats[("vhi", i)][0] > -0.3:
            r["flags"].append("VEL CLIPS")
        xh = wav(i, "hold")
        r["move"] = movement(read_stereo(os.path.join(adir, "%03d move.wav" % i)))
        slow, fast, stereo, swing = r["move"]
        if p["code"] != "PRC" and slow < MOVE_SLOW_DB and fast < MOVE_FAST_DB and stereo < MOVE_STEREO_DB \
                and swing < PULSE_DB:
            (r["notes"] if tmpl else r["flags"]).append("STATIC")
        layers, probs, _over = plans[i]
        r["sig"] = None
        if layers and ("nosig", i) in stats:
            r["sig"] = sig_change(spectrogram_db(xh), spectrogram_db(wav(i, "nosig")))
            if r["sig"] < SIG_DB:
                probs = probs + ["switching %s off changes the held sound by only %.1f dB" % (" + ".join(layers), r["sig"])]
        elif not layers and not tmpl:
            probs = probs + ["no signature layer named"]
        for pr in probs:
            (r["notes"] if tmpl else r["flags"]).append("SIG: " + pr)
        r["wave"], r["mover"], r["layers"] = BP.main_wave(p, by_id), BP.main_mover(p, by_id), layers
        if i in cpu and a0:
            a, t = cpu[i]
            r["cpu"] = (DEVICE_DSP_BASE * a / a0, DEVICE_TOTAL_BASE * t / t0)
            if r["cpu"][0] > CPU_OVER or r["cpu"][1] > TOTAL_OVER:
                r["flags"].append("CPU OVER")
            elif r["cpu"][0] > CPU_HIGH:
                r["flags"].append("CPU HIGH")
        rows.append(r)
        if r["flags"]:
            problems.append(r)

    lines = ["NoctoSynth preset audit (presets/audit.py). 44.1 kHz, song transport at each preset's tempo.",
             "MW / AT: change = mean spectral difference (dB, level included) at 127 vs untouched; dLUFS = loudness",
             "change. Vel: velocity 40 vs 127. Move (one held note): slow / fast / stereo / level swing (dB). Sig: change",
             "when the signature is switched off. CPU: Live III estimate, DSP Load % / CPU Total % (16 voices).",
             "Flags: WEAK < %.1f dB, LOUD |dLUFS| > %.0f, CLIPS peak > -0.3 dBFS, STATIC slow < %.1f, fast < %.1f,"
             % (WEAK_DB, LOUD_DB, MOVE_SLOW_DB, MOVE_FAST_DB),
             "stereo < %.1f and swing < %.0f," % (MOVE_STEREO_DB, PULSE_DB),
             "SIG (off, unknown or < %.1f dB), CPU HIGH > %.0f %% DSP, CPU OVER > %.0f %% DSP or > %.0f %% total, LEVEL outside"
             % (SIG_DB, CPU_HIGH, CPU_OVER, TOTAL_OVER),
             "%.1f..%.1f LUFS or peak over %.0f dBFS. Init templates: signature / movement / sameness noted, not flagged."
             % (BP.LEVEL_LO, BP.LEVEL_HI, BP.PEAK_CEILING), "",
             "  #  program                  LUFS  peak |  MW ch  dLU |  AT ch  dLU | Vel ch  dLU | slow fast  ster swing |  sig | "
             "DSP%  tot% | flags"]
    for r in rows:
        sig = "%4.1f" % r["sig"] if r["sig"] is not None else "   -"
        c = "%4.1f %5.1f" % r["cpu"] if "cpu" in r else "   ?     ?"
        lines.append("%3d  %-23s %5.1f %5.1f | %5.1f %+5.1f | %5.1f %+5.1f | %5.1f %+5.1f | %4.1f %4.2f %5.1f %5.1f | %s | %s | %s" % (
            r["i"], r["p"]["full"], r["level"][1], r["level"][0], r["mw"][0], r["mw"][1], r["at"][0], r["at"][1],
            r["vel"][0], r["vel"][1], r["move"][0], r["move"][1], r["move"][2], r["move"][3], sig, c,
            ", ".join(r["flags"] + ["(%s)" % n for n in r["notes"]]) or "ok"))
    lines += ["", "Main wave / main mover / signature layers:"]
    for r in rows:
        lines.append("%3d  %-23s %s / %s / %s" % (r["i"], r["p"]["full"], r["wave"], r["mover"],
                                                 " + ".join(r["layers"]) or "-"))
    same, twins = [], []
    for x in range(len(rows)):
        for y in range(x + 1, len(rows)):
            a, b = rows[x], rows[y]
            if a["p"]["code"] != b["p"]["code"] or a["p"]["code"] == "INI":
                continue
            if (a["wave"], a["mover"], sorted(a["layers"])) == (b["wave"], b["mover"], sorted(b["layers"])):
                same.append((a, b))
            if a["p"]["preview"] == b["p"]["preview"]:
                d = shape_distance(longterm[a["i"]], longterm[b["i"]])
                if d < TWIN_DB:
                    twins.append((d, a, b))
    lines += ["", "SAME: presets of one category sharing main wave, main mover and signature (DESIGN 6.1):"]
    lines += ["  %3d %s  and  %3d %s" % (a["i"], a["p"]["full"], b["i"], b["p"]["full"]) for a, b in same] or ["  none"]
    lines += ["", "Look-alike long-term spectra in one category (shape distance < %.1f dB):" % TWIN_DB]
    lines += ["  %5.2f dB  %3d %s  /  %3d %s" % (d, a["i"], a["p"]["full"], b["i"], b["p"]["full"])
              for d, a, b in sorted(twins, key=lambda t: t[0])] or ["  none"]
    if failed:
        lines += ["", "FAILED renders:"] + ["  " + f for f in failed]
    if a0:
        lines += ["", "CPU yardstick: INI Basic on this computer, audio thread %.2f %%, all threads %.2f %% of one core"
                  % (a0, t0)]
    text = "\n".join(lines) + "\n"
    out = os.path.join(BP.PREVIEW_DIR, "audit.txt")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(text)
    n_bad = len(problems) + len(same) + len(failed)
    print("%d presets flagged, %d SAME pairs, %d failed renders; written to %s"
          % (len(problems), len(same), len(failed), BP.rel(out)))
    return 1 if failed else 0
