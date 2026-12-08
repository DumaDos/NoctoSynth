#!/usr/bin/env python3
"""Compiles tests/engine_check.cpp for this computer and runs it at 44.1 kHz and 48 kHz.

    python plugins/NoctoSynth/tests/run.py            (from the SDK folder)

WAV files land in plugins/NoctoSynth/build/checks/. Exit code 0 = every check passed.
"""
import os, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
SDK = os.path.dirname(os.path.dirname(PROJECT))
OUT = os.path.join(PROJECT, "build", "checks")


def main():
    sys.path.insert(0, os.path.join(SDK, "tools"))
    import build as B                                     # the SDK's build.py (zig lookup)
    os.environ.setdefault("ZIG_GLOBAL_CACHE_DIR", os.path.join(SDK, ".sdk-tools", "zig-cache"))
    os.environ.setdefault("ZIG_LOCAL_CACHE_DIR", os.path.join(SDK, ".sdk-tools", "zig-cache-local"))
    zig = B.find_zig(None)
    os.makedirs(OUT, exist_ok=True)
    exe = os.path.join(OUT, "engine_check.exe" if os.name == "nt" else "engine_check")
    cmd = zig + ["c++", "-std=c++17", "-O2", "-Wall", "-Wextra"] + B.native_target_flags_for_zig() + [
        "-I" + os.path.join(SDK, "framework"), "-I" + os.path.join(PROJECT, "src"),
        os.path.join(HERE, "engine_check.cpp"), "-o", exe]
    print("compiling engine_check ...", flush=True)
    r = subprocess.run(cmd)
    if r.returncode != 0:
        return r.returncode
    code = 0
    args = sys.argv[1:]
    extra = [a for a in args if not a.isdigit()]         # e.g. "bench": only the CPU table
    for sr in ([a for a in args if a.isdigit()] or ["44100", "48000"]):
        r = subprocess.run([exe, OUT, "sr=" + sr] + extra)
        code = code or r.returncode
    return code


if __name__ == "__main__":
    sys.exit(main())
