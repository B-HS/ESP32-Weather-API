#!/usr/bin/env python3
"""Generate a TFT_eSPI-compatible VLW font from a TTF, subset to the chars we need.

Output format (big-endian):
  header  (16 B):  numGlyphs, version=11, fontSize, yAdvance
  per glyph (28 B): unicode, height, width, xAdvance, dY, dX, pad=0
  bitmap (W*H B):  8-bit alpha, row-major
"""

import struct
import sys
from pathlib import Path

import freetype

# ---- Character subset ------------------------------------------------------

ASCII = "".join(chr(c) for c in range(0x20, 0x7F))
DEGREE = "°"

# Common Hangul syllables used in weather/location/UI strings.
# Expand as needed. These cover the fixed UI labels plus the sample locations
# we use for quick testing (서울/부산/강남 etc).
HANGUL_UI = (
    "현재맑음구름많음조금흐림비눈안개천둥번개"
    "습도풍속풍향강수량기온체감최저높"
    "시간별온도날씨위치검색취소확인저장"
    "네트워크연결중재시도비밀번호다른서버응답없음"
    "월화수목금토일요"
)
HANGUL_LOC = (
    "서울특별시부산광역시대구인천세종대전울산"
    "경기강원충청남북전라경상도"
    "종로구중구용산성동광진동대문서대문마포양천"
    "강서구로금천영등포관악서초강남송파강동"
    "해운대수영진주창원포항안양성남수원"
)
HANGUL_EXTRA = "의를은는이가을를에서로부터까지와과"

SUBSET = sorted(set(ASCII + DEGREE + HANGUL_UI + HANGUL_LOC + HANGUL_EXTRA))

# ---- VLW writer ------------------------------------------------------------

def render_font(ttf_path: Path, size: int, out_path: Path):
    face = freetype.Face(str(ttf_path))
    face.set_pixel_sizes(0, size)

    ascent = face.size.ascender >> 6
    descent = -(face.size.descender >> 6)  # make positive
    y_advance = ascent + descent

    glyphs = []
    for ch in SUBSET:
        if face.get_char_index(ch) == 0:
            continue
        face.load_char(ch, freetype.FT_LOAD_RENDER | freetype.FT_LOAD_TARGET_NORMAL)
        g = face.glyph
        bm = g.bitmap
        w = bm.width
        h = bm.rows
        pitch = bm.pitch
        # Re-pack the rows to exactly `w` bytes per row (bitmap.pitch can be padded).
        data = bytearray()
        buf = bm.buffer
        for r in range(h):
            start = r * pitch
            data.extend(buf[start:start + w])
        x_advance = g.advance.x >> 6
        bearing_x = g.bitmap_left
        # dY: distance from baseline up to glyph top. In freetype this is bitmap_top.
        dy = g.bitmap_top
        glyphs.append({
            "unicode": ord(ch),
            "height": h,
            "width": w,
            "xAdvance": x_advance,
            "dY": dy,
            "dX": bearing_x,
            "bitmap": bytes(data),
        })

    with open(out_path, "wb") as f:
        f.write(struct.pack(">IIII", len(glyphs), 11, size, y_advance))
        for g in glyphs:
            f.write(struct.pack(
                ">IIIIiiI",
                g["unicode"], g["height"], g["width"],
                g["xAdvance"], g["dY"], g["dX"], 0,
            ))
        for g in glyphs:
            f.write(g["bitmap"])

    total = out_path.stat().st_size
    print(f"  wrote {out_path}  ({len(glyphs)} glyphs, {total/1024:.1f} KB, size={size}, yAdv={y_advance})")


def main():
    root = Path(__file__).resolve().parent.parent
    ttf = root / "fonts" / "Nanum_Gothic" / "NanumGothic-Regular.ttf"
    out_dir = root / "data" / "fonts"
    out_dir.mkdir(parents=True, exist_ok=True)

    print(f"Source TTF: {ttf}")
    print(f"Subset: {len(SUBSET)} chars")

    sizes = [
        (16, out_dir / "NotoKR-16.vlw"),
        (28, out_dir / "NotoKR-28.vlw"),
    ]
    for size, out in sizes:
        render_font(ttf, size, out)


if __name__ == "__main__":
    main()
