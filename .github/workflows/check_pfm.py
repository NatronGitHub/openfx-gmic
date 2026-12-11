"""Check a PFM image written by hostDemo (render_plugins.sh).

Usage: check_pfm.py <image.pfm>
Prints the size and the range of the values; exits with status 1 if a value is not finite, or if
the image has fewer than three distinct values: uniform (e.g. all zero: nothing was rendered), or
two-valued like render_plugins.sh's checkerboard input (the input passed through unchanged).
"""

import math
import struct
import sys


def main(path):
    """Checks the PFM image at path; returns the exit status."""
    with open(path, "rb") as f:
        data = f.read()
    # header: "PF" (RGB) or "Pf" (grey), "<width> <height>", the scale (negative: little-endian),
    # each on its own line
    lines = data.split(b"\n", 3)
    kind = lines[0].strip()
    if kind not in (b"PF", b"Pf"):
        print(f"{path}: not a PFM image")
        return 1
    width, height = (int(v) for v in lines[1].split())
    scale = float(lines[2])
    channels = 3 if kind == b"PF" else 1
    count = width * height * channels
    pixels = lines[3]
    if len(pixels) < 4 * count:
        print(f"{path}: truncated ({len(pixels)} bytes of pixels, {4 * count} expected)")
        return 1
    values = struct.unpack(("<" if scale < 0 else ">") + f"{count}f", pixels[:4 * count])
    bad = sum(1 for v in values if not math.isfinite(v))
    if bad:
        print(f"{path}: {bad} values are not finite")
        return 1
    low, high = min(values), max(values)
    distinct = len(set(values))
    if distinct < 3:
        print(f"{path}: {distinct} distinct value(s) in [{low}, {high}]: nothing rendered, or "
              "the input unchanged")
        return 1
    print(f"{width}x{height}, values in [{low:.4g}, {high:.4g}]")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1]))
