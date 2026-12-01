#!/usr/bin/env python3
"""Compares Unlimited-SVG servers (e.g. BF16 vs. Q8_0) on an image corpus.

Every image is sent to every server through the REST API
(POST /api/convert?evaluate=true); the quality metrics computed by the server
are collected into a Markdown report and a JSON file.

    python tools/compare_models.py --corpus test/corpus \\
        --server BF16=http://127.0.0.1:8765 --server Q8_0=http://127.0.0.1:8766 \\
        --out test/compare

Images up to --pixel-art-limit px are enlarged to 2048 px with nearest
neighbour first, as the web UI does. Requires Pillow.
"""

import argparse
import io
import json
import pathlib
import statistics
import sys
import time
import urllib.error
import urllib.request

from PIL import Image

MODEL_SIDE = 2048
METRICS = [  # key, label, format, higher is better
    ("f1", "F1", "{:.1%}", True),
    ("missing_ratio", "missing", "{:.1%}", False),
    ("extra_ratio", "extra", "{:.1%}", False),
    ("edge_error", "edges", "{:.1%}", False),
    ("worst_tile_error", "worst tile", "{:.0%}", False),
    ("ssim", "SSIM", "{:.3f}", True),
    ("mean_delta_e", "ΔE", "{:.1f}", False),
    ("visible_color_ratio", "ΔE>5", "{:.1%}", False),
]


def prepare(path: pathlib.Path, pixel_art_limit: int) -> bytes:
    image = Image.open(path).convert("RGBA")
    background = Image.new("RGBA", image.size, (255, 255, 255, 255))
    image = Image.alpha_composite(background, image).convert("RGB")
    if max(image.size) <= pixel_art_limit:
        scale = MODEL_SIDE / max(image.size)
        image = image.resize((round(image.width * scale),
                              round(image.height * scale)), Image.NEAREST)
    buffer = io.BytesIO()
    image.save(buffer, format="PNG")
    return buffer.getvalue()


def convert(server: str, png: bytes, temperature: float, timeout: float):
    request = urllib.request.Request(
        f"{server}/api/convert?temperature={temperature}&evaluate=true",
        data=png, method="POST", headers={"Content-Type": "image/png"})
    text, summary, error = [], None, None
    started = time.monotonic()
    with urllib.request.urlopen(request, timeout=timeout) as response:
        for raw in response:
            if not raw.strip():
                continue
            message = json.loads(raw)
            if "t" in message:
                text.append(message["t"])
            elif message.get("done"):
                summary = message
            elif "error" in message:
                error = message["error"]
    return "".join(text), summary, error, time.monotonic() - started


def flatten(summary: dict) -> dict:
    quality = summary.get("quality") or {}
    tile = quality.get("worst_tile") or {}
    row = {key: quality.get(key) for key, *_ in METRICS}
    row["worst_tile_error"] = tile.get("error", 0.0) if quality else None
    row.update(
        tokens=summary.get("tokens"), complete=summary.get("complete"),
        loop=summary.get("loop", False),
        gen_seconds=summary.get("gen_seconds"),
        svg_bytes=quality.get("svg_bytes"), svg_paths=quality.get("svg_paths"),
        quality_error=summary.get("quality_error"))
    return row


def fmt(value, pattern):
    return "–" if value is None else pattern.format(value)


def write_report(results: dict, labels: list, out: pathlib.Path) -> str:
    lines = ["# Model comparison", ""]
    # aggregate table
    lines += ["| metric | " + " | ".join(labels) + " |",
              "|---|" + "---|" * len(labels)]
    for key, label, pattern, _ in METRICS + [
            ("tokens", "tokens", "{:.0f}", None),
            ("gen_seconds", "generation s", "{:.1f}", None),
            ("svg_bytes", "SVG bytes", "{:.0f}", None)]:
        cells = []
        for model in labels:
            values = [r[model][key] for r in results.values()
                      if r.get(model) and r[model].get(key) is not None]
            cells.append(
                f"{fmt(statistics.mean(values), pattern)} (median "
                f"{fmt(statistics.median(values), pattern)})" if values else "–")
        lines.append(f"| {label} | " + " | ".join(cells) + " |")
    complete = {m: sum(1 for r in results.values() if r.get(m, {}).get("complete"))
                for m in labels}
    lines.append("| complete | " + " | ".join(
        f"{complete[m]}/{len(results)}" for m in labels) + " |")
    loops = {m: sum(1 for r in results.values() if r.get(m, {}).get("loop"))
             for m in labels}
    lines.append("| repetition loops | " + " | ".join(
        str(loops[m]) for m in labels) + " |")
    lines += ["", "## Per image", ""]
    header = ["image"] + [f"{label} {m}" for m in labels for _, label, _, _ in
                          METRICS[:1] + METRICS[5:7]] + [f"tokens {m}" for m in labels]
    lines += ["| " + " | ".join(header) + " |", "|---" * len(header) + "|"]
    for name, row in results.items():
        cells = [name]
        for model in labels:
            data = row.get(model) or {}
            for key, _, pattern, _ in METRICS[:1] + METRICS[5:7]:
                cells.append(fmt(data.get(key), pattern))
        for model in labels:
            cells.append(fmt((row.get(model) or {}).get("tokens"), "{:.0f}"))
        lines.append("| " + " | ".join(cells) + " |")
    report = "\n".join(lines) + "\n"
    (out / "report.md").write_text(report)
    (out / "results.json").write_text(json.dumps(results, indent=2))
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--corpus", type=pathlib.Path, required=True)
    parser.add_argument("--server", action="append", required=True,
                        help="LABEL=URL, repeatable")
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--temperature", type=float, default=0.0)
    parser.add_argument("--pixel-art-limit", type=int, default=256)
    parser.add_argument("--timeout", type=float, default=600.0)
    args = parser.parse_args()

    servers = dict(entry.split("=", 1) for entry in args.server)
    labels = list(servers)
    args.out.mkdir(parents=True, exist_ok=True)
    images = sorted(p for p in args.corpus.iterdir()
                    if p.suffix.lower() in {".png", ".jpg", ".jpeg", ".gif", ".bmp"})
    results = {}
    for path in images:
        png = prepare(path, args.pixel_art_limit)
        results[path.stem] = {}
        for label, url in servers.items():
            try:
                svg, summary, error, seconds = convert(url, png, args.temperature,
                                                       args.timeout)
            except (urllib.error.URLError, OSError, ValueError) as failure:
                print(f"{path.stem:32s} {label:6s} FAILED: {failure}", file=sys.stderr)
                continue
            (args.out / f"{path.stem}.{label}.svg").write_text(svg)
            if summary is None:
                print(f"{path.stem:32s} {label:6s} ERROR: {error}", file=sys.stderr)
                continue
            row = flatten(summary)
            results[path.stem][label] = row
            print(f"{path.stem:32s} {label:6s} F1 {fmt(row['f1'], '{:.3f}')} "
                  f"SSIM {fmt(row['ssim'], '{:.3f}')} ΔE {fmt(row['mean_delta_e'], '{:.1f}')} "
                  f"tokens {row['tokens']} {seconds:.1f}s"
                  + (f" quality_error={row['quality_error']}" if row["quality_error"] else ""))
    print()
    print(write_report(results, labels, args.out))
    return 0


if __name__ == "__main__":
    sys.exit(main())
