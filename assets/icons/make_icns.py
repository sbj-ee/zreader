#!/usr/bin/env python3
"""Build assets/icons/zreader.icns from the macOS icon variants (no iconutil needed).

The macOS variants (zreader-macos-1024.png / zreader-macos-512.png) carry the Apple icon-grid body and shadow.
Sizes above 512 use the supplied files; the smaller ones are Lanczos downscales of the 1024 variant (needs
ImageMagick's `convert`, only when regenerating). The .icns is committed, so building zreader never runs this.

  python3 assets/icons/make_icns.py            # writes assets/icons/zreader.icns
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC1024 = os.path.join(HERE, "zreader-macos-1024.png")
SRC512 = os.path.join(HERE, "zreader-macos-512.png")

# (icns type, pixel size): the iconset names icon_16x16 ... icon_512x512@2x map onto these PNG types.
TYPES = [
    ("icp4", 16),    # 16x16
    ("icp5", 32),    # 32x32
    ("icp6", 64),    # 64x64
    ("ic07", 128),   # 128x128
    ("ic08", 256),   # 256x256
    ("ic09", 512),   # 512x512
    ("ic10", 1024),  # 512x512@2x
    ("ic11", 32),    # 16x16@2x
    ("ic12", 64),    # 32x32@2x
    ("ic13", 256),   # 128x128@2x
    ("ic14", 512),   # 256x256@2x
]


def png_for(size, tmp):
    if size == 1024:
        return SRC1024
    if size == 512:
        return SRC512
    out = os.path.join(tmp, f"{size}.png")
    if not os.path.exists(out):
        convert = shutil.which("magick") or shutil.which("convert")
        if not convert:
            sys.exit("ImageMagick (convert) is needed to derive the small sizes")
        cmd = [convert, SRC1024, "-filter", "Lanczos", "-resize", f"{size}x{size}", "-strip", out]
        if os.path.basename(convert) == "magick":
            cmd = [convert] + cmd[1:]
        subprocess.run(cmd, check=True)
    return out


def main():
    with tempfile.TemporaryDirectory() as tmp:
        chunks = b""
        for kind, size in TYPES:
            with open(png_for(size, tmp), "rb") as f:
                data = f.read()
            assert data[:8] == b"\x89PNG\r\n\x1a\n"
            chunks += kind.encode("ascii") + struct.pack(">I", 8 + len(data)) + data
    out = os.path.join(HERE, "zreader.icns")
    with open(out, "wb") as f:
        f.write(b"icns" + struct.pack(">I", 8 + len(chunks)) + chunks)
    print(f"wrote {out} ({8 + len(chunks)} bytes, {len(TYPES)} images)")


if __name__ == "__main__":
    main()
