#!/usr/bin/env python3
# 从系统 CJK 字体生成 4bpp 抗锯齿位图字体，输出 source/font_data.cpp
import sys, os

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_FILES = [
    os.path.join(ROOT, "source", "strings.cpp"),
    os.path.join(ROOT, "source", "app.cpp"),
    os.path.join(ROOT, "source", "compat.cpp"),
]
FONT_CANDIDATES = [
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
    "/Library/Fonts/Arial Unicode.ttf",
]
SIZE = 24


def pick_font():
    for p in FONT_CANDIDATES:
        if os.path.exists(p):
            return p
    sys.exit("找不到可用的 CJK 字体")


def collect_chars():
    chars = set()
    for p in SRC_FILES:
        if not os.path.exists(p):
            continue
        with open(p, "r", encoding="utf-8") as f:
            text = f.read()
        for ch in text:
            if ord(ch) >= 32:
                chars.add(ch)
    for c in range(32, 127):
        chars.add(chr(c))
    for ch in "→←↑↓·—✓×：，。、（）「」《》“”…％℃▶◀▲▼●○■□":
        chars.add(ch)
    return sorted(chars)


def main():
    font_path = pick_font()
    font = ImageFont.truetype(font_path, SIZE)
    ascent, descent = font.getmetrics()
    line_h = ascent + descent + 2

    chars = collect_chars()
    glyphs = []
    blob = bytearray()
    missing = []

    for ch in chars:
        cp = ord(ch)
        try:
            bbox = font.getbbox(ch)
        except Exception:
            missing.append(ch)
            continue
        x0, y0, x1, y1 = bbox
        adv = int(round(font.getlength(ch)))
        w, h = x1 - x0, y1 - y0
        if w <= 0 or h <= 0:
            glyphs.append((cp, 0, 0, 0, 0, max(adv, 1), len(blob)))
            continue

        img = Image.new("L", (w, h), 0)
        d = ImageDraw.Draw(img)
        d.text((-x0, -y0), ch, font=font, fill=255)
        pix = img.load()

        stride = (w + 1) // 2          # 4bpp：每字节 2 像素，高 4 位在前
        start = len(blob)
        blob.extend(b"\x00" * (stride * h))
        for row in range(h):
            for col in range(w):
                a = pix[col, row] >> 4     # 0..15
                if a == 0:
                    continue
                idx = start + row * stride + (col >> 1)
                if col & 1:
                    blob[idx] |= a
                else:
                    blob[idx] |= (a << 4)
        glyphs.append((cp, w, h, x0, y0, adv, start))

    out = os.path.join(ROOT, "source", "font_data.cpp")
    with open(out, "w", encoding="utf-8") as f:
        f.write("// 由 tools/gen_font.py 自动生成，请勿手工修改\n")
        f.write('#include "font.h"\n\n')
        f.write("const int FONT_LINE_H = %d;\n" % line_h)
        f.write("const int FONT_ASCENT = %d;\n\n" % ascent)
        f.write("const int g_glyph_count = %d;\n\n" % len(glyphs))
        f.write("const GlyphInfo g_glyphs[] = {\n")
        for cp, w, h, ox, oy, adv, off in glyphs:
            f.write("  {0x%X, %d, %d, %d, %d, %d, %d},\n" % (cp, w, h, ox, oy, adv, off))
        f.write("};\n\n")
        f.write("const uint8_t g_glyph_bits[] = {\n")
        for i in range(0, len(blob), 24):
            f.write("  " + ",".join(str(b) for b in blob[i:i + 24]) + ",\n")
        f.write("};\n")

    print("font    :", font_path)
    print("glyphs  :", len(glyphs), "bytes:", len(blob), "line_h:", line_h)
    if missing:
        print("missing :", "".join(missing[:40]))
    print("output  :", out)


if __name__ == "__main__":
    main()