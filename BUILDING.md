# Building NoctoSynth from source

Players do not need this: the ready-made plugin is in the zip on the
[Releases page](https://github.com/DumaDos/NoctoSynth/releases/latest).

NoctoSynth is built with the [MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk)
by inMusic. It ships a 64-bit build only.

1. Get the SDK and set up its tools as its own README describes.
2. Put this folder into the SDK as `plugins/NoctoSynth`.
3. From the SDK folder, build the plugin and then finish its screen:

   ```
   python tools/build.py plugins/NoctoSynth
   python plugins/NoctoSynth/postbuild.py
   ```

   The second step is needed: without it the plugin has only a plain screen. The finished plugin is the
   folder `plugins/NoctoSynth/build/DumaDos - VST - NoctoSynth`.
4. Test it on the computer with the SDK's host simulator and the project's own checks:

   ```
   .sdk-tools/host_sim plugins/NoctoSynth/build/native/noctosynth.dll test
   python plugins/NoctoSynth/tests/run.py 44100
   ```

   (On macOS and Linux the native library ends in `.dylib` or `.so`.)
5. Make the zip for sharing, with the PDF manual (needs `pip install pymupdf pillow`):

   ```
   python plugins/NoctoSynth/make_zip.py
   ```

## What is where

| Path | What |
|---|---|
| `src/` | The plugin: `NoctoSynth.cpp`, the engine in `src/engine/`, the synth in `src/synth/` |
| `presets/` | The 108 built-in sounds as JSON, and the tools that build and check them (see `presets/README.md`) |
| `tests/` | The engine checks, and the scripts that draw the screen (`make_ui.py` writes `ui.json`) |
| `art/`, `assets/` | The artwork and the page backgrounds made from it |
| `postbuild.py` | Finishes the screen after the SDK's build |
| `make_manual.py`, `make_zip.py` | Make the PDF manual from `README.md`, and the zip |

Rules that must hold for every release, so that people's projects keep working: the plugin id (`Dnct`),
the parameter ids and their order never change (new parameters go at the end), and the built-in sounds
keep their numbers (`presets/program-order.txt` only ever grows).
