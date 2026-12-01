#!/usr/bin/env python3
"""Renders SVG files to PNG test images (long edge N px, white background).

Builds an evaluation corpus from existing vector graphics, e.g. icons:

    python tools/rasterize_svgs.py --out test/corpus --size 512 icons/*.svg

Requires cairosvg (pip install cairosvg).
"""

import argparse
import io
import pathlib
import sys

import cairosvg
from PIL import Image


def rasterize(svg_path: pathlib.Path, size: int) -> Image.Image:
    # Render at the target size, keeping the aspect ratio of the SVG.
    probe = Image.open(io.BytesIO(cairosvg.svg2png(url=str(svg_path))))
    scale = size / max(probe.size)
    png = cairosvg.svg2png(url=str(svg_path),
                           output_width=max(1, round(probe.width * scale)),
                           output_height=max(1, round(probe.height * scale)))
    image = Image.open(io.BytesIO(png)).convert("RGBA")
    background = Image.new("RGBA", image.size, (255, 255, 255, 255))
    return Image.alpha_composite(background, image).convert("RGB")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--size", type=int, default=512)
    parser.add_argument("svgs", nargs="+", type=pathlib.Path)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    failures = 0
    for svg in args.svgs:
        target = args.out / (svg.stem + ".png")
        try:
            rasterize(svg, args.size).save(target)
            print(f"ok    {target}")
        except Exception as error:  # report and continue with the next file
            failures += 1
            print(f"FAIL  {svg}: {error}", file=sys.stderr)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
