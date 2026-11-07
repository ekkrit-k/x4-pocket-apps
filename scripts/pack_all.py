#!/usr/bin/env python3
"""Bundle every dist/*.xpa into dist/x4-apps-all.zip, laid out as apps/<id>/... so that unzipping it at
the root of the SD card installs all the apps at once.

    python3 scripts/pack_all.py        (after scripts/build.sh)
"""
import sys
import zipfile
from pathlib import Path

dist = Path(__file__).resolve().parent.parent / "dist"
packages = sorted(p for p in dist.glob("*.xpa"))
if not packages:
    sys.exit("no dist/*.xpa: run scripts/build.sh first")
out = dist / "x4-apps-all.zip"
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as bundle:
    for xpa in packages:
        with zipfile.ZipFile(xpa) as z:
            for info in z.infolist():
                if not info.is_dir():
                    bundle.writestr("apps/" + info.filename, z.read(info))
print(f"{out.name}: {len(packages)} apps, {out.stat().st_size // 1024} KB")
