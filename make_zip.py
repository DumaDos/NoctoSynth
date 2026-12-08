"""make_zip.py - package NoctoSynth for sharing.

Makes the PDF manual from the README (make_manual.py), runs the SDK's tools/package.py (the plugin folder,
INSTALL.txt and README.md) and then adds NoctoSynth-Manual.pdf, LICENSE and the README's pictures to the
same zip, dist/noctosynth-<version>-mpc.zip, and copies it to dist/NoctoSynth-<version>-mpc-sdk.zip, the
name of the download on GitHub.

Usage, from the SDK folder:  python plugins/NoctoSynth/make_zip.py
SPDX-License-Identifier: MIT
"""
import json
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.dirname(os.path.dirname(HERE))

# The finished screen is made by postbuild.py, which only build.ps1 runs. A plain tools/build.py leaves
# about 25 files in Plugin Skins instead of about 226: refuse to package that.
skins = os.path.join(HERE, "build", "DumaDos - VST - NoctoSynth", "Plugin Skins")
if not os.path.isdir(skins) or len(os.listdir(skins)) < 200:
    sys.exit("The build folder has no finished screen. Run postbuild.py after tools/build.py (see BUILDING.md).")

for step in ([os.path.join(HERE, "make_manual.py")], [os.path.join(SDK, "tools", "package.py"), HERE]):
    r = subprocess.run([sys.executable] + step)
    if r.returncode != 0:
        sys.exit(r.returncode)

version = json.load(open(os.path.join(HERE, "plugin.json"), encoding="utf-8"))["version"]
zip_path = os.path.join(HERE, "dist", "noctosynth-%s-mpc.zip" % version)
extra = ["NoctoSynth-Manual.pdf", "LICENSE"]
extra += ["images/" + f for f in sorted(os.listdir(os.path.join(HERE, "images")))]
with zipfile.ZipFile(zip_path, "a", zipfile.ZIP_DEFLATED) as z:
    have = set(z.namelist())
    for name in extra:
        if name not in have:
            z.write(os.path.join(HERE, name.replace("/", os.sep)), name)
print("Added the manual, the licence and %d pictures to %s" % (len(extra) - 2, zip_path))

# The name the download has on GitHub ("-mpc-sdk": built with the Akai MPC Plugin SDK), as plugin
# catalogues expect it.
release_path = os.path.join(HERE, "dist", "NoctoSynth-%s-mpc-sdk.zip" % version)
shutil.copyfile(zip_path, release_path)
print("Release copy:", release_path)
