#!/usr/bin/env python3
"""Rasterize SVG icons into RGB565 C++ arrays.

Each icon is emitted for multiple target sizes. The SVG source uses `currentColor`
for strokes, so we swap that for a fixed white render color here and store the
result as RGB565. Background pixels (transparent in the SVG) become TFT_BLACK,
which acts as the transparent color when pushed with `pushImage(x, y, w, h, data,
TFT_BLACK)`.
"""

import re
from pathlib import Path

import cairosvg
from PIL import Image

# ---- What to render --------------------------------------------------------

# name (matching <basename>.svg) -> list of target sizes
TARGETS = {
    # Weather big: 48x48 for current card; small: 32x32 for hourly strip
    "sun":             [48, 32],
    "cloud-sun":       [48, 32],
    "cloud-rain":      [48, 32],
    "cloud-snow":      [48, 32],
    "cloud-fog":       [48, 32],
    "cloud-lightning": [48, 32],
    "wind":            [48, 32],
    # Wifi indicators on status bar: 16x16 (small) or 20x20 (slightly readable)
    "wifi-slash":  [20],
    "wifi-none":   [20],
    "wifi-low":    [20],
    "wifi-medium": [20],
    "wifi-high":   [20],
}

FG_COLOR = (255, 255, 255)  # render strokes white (foreground)

# ---- Helpers ---------------------------------------------------------------

def sanitize(name: str) -> str:
    return re.sub(r"\W+", "_", name)

def rgb565(r: int, g: int, b: int) -> int:
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)

def render_svg(svg_path: Path, size: int) -> Image.Image:
    # Replace currentColor with our fg color
    svg = svg_path.read_text()
    svg = svg.replace("currentColor", f"rgb{FG_COLOR}")
    png_bytes = cairosvg.svg2png(bytestring=svg.encode(), output_width=size, output_height=size)
    from io import BytesIO
    img = Image.open(BytesIO(png_bytes)).convert("RGBA")
    return img

def flatten_to_rgb565(img: Image.Image, fg=FG_COLOR) -> list[int]:
    """Composite the RGBA image onto black and convert to RGB565."""
    out = []
    pixels = img.load()
    for y in range(img.height):
        for x in range(img.width):
            r, g, b, a = pixels[x, y]
            # Blend onto black using alpha premultiplied
            R = (r * a) // 255
            G = (g * a) // 255
            B = (b * a) // 255
            out.append(rgb565(R, G, B))
    return out

# ---- Emit C++ --------------------------------------------------------------

def emit_array(name: str, w: int, h: int, data: list[int]) -> str:
    # RGB565 as uint16_t. 16 per row for readability.
    lines = [f"static const uint16_t {name}_data[{w*h}] = {{"]
    row = []
    for i, v in enumerate(data):
        row.append(f"0x{v:04X}")
        if len(row) == 16:
            lines.append("  " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("  " + ", ".join(row) + ",")
    lines.append("};")
    lines.append(f"const Icon icon_{name} = {{ {name}_data, {w}, {h} }};")
    return "\n".join(lines)

def main():
    root = Path(__file__).resolve().parent.parent
    icons_dir = root / "icons"
    src_dir = root / "src"
    src_dir.mkdir(exist_ok=True)

    declarations = []   # for .hpp
    definitions = []    # for .cpp

    declarations.append("#pragma once")
    declarations.append("#include <cstdint>")
    declarations.append("")
    declarations.append("struct Icon { const uint16_t* data; uint16_t w, h; };")
    declarations.append("")

    definitions.append('#include "ui_icons.hpp"')
    definitions.append("")

    total_bytes = 0
    for icon_name, sizes in TARGETS.items():
        svg = icons_dir / f"{icon_name}.svg"
        if not svg.exists():
            print(f"  SKIP (missing): {svg}")
            continue
        for s in sizes:
            img = render_svg(svg, s)
            pixels = flatten_to_rgb565(img)
            short = sanitize(icon_name) + f"_{s}"
            definitions.append(emit_array(short, s, s, pixels))
            definitions.append("")
            declarations.append(f"extern const Icon icon_{short};")
            total_bytes += len(pixels) * 2
            print(f"  {icon_name}  {s}x{s}  → icon_{short}  ({len(pixels)*2} bytes)")

    (src_dir / "ui_icons.hpp").write_text("\n".join(declarations) + "\n")
    (src_dir / "ui_icons.cpp").write_text("\n".join(definitions) + "\n")

    print(f"\nGenerated ui_icons.hpp / .cpp  ({total_bytes/1024:.1f} KB of pixel data embedded)")


if __name__ == "__main__":
    main()
