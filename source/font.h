#pragma once
#include <stdint.h>
#include <stddef.h>

// 4bpp 抗锯齿位图字体：字形在构建期由 tools/gen_font.py 从系统 CJK 字体栅格化生成。
// 每个像素 4 位 alpha（0..15），每字节两像素，高 4 位为左像素。
struct GlyphInfo {
    uint32_t cp;
    uint16_t w;
    uint16_t h;
    int16_t  ox;
    int16_t  oy;
    uint16_t adv;
    uint32_t off;
};

extern const GlyphInfo g_glyphs[];
extern const int       g_glyph_count;
extern const uint8_t   g_glyph_bits[];
extern const int       FONT_LINE_H;   // 行高（像素）
extern const int       FONT_ASCENT;

const GlyphInfo* font_find(uint32_t cp);

int font_utf8_next(const char* s, uint32_t* cp);
int font_width(const char* s);

// 颜色为 0xAABBGGRR 小端 RGBA8888；涂到已有像素上做 alpha 混合
int font_draw(uint8_t* base, int stride, int sw, int sh,
              int x, int y, const char* s, uint32_t color);

// 伪粗体：向右、向下各多涂 1px 的 alpha，笔画更实
int font_draw_bold(uint8_t* base, int stride, int sw, int sh,
                   int x, int y, const char* s, uint32_t color);

int font_draw_wrapped(uint8_t* base, int stride, int sw, int sh,
                      int x, int y, int maxw, const char* s, uint32_t color);

// 半号字（13px）：26px 字形 2×2 平均降采样，用于副标题/标签等次要信息
int font_width_half(const char* s);
int font_draw_half(uint8_t* base, int stride, int sw, int sh,
                   int x, int y, const char* s, uint32_t color);