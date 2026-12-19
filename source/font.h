#pragma once
#include <stdint.h>
#include <stddef.h>

// 位图字体：字形在构建期由 tools/gen_font.py 从系统 CJK 字体栅格化生成。
// 每个字形 1bpp 行优先存储，stride = (w + 7) / 8。
struct GlyphInfo {
    uint32_t cp;    // Unicode 码点
    uint16_t w;     // 位图宽
    uint16_t h;     // 位图高
    int16_t  ox;    // 相对笔位的 x 偏移
    int16_t  oy;    // 相对基线的 y 偏移（顶部为基线 - oy）
    uint16_t adv;   // 步进宽度
    uint32_t off;   // 在 g_glyph_bits 中的字节偏移
};

extern const GlyphInfo g_glyphs[];
extern const int       g_glyph_count;
extern const uint8_t   g_glyph_bits[];
extern const int       FONT_LINE_H;   // 行高（像素）
extern const int       FONT_ASCENT;   // 基线到顶部的距离

const GlyphInfo* font_find(uint32_t cp);

// 解码一个 UTF-8 字符，返回写入 *cp 的码点，返回消耗字节数
int font_utf8_next(const char* s, uint32_t* cp);

// 计算一行文本的像素宽度
int font_width(const char* s);

// 在 RGBA8888 缓冲区上绘制文本；返回结束时的 x
// px 为缓冲区首地址，sw/sh 为像素宽高，stride 为每行字节数
int font_draw(uint8_t* base, int stride, int sw, int sh,
              int x, int y, const char* s, uint32_t color);

// 自动换行绘制，返回绘制后的 y
int font_draw_wrapped(uint8_t* base, int stride, int sw, int sh,
                      int x, int y, int maxw, const char* s, uint32_t color);
