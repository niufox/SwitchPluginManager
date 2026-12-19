#!/usr/bin/env python3
# 从系统 CJK 字体生成 1bpp 位图字体，输出 source/font_data.cpp
# 需要: pip install pillow
import sys, os, re

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_FILES = [
    os.path.join(ROOT, "source", "strings.cpp"),
    os.path.join(ROOT, "source", "app.cpp"),
]
FONT_CANDIDATES = [
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
    "/System/Library/Fonts/Supplemental/Songti.ttc",
    "/Library/Fonts/Arial Unicode.ttf",
]
SIZE = 16
THRESHOLD = 96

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
        # 跳过 C 转义和 ASCII 控制字符，保留可打印内容
        for ch in text:
            if ord(ch) >= 32:
                chars.add(ch)
    for c in range(32, 127):
        chars.add(chr(c))
    # 常用符号兜底
    for ch in "→←↑↓·—✓×：，。、（）「」《》“”…％℃":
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
            glyphs.append((cp, 0, 0, 0, 0, adv, len(blob)))
            continue

        img = Image.new("L", (w, h), 0)
        d = ImageDraw.Draw(img)
        d.text((-x0, -y0), ch, font=font, fill=255)
        px = img.load()

        bpr = (w + 7) // 8
        start = len(blob)
        blob.extend(b"\x00" * (bpr * h))
        for row in range(h):
            for col in range(w):
                if px[col, row] >= THRESHOLD:
                    blob[start + row * bpr + (col >> 3)] |= (0x80 >> (col & 7))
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
        for i in range(0, len(blob), 20):
            f.write("  " + ",".join(str(b) for b in blob[i:i + 20]) + ",\n")
        f.write("};\n")

    print("font    :", font_path)
    print("glyphs  :", len(glyphs), "bytes:", len(blob), "line_h:", line_h)
    if missing:
        print("missing :", "".join(missing[:40]))
    print("output  :", out)

if __name__ == "__main__":
    main()
