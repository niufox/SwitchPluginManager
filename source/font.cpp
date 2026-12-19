#include "font.h"

const GlyphInfo* font_find(uint32_t cp)
{
    int lo = 0, hi = g_glyph_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        if (g_glyphs[mid].cp == cp) return &g_glyphs[mid];
        if (g_glyphs[mid].cp < cp) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

int font_utf8_next(const char* s, uint32_t* cp)
{
    const unsigned char* p = (const unsigned char*)s;
    if (p[0] == 0) { *cp = 0; return 0; }
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0) { *cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu); return 2; }
    if ((p[0] & 0xF0) == 0xE0) { *cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); return 3; }
    if ((p[0] & 0xF8) == 0xF0) { *cp = ((p[0] & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu); return 4; }
    *cp = 0xFFFD;
    return 1;
}

int font_width(const char* s)
{
    int w = 0;
    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        s += n;
        if (cp == '\n') { w = 0; continue; }
        const GlyphInfo* g = font_find(cp);
        w += g ? g->adv : FONT_LINE_H / 2;
    }
    return w;
}

static inline void put_px(uint8_t* base, int stride, int sw, int sh,
                          int x, int y, uint32_t color)
{
    if (x < 0 || y < 0 || x >= sw || y >= sh) return;
    uint32_t* row = (uint32_t*)(base + (size_t)y * (size_t)stride);
    row[x] = color;
}

int font_draw(uint8_t* base, int stride, int sw, int sh,
              int x, int y, const char* s, uint32_t color)
{
    int penx = x;
    int peny = y;
    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        s += n;
        if (cp == '\n') {
            penx = x;
            peny += FONT_LINE_H;
            continue;
        }
        const GlyphInfo* g = font_find(cp);
        if (!g) { penx += FONT_LINE_H / 2; continue; }

        // ox/oy 均为相对"笔位 + 行顶部"的偏移，由生成器直接给出
        int gx = penx + g->ox;
        int gy = peny + g->oy;

        int bytes_per_row = (g->w + 7) / 8;
        for (int row = 0; row < g->h; row++) {
            const uint8_t* src = g_glyph_bits + g->off + (size_t)row * bytes_per_row;
            for (int col = 0; col < g->w; col++) {
                if (src[col >> 3] & (0x80 >> (col & 7)))
                    put_px(base, stride, sw, sh, gx + col, gy + row, color);
            }
        }
        penx += g->adv;
    }
    return penx;
}

int font_draw_wrapped(uint8_t* base, int stride, int sw, int sh,
                      int x, int y, int maxw, const char* s, uint32_t color)
{
    char line[512];
    int li = 0;
    int penx = 0;
    int cur_x = x;
    int cur_y = y;

    auto flush = [&]() {
        line[li] = 0;
        if (li > 0) font_draw(base, stride, sw, sh, cur_x, cur_y, line, color);
        cur_y += FONT_LINE_H;
        li = 0;
        penx = 0;
        cur_x = x;
    };

    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        if (cp == '\n') { s += n; flush(); continue; }

        const GlyphInfo* g = font_find(cp);
        int gw = g ? g->adv : FONT_LINE_H / 2;
        if (penx + gw > maxw) {
            flush();
            if (cp == ' ') { s += n; continue; }
        }
        if (li + n < (int)sizeof(line) - 1) {
            for (int i = 0; i < n; i++) line[li++] = s[i];
        }
        penx += gw;
        s += n;
    }
    line[li] = 0;
    if (li > 0) font_draw(base, stride, sw, sh, cur_x, cur_y, line, color);
    return cur_y + FONT_LINE_H;
}
