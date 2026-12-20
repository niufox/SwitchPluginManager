#!/usr/bin/env python3
"""把 data/bg.jpg 转成内嵌 C++ 数组 source/bg_jpg.cpp（UI 页面背景图）。

用法：python3 tools/gen_bg.py
修改 data/bg.jpg 后重新运行本脚本即可，无需在 Switch 上读取 SD 卡。
"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "data", "bg.jpg")
OUT = os.path.join(ROOT, "source", "bg_jpg.cpp")


def main():
    data = open(SRC, "rb").read()
    lines = []
    for i in range(0, len(data), 16):
        lines.append("    " + ",".join("0x%02x" % b for b in data[i:i + 16]) + ",")
    body = "\n".join(lines)
    out = (
        "// 自动生成，请勿手改：python3 tools/gen_bg.py（源：data/bg.jpg）\n"
        "// 页面背景图 JPEG 字节流，由 source/bg.cpp 用 stb_image 解码。\n"
        "extern \"C\" {\n"
        "extern const unsigned bg_jpg_len;\n"
        "extern const unsigned char bg_jpg[];\n"
        "const unsigned bg_jpg_len = %d;\n"
        "const unsigned char bg_jpg[] = {\n%s\n};\n"
        "}\n" % (len(data), body)
    )
    open(OUT, "w", encoding="utf-8").write(out)
    print("wrote %s (%d bytes jpeg, %d bytes cpp)" % (OUT, len(data), len(out)))


if __name__ == "__main__":
    main()
