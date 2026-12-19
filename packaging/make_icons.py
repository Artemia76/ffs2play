#!/usr/bin/env python3
"""Regenerate the application icons (.png, .ico, .icns) from gfx/src/*.svg.

Needs rsvg-convert (librsvg), ImageMagick and Pillow.
Usage : python3 packaging/make_icons.py
"""
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
GFX = ROOT / "gfx"
SRC = GFX / "src"
PNG_SIZES = {"close": 16, "flightgear": 64}  # 72 px otherwise
ICO_SIZES = (16, 24, 32, 48, 64, 72, 96, 128, 256)
ICNS_SIZES = (32, 64, 128, 256, 512, 1024)


def render(name, size, out):
    subprocess.run(["rsvg-convert", "-w", str(size), "-h", str(size),
                    str(SRC / f"{name}.svg"), "-o", str(out)], check=True)


def app_icon(size, folder):
    """Below 32 px the simplified drawing stays readable."""
    out = folder / f"{size}.png"
    render("plane_small" if size < 32 else "plane", size, out)
    return out


def main():
    for svg in sorted(SRC.glob("*.svg")):
        if svg.stem != "plane_small":
            render(svg.stem, PNG_SIZES.get(svg.stem, 72), GFX / f"{svg.stem}.png")

    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        ico = [str(app_icon(size, folder)) for size in ICO_SIZES]
        icns = [Image.open(app_icon(size, folder)) for size in ICNS_SIZES]
        # CMake uses the files at the root, ffs2play.rc the one in gfx/
        for target in (ROOT, GFX):
            subprocess.run(["magick", *ico, str(target / "ffs2play_48x48.ico")], check=True)
            icns[-1].save(target / "ffs2play.icns", append_images=icns[:-1])


if __name__ == "__main__":
    main()
