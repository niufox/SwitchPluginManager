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
    // 先确认后续字节存在且是 10xxxxxx 续字节，避免截断串越界读
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        return 2;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (uint32_t)(p[2] & 0x3F);
        return 3;
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
              ((uint32_t)(p[2] & 0x3F) << 6) | (uint32_t)(p[3] & 0x3F);
        return 4;
    }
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

static inline void blend_px(uint8_t* base, int stride, int sw, int sh,
                            int x, int y, uint32_t color, uint32_t a)
{
    if (x < 0 || y < 0 || x >= sw || y >= sh || a == 0) return;
    uint32_t* row = (uint32_t*)(base + (size_t)y * (size_t)stride);
    uint32_t d = row[x];
    uint32_t dr = d & 0xFF, dg = (d >> 8) & 0xFF, db = (d >> 16) & 0xFF;
    uint32_t sr = color & 0xFF, sg = (color >> 8) & 0xFF, sb = (color >> 16) & 0xFF;
    uint32_t nr = (sr * a + dr * (255 - a)) / 255;
    uint32_t ng = (sg * a + dg * (255 - a)) / 255;
    uint32_t nb = (sb * a + db * (255 - a)) / 255;
    row[x] = nr | (ng << 8) | (nb << 16) | 0xFF000000u;
}

static void draw_impl(uint8_t* base, int stride, int sw, int sh,
                      int x, int y, const char* s, uint32_t color, bool bold)
{
    int penx = x;
    int peny = y;
    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        s += n;
        if (cp == '\n') { penx = x; peny += FONT_LINE_H; continue; }
        const GlyphInfo* g = font_find(cp);
        if (!g) { penx += FONT_LINE_H / 2; continue; }
        if (g->w > 0) {
            int gx = penx + g->ox;
            int gy = peny + g->oy;
            int rowbytes = (g->w + 1) / 2;
            for (int row = 0; row < g->h; row++) {
                const uint8_t* src = g_glyph_bits + g->off + (size_t)row * rowbytes;
                for (int col = 0; col < g->w; col++) {
                    uint8_t b = src[col >> 1];
                    uint32_t a = (col & 1) ? (b & 0x0F) : (b >> 4);
                    if (!a) continue;
                    uint32_t A = a * 17;   // 0..255
                    blend_px(base, stride, sw, sh, gx + col, gy + row, color, A);
                    if (bold) {
                        blend_px(base, stride, sw, sh, gx + col + 1, gy + row, color, A / 2);
                        blend_px(base, stride, sw, sh, gx + col, gy + row + 1, color, A / 3);
                    }
                }
            }
        }
        penx += g->adv;
    }
}

int font_draw(uint8_t* base, int stride, int sw, int sh,
              int x, int y, const char* s, uint32_t color)
{
    draw_impl(base, stride, sw, sh, x, y, s, color, false);
    return x + font_width(s);
}

int font_draw_bold(uint8_t* base, int stride, int sw, int sh,
                   int x, int y, const char* s, uint32_t color)
{
    draw_impl(base, stride, sw, sh, x, y, s, color, true);
    return x + font_width(s);
}

int font_draw_wrapped(uint8_t* base, int stride, int sw, int sh,
                      int x, int y, int maxw, const char* s, uint32_t color)
{
    char line[512];
    int li = 0;
    int penx = 0;
    int cur_y = y;

    auto flush = [&]() {
        line[li] = 0;
        if (li > 0) draw_impl(base, stride, sw, sh, x, cur_y, line, color, false);
        cur_y += FONT_LINE_H;
        li = 0;
        penx = 0;
    };

    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        if (cp == '\n') { s += n; flush(); continue; }

        const GlyphInfo* g = font_find(cp);
        int gw = g ? g->adv : FONT_LINE_H / 2;

        // 英文/URL 按词换行：行尾放不下的整个 ASCII 词移到下一行，避免把 bootwait / hbl.nsp 拆开
        if (cp > 0x20 && cp < 0x7F && penx > 0 && (li == 0 || line[li - 1] == ' ')) {
            int wordW = 0;
            const char* q = s;
            while (*q) {
                uint32_t c2 = 0;
                int n2 = font_utf8_next(q, &c2);
                if (!n2 || c2 <= 0x20 || c2 >= 0x7F) break;
                const GlyphInfo* g2 = font_find(c2);
                wordW += g2 ? g2->adv : FONT_LINE_H / 2;
                q += n2;
            }
            if (penx + wordW > maxw && wordW <= maxw) flush();
        }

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
    if (li > 0) draw_impl(base, stride, sw, sh, x, cur_y, line, color, false);
    return cur_y + FONT_LINE_H;
}
// ---------------------------------------------------------------- 半号字（13px）
// 26px 字形做 2×2 平均降采样：整数比，笔画不断线、边缘不发糊。
// 用于行副标题、pill、页脚提示这类次要信息，与 26px 主字形成清晰层级。
static inline uint32_t glyph_alpha_at(const GlyphInfo* g, int col, int row)
{
    if (col < 0 || row < 0 || col >= (int)g->w || row >= (int)g->h) return 0;
    int rowbytes = (g->w + 1) / 2;
    uint8_t b = g_glyph_bits[g->off + (size_t)row * (size_t)rowbytes + (size_t)(col >> 1)];
    uint32_t a = (col & 1) ? (b & 0x0F) : (uint32_t)(b >> 4);
    return a * 17;
}

int font_width_half(const char* s)
{
    return (font_width(s) + 1) / 2;
}

int font_draw_half(uint8_t* base, int stride, int sw, int sh,
                   int x, int y, const char* s, uint32_t color)
{
    int penx = x, peny = y;
    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        s += n;
        if (cp == '\n') { penx = x; peny += FONT_LINE_H / 2; continue; }
        const GlyphInfo* g = font_find(cp);
        if (!g) { penx += FONT_LINE_H / 4; continue; }
        if (g->w > 0 && g->h > 0) {
            int gx = penx + g->ox / 2;
            int gy = peny + g->oy / 2;
            int hw = (g->w + 1) / 2, hh = (g->h + 1) / 2;
            for (int hy = 0; hy < hh; hy++) {
                for (int hx = 0; hx < hw; hx++) {
                    uint32_t sum = glyph_alpha_at(g, hx * 2, hy * 2)
                                 + glyph_alpha_at(g, hx * 2 + 1, hy * 2)
                                 + glyph_alpha_at(g, hx * 2, hy * 2 + 1)
                                 + glyph_alpha_at(g, hx * 2 + 1, hy * 2 + 1);
                    uint32_t a = sum / 4;
                    if (!a) continue;
                    blend_px(base, stride, sw, sh, gx + hx, gy + hy, color, a);
                }
            }
        }
        penx += (g->adv + 1) / 2;
    }
    return x + font_width_half(s);
}
