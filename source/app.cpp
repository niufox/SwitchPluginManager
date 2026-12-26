// Plugin Manager 3.2 — Nintendo Switch homebrew (pure libnx)
// 已装插件管理 / 模块启停 / 推荐+简介+图标+后台下载+完成提醒 / 重启到 hekate / 磁盘与崩溃诊断
// UI 配色：03 NEXUS 蓝地球三色法则（底 #0A0D1E，唯一强调 #4176E9，辅助文字 #B0BBBC，
//          语义：正常=#4176E9，提醒=#F4B57E，危险=#D31636）
#include <switch.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <map>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <unistd.h>

#include "font.h"
#include "strings.h"
#include "emptydir.h"
#include "net.h"
#include "unzip.h"
#include "compat.h"
#include "mcp.h"
#include "bg.h"
#include "core.h"
#include "preset.h"
#include "verhash.h"

#ifdef __SWITCH__
#include <switch/applets/swkbd.h>
#endif

#if __has_include(<switch/display/framebuffer.h>)
#include <switch/display/framebuffer.h>
#endif

// ------------------------------------------------------------------ 配色 Token（NEXUS 蓝地球）
#define C_RGB(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | 0xFF000000u)

static const uint32_t C_BG       = C_RGB(10, 13, 30);    // #0A0D1E 底色
static const uint32_t C_PANEL    = C_RGB(14, 20, 48);    // #0E1430 面板（#133885 低亮层）
static const uint32_t C_PANEL2   = C_RGB(19, 30, 77);    // #131E4D 选中行 / 嵌套槽
static const uint32_t C_PANEL3   = C_RGB(19, 56, 133);   // #133885 次级面板（低亮用法）
static const uint32_t C_LINE     = C_RGB(27, 44, 102);   // #1B2C66 边框 / 分隔线
static const uint32_t C_TEXT     = C_RGB(176, 187, 188); // #B0BBBC 中性辅助文字
static const uint32_t C_HEAD     = C_RGB(230, 236, 244); // #E6ECF4 标题（中性提亮）
static const uint32_t C_DIM      = C_RGB(108, 123, 145); // #6C7B91 弱化文字
static const uint32_t C_ACCENT   = C_RGB(65, 118, 233);  // #4176E9 唯一强调色
static const uint32_t C_ACCENT_D = C_RGB(40, 74, 150);   // #284A96 强调色降亮（同色相渐变端）
static const uint32_t C_WARN     = C_RGB(244, 181, 126); // #F4B57E 提醒
static const uint32_t C_DANGER   = C_RGB(211, 22, 54);   // #D31636 危险
static const uint32_t C_OK       = C_ACCENT;             // 正常态 = 强调色
static const uint32_t C_BLACK    = C_RGB(0, 0, 0);

static const int SCR_W   = 1280;
static const int SCR_H   = 720;
static const int HEAD_H  = 96;
static const int SIDE_W  = 300;
static const int FOOT_H  = 60;
static const int ROW_H   = 86;
static const int ROW_GAP = 10;

// 侧栏标签页编号（与侧栏显示顺序一致：已安装 / 推荐 / 诊断 / MCP / 关于 / 重启引导）
// 「重启引导」固定在侧栏最下面。
enum {
    TAB_INST = 0,
    TAB_REC  = 1,
    TAB_DIAG = 2,
    TAB_MCP  = 3,
    TAB_ABOUT = 4,
    TAB_BOOT = 5,
    TAB_COUNT = 6,
};

static const size_t IRAM_PAYLOAD_MAX_SIZE = 0x24000;     // Atmosphère reboot_payload 上限 147456
static u8 g_rebootPayload[IRAM_PAYLOAD_MAX_SIZE] __attribute__((aligned(0x1000)));

static uint8_t*    g_buf = nullptr;
static int         g_stride = 0;
static int         g_lang = LNG_ZH;
static Framebuffer g_fb;

static inline const char* L(int id) { return SZ[id][g_lang]; }

// ------------------------------------------------------------------ 热区 / 状态
enum {
    HOT_NONE = 0,
    HOT_TAB, HOT_LANG, HOT_EXIT,
    HOT_ROW_INST, HOT_ROW_REC, HOT_ROW_DIAG,
    HOT_BOOT_REBOOT, HOT_BOOT_PREP,
    HOT_BACK, HOT_INSTALL, HOT_TOGGLE, HOT_EXPORT, HOT_CRASH_VIEW,
    HOT_CONFIRM_NO, HOT_CONFIRM_YES,
    HOT_JOB_YES, HOT_JOB_NO, HOT_CLEAN_CACHE,
    HOT_DIAG_FIX, HOT_EXPORT_FIX, HOT_UMS_YES, HOT_UMS_NO,
    HOT_COMPAT_YES, HOT_COMPAT_NO,
    HOT_MCP_TOGGLE, HOT_MCP_RO,
    HOT_WAITPOOL, HOT_WAIT_CLOSE, HOT_WAIT_DEL, HOT_WAIT_ROW,
    HOT_REC_FILTER, HOT_REC_SEARCH, HOT_REC_CLEAR,
    HOT_PRESET_ROW, HOT_PRESET_CLOSE, HOT_FWCHK_OK,
    HOT_SU_GO, HOT_SU_LATER,
};
struct Hot { int x, y, w, h, act, arg; };
static std::vector<Hot> g_hots;
static void addHot(int x, int y, int w, int h, int act, int arg = 0)
{
    Hot z; z.x = x; z.y = y; z.w = w; z.h = h; z.act = act; z.arg = arg;
    g_hots.push_back(z);
}

static int  g_panelX = 0, g_panelY = 0, g_panelW = 0, g_panelH = 0;
static bool g_confirmReboot = false;
static bool g_confirmEmpty = false;   // 3.7.2：同一个确认框，语义切到「清理空文件夹」
static int  g_emptyHits = 0;          // 本次扫描到的空文件夹数量（确认框展示用）
static int  g_confirmSel = 0;       // 0 = 取消（默认安全），1 = 重启
static bool g_umsDialog = false;     // fix.txt 导出后的 U 盘模式引导
// 3.7.1：启动自检到新版本后的确认弹框
static bool g_selfUpdDialog = false;
static int  g_selfUpdSel = 1;                  // 0 = 稍后，1 = 立即更新（默认）
static std::string g_selfUpdPromptedVer;       // 本次运行已弹过框的版本
static std::string g_selfUpdSnoozedVer;        // 用户选了「稍后」的版本
static bool g_compatConfirm = false; // 插件不适配当前固件时的二次确认
static int  g_compatSel = 0;         // 0 = 取消（默认安全），1 = 仍要下载
static int  g_compatDi = -1;
static bool g_compatFromCache = false;
static std::string g_appUpdateVer, g_appUpdateUrl;
static std::string g_appUpdateAssetUrl;          // 自身更新包（PluginManager.nro）直链
static unsigned long long g_appUpdateAssetSize = 0;
static std::string g_appUpdateAssetSha256;       // 3.6：API digest / sidecar 声明的期望摘要
static std::string g_appUpdateSidecarName, g_appUpdateSidecarUrl;
static unsigned long long g_appUpdateSidecarSize = 0;
static std::vector<std::string> g_zeroNcas;   // 0 字节 NCA 相对路径清单
static bool g_quit = false;

// ------------------------------------------------------------------ 绘图基础
static void px(int x, int y, uint32_t c)
{
    if (x < 0 || y < 0 || x >= SCR_W || y >= SCR_H || !g_buf) return;
    *(uint32_t*)(g_buf + (size_t)y * (size_t)g_stride + (size_t)x * 4) = c;
}

static void fillRect(int x, int y, int w, int h, uint32_t c)
{
    if (!g_buf) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0) return;
    for (int r = 0; r < h; r++) {
        uint32_t* p = (uint32_t*)(g_buf + (size_t)(y + r) * (size_t)g_stride) + x;
        for (int i = 0; i < w; i++) p[i] = c;
    }
}

static void blendRect(int x, int y, int w, int h, uint32_t c, int a)
{
    if (!g_buf) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0) return;
    if (a < 0) a = 0;
    if (a > 255) a = 255;
    uint32_t cr = c & 0xFF, cg = (c >> 8) & 0xFF, cb = (c >> 16) & 0xFF;
    for (int r = 0; r < h; r++) {
        uint32_t* p = (uint32_t*)(g_buf + (size_t)(y + r) * (size_t)g_stride) + x;
        for (int i = 0; i < w; i++) {
            uint32_t d = p[i];
            uint32_t dr = d & 0xFF, dg = (d >> 8) & 0xFF, db = (d >> 16) & 0xFF;
            uint32_t nr = (cr * a + dr * (255 - a)) / 255;
            uint32_t ng = (cg * a + dg * (255 - a)) / 255;
            uint32_t nb = (cb * a + db * (255 - a)) / 255;
            p[i] = nr | (ng << 8) | (nb << 16) | 0xFF000000u;
        }
    }
}

static void vGrad(int x, int y, int w, int h, uint32_t c1, uint32_t c2)
{
    if (h <= 0) return;
    uint32_t r1 = c1 & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = (c1 >> 16) & 0xFF;
    uint32_t r2 = c2 & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = (c2 >> 16) & 0xFF;
    for (int r = 0; r < h; r++) {
        int t = (h > 1) ? (r * 255) / (h - 1) : 0;
        uint32_t cr = (r1 * (255 - t) + r2 * t) / 255;
        uint32_t cg = (g1 * (255 - t) + g2 * t) / 255;
        uint32_t cb = (b1 * (255 - t) + b2 * t) / 255;
        fillRect(x, y + r, w, 1, cr | (cg << 8) | (cb << 16) | 0xFF000000u);
    }
}

// 半透明竖向渐变（叠在背景图上做「玻璃」顶栏/底栏）
static void vGradBlend(int x, int y, int w, int h, uint32_t c1, int a1, uint32_t c2, int a2)
{
    if (h <= 0) return;
    uint32_t r1 = c1 & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = (c1 >> 16) & 0xFF;
    uint32_t r2 = c2 & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = (c2 >> 16) & 0xFF;
    for (int r = 0; r < h; r++) {
        int t = (h > 1) ? (r * 255) / (h - 1) : 0;
        uint32_t cr = (r1 * (255 - t) + r2 * t) / 255;
        uint32_t cg = (g1 * (255 - t) + g2 * t) / 255;
        uint32_t cb = (b1 * (255 - t) + b2 * t) / 255;
        int a = (a1 * (255 - t) + a2 * t) / 255;
        blendRect(x, y + r, w, 1, cr | (cg << 8) | (cb << 16) | 0xFF000000u, a);
    }
}

// 背景层：内嵌背景图 + 一层薄暗色罩，保证前景卡片与文字的对比度
static void drawBackdrop()
{
    if (!g_buf) return;
    if (bgReady()) {
        bgDraw(g_buf, g_stride, SCR_W, SCR_H);
        blendRect(0, 0, SCR_W, SCR_H, C_BG, 48);
    } else {
        fillRect(0, 0, SCR_W, SCR_H, C_BG);
    }
}

static int isqrt_i(int v)
{
    if (v <= 0) return 0;
    int x = v, y = (x + 1) / 2;
    while (y < x) { x = y; y = (x + v / x) / 2; }
    return x;
}

static void roundRect(int x, int y, int w, int h, int r, uint32_t c)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0) { fillRect(x, y, w, h, c); return; }
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    // 中间横向满宽；上下各 r 行按圆角收窄
    fillRect(x, y + r, w, h - 2 * r, c);
    for (int dy = 0; dy < r; dy++) {
        int dd = r - dy;
        int dx = r - isqrt_i(r * r - dd * dd);
        fillRect(x + dx, y + dy, w - 2 * dx, 1, c);
        fillRect(x + dx, y + h - 1 - dy, w - 2 * dx, 1, c);
    }
}

static void roundRectBlend(int x, int y, int w, int h, int r, uint32_t c, int a)
{
    if (w <= 0 || h <= 0) return;
    if (r * 2 > h) r = h / 2;
    for (int dy = 0; dy < h; dy++) {
        int inset = 0;
        if (dy < r) { int dd = r - dy; inset = r - isqrt_i(r * r - dd * dd); }
        else if (dy >= h - r) { int dd = dy - (h - r) + 1; inset = r - isqrt_i(r * r - dd * dd); }
        if (w - 2 * inset > 0) blendRect(x + inset, y + dy, w - 2 * inset, 1, c, a);
    }
}

static void roundRectOutline(int x, int y, int w, int h, int r, uint32_t c, int thick)
{
    for (int t = 0; t < thick; t++) {
        int xx = x + t, yy = y + t, ww = w - 2 * t, hh = h - 2 * t;
        if (ww <= 0 || hh <= 0) break;
        int rr = r - t; if (rr < 0) rr = 0;
        if (rr == 0) {
            fillRect(xx, yy, ww, 1, c);
            fillRect(xx, yy + hh - 1, ww, 1, c);
            fillRect(xx, yy, 1, hh, c);
            fillRect(xx + ww - 1, yy, 1, hh, c);
            continue;
        }
        for (int dy = 0; dy <= rr; dy++) {
            int dd = rr - dy;
            int dx = rr - isqrt_i(rr * rr - dd * dd);
            px(xx + dx, yy + dy, c);
            px(xx + ww - 1 - dx, yy + dy, c);
            px(xx + dx, yy + hh - 1 - dy, c);
            px(xx + ww - 1 - dx, yy + hh - 1 - dy, c);
        }
        fillRect(xx + rr, yy, ww - 2 * rr, 1, c);
        fillRect(xx + rr, yy + hh - 1, ww - 2 * rr, 1, c);
        fillRect(xx, yy + rr, 1, hh - 2 * rr, c);
        fillRect(xx + ww - 1, yy + rr, 1, hh - 2 * rr, c);
    }
}

// ------------------------------------------------------------------ 文字
static int drawT(int x, int y, const char* s, uint32_t color, bool bold)
{
    if (!s) return x;
    if (bold) return font_draw_bold(g_buf, g_stride, SCR_W, SCR_H, x, y, s, color);
    return font_draw(g_buf, g_stride, SCR_W, SCR_H, x, y, s, color);
}
static int drawT(int x, int y, const char* s, uint32_t color) { return drawT(x, y, s, color, false); }
static int drawT(int x, int y, const std::string& s, uint32_t color, bool bold = false)
{
    return drawT(x, y, s.c_str(), color, bold);
}

// 半号字（13px）包装：副标题/标签/页脚这类次要信息
static int drawTH(int x, int y, const char* s, uint32_t color)
{
    if (!s) return x;
    return font_draw_half(g_buf, g_stride, SCR_W, SCR_H, x, y, s, color);
}
static int drawTH(int x, int y, const std::string& s, uint32_t color) { return drawTH(x, y, s.c_str(), color); }
static int textWH(const char* s) { return s ? font_width_half(s) : 0; }
static int textWH(const std::string& s) { return font_width_half(s.c_str()); }

static int textW(const char* s) { return s ? font_width(s) : 0; }
static int textW(const std::string& s) { return font_width(s.c_str()); }

static std::string fitText(const std::string& s, int maxw)
{
    if (maxw <= 0) return std::string();
    if (textW(s) <= maxw) return s;
    const int ell = textW("…");
    std::string out;
    const char* p = s.c_str();
    int w = 0;
    while (*p) {
        uint32_t cp = 0;
        int n = font_utf8_next(p, &cp);
        if (!n) break;
        const GlyphInfo* g = font_find(cp);
        int adv = g ? g->adv : FONT_LINE_H / 2;
        if (w + adv + ell > maxw) break;
        out.append(p, n);
        w += adv;
        p += n;
    }
    out += "…";
    return out;
}

static int drawFit(int x, int y, int maxw, const std::string& s, uint32_t color, bool bold = false)
{
    std::string t = fitText(s, maxw);
    drawT(x, y, t, color, bold);
    return x + textW(t);
}

static std::string fitTextHalf(const std::string& s, int maxw)
{
    if (maxw <= 0) return std::string();
    if (textWH(s) <= maxw) return s;
    const int ell = textWH("…");
    std::string out;
    const char* p = s.c_str();
    int w = 0;
    while (*p) {
        uint32_t cp = 0;
        int n = font_utf8_next(p, &cp);
        if (!n) break;
        const GlyphInfo* g = font_find(cp);
        int adv = g ? ((g->adv + 1) / 2) : (FONT_LINE_H / 4);
        if (w + adv + ell > maxw) break;
        out.append(p, n);
        w += adv;
        p += n;
    }
    out += "…";
    return out;
}


static int drawWrapped(int x, int y, int maxw, const char* s, uint32_t color)
{
    if (!s) return y;
    return font_draw_wrapped(g_buf, g_stride, SCR_W, SCR_H, x, y, maxw, s, color);
}
static int drawWrapped(int x, int y, int maxw, const std::string& s, uint32_t color)
{
    return drawWrapped(x, y, maxw, s.c_str(), color);
}

// 紧凑行距换行（长文本 / 错误码表）
static int drawWrappedLH(int x, int y, int maxw, const std::string& s, uint32_t color, int lh)
{
    std::string line;
    int pen = 0;
    int curY = y;
    const char* p = s.c_str();
    while (*p) {
        uint32_t cp = 0;
        int n = font_utf8_next(p, &cp);
        if (!n) break;
        if (cp == '\n') {
            if (!line.empty()) drawT(x, curY, line, color);
            line.clear(); pen = 0; curY += lh; p += n;
            continue;
        }
        const GlyphInfo* g = font_find(cp);
        int gw = g ? g->adv : lh / 2;
        if (pen + gw > maxw && !line.empty()) {
            drawT(x, curY, line, color);
            line.clear(); pen = 0; curY += lh;
            if (cp == ' ') { p += n; continue; }
        }
        line.append(p, n);
        pen += gw;
        p += n;
    }
    if (!line.empty()) { drawT(x, curY, line, color); curY += lh; }
    return curY;
}

static int wrapLineCount(const std::string& s, int maxw)
{
    int lines = 1, pen = 0;
    const char* p = s.c_str();
    while (*p) {
        uint32_t cp = 0;
        int n = font_utf8_next(p, &cp);
        if (!n) break;
        if (cp == '\n') { lines++; pen = 0; p += n; continue; }
        const GlyphInfo* g = font_find(cp);
        int gw = g ? g->adv : FONT_LINE_H / 2;
        if (pen + gw > maxw && pen > 0) {
            lines++; pen = 0;
            if (cp == ' ') { p += n; continue; }
        }
        pen += gw;
        p += n;
    }
    return lines;
}

struct HintSpec { const char* key; const char* label; int act; int arg; };

// 从右向左排列按键提示，返回最左侧 x；同时登记触屏热区
static int drawKeyHints(const HintSpec* hs, int n, int y)
{
    int rightX = SCR_W - 24;
    for (int i = 0; i < n; i++) {
        const char* label = hs[i].label ? hs[i].label : "";
        int kw = textW(hs[i].key) + 18;
        int lw = label[0] ? textW(label) : 0;
        int total = kw + (lw ? 10 + lw : 0);
        int x = rightX - total;
        roundRect(x, y - 4, kw, 36, 10, C_PANEL2);
        roundRectOutline(x, y - 4, kw, 36, 10, C_LINE, 1);
        drawT(x + 9, y, hs[i].key, C_ACCENT, true);
        if (lw) drawT(x + kw + 10, y, label, C_DIM);
        if (hs[i].act) addHot(x - 8, y - 12, total + 16, 50, hs[i].act, hs[i].arg);
        rightX = x - 22;
    }
    return rightX;
}

// 插件图标徽章：同蓝色阶底 + 居中标签
static void drawBadge(int x, int y, int size, const char* label, uint32_t color)
{
    roundRect(x, y, size, size, size / 4, color);
    blendRect(x + 3, y + 2, size - 6, size / 3, C_RGB(255, 255, 255), 14);
    roundRectOutline(x, y, size, size, size / 4, C_LINE, 1);
    if (!label) label = "";
    int tw = textW(label);
    drawT(x + (size - tw) / 2, y + (size - FONT_ASCENT) / 2, label, C_HEAD, true);
}

// ---------------------------------------------------------------- 几何矢量图标（P0）
// 侧栏用 22px 线性图标替代 "1"~"6" 文字占位；只用矩形/圆角/线段绘制，无位图资源。
static void lineSeg(int x0, int y0, int x1, int y1, int t, uint32_t c)
{
    int dx = (x1 > x0) ? x1 - x0 : x0 - x1;
    int dy = (y1 > y0) ? y1 - y0 : y0 - y1;
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    int half = t / 2;
    for (int guard = 0; guard < 4096; guard++) {
        fillRect(x0 - half, y0 - half, t, t, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

// 以 (cx,cy) 为中心、底边宽 w、高 h 的三角形
static void triUp(int cx, int cy, int w, int h, uint32_t c)
{
    if (h <= 0) return;
    for (int r = 0; r < h; r++) {
        int ww = 1 + (w - 1) * r / (h > 1 ? h - 1 : 1);
        fillRect(cx - ww / 2, cy - h / 2 + r, ww, 1, c);
    }
}
static void triDown(int cx, int cy, int w, int h, uint32_t c)
{
    if (h <= 0) return;
    for (int r = 0; r < h; r++) {
        int ww = 1 + (w - 1) * (h - 1 - r) / (h > 1 ? h - 1 : 1);
        fillRect(cx - ww / 2, cy - h / 2 + r, ww, 1, c);
    }
}
static void diamond(int cx, int cy, int w, int h, uint32_t c)
{
    triUp(cx, cy - h / 4, w, h / 2, c);
    triDown(cx, cy + h / 4, w, h / 2, c);
}

// icon: 0 已安装 / 1 推荐 / 2 诊断 / 3 MCP / 4 关于 / 5 重启引导
static void drawTabIcon(int icon, int cx, int cy, uint32_t fg, uint32_t bg)
{
    switch (icon) {
    case 0:   // 插件盒：盒体轮廓 + 顶部盖线 + 中央提带
        roundRectOutline(cx - 11, cy - 8, 22, 17, 3, fg, 2);
        fillRect(cx - 11, cy - 2, 22, 2, fg);
        fillRect(cx - 2, cy - 10, 4, 8, fg);
        break;
    case 1:   // 推荐：菱形主星 + 右上小星芒
        diamond(cx - 2, cy + 2, 19, 20, fg);
        diamond(cx + 9, cy - 7, 8, 8, fg);
        break;
    case 2:   // 诊断：心跳折线
        lineSeg(cx - 11, cy + 1, cx - 7, cy + 1, 2, fg);
        lineSeg(cx - 7, cy + 1, cx - 3, cy - 7, 2, fg);
        lineSeg(cx - 3, cy - 7, cx + 2, cy + 9, 2, fg);
        lineSeg(cx + 2, cy + 9, cx + 5, cy - 2, 2, fg);
        lineSeg(cx + 5, cy - 2, cx + 11, cy - 2, 2, fg);
        break;
    case 3:   // MCP：三节点联网（上两个 + 下一个）
        roundRectOutline(cx - 10, cy - 9, 8, 8, 4, fg, 2);
        roundRectOutline(cx + 2, cy - 9, 8, 8, 4, fg, 2);
        roundRectOutline(cx - 4, cy + 3, 8, 8, 4, fg, 2);
        lineSeg(cx - 6, cy - 1, cx + 6, cy - 1, 1, fg);
        lineSeg(cx, cy - 1, cx, cy + 5, 1, fg);
        break;
    case 4:   // 关于：圆环 + i
        roundRectOutline(cx - 11, cy - 11, 22, 22, 11, fg, 2);
        fillRect(cx - 1, cy - 6, 3, 3, fg);
        fillRect(cx - 1, cy - 1, 3, 8, fg);
        break;
    default:  // 重启引导：环形 + 顺时针缺口 + 箭头
        roundRectOutline(cx - 11, cy - 11, 22, 22, 11, fg, 2);
        roundRect(cx + 3, cy - 12, 9, 7, 3, bg);       // 右上开口
        triDown(cx + 7, cy - 8, 8, 7, fg);             // 开口处朝下箭头（顺时针）
        break;
    }
}

static void drawIconBadge(int x, int y, int size, int icon, uint32_t fg, uint32_t bg)
{
    roundRect(x, y, size, size, size / 4, bg);
    blendRect(x + 3, y + 2, size - 6, size / 3, C_RGB(255, 255, 255), 12);
    roundRectOutline(x, y, size, size, size / 4, C_LINE, 1);
    drawTabIcon(icon, x + size / 2, y + size / 2, fg, bg);
}

// 语义状态徽章：低饱和底 + 语义色描边/文字
static void drawSemBadge(int x, int y, int size, const char* label, uint32_t color)
{
    roundRect(x, y, size, size, size / 4, C_PANEL2);
    roundRectOutline(x, y, size, size, size / 4, color, 2);
    int tw = textW(label);
    drawT(x + (size - tw) / 2, y + (size - FONT_ASCENT) / 2, label, color, true);
}

static int pillWidth(const char* text) { return textW(text) + 24; }

static void drawPill(int x, int y, const char* text, uint32_t col)
{
    int w = pillWidth(text);
    roundRect(x, y, w, 36, 18, C_PANEL2);
    roundRectOutline(x, y, w, 36, 18, col, 1);
    drawT(x + 12, y + 3, text, col);
}

// ------------------------------------------------------------------ 文件
static bool fileExists(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static long fileMTime(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return 0;
    return (long)st.st_mtime;
}

static long long fileSize(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return -1;
    return (long long)st.st_size;
}

static std::string readFileSmall(const std::string& p, size_t maxsz)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[4096];
    size_t got;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
        out.append(buf, got);
        if (out.size() > maxsz) break;
    }
    fclose(f);
    return out;
}

static bool writeFileAll(const std::string& p, const std::string& data)
{
    FILE* f = fopen(p.c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || fwrite(data.data(), 1, data.size(), f) == data.size();
    if (fflush(f) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    return ok;
}

static bool writeFileAtomic(const std::string& p, const std::string& data)
{
    std::string tmp = p + ".tmp";
    if (!writeFileAll(tmp, data)) { remove(tmp.c_str()); return false; }
    if (rename(tmp.c_str(), p.c_str()) == 0) return true;
    remove(p.c_str());
    if (rename(tmp.c_str(), p.c_str()) == 0) return true;
    remove(tmp.c_str());
    return false;
}

static std::vector<std::string> listDir(const std::string& p)
{
    std::vector<std::string> out;
    DIR* d = opendir(p.c_str());
    if (!d) return out;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        out.push_back(std::string(e->d_name));
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

static bool copyFile(const std::string& from, const std::string& to)
{
    FILE* fi = fopen(from.c_str(), "rb");
    if (!fi) return false;
    FILE* fo = fopen(to.c_str(), "wb");
    if (!fo) { fclose(fi); return false; }
    char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), fi)) > 0) {
        if (fwrite(buf, 1, n, fo) != n) { ok = false; break; }
    }
    if (ferror(fi)) ok = false;
    if (fflush(fo) != 0) ok = false;
    if (fclose(fo) != 0) ok = false;
    fclose(fi);
    return ok;
}

static bool copyFileAtomic(const std::string& from, const std::string& to)
{
    std::string tmp = to + ".pmtmp";
    if (!copyFile(from, tmp)) { remove(tmp.c_str()); return false; }
    if (fileSize(tmp) != fileSize(from)) { remove(tmp.c_str()); return false; }
    if (rename(tmp.c_str(), to.c_str()) == 0) return true;
    remove(to.c_str());
    if (rename(tmp.c_str(), to.c_str()) == 0) return true;
    remove(tmp.c_str());
    return false;
}

static const char* ROOT = "sdmc:";

static void mkdirP(const std::string& p)
{
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i] == '/' && i > 2) mkdir(p.substr(0, i).c_str(), 0777);
    }
    mkdir(p.c_str(), 0777);
}

// 下载暂存目录放进 cache（cache 里始终有 versions.txt，不会在 sd:/switch/PluginManager/ 下
// 留一个平时空着、在相册/文件浏览里碍眼的 dl 目录）
static std::string dlStageDir()
{
    return std::string(ROOT) + "/switch/PluginManager/cache/dl";
}

static void rmdirIfEmpty(const std::string& p) { rmdir(p.c_str()); }   // rmdir 只在空目录时成功

// 清掉运行时产生的空目录：相册/hbmenu 里看见空目录很难受
static void tidyEmptyDirs()
{
    std::string base = std::string(ROOT) + "/switch/PluginManager";
    rmdirIfEmpty(dlStageDir());     // 下载完就撤掉
    rmdirIfEmpty(base + "/dl");     // 旧版本遗留的独立 dl
    rmdirIfEmpty(base + "/staging");// 3.6：安装事务 staging 空目录
    rmdirIfEmpty(base + "/trash");  // 回收站清空后不留空壳
    rmdirIfEmpty(base + "/backup"); // 备份删光后不留空壳
}

// ------------------------------------------------------------------ 3.5：回收站 / 备份 容量上限
static std::string iniValue(const std::string& content, const std::string& key);
static void toast(const std::string& s);

static unsigned long long pathSize(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return 0;
    if (S_ISDIR(st.st_mode)) {
        unsigned long long t = 0;
        std::vector<std::string> fl = listDir(p);
        for (size_t i = 0; i < fl.size(); i++) t += pathSize(p + "/" + fl[i]);
        return t;
    }
    return (unsigned long long)st.st_size;
}

static void removeAll(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        std::vector<std::string> fl = listDir(p);
        for (size_t i = 0; i < fl.size(); i++) removeAll(p + "/" + fl[i]);
        rmdir(p.c_str());
    } else {
        remove(p.c_str());
    }
}

// 进程内缓存一次（config.ini 手改后本就需要重启生效，避免关于页每帧读盘）
static unsigned long long backupCapBytes()
{
    static bool loaded = false;
    static unsigned long long bytes = 1024ULL * 1024ULL * 1024ULL;
    if (loaded) return bytes;
    loaded = true;
    std::string cfg = readFileSmall(std::string("sdmc:") + "/switch/PluginManager/config.ini", 65536);
    std::string v = iniValue(cfg, "backup_cap_mb");
    long mb = v.empty() ? 1024 : atol(v.c_str());
    if (mb <= 0) mb = 1024;
    if (mb > 65536) mb = 65536;
    bytes = (unsigned long long)mb * 1024ULL * 1024ULL;
    return bytes;
}

// 超过 backup_cap_mb（默认 1024 MB）时，按修改时间从旧到新删除 trash/ 与 backup/ 下的条目
static void pruneStorage()
{
    std::string base = std::string("sdmc:") + "/switch/PluginManager";
    std::string dirs[2] = { base + "/trash", base + "/backup" };
    unsigned long long cap = backupCapBytes();
    unsigned long long total = 0;
    for (int d = 0; d < 2; d++) total += pathSize(dirs[d]);
    if (total <= cap) return;

    struct Child { std::string path; long mtime; unsigned long long bytes; };
    std::vector<Child> kids;
    for (int d = 0; d < 2; d++) {
        std::vector<std::string> fl = listDir(dirs[d]);
        for (size_t i = 0; i < fl.size(); i++) {
            Child c;
            c.path = dirs[d] + "/" + fl[i];
            c.mtime = fileMTime(c.path);
            c.bytes = pathSize(c.path);
            kids.push_back(c);
        }
    }
    std::sort(kids.begin(), kids.end(), [](const Child& a, const Child& b) {
        if (a.mtime != b.mtime) return a.mtime < b.mtime;
        return a.path < b.path;
    });
    bool removedAny = false;
    for (size_t i = 0; i < kids.size() && total > cap; i++) {
        removeAll(kids[i].path);
        total = total > kids[i].bytes ? total - kids[i].bytes : 0;
        removedAny = true;
    }
    if (removedAny) toast(L(S_CAP_CLEANED));
}

static std::string fmtDate(long t)
{
    if (t <= 0) return std::string("-");
    struct tm tmv;
    time_t tt = (time_t)t;
    localtime_r(&tt, &tmv);
    char b[32];
    snprintf(b, sizeof(b), "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    return std::string(b);
}

static std::string jsonVersion(const std::string& js)
{
    size_t p = js.find("\"version\"");
    if (p == std::string::npos) return std::string();
    p = js.find(':', p);
    if (p == std::string::npos) return std::string();
    p = js.find('"', p);
    if (p == std::string::npos) return std::string();
    size_t q = js.find('"', p + 1);
    if (q == std::string::npos) return std::string();
    return js.substr(p + 1, q - p - 1);
}

static std::string toLower(std::string s)
{
    for (size_t i = 0; i < s.size(); i++) if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] - 'A' + 'a');
    return s;
}

static bool endsWith(const std::string& s, const std::string& suf)
{
    if (s.size() < suf.size()) return false;
    return toLower(s.substr(s.size() - suf.size())) == suf;
}

// ------------------------------------------------------------------ 3.6 P0-1：资产完整性（SHA-256）
static bool findSha256Sidecar(const ReleaseInfo& ri, const std::string& assetName, AssetInfo* out)
{
    if (!out) return false;
    *out = AssetInfo();
    std::string mainLow = toLower(assetName);
    std::string want1 = mainLow + ".sha256";
    std::string want2 = mainLow + ".sha256.txt";
    for (size_t i = 0; i < ri.assets.size(); i++) {
        std::string n = toLower(ri.assets[i].name);
        if (n == want1 || n == want2) { *out = ri.assets[i]; return true; }
    }
    return false;
}

static bool downloadSidecarHash(const std::string& url, unsigned long long size, const std::string& name,
                                const std::string& dir, const NetCallbacks* cb,
                                std::string* hexOut, std::string* err)
{
    if (hexOut) hexOut->clear();
    if (!coreSafeAssetName(name)) {
        if (err) *err = "unsafe sha256 asset name";
        return false;
    }
    std::string p = dir + "/.sha256-" + name;
    remove(p.c_str());
    std::string serr;
    if (!netDownload(url, p, size, cb, nullptr, &serr)) {
        remove(p.c_str());
        if (err) *err = "sha256 asset download failed: " + serr;
        return false;
    }
    std::string text = readFileSmall(p, 4096);
    remove(p.c_str());
    if (!coreExtractSha256Hex(text, hexOut)) {
        if (err) *err = "invalid sha256 asset content";
        return false;
    }
    return true;
}

// API digest 优先；否则查找并下载 <asset>.sha256 sidecar。返回 false 表示失败（失败关闭）
static bool fetchExpectedSha(const ReleaseInfo& ri, const AssetInfo& main, const std::string& dir,
                             const NetCallbacks* cb, std::string* expectedOut, std::string* err)
{
    if (expectedOut) expectedOut->clear();
    std::string d = coreNormalizeSha256(main.sha256);
    if (!d.empty()) {
        if (expectedOut) *expectedOut = d;
        return true;
    }
    AssetInfo side;
    if (!findSha256Sidecar(ri, main.name, &side)) return true;   // 上游未提供 .sha256 资产
    return downloadSidecarHash(side.url, side.size, side.name, dir, cb, expectedOut, err);
}

static std::string shortSha(const std::string& sha)
{
    if (sha.size() <= 16) return sha;
    return sha.substr(0, 16) + "…";
}

static std::string fmtKB(unsigned long long b)
{
    return coreFmtSize(b);   // 3.5：与宿主单测共用一份实现
}

// ------------------------------------------------------------------ 数据模型
enum { VER_UNKNOWN = 0, VER_OK = 1, VER_UPDATE = 2 };

struct Item {
    std::string key, name, path, sub, verLocal;
    int  kind = KIND_SYS;
    bool enabled = true;
    long mtime = 0;
    int  db = -1;
    int  verdict = VER_UNKNOWN;
    std::string vLatest, rDate, rUrl;
    std::string sha;            // 3.6.1：本地文件 SHA-256（按需计算，落 hashes.tsv）
    bool hashHit = false;       // 版本是由哈希指纹确定的，不是靠插件自报版本号
};

// 诊断可一键修复的动作（程序能自动修的才给按钮）
enum {
    FIX_NONE = 0, FIX_HBL, FIX_FUSEE, FIX_PATCH, FIX_CLEAN, FIX_BOOT, FIX_CRASH,
    FIX_EMPTYDIR   // 3.7.2：清理 SD 卡根目录 + switch 下的空文件夹
};

struct Diag {
    int level = 0;        // 0 正常 1 注意 2 异常
    int title = 0;        // S_ id
    int advice = -1;      // S_ id，-1 无
    int fix = FIX_NONE;   // FIX_*：非 0 时详情提供「X 一键修复」
    std::string detail;
    std::string extra;    // 受影响文件清单等补充文字
    bool isErrtable = false;
};

static std::vector<Item>        g_inst;
static std::vector<int>         g_rec;
static std::vector<std::string> g_crash;
static std::vector<Diag>        g_diag;
static bool                     g_diagDone = false;

static int  g_tab = TAB_INST;
static int  g_sel[TAB_COUNT] = { 0, 0, 0, 0, 0, 0 };
static int  g_scroll[TAB_COUNT] = { 0, 0, 0, 0, 0, 0 };

// 3.5：推荐页筛选 / 搜索；一键套餐弹框；固件变化体检弹框
static int         g_recFilter = REC_FILTER_ALL;
static std::string g_recQuery;
static bool        g_presetDialog = false;
static int         g_presetSel = 0;
static bool        g_fwDialog = false;
static std::string g_fwOld;
static std::vector<std::string> g_fwChkLines;

// 详情层：0 无 1 已装项 2 推荐项 3 崩溃报告 4 诊断项
static int  g_detailKind = 0;
static int  g_detailIdx = 0;

static std::string g_toast;
static int         g_toastT = 0;
static std::string g_fw = "?";
static std::string g_busySub;

// ------------------------------------------------------------------ 后台下载任务（3.2）
// 数据竞争约定：worker 在改变 phase 前写好相关 std::string 字段，main 先 acquire 读取 phase
// 再读对应字段；进度/取消/决定全部用 std::atomic。这样无需锁，也不依赖 pthread。
enum {
    BG_IDLE = 0,     // 无任务 / 已结束
    BG_FETCH,        // 获取 release 信息
    BG_DOWNLOAD,     // 下载中
    BG_WAIT,         // 下载完成，等待用户选 安装/稍后
    BG_INSTALL,      // 解压/拷贝安装中
    BG_FIX,          // 一键修复执行中
    BG_DONE_OK,      // 安装/修复成功（主线程回收后 toast + 重扫）
    BG_DONE_FAIL     // 失败（主线程回收后 toast + 错误条）
};

enum { JOB_INSTALL = 0, JOB_FIX = 1, JOB_SELFUPD = 2 };

struct BgJob {
    int jobKind = JOB_INSTALL;
    int fixAct = FIX_NONE;
    std::atomic<int> phase;
    std::atomic<bool> cancel;
    std::atomic<int> decide;      // 0 未决定, 1 安装, 2 稍后
    std::atomic<size_t> now;
    std::atomic<size_t> total;
    std::atomic<int> routeIdx;    // 当前线路双缓冲索引 (-1 未知)
    char routeBuf[2][96];

    int dbIndex = -1;
    bool fromCache = false;
    int errCode = 0;              // 0 原始错误, 1 联网失败, 2 无可用资产
    std::string name, ver, assetName, assetUrl, dlPath, source, err, installMsg;
    unsigned long long dlSize = 0;
    unsigned long long assetSize = 0;
    // 3.6 P0-1：资产完整性校验
    std::string sha256;          // 实际下载后的 SHA-256
    std::string expectedSha256;  // 上游 digest / .sha256 资产声明的期望值；空=上游未提供
    std::string sidecarName, sidecarUrl;
    unsigned long long sidecarSize = 0;

    BgJob() : phase(BG_IDLE), cancel(false), decide(0), now(0), total(0), routeIdx(-1)
    {
        routeBuf[0][0] = 0;
        routeBuf[1][0] = 0;
    }
};
static BgJob g_job;
static Thread g_jobThread;
static std::atomic<bool> g_jobThreadRunning(false);
static bool g_jobDialog = false;
static int  g_jobErrT = 0;
static std::string g_jobErrName, g_jobErrText;
static int  g_frameTick = 0;

// 后台下载等待池：当前任务进行中时再点的安装/下载会排到这里（FIFO），当前任务结束后自动开始
struct WaitItem {
    int dbIndex = -1;
    bool fromCache = false;
    std::string name, ver;
};
static std::vector<WaitItem> g_waitPool;
static bool g_waitDialog = false;   // 等待池面板是否打开
static int  g_waitSel = 0;          // 等待池面板里选中的行

static int jobBarState()
{
    if (g_jobErrT > 0) return 2;   // 错误条（短暂停留）
    if (!g_jobThreadRunning) return 0;
    int ph = g_job.phase.load(std::memory_order_acquire);
    if (ph == BG_FETCH || ph == BG_DOWNLOAD || ph == BG_INSTALL || ph == BG_FIX) return 1;
    return 0;
}

static bool jobIsActive()
{
    if (!g_jobThreadRunning) return false;
    int ph = g_job.phase.load(std::memory_order_acquire);
    return ph == BG_FETCH || ph == BG_DOWNLOAD || ph == BG_WAIT || ph == BG_INSTALL || ph == BG_FIX;
}

// 3.6 P0-3：MCP reboot 请求前检查后台任务（在 MCP 线程调用，g_jobThreadRunning 为 atomic）
static bool rebootGateCb(std::string* reason)
{
    CoreRebootCheck c = coreRebootPrecondition(jobIsActive(), g_jobThreadRunning.load());
    if (!c.ok) {
        if (reason) *reason = c.reason;
        return false;
    }
    return true;
}

static std::string sourceLabel(const std::string& src)
{
    if (src.empty() || src == "direct") return L(S_BG_DIRECT);
    return src;
}

static std::string jobErrorText()
{
    if (g_job.errCode == 1) return std::string(L(S_NETFAIL)) + " (" + g_job.err + ")";
    if (g_job.errCode == 2) return L(S_NOASSET);
    return g_job.err;
}

static void toast(const std::string& s)
{
    g_toast = s;
    // 长错误多停一会儿（约 3~6 秒）
    int extra = (int)(s.size() > 90 ? 90 : s.size()) * 2;
    g_toastT = 170 + extra;
}
static void toast(const char* s) { toast(std::string(s ? s : "")); }

static int cmpVer(const std::string& a, const std::string& b)
{
    return coreVerCmp(a, b);   // 3.5：纯逻辑移到 core.cpp，由 tools/core_test.cpp 单测覆盖
}

// ------------------------------------------------------------------ 固件适配查询
static CompatStatus compatStatusForKey(const std::string& key, const CompatEntry** outEntry = nullptr)
{
    const CompatEntry* e = compatFind(key);
    if (outEntry) *outEntry = e;
    return compatEval(e, g_fw);
}

static const char* compatText(int st)
{
    if (st == COMPAT_OK) return L(S_COMPAT_OK);
    if (st == COMPAT_NOTE) return L(S_COMPAT_NOTE);
    if (st == COMPAT_BAD) return L(S_COMPAT_BAD);
    return L(S_COMPAT_UNKNOWN);
}

static uint32_t compatColor(int st)
{
    if (st == COMPAT_OK) return C_ACCENT;
    if (st == COMPAT_NOTE) return C_WARN;
    if (st == COMPAT_BAD) return C_DANGER;
    return C_DIM;
}

static int dbFind(const std::string& key)
{
    for (int i = 0; i < kDbCount; i++)
        if (key == kDb[i].key) return i;
    return -1;
}

// 3.6.1 版本指纹：定义在 LiveVer 之后（要用 g_liveVer / g_ledger）
static bool verByHash(Item& it);
static void loadVerHashCache();
static void enqueueShaMissing();
static void pollShaQueue();

static void computeVerdict(Item& it)
{
    if (it.db < 0) { it.verdict = VER_UNKNOWN; return; }
    const DbEntry& e = kDb[it.db];
    if (it.vLatest.empty()) it.vLatest = e.latest ? e.latest : "";
    if (it.rDate.empty())   it.rDate = e.date ? e.date : "";
    if (it.rUrl.empty())    it.rUrl = e.url ? e.url : "";
    // 有本地文件哈希时先走指纹判定：不依赖插件是否自报版本号
    if (verByHash(it)) return;
    if (it.verLocal.empty() || it.vLatest.empty()) { it.verdict = VER_UNKNOWN; return; }
    it.verdict = (cmpVer(it.verLocal, it.vLatest) >= 0) ? VER_OK : VER_UPDATE;
}

static void clampSelections()
{
    int totals[TAB_COUNT] = { 0 };
    totals[TAB_INST] = (int)g_inst.size();
    totals[TAB_REC] = (int)g_rec.size();
    totals[TAB_DIAG] = (int)g_diag.size();
    for (int t = 0; t < TAB_COUNT; t++) {
        if (totals[t] <= 0) { g_sel[t] = 0; g_scroll[t] = 0; continue; }
        if (g_sel[t] >= totals[t]) g_sel[t] = totals[t] - 1;
        if (g_sel[t] < 0) g_sel[t] = 0;
        if (g_scroll[t] < 0) g_scroll[t] = 0;
    }
    if (g_detailKind == 1 && (g_detailIdx < 0 || g_detailIdx >= (int)g_inst.size())) g_detailKind = 0;
    if (g_detailKind == 2 && (g_detailIdx < 0 || g_detailIdx >= (int)g_rec.size())) g_detailKind = 0;
    if (g_detailKind == 3 && (g_detailIdx < 0 || g_detailIdx >= (int)g_crash.size())) g_detailKind = 0;
    if (g_detailKind == 4 && (g_detailIdx < 0 || g_detailIdx >= (int)g_diag.size())) g_detailKind = 0;
    if (g_detailKind == 0) g_detailIdx = 0;
}

static Item* installedByDb(int di);
static void rebuildRecView();

static void scanCard()
{
    g_inst.clear();

    std::string cdir = std::string(ROOT) + "/atmosphere/contents";
    {
        std::vector<std::string> names = listDir(cdir);
        for (size_t i = 0; i < names.size(); i++) {
            const std::string& name = names[i];
            std::string dir = cdir + "/" + name;
            std::string nsp = dir + "/exefs.nsp";
            if (!fileExists(nsp)) continue;
            Item it;
            it.key = name;
            it.sub = name;
            it.path = nsp;
            it.kind = KIND_SYS;
            it.mtime = fileMTime(nsp);
            it.enabled = fileExists(dir + "/flags/boot2.flag");
            it.verLocal = jsonVersion(readFileSmall(dir + "/toolbox.json", 16384));
            it.db = dbFind(name);
            it.name = (it.db >= 0) ? kDb[it.db].name : name;
            computeVerdict(it);
            g_inst.push_back(it);
        }
    }

    {
        std::string odir = std::string(ROOT) + "/switch/.overlays";
        std::vector<std::string> fl = listDir(odir);
        for (size_t i = 0; i < fl.size(); i++) {
            const std::string& f = fl[i];
            if (!endsWith(f, ".ovl") && !endsWith(f, ".ovls")) continue;
            Item it;
            it.key = f;
            it.sub = f;
            it.path = odir + "/" + f;
            it.kind = KIND_OVL;
            it.mtime = fileMTime(it.path);
            it.enabled = true;
            it.db = dbFind(f);
            it.name = (it.db >= 0) ? kDb[it.db].name : f.substr(0, f.size() - 4);
            computeVerdict(it);
            g_inst.push_back(it);
        }
    }

    {
        std::string sdir = std::string(ROOT) + "/switch";
        std::vector<std::string> fl = listDir(sdir);
        for (size_t i = 0; i < fl.size(); i++) {
            const std::string& f = fl[i];
            if (!endsWith(f, ".nro")) continue;
            Item it;
            it.key = f;
            it.sub = std::string("switch/") + f;
            it.path = sdir + "/" + f;
            it.kind = KIND_TOOL;
            it.mtime = fileMTime(it.path);
            it.enabled = true;
            it.db = dbFind(f);
            it.name = (it.db >= 0) ? kDb[it.db].name : f.substr(0, f.size() - 4);
            computeVerdict(it);
            g_inst.push_back(it);
        }
        // 子目录里的 nro（如 /switch/sphaira/sphaira.nro）：只扫一层，同名只保留第一个
        for (size_t i = 0; i < fl.size(); i++) {
            const std::string& d = fl[i];
            std::string sub = sdir + "/" + d;
            std::vector<std::string> inner = listDir(sub);
            for (size_t k = 0; k < inner.size(); k++) {
                const std::string& f = inner[k];
                if (!endsWith(f, ".nro")) continue;
                bool dup = false;
                for (size_t q = 0; q < g_inst.size(); q++)
                    if (g_inst[q].kind == KIND_TOOL && g_inst[q].key == f) { dup = true; break; }
                if (dup) continue;
                Item it;
                it.key = f;
                it.sub = std::string("switch/") + d + "/" + f;
                it.path = sub + "/" + f;
                it.kind = KIND_TOOL;
                it.mtime = fileMTime(it.path);
                it.enabled = true;
                it.db = dbFind(f);
                it.name = (it.db >= 0) ? kDb[it.db].name : f.substr(0, f.size() - 4);
                computeVerdict(it);
                g_inst.push_back(it);
            }
        }
    }

    rebuildRecView();

    g_crash.clear();
    const char* dirs[3] = { "/atmosphere/fatal_errors", "/atmosphere/fatal_reports", "/atmosphere/crash_reports" };
    for (int i = 0; i < 3; i++) {
        std::string d = std::string(ROOT) + dirs[i];
        std::vector<std::string> fl = listDir(d);
        for (size_t k = 0; k < fl.size(); k++) {
            const std::string& f = fl[k];
            if (endsWith(f, ".bin")) g_crash.push_back(d + "/" + f);
        }
    }
    clampSelections();
}

static Item* installedByDb(int di)
{
    for (size_t i = 0; i < g_inst.size(); i++)
        if (g_inst[i].db == di) return &g_inst[i];
    return nullptr;
}

// 3.5：按当前筛选模式 + 关键词 + 语言重建推荐列表（排序：必装 → 适配度 → 原始顺序）
static void rebuildRecView()
{
    g_rec.clear();
    for (int i = 0; i < kDbCount; i++) {
        Item* it = installedByDb(i);
        bool inst = (it != nullptr);
        bool upd = inst && (it->verdict == VER_UPDATE);
        CompatStatus st = compatStatusForKey(kDb[i].key);
        bool cok = (st == COMPAT_OK || st == COMPAT_NOTE);
        if (!coreMatchFilter(inst, upd, cok, g_recFilter)) continue;
        std::string desc = (kDb[i].desc && kDb[i].desc[g_lang]) ? kDb[i].desc[g_lang] : "";
        if (!coreMatchItem(kDb[i].name ? kDb[i].name : "", desc,
                           kDb[i].key ? kDb[i].key : "", kDb[i].repo ? kDb[i].repo : "", g_recQuery)) continue;
        g_rec.push_back(i);
    }
    auto compatRank = [](int di) -> int {
        CompatStatus st = compatStatusForKey(kDb[di].key);
        if (st == COMPAT_BAD) return 2;       // 不适配沉底
        if (st == COMPAT_UNKNOWN) return 1;   // 未验证其次
        return 0;                             // 适配 / 注意
    };
    std::sort(g_rec.begin(), g_rec.end(), [&](int a, int b) {
        if (kDb[a].essential != kDb[b].essential) return kDb[a].essential > kDb[b].essential;
        int ra = compatRank(a), rb = compatRank(b);
        if (ra != rb) return ra < rb;
        return a < b;
    });
    if (g_sel[TAB_REC] >= (int)g_rec.size()) g_sel[TAB_REC] = g_rec.empty() ? 0 : (int)g_rec.size() - 1;
    if (g_sel[TAB_REC] < 0) g_sel[TAB_REC] = 0;
    if (g_scroll[TAB_REC] > g_sel[TAB_REC]) g_scroll[TAB_REC] = g_sel[TAB_REC];
}

// 3.5：固件升级后体检——记住上次运行时的固件号，变了就弹框列出需要关注的已安装插件
static void fwCheckupOnStartup()
{
    if (g_fw.empty() || g_fw == "?") return;
    std::string p = std::string(ROOT) + "/switch/PluginManager/last_fw.txt";
    std::string old = readFileSmall(p, 64);
    while (!old.empty() && (old.back() == '\n' || old.back() == '\r' || old.back() == ' ')) old.pop_back();
    if (!old.empty() && old != g_fw) {
        g_fwOld = old;
        g_fwChkLines.clear();
        for (size_t i = 0; i < g_inst.size(); i++) {
            const Item& it = g_inst[i];
            if (it.db < 0) continue;
            CompatStatus st = compatStatusForKey(kDb[it.db].key);
            if (st == COMPAT_BAD || st == COMPAT_NOTE || st == COMPAT_UNKNOWN)
                g_fwChkLines.push_back(it.name + "  ·  " + compatText(st));
        }
        g_fwDialog = true;
    }
    if (old != g_fw) {
        mkdirP(std::string(ROOT) + "/switch/PluginManager");
        writeFileAll(p, g_fw + "\n");
    }
}

// ------------------------------------------------------------------ 忙碌 / 进度
static void renderBusy(const char* title, const std::string& sub, double frac)
{
    drawBackdrop();
    int pw = 760, ph = 264;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    roundRectBlend(x - 8, y + 14, pw + 16, ph, 26, C_BLACK, 120);
    roundRectBlend(x, y, pw, ph, 22, C_PANEL, 228);
    roundRectOutline(x, y, pw, ph, 22, C_LINE, 1);
    vGrad(x + 24, y + 1, pw - 48, 4, C_ACCENT, C_ACCENT_D);

    drawT(x + 34, y + 28, title, C_HEAD, true);
    drawWrapped(x + 34, y + 76, pw - 68, sub, C_TEXT);

    int bx = x + 34, by = y + 176, bw = pw - 68;
    roundRect(bx, by, bw, 14, 7, C_PANEL2);
    roundRectOutline(bx, by, bw, 14, 7, C_LINE, 1);
    if (frac < 0) {
        static int spin = 0;
        spin = (spin + 41) % (bw - 140);
        roundRect(bx + 4 + spin, by + 2, 132, 10, 5, C_ACCENT);
    } else {
        if (frac > 1) frac = 1;
        if (frac < 0) frac = 0;
        int w = (int)((bw - 4) * frac);
        if (w > 8) roundRect(bx + 2, by + 2, w, 10, 5, C_ACCENT);
        char pc[32];
        snprintf(pc, sizeof(pc), "%d%%", (int)(frac * 100.0 + 0.5));
        drawT(x + pw - 34 - textW(pc), y + 204, pc, C_ACCENT, true);
    }
}

static void showBusy(const char* title, const std::string& sub, double frac)
{
    u32 stride = 0;
    void* base = framebufferBegin(&g_fb, &stride);
    g_buf = (uint8_t*)base;
    g_stride = (int)stride;
    renderBusy(title, sub, frac);
    framebufferEnd(&g_fb);
}

// ------------------------------------------------------------------ 在线版本信息（实时检测 + 磁盘缓存）
struct LiveVer {
    std::string tag, date, url, assetName, assetUrl;
    unsigned long long assetSize = 0;
    std::string assetSha256;
    std::string sidecarName, sidecarUrl;
    unsigned long long sidecarSize = 0;
    long long when = 0;
    std::string etag;       // 3.5：ETag 条件请求缓存（304 不消耗 API 配额）
};
static std::map<std::string, LiveVer> g_liveVer;   // repo -> 线上最新 release
static LiveVer g_appLive;                          // 插件管家自身最新 release
static bool    g_appLiveOk = false;
static long long g_lastUpdAt = 0;                  // 上次成功刷新的时间戳（秒）
static long long g_updAttemptAt = 0;               // 上次发起刷新的时间戳（秒，失败退避用）
static bool pickAsset(const DbEntry& e, const ReleaseInfo& ri, AssetInfo* out);

static long long epochNow() { return (long long)time(nullptr); }

static std::string verCachePath()
{
    return std::string(ROOT) + "/switch/PluginManager/cache/versions.txt";
}

static void applyLiveToDb()
{
    for (int i = 0; i < kDbCount; i++) {
        if (!kDb[i].repo || !kDb[i].repo[0]) continue;
        std::map<std::string, LiveVer>::iterator it = g_liveVer.find(kDb[i].repo);
        if (it == g_liveVer.end()) continue;
        const LiveVer& lv = it->second;
        if (!lv.tag.empty())  kDb[i].latest = lv.tag.c_str();
        if (!lv.date.empty()) kDb[i].date  = lv.date.c_str();
        if (!lv.url.empty())  kDb[i].url   = lv.url.c_str();
    }
}

// ------------------------------------------------------------------ 3.6.1 版本指纹（本地哈希 ⇄ 线上资产哈希）
// 思路：Switch 插件大多不自报版本号（.ovl、普通 .nro 没有任何版本字段），所以「可升级/已最新」
// 常年是未知。GitHub release 的 asset 自带 sha256 digest，本地文件算一遍就能确定它到底属于哪一版，
// 完全不依赖插件自觉；台账 digests.tsv 逐次检查累积，历史版本也能反查。
static std::vector<VhHashEntry>   g_hashCache;
static std::vector<VhLedgerEntry> g_ledger;
static std::vector<int>           g_shaQueue;      // 待算哈希的 g_inst 下标（主线程分帧，每帧一个）

static std::string hashCachePath() { return std::string(ROOT) + "/switch/PluginManager/cache/hashes.tsv"; }
static std::string ledgerPath()    { return std::string(ROOT) + "/switch/PluginManager/cache/digests.tsv"; }

// 返回 true 表示已用指纹定性（调用方不必再比版本号）
static bool verByHash(Item& it)
{
    if (it.db < 0 || it.sha.empty()) return false;
    const DbEntry& e = kDb[it.db];
    const LiveVer* lv = nullptr;
    if (e.repo && e.repo[0]) {
        std::map<std::string, LiveVer>::const_iterator f = g_liveVer.find(e.repo);
        if (f != g_liveVer.end()) lv = &f->second;
    }
    // 本地文件就是线上最新资产：连版本号都不用解析，直接确认最新
    if (lv && !lv->assetSha256.empty() && vhShaEqual(it.sha, lv->assetSha256)) {
        if (!lv->tag.empty()) { it.verLocal = lv->tag; it.vLatest = lv->tag; }
        it.verdict = VER_OK;
        it.hashHit = true;
        return true;
    }
    // 台账里命中某个历史版本
    std::string tag;
    if (vhLookupTag(g_ledger, e.repo ? std::string(e.repo) : std::string(), 0, it.sha, &tag)) {
        it.verLocal = tag;
        it.hashHit = true;
        if (!it.vLatest.empty()) {
            it.verdict = (cmpVer(it.verLocal, it.vLatest) >= 0) ? VER_OK : VER_UPDATE;
            return true;
        }
    }
    return false;
}

static void loadVerHashCache()
{
    g_hashCache.clear();
    g_ledger.clear();
    vhParseHashCache(readFileSmall(hashCachePath(), 1u << 20), &g_hashCache);
    vhParseLedger(readFileSmall(ledgerPath(), 1u << 20), &g_ledger);
    // 台账是追加式，只保留最近 1200 条，避免无限增长
    if (g_ledger.size() > 1200) g_ledger.erase(g_ledger.begin(), g_ledger.begin() + (long)(g_ledger.size() - 1200));
}

static bool shaQueued(int idx)
{
    for (size_t i = 0; i < g_shaQueue.size(); i++) if (g_shaQueue[i] == idx) return true;
    return false;
}

static void enqueueShaFor(int idx)
{
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    if (!g_inst[idx].sha.empty() || g_inst[idx].path.empty()) return;
    if (shaQueued(idx)) return;
    g_shaQueue.push_back(idx);
}

// 只对「在插件库里、文件存在、且哈希未知」的项排期。命中缓存则当场定性，不做 IO。
static void enqueueShaMissing()
{
    for (int i = 0; i < (int)g_inst.size(); i++) {
        Item& it = g_inst[i];
        if (!it.sha.empty() || it.db < 0 || it.path.empty()) continue;
        // 线上没有 digest、台账里也没有这个仓库的指纹时，算了也没处比，直接跳过省 IO
        const DbEntry& e = kDb[it.db];
        bool haveFingerprint = false;
        if (e.repo && e.repo[0]) {
            std::map<std::string, LiveVer>::const_iterator f = g_liveVer.find(e.repo);
            if (f != g_liveVer.end() && !f->second.assetSha256.empty()) haveFingerprint = true;
            if (!haveFingerprint) {
                for (size_t k = 0; k < g_ledger.size(); k++) {
                    if (g_ledger[k].repo == e.repo) { haveFingerprint = true; break; }
                }
            }
        }
        if (!haveFingerprint) continue;
        long long sz = fileSize(it.path);
        if (sz <= 0) continue;
        long mt = fileMTime(it.path);
        std::string cached;
        if (vhHashCacheLookup(g_hashCache, it.path, sz, mt, &cached)) {
            it.sha = cached;
            computeVerdict(it);
            continue;
        }
        enqueueShaFor(i);
    }
}

// 主线程分帧：每帧最多算一个文件，插件再大也不会卡住画面
static void pollShaQueue()
{
    if (g_shaQueue.empty()) return;
    int idx = g_shaQueue.front();
    g_shaQueue.erase(g_shaQueue.begin());
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    Item& it = g_inst[idx];
    long long sz = fileSize(it.path);
    if (sz <= 0) return;
    long mt = fileMTime(it.path);
    std::string hex;
    if (!coreSha256File(it.path, &hex)) return;
    std::string norm = vhNormSha(hex);
    if (norm.empty()) return;
    it.sha = norm;
    std::string line = vhFormatHashLine(it.path, sz, mt, norm);
    if (!line.empty()) {
        mkdirP(std::string(ROOT) + "/switch/PluginManager/cache");
        FILE* f = fopen(hashCachePath().c_str(), "ab");
        if (f) {
            if (fwrite(line.data(), 1, line.size(), f) != line.size()) { /* 缓存写失败无碍，下次重算 */ }
            fclose(f);
            VhHashEntry e;
            e.path = it.path; e.size = sz; e.mtime = mt; e.sha = norm;
            g_hashCache.push_back(e);
        }
    }
    computeVerdict(it);
    if (g_shaQueue.empty()) rebuildRecView();   // 一批算完再刷一次推荐视图
}

// 每次拿到线上最新版后，把它的指纹记进台账，供以后反查旧版本
static void appendLedgerFromLive()
{
    std::string buf;
    for (std::map<std::string, LiveVer>::const_iterator kv = g_liveVer.begin(); kv != g_liveVer.end(); ++kv) {
        const LiveVer& lv = kv->second;
        if (lv.tag.empty() || lv.assetSha256.empty()) continue;
        long long sz = (long long)lv.assetSize;
        if (!vhLedgerNeedsAppend(g_ledger, kv->first, lv.tag, sz, lv.assetSha256)) continue;
        buf += vhFormatLedgerLine(kv->first, lv.tag, sz, lv.assetSha256);
        VhLedgerEntry e;
        e.repo = kv->first; e.tag = lv.tag; e.size = sz; e.sha = vhNormSha(lv.assetSha256);
        g_ledger.push_back(e);
    }
    if (buf.empty()) return;
    mkdirP(std::string(ROOT) + "/switch/PluginManager/cache");
    FILE* f = fopen(ledgerPath().c_str(), "ab");
    if (f) { (void)!fwrite(buf.data(), 1, buf.size(), f); fclose(f); }
}

static void recomputeVerdicts()
{
    for (size_t i = 0; i < g_inst.size(); i++) {
        int di = g_inst[i].db;
        if (di >= 0 && kDb[di].latest) g_inst[i].vLatest = kDb[di].latest;
        computeVerdict(g_inst[i]);
    }
    rebuildRecView();   // 3.5：「可更新」筛选依赖最新 verdict
}

static void applyAppUpdate()
{
    g_appUpdateVer.clear();
    g_appUpdateUrl.clear();
    g_appUpdateAssetUrl.clear();
    g_appUpdateAssetSize = 0;
    g_appUpdateAssetSha256.clear();
    g_appUpdateSidecarName.clear();
    g_appUpdateSidecarUrl.clear();
    g_appUpdateSidecarSize = 0;
    if (!g_appLiveOk || g_appLive.tag.empty()) return;
    if (cmpVer(g_appLive.tag, PM_VERSION) > 0) {
        g_appUpdateVer = g_appLive.tag;
        g_appUpdateUrl = g_appLive.url.empty() ? "https://github.com/niufox/SwitchPluginManager/releases" : g_appLive.url;
        g_appUpdateAssetUrl = g_appLive.assetUrl;
        g_appUpdateAssetSize = g_appLive.assetSize;
        g_appUpdateAssetSha256 = g_appLive.assetSha256;
        g_appUpdateSidecarName = g_appLive.sidecarName;
        g_appUpdateSidecarUrl = g_appLive.sidecarUrl;
        g_appUpdateSidecarSize = g_appLive.sidecarSize;
    }
}

static void saveVerCache()
{
    mkdirP(std::string(ROOT) + "/switch/PluginManager/cache");
    std::string path = verCachePath(), tmp = path + ".pmtmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return;
    fprintf(f, "# PluginManager version cache v2\n");
    if (g_appLiveOk)
        fprintf(f, "app\t%s\t%s\t%s\t%lld\t%s\t%s\t%llu\t%s\t%s\t%s\t%s\t%llu\n", g_appLive.tag.c_str(), g_appLive.date.c_str(),
                g_appLive.url.c_str(), g_appLive.when, g_appLive.assetName.c_str(), g_appLive.assetUrl.c_str(),
                g_appLive.assetSize, g_appLive.etag.c_str(), g_appLive.assetSha256.c_str(),
                g_appLive.sidecarName.c_str(), g_appLive.sidecarUrl.c_str(), g_appLive.sidecarSize);
    for (std::map<std::string, LiveVer>::iterator it = g_liveVer.begin(); it != g_liveVer.end(); ++it) {
        const LiveVer& lv = it->second;
        fprintf(f, "%s\t%s\t%s\t%s\t%lld\t%s\t%s\t%llu\t%s\t%s\n", it->first.c_str(), lv.tag.c_str(), lv.date.c_str(),
                lv.url.c_str(), lv.when, lv.assetName.c_str(), lv.assetUrl.c_str(), lv.assetSize, lv.etag.c_str(),
                lv.assetSha256.c_str());
    }
    fclose(f);
    remove(path.c_str());
    rename(tmp.c_str(), path.c_str());
}

static void loadVerCache()
{
    FILE* f = fopen(verCachePath().c_str(), "rb");
    if (!f) return;
    char buf[2048];
    while (fgets(buf, sizeof(buf), f)) {
        std::string line(buf);
        while (!line.empty() && (line[line.size()-1] == '\n' || line[line.size()-1] == '\r')) line.erase(line.size()-1);
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> fs;
        size_t st = 0;
        while (true) {
            size_t p = line.find('\t', st);
            if (p == std::string::npos) { fs.push_back(line.substr(st)); break; }
            fs.push_back(line.substr(st, p - st));
            st = p + 1;
        }
        if (fs.size() < 8) continue;
        LiveVer lv;
        lv.tag = fs[1]; lv.date = fs[2]; lv.url = fs[3];
        lv.when = atoll(fs[4].c_str());
        lv.assetName = fs[5]; lv.assetUrl = fs[6]; lv.assetSize = strtoull(fs[7].c_str(), nullptr, 10);
        if (fs.size() > 8) lv.etag = fs[8];
        if (fs.size() > 9) lv.assetSha256 = coreNormalizeSha256(fs[9]);
        if (fs.size() > 10) lv.sidecarName = fs[10];
        if (fs.size() > 11) lv.sidecarUrl = fs[11];
        if (fs.size() > 12) lv.sidecarSize = strtoull(fs[12].c_str(), nullptr, 10);
        if (fs[0] == "app") { g_appLive = lv; g_appLiveOk = true; }
        else if (!fs[0].empty()) g_liveVer[fs[0]] = lv;
        if (lv.when > g_lastUpdAt) g_lastUpdAt = lv.when;
    }
    fclose(f);
    applyLiveToDb();
    applyAppUpdate();
}

static LiveVer liveFromRelease(const std::string& repo, const ReleaseInfo& ri, const char* fallbackUrl)
{
    LiveVer lv;
    lv.tag = netCleanTag(ri.tag);
    if (lv.tag.empty()) lv.tag = ri.tag;
    lv.date = ri.date;
    lv.url = ri.url.empty() ? std::string(fallbackUrl ? fallbackUrl : "") : ri.url;
    lv.when = epochNow();
    for (int i = 0; i < kDbCount; i++) {
        if (kDb[i].repo && repo == kDb[i].repo) {
            AssetInfo a;
            if (pickAsset(kDb[i], ri, &a)) {
                lv.assetName = a.name; lv.assetUrl = a.url; lv.assetSize = a.size;
                lv.assetSha256 = coreNormalizeSha256(a.sha256);
            }
            break;
        }
    }
    return lv;
}

static LiveVer liveFromAppRelease(const ReleaseInfo& ri)
{
    LiveVer lv;
    lv.tag = netCleanTag(ri.tag);
    if (lv.tag.empty()) lv.tag = ri.tag;
    lv.date = ri.date;
    lv.url = "https://github.com/niufox/SwitchPluginManager/releases";
    lv.when = epochNow();
    for (size_t i = 0; i < ri.assets.size(); i++) {
        std::string n = toLower(ri.assets[i].name);
        if (n.find("pluginmanager") != std::string::npos && endsWith(n, ".nro")) {
            lv.assetName = ri.assets[i].name;
            lv.assetUrl = ri.assets[i].url;
            lv.assetSize = ri.assets[i].size;
            lv.assetSha256 = coreNormalizeSha256(ri.assets[i].sha256);
            AssetInfo side;
            if (findSha256Sidecar(ri, ri.assets[i].name, &side)) {
                lv.sidecarName = side.name;
                lv.sidecarUrl = side.url;
                lv.sidecarSize = side.size;
            }
            break;
        }
    }
    return lv;
}

// 后台自动刷新：启动时 / 切到推荐·已安装页且缓存超过 30 分钟 / 空闲时
static Thread g_updThread;
static bool   g_updThreadValid = false;
static std::atomic<bool> g_updRunning(false);
static std::atomic<bool> g_updStop(false);
static std::atomic<bool> g_updDoneFlag(false);
static std::atomic<int>  g_updDoneCnt(0), g_updTotalCnt(0);
static std::map<std::string, LiveVer> g_updRes;
static LiveVer g_updApp;
static bool g_updAppOk = false;
static std::atomic<bool> g_updRateLimited(false);

// 3.5：带 ETag 条件请求的拉取；304 时沿用旧数据并刷新时间戳/ETag（不消耗 API 配额）
// 返回 true 表示有可用结果（含 304）；false 表示失败。rateLimited 置位后本轮剩余请求直接跳过。
static bool fetchLatestCached(const std::string& repo, LiveVer* out, LiveVer* appOut, bool app)
{
    std::string etagIn;
    if (app) { if (g_appLiveOk) etagIn = g_appLive.etag; }
    else { std::map<std::string, LiveVer>::iterator it = g_liveVer.find(repo); if (it != g_liveVer.end()) etagIn = it->second.etag; }
    ReleaseInfo ri;
    std::string etagOut;
    bool notMod = false;
    if (!netFetchLatest(repo.c_str(), &ri, nullptr, etagIn.c_str(), &etagOut, &notMod)) {
        if (netRateLimited()) g_updRateLimited.store(true, std::memory_order_release);
        return false;
    }
    if (notMod) {
        LiveVer old;
        if (app) { if (!g_appLiveOk) return false; old = g_appLive; }
        else {
            std::map<std::string, LiveVer>::iterator it = g_liveVer.find(repo);
            if (it == g_liveVer.end()) return false;
            old = it->second;
        }
        old.when = epochNow();
        if (!etagOut.empty()) old.etag = etagOut;
        if (app) *appOut = old; else *out = old;
        return true;
    }
    LiveVer lv = app ? liveFromAppRelease(ri) : liveFromRelease(repo, ri, "");
    lv.etag = etagOut;
    if (app) *appOut = lv; else *out = lv;
    return true;
}

static void updThreadEntry(void*)
{
    std::vector<std::string> repos;
    for (int i = 0; i < kDbCount; i++) {
        if (!kDb[i].repo || !kDb[i].repo[0]) continue;
        std::string r = kDb[i].repo;
        if (std::find(repos.begin(), repos.end(), r) == repos.end()) repos.push_back(r);
    }
    g_updTotalCnt.store((int)repos.size() + 1);
    g_updDoneCnt.store(0);
    g_updRateLimited.store(false, std::memory_order_release);
    for (size_t i = 0; i < repos.size(); i++) {
        if (g_updStop.load()) { g_updDoneFlag.store(true, std::memory_order_release); return; }
        if (g_updRateLimited.load()) { g_updDoneCnt.fetch_add(1); continue; }
        LiveVer lv;
        if (fetchLatestCached(repos[i], &lv, nullptr, false))
            g_updRes[repos[i]] = lv;
        g_updDoneCnt.fetch_add(1);
    }
    if (g_updStop.load()) { g_updDoneFlag.store(true, std::memory_order_release); return; }
    if (!g_updRateLimited.load()) {
        LiveVer alv;
        if (fetchLatestCached("niufox/SwitchPluginManager", nullptr, &alv, true)) { g_updApp = alv; g_updAppOk = true; }
    }
    g_updDoneCnt.fetch_add(1);
    g_updDoneFlag.store(true, std::memory_order_release);
}

static void maybePromptSelfUpdate(bool force);   // 3.7.1 定义在下方（自检块）

static void mergeUpdResults()
{
    for (std::map<std::string, LiveVer>::iterator it = g_updRes.begin(); it != g_updRes.end(); ++it)
        g_liveVer[it->first] = it->second;
    g_updRes.clear();
    if (g_updAppOk) { g_appLive = g_updApp; g_appLiveOk = true; }
    applyLiveToDb();
    applyAppUpdate();
    recomputeVerdicts();
    saveVerCache();
    g_lastUpdAt = epochNow();
    maybePromptSelfUpdate(false);
}

// 主线程每帧调用：后台刷新完成后合并结果
static void pollUpdates()
{
    if (!g_updRunning.load(std::memory_order_acquire)) return;
    if (!g_updDoneFlag.load(std::memory_order_acquire)) return;
    if (g_updThreadValid) { threadWaitForExit(&g_updThread); threadClose(&g_updThread); g_updThreadValid = false; }
    g_updRunning.store(false, std::memory_order_release);
    bool stopped = g_updStop.load();
    g_updDoneFlag.store(false);
    g_updStop.store(false);
    g_updAppOk = false;
    if (!stopped) { mergeUpdResults(); appendLedgerFromLive(); enqueueShaMissing(); }
    else g_updRes.clear();
}

static bool startUpdThread();   // 定义在下方全量刷新块，前置声明供自检收尾调用
// ------------------------------------------------------------------ 3.7.1：启动自检自身更新
// 进入应用后先单独查一次本体的 release（只发 1 个请求），命中新版本就弹确认框；
// 查完再跑全量插件刷新，两个线程都碰 net 模块，必须串行。
static Thread g_selfChkThread;
static bool   g_selfChkThreadValid = false;
static std::atomic<bool> g_selfChkRunning(false);
static std::atomic<bool> g_selfChkDone(false);
static std::atomic<bool> g_selfChkOk(false);
static bool   g_needFullRefresh = false;
static LiveVer g_selfChkApp;

static void maybePromptSelfUpdate(bool force)
{
    if (g_appUpdateVer.empty()) return;
    if (!force && g_appUpdateVer == g_selfUpdSnoozedVer) return;
    if (g_appUpdateVer == g_selfUpdPromptedVer) return;
    if (g_jobThreadRunning.load() || jobIsActive()) return;   // 正在下载时别插队
    g_selfUpdPromptedVer = g_appUpdateVer;
    g_selfUpdSel = 1;
    g_selfUpdDialog = true;
    // 弹框独占输入：收起其它面板，避免按键被别处吃掉
    g_detailKind = 0;
    g_confirmReboot = false;
    g_umsDialog = false;
    g_waitDialog = false;
    g_compatConfirm = false;
    g_presetDialog = false;
    g_fwDialog = false;
    g_jobDialog = false;
}

static void selfChkEntry(void*)
{
    if (!netInit()) { g_selfChkDone.store(true, std::memory_order_release); return; }
    netResetRateLimit();
    LiveVer lv;
    if (fetchLatestCached("niufox/SwitchPluginManager", nullptr, &lv, true)) {
        g_selfChkApp = lv;
        g_selfChkOk.store(true, std::memory_order_release);
    }
    g_selfChkDone.store(true, std::memory_order_release);
}

static bool startSelfCheck()
{
    if (g_selfChkRunning.load()) return true;
    if (!netInit()) return false;
    g_selfChkOk.store(false, std::memory_order_release);
    g_selfChkDone.store(false, std::memory_order_release);
    Result rc = threadCreate(&g_selfChkThread, selfChkEntry, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) return false;
    rc = threadStart(&g_selfChkThread);
    if (R_FAILED(rc)) { threadClose(&g_selfChkThread); return false; }
    g_selfChkThreadValid = true;
    g_selfChkRunning.store(true, std::memory_order_release);
    return true;
}

// 任何网络任务开始前调用：回收自检线程，避免两处同时用 net 模块
static void stopSelfCheckAndJoin()
{
    if (!g_selfChkRunning.load()) return;
    if (g_selfChkThreadValid) {
        threadWaitForExit(&g_selfChkThread);
        threadClose(&g_selfChkThread);
        g_selfChkThreadValid = false;
    }
    g_selfChkRunning.store(false, std::memory_order_release);
    g_selfChkDone.store(false, std::memory_order_release);
    g_selfChkOk.store(false, std::memory_order_release);
    g_needFullRefresh = false;
}

// 主线程每帧调用：自身检查完成后合并 + 弹框，随后补上全量刷新
static void pollSelfCheck()
{
    if (!g_selfChkRunning.load()) return;
    if (!g_selfChkDone.load()) return;
    if (g_selfChkThreadValid) {
        threadWaitForExit(&g_selfChkThread);
        threadClose(&g_selfChkThread);
        g_selfChkThreadValid = false;
    }
    g_selfChkRunning.store(false, std::memory_order_release);
    bool ok = g_selfChkOk.load();
    g_selfChkOk.store(false, std::memory_order_release);
    g_selfChkDone.store(false, std::memory_order_release);
    if (ok) {
        g_appLive = g_selfChkApp;
        g_appLiveOk = true;
        applyAppUpdate();
        saveVerCache();
        maybePromptSelfUpdate(false);
    }
    if (g_needFullRefresh) {
        g_needFullRefresh = false;
        startUpdThread();
    }
}

static bool startUpdThread()
{
    if (g_updRunning.load()) return true;
    if (!netInit()) return false;
    netResetRateLimit();     // 3.5：每次新一轮刷新重新计数（会话内 403 熔断只作用于“这一轮”）
    g_updRes.clear();
    g_updAppOk = false;
    g_updStop.store(false);
    g_updDoneFlag.store(false);
    g_updTotalCnt.store(0);
    g_updDoneCnt.store(0);
    Result rc = threadCreate(&g_updThread, updThreadEntry, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) return false;
    rc = threadStart(&g_updThread);
    if (R_FAILED(rc)) { threadClose(&g_updThread); return false; }
    g_updThreadValid = true;
    g_updAttemptAt = epochNow();
    g_updRunning.store(true, std::memory_order_release);
    return true;
}

// 启动下载/修复/自更新或手动检查前调用：停掉后台刷新线程，避免与任务线程并发使用网络模块
static void stopUpdThreadAndJoin()
{
    stopSelfCheckAndJoin();
    if (!g_updRunning.load()) return;
    g_updStop.store(true, std::memory_order_release);
    if (g_updThreadValid) { threadWaitForExit(&g_updThread); threadClose(&g_updThread); g_updThreadValid = false; }
    g_updRunning.store(false, std::memory_order_release);
    g_updDoneFlag.store(false);
    g_updStop.store(false);
    g_updRes.clear();
    g_updAppOk = false;
}

// ------------------------------------------------------------------ 检查更新（手动 X：同步刷新全部推荐插件 + 本体）
static void checkUpdates()
{
    if (jobIsActive() || g_jobThreadRunning) {   // 与安装共用 net 全局状态，必须互斥
        toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
        return;
    }
    stopUpdThreadAndJoin();
    if (!netInit()) { toast(L(S_NETFAIL)); return; }
    netResetRateLimit();
    g_updRateLimited.store(false, std::memory_order_release);
    std::vector<std::string> repos;
    for (int i = 0; i < kDbCount; i++) {
        if (!kDb[i].repo || !kDb[i].repo[0]) continue;
        std::string r = kDb[i].repo;
        if (std::find(repos.begin(), repos.end(), r) == repos.end()) repos.push_back(r);
    }
    int total = (int)repos.size() + 1, okCnt = 0, failCnt = 0, skipCnt = 0, notModCnt = 0;
    std::string lastErr;
    for (int n = 0; n < total; n++) {
        std::string label = (n < (int)repos.size()) ? repos[n] : std::string("PluginManager");
        char sub[160];
        snprintf(sub, sizeof(sub), "%s  (%d/%d)", label.c_str(), n + 1, total);
        showBusy(L(S_CHECKING), sub, (double)n / (double)total);
        if (netRateLimited()) { skipCnt += total - n; break; }
        if (n < (int)repos.size()) {
            LiveVer before;
            std::map<std::string, LiveVer>::iterator it = g_liveVer.find(repos[n]);
            bool had = (it != g_liveVer.end());
            if (had) before = it->second;
            LiveVer lv;
            ReleaseInfo ri;
            std::string etagOut;
            bool notMod = false;
            if (netFetchLatest(repos[n].c_str(), &ri, nullptr, had ? before.etag.c_str() : "", &etagOut, &notMod)) {
                if (notMod && had) { lv = before; lv.when = epochNow(); if (!etagOut.empty()) lv.etag = etagOut; notModCnt++; }
                else { lv = liveFromRelease(repos[n], ri, ""); lv.etag = etagOut; }
                g_liveVer[repos[n]] = lv;
                okCnt++;
            } else { failCnt++; if (lastErr.empty()) lastErr = ri.err; }
        } else {
            LiveVer alv;
            if (fetchLatestCached("niufox/SwitchPluginManager", nullptr, &alv, true)) {
                g_appLive = alv; g_appLiveOk = true; okCnt++;
            } else { failCnt++; if (lastErr.empty()) lastErr = netRateLimited() ? "HTTP 403/429 rate limit" : "failed"; }
        }
    }
    applyLiveToDb();
    applyAppUpdate();
    recomputeVerdicts();
    saveVerCache();
    g_lastUpdAt = epochNow();
    showBusy(L(S_CHECKING), L(S_DONE), 1.0);
    char b[420];
    if (netRateLimited()) {
        snprintf(b, sizeof(b), "%s %d/%d  ·  %s (%d)  ·  %s", L(S_DONE), okCnt, total, L(S_RATE_LIMIT), skipCnt, L(S_RATE_LIMIT_HINT));
    } else if (failCnt > 0) {
        snprintf(b, sizeof(b), "%s %d/%d  ·  %s %d: %s", L(S_DONE), okCnt, total,
                 L(S_FAIL), failCnt, lastErr.empty() ? "-" : lastErr.c_str());
    } else {
        snprintf(b, sizeof(b), "%s %d/%d  ·  304 %d", L(S_DONE), okCnt, total, notModCnt);
    }
    std::string msg = b;
    if (!g_appUpdateVer.empty())
        msg += std::string("  ·  ") + L(S_SELFUPD_AVAIL) + " v" + g_appUpdateVer;
    toast(msg);
    maybePromptSelfUpdate(false);   // 手动检查也走同一个弹框
}

// ------------------------------------------------------------------ 在线下载安装
static bool pickAsset(const DbEntry& e, const ReleaseInfo& ri, AssetInfo* out)
{
    std::string hint = e.asset_hint ? toLower(e.asset_hint) : "";
    auto isSource = [](const std::string& n) -> bool {
        if (n == "latest.zip") return true;
        if (n.compare(0, 6, "source") == 0) return true;
        if (n.find("source-code") != std::string::npos) return true;
        if (n.find("sourcecode") != std::string::npos) return true;
        if (endsWith(n, ".tar.gz") || endsWith(n, ".tar.xz") || endsWith(n, ".tgz")) return true;
        return false;
    };
    auto isZip = [&](const std::string& n) { return endsWith(n, ".zip") && !isSource(n); };
    auto isBin = [](const std::string& n) { return endsWith(n, ".ovl") || endsWith(n, ".ovls") || endsWith(n, ".nro"); };
    auto usable = [](const AssetInfo& a) {
        return coreSafeAssetName(a.name) && coreUrlAllowed(a.url);
    };

    // 1) 名字含 hint 的 zip（保留完整目录结构里的语言包等附加文件）
    if (!hint.empty()) {
        for (size_t i = 0; i < ri.assets.size(); i++) {
            std::string n = toLower(ri.assets[i].name);
            if (usable(ri.assets[i]) && isZip(n) && n.find(hint) != std::string::npos) { *out = ri.assets[i]; return true; }
        }
    }
    // 2) 名字含 hint 的 ovl / nro 直链
    if (!hint.empty()) {
        for (size_t i = 0; i < ri.assets.size(); i++) {
            std::string n = toLower(ri.assets[i].name);
            if (usable(ri.assets[i]) && isBin(n) && n.find(hint) != std::string::npos) { *out = ri.assets[i]; return true; }
        }
    }
    // 3) 任意 ovl / nro 直链
    for (size_t i = 0; i < ri.assets.size(); i++) {
        if (usable(ri.assets[i]) && isBin(ri.assets[i].name)) { *out = ri.assets[i]; return true; }
    }
    // 4) 任意 zip（排除源码包 / latest.zip）
    for (size_t i = 0; i < ri.assets.size(); i++) {
        if (usable(ri.assets[i]) && isZip(ri.assets[i].name)) { *out = ri.assets[i]; return true; }
    }
    return false;
}

static bool backupExisting(const std::string& src, const std::string& backupRoot, const std::string& rel)
{
    if (!fileExists(src)) return true;
    std::string bak = backupRoot + "/" + rel;
    size_t sl = bak.find_last_of('/');
    if (sl != std::string::npos) mkdirP(bak.substr(0, sl));
    return copyFile(src, bak);
}

// ------------------------------------------------------------------ 缓存与安装（3.2）
struct CacheInfo {
    bool ok = false;
    std::string path, dir, meta, asset, ver, source, sha256;
    unsigned long long size = 0;
};

static std::string cacheDirOf(int di)
{
    const DbEntry& e = kDb[di];
    std::string keyName = (e.key && e.key[0]) ? e.key : "misc";
    return std::string(ROOT) + "/switch/PluginManager/cache/" + keyName;
}

static std::string iniValue(const std::string& content, const std::string& key)
{
    size_t pos = 0;
    while (pos <= content.size()) {
        size_t nl = content.find('\n', pos);
        std::string line = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() + 1 : nl + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() > key.size() && line.compare(0, key.size(), key) == 0 && line[key.size()] == '=') {
            std::string v = line.substr(key.size() + 1);
            size_t a = 0;
            while (a < v.size() && (v[a] == ' ' || v[a] == '\t')) a++;
            return v.substr(a);
        }
    }
    return std::string();
}

static bool readCache(int di, CacheInfo* out)
{
    if (!out) return false;
    *out = CacheInfo();
    if (di < 0 || di >= kDbCount) return false;
    out->dir = cacheDirOf(di);
    out->meta = out->dir + "/meta.ini";
    if (!fileExists(out->meta)) return false;
    std::string c = readFileSmall(out->meta, 4096);
    out->asset = iniValue(c, "asset");
    out->ver = iniValue(c, "ver");
    out->source = iniValue(c, "source");
    out->sha256 = iniValue(c, "sha256");
    std::string sz = iniValue(c, "size");
    out->size = (unsigned long long)strtoull(sz.c_str(), nullptr, 10);
    if (out->asset.empty() || strstr(out->asset.c_str(), "..") || strchr(out->asset.c_str(), '/'))
        return false;
    out->path = out->dir + "/" + out->asset;
    long long real = fileSize(out->path);
    if (real <= 0) return false;
    if (out->size == 0 || (unsigned long long)real != out->size) out->size = (unsigned long long)real;
    out->ok = true;
    return true;
}

static bool writeCacheMeta(int di, const std::string& asset, const std::string& ver,
                           unsigned long long size, const std::string& source,
                           const std::string& sha256)
{
    if (di < 0 || di >= kDbCount) return false;
    std::string dir = cacheDirOf(di);
    mkdirP(std::string(ROOT) + "/switch/PluginManager/cache");
    mkdirP(dir);
    std::string meta = dir + "/meta.ini";
    std::string c;
    c += "asset=" + asset + "\n";
    c += "ver=" + ver + "\n";
    c += "size=" + std::to_string(size) + "\n";
    c += "source=" + (source.empty() ? std::string("direct") : source) + "\n";
    if (!sha256.empty()) c += "sha256=" + sha256 + "\n";
    return writeFileAtomic(meta, c);
}

static void cleanCache(int di)
{
    CacheInfo ci;
    if (readCache(di, &ci)) {
        remove(ci.path.c_str());
        remove((ci.path + ".part").c_str());
        remove(ci.meta.c_str());
        return;
    }
    // 元数据损坏也尽量清理目录里的残留文件
    std::string dir = cacheDirOf(di);
    std::vector<std::string> fl = listDir(dir);
    for (size_t i = 0; i < fl.size(); i++) remove((dir + "/" + fl[i]).c_str());
}

// 解压 / 拷贝安装（3.6 P0-2：整包事务 staging + 预检 + 唯一备份/清单 + 失败自动回滚）
static bool installFromFile(int di, const std::string& filePath, const std::string& assetName, std::string* detailOut)
{
    bool ok = false;
    std::string detail;
    if (di < 0 || di >= kDbCount) { if (detailOut) *detailOut = "bad index"; return false; }
    const DbEntry& e = kDb[di];
    std::string keyName = (e.key && e.key[0]) ? e.key : "misc";
    std::string backupRoot = std::string(ROOT) + "/switch/PluginManager/backup/" + keyName;
    std::string stagingRoot = std::string(ROOT) + "/switch/PluginManager/staging";
    if (!coreSafeAssetName(assetName)) { if (detailOut) *detailOut = "unsafe asset name"; return false; }

    if (endsWith(assetName, ".zip")) {
        ZipInstallOptions zopt;
        zopt.backupRoot = backupRoot;
        zopt.stagingRoot = stagingRoot;
        UnzipResult ur;
        bool rawOk = zipInstallTransaction(filePath, ROOT, zopt, &ur);
        // 3.6：skipped>0 不再视为成功（事务内预检/解压失败已返回 false，这里再显式拦截）
        ok = coreInstallAccepted(rawOk, ur.skipped);
        if (!ok) {
            if (ur.skipped > 0 && ur.err.empty()) detail = "skipped " + std::to_string(ur.skipped);
            else if (ur.skipped > 0) detail = "skipped " + std::to_string(ur.skipped) + ": " + ur.err;
            else detail = ur.err.empty() ? "unzip failed" : ur.err;
            if (ur.rolledBack) detail += " [rolled back]";
        } else {
            detail = "files " + std::to_string(ur.files) + ", backed up " + std::to_string(ur.backedUp);
            if (!ur.backupDir.empty()) {
                std::string br = ur.backupDir;
                std::string rootStr = ROOT;
                if (br.compare(0, rootStr.size(), rootStr) == 0) br = br.substr(rootStr.size());
                while (!br.empty() && br[0] == '/') br = br.substr(1);
                detail += ", backup " + br;
            }
        }
    } else if (endsWith(assetName, ".ovl") || endsWith(assetName, ".ovls")) {
        bool keyOvl = e.key && strstr(e.key, ".ovl") != nullptr;
        std::string fname = keyOvl ? std::string(e.key) : assetName;
        if (!coreSafeAssetName(fname)) { detail = "unsafe file name"; }
        else {
            UnzipResult ur;
            ok = fileInstallTransaction(filePath, ROOT, std::string("switch/.overlays/") + fname, backupRoot, &ur);
            if (!ok) detail = ur.err.empty() ? "install failed" : ur.err;
            else detail = "backed up " + std::to_string(ur.backedUp);
        }
    } else if (endsWith(assetName, ".nro")) {
        bool keyNro = e.key && strstr(e.key, ".nro") != nullptr;
        std::string fname = keyNro ? std::string(e.key) : assetName;
        if (!coreSafeAssetName(fname)) { detail = "unsafe file name"; }
        else {
            UnzipResult ur;
            ok = fileInstallTransaction(filePath, ROOT, std::string("switch/") + fname, backupRoot, &ur);
            if (!ok) detail = ur.err.empty() ? "install failed" : ur.err;
            else detail = "backed up " + std::to_string(ur.backedUp);
        }
    } else {
        detail = "unsupported file";
    }
    if (detailOut) *detailOut = detail;
    return ok;
}

// ------------------------------------------------------------------ 诊断修复辅助（前向声明）
static bool preparePayloadFile(std::string* err);
static void runDiag();
static bool jobCancelCb(void* user);
static bool jobProgressCb(size_t now, size_t total, void* user);
static void jobRouteCb(const char* name, void* user);
static void jobFail(int code, const std::string& msg);
static bool payloadSizeOk(long long sz);

static bool dirExists(const std::string& p)
{
    DIR* d = opendir(p.c_str());
    if (!d) return false;
    closedir(d);
    return true;
}

// 收集可清理的残留：dl 目录下所有文件 + cache 下 .part/.pmtmp
static void collectCleanables(const std::string& dir, bool wholeDir, std::vector<std::string>* out, unsigned long long* bytes)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { collectCleanables(p, wholeDir, out, bytes); continue; }
        bool take = wholeDir || endsWith(e->d_name, ".part") || endsWith(e->d_name, ".pmtmp");
        if (!take) continue;
        if (out) out->push_back(p);
        if (bytes) *bytes += (unsigned long long)(st.st_size > 0 ? st.st_size : 0);
    }
    closedir(d);
}

static void cleanLeftoverFiles(int* removed, unsigned long long* freed)
{
    std::vector<std::string> fl;
    unsigned long long bytes = 0;
    std::string base = std::string(ROOT) + "/switch/PluginManager";
    collectCleanables(dlStageDir(), true, &fl, &bytes);
    collectCleanables(base + "/dl", true, &fl, &bytes);
    collectCleanables(base + "/cache", false, &fl, &bytes);
    int n = 0;
    for (size_t i = 0; i < fl.size(); i++) {
        if (remove(fl[i].c_str()) == 0) n++;
    }
    if (removed) *removed = n;
    if (freed) *freed = bytes;
}

static std::string backupCrashReports(int* moved)
{
    int n = 0;
    std::string R = ROOT;
    std::string bakRoot = R + "/switch/PluginManager/backup/crash";
    for (size_t i = 0; i < g_crash.size(); i++) {
        std::string rel = g_crash[i];
        if (rel.compare(0, R.size(), R) == 0) rel = rel.substr(R.size());
        while (!rel.empty() && rel[0] == '/') rel = rel.substr(1);
        if (rel.empty()) continue;
        std::string dst = bakRoot + "/" + rel;
        if (!backupExisting(g_crash[i], bakRoot, rel)) continue;
        if (remove(g_crash[i].c_str()) == 0) n++;
    }
    if (moved) *moved = n;
    return bakRoot;
}

// 下载 Atmosphere 最新 release 的指定资产到 dl/，返回本地路径与 tag
static bool fixFetchAtmosAsset(bool wantZip, NetCallbacks* cb, std::string* localPath, std::string* tagOut, int* code, std::string* err)
{
    ReleaseInfo ri;
    if (!netFetchLatest("Atmosphere-NX/Atmosphere", &ri, cb)) {
        if (g_job.cancel.load() || ri.err == "cancelled") { *err = "cancelled"; *code = -1; return false; }
        *err = ri.err.empty() ? std::string("atmosphere release failed") : ri.err;
        *code = 1;
        return false;
    }
    if (tagOut) *tagOut = netCleanTag(ri.tag);
    AssetInfo pick;
    bool found = false;
    for (size_t i = 0; i < ri.assets.size() && !found; i++) {
        std::string n = toLower(ri.assets[i].name);
        if (wantZip) {
            if (!endsWith(n, ".zip") || n.find("source") != std::string::npos) continue;
            if (n.find("atmosphere") != std::string::npos) { pick = ri.assets[i]; found = true; }
        } else {
            if (n == "fusee.bin" || endsWith(n, "/fusee.bin") || endsWith(n, "-fusee.bin")) { pick = ri.assets[i]; found = true; }
        }
    }
    if (!found) { *err = wantZip ? "atmosphere zip asset not found" : "fusee.bin asset not found"; *code = 2; return false; }

    std::string dl = dlStageDir();
    mkdirP(dl);
    std::string path = dl + "/" + (wantZip ? std::string("atmo_fix_") : std::string("fusee_fix_")) + pick.name;
    if (!coreSafeAssetName(pick.name) || !coreUrlAllowed(pick.url)) {
        *err = "unsafe atmosphere asset";
        *code = 2;
        return false;
    }
    std::string expectedSha, shaErr;
    if (!fetchExpectedSha(ri, pick, dl, cb, &expectedSha, &shaErr)) {
        *err = shaErr.empty() ? std::string("sha256 check failed") : shaErr;
        *code = 0;
        return false;
    }
    g_job.assetName = pick.name;
    g_job.assetUrl = pick.url;
    g_job.dlSize = pick.size;
    g_job.expectedSha256 = expectedSha;
    g_job.sha256.clear();
    g_job.now.store(0);
    g_job.total.store((size_t)pick.size);
    g_job.phase.store(BG_DOWNLOAD, std::memory_order_release);
    std::string srcLine, derr, actualSha;
    if (!netDownload(pick.url, path, pick.size, cb, &srcLine, &derr, &actualSha)) {
        if (g_job.cancel.load() || derr == "cancelled") { *err = "cancelled"; *code = -1; return false; }
        *err = derr.empty() ? std::string("download failed") : derr;
        *code = 0;
        return false;
    }
    g_job.sha256 = actualSha;
    if (!expectedSha.empty() && coreLower(actualSha) != coreLower(expectedSha)) {
        remove(path.c_str());
        remove((path + ".part").c_str());
        *err = "sha256 mismatch";
        *code = 0;
        return false;
    }
    g_job.source = srcLine;
    g_job.phase.store(BG_FIX, std::memory_order_release);
    *localPath = path;
    return true;
}

// 一键修复的后台 worker（结果写入 g_job.installMsg）
static void runFixJob()
{
    int act = g_job.fixAct;
    std::string err;
    int code = 0;
    std::string detail;
    bool ok = false;
    std::string R = ROOT;
    std::string bakBase = R + "/switch/PluginManager/backup/atmo_fix";
    if ((act == FIX_HBL || act == FIX_FUSEE) && !netInit()) { jobFail(0, "network init failed"); return; }

    NetCallbacks cb;
    cb.progress = jobProgressCb;
    cb.cancelled = jobCancelCb;
    cb.route = jobRouteCb;
    cb.user = nullptr;

    if (act == FIX_HBL) {
        std::string zip, tag;
        if (!fixFetchAtmosAsset(true, &cb, &zip, &tag, &code, &err)) { jobFail(code, err); return; }
        g_job.ver = tag;
        std::string bakRoot = bakBase + "/hbl";
        std::vector<std::string> only;
        only.push_back("atmosphere/hbl.nsp");
        only.push_back("hbmenu.nro");
        ZipInstallOptions zopt;
        zopt.backupRoot = bakRoot;
        zopt.stagingRoot = R + "/switch/PluginManager/staging";
        zopt.onlyFiles = only;
        UnzipResult ur;
        bool rawOk = zipInstallTransaction(zip, R, zopt, &ur);
        remove(zip.c_str());
        ok = coreInstallAccepted(rawOk, ur.skipped);
        if (!ok) { err = ur.err.empty() ? std::string("unzip hbl failed") : ur.err; jobFail(0, err); return; }
        if (!fileExists(R + "/atmosphere/hbl.nsp") || !fileExists(R + "/hbmenu.nro")) {
            jobFail(0, "hbl.nsp/hbmenu.nro missing in release");
            return;
        }
        detail = "hbl.nsp + hbmenu.nro (" + tag + ", backup: backup/atmo_fix/hbl)";
    } else if (act == FIX_FUSEE) {
        std::string bin, tag;
        if (!fixFetchAtmosAsset(false, &cb, &bin, &tag, &code, &err)) { jobFail(code, err); return; }
        g_job.ver = tag;
        UnzipResult ur;
        ok = fileInstallTransaction(bin, R, "bootloader/payloads/fusee.bin", bakBase + "/fusee", &ur);
        remove(bin.c_str());
        if (!ok) { jobFail(0, ur.err.empty() ? std::string("replace fusee.bin failed") : ur.err); return; }
        detail = "fusee.bin (" + tag + ", backup: backup/atmo_fix/fusee)";
    } else if (act == FIX_PATCH) {
        g_job.phase.store(BG_FIX, std::memory_order_release);
        int di = dbFind("420000000000000B");
        Item* sysp = (di >= 0) ? installedByDb(di) : nullptr;
        if (!sysp) { jobFail(0, "sys-patch not installed"); return; }
        std::string src = R + "/atmosphere/exefs_patches";
        if (!dirExists(src)) { jobFail(0, "exefs_patches not found"); return; }
        std::string bakDir = R + "/switch/PluginManager/backup/atmo_fix";
        mkdirP(bakDir);
        char sfx[32];
        snprintf(sfx, sizeof(sfx), "_%ld", (long)time(nullptr));
        std::string dst = bakDir + "/exefs_patches" + sfx;
        if (rename(src.c_str(), dst.c_str()) != 0) { jobFail(0, "move exefs_patches to backup failed"); return; }
        detail = "exefs_patches -> backup/atmo_fix/exefs_patches" + std::string(sfx);
    } else if (act == FIX_CLEAN) {
        g_job.phase.store(BG_FIX, std::memory_order_release);
        int n = 0;
        unsigned long long freed = 0;
        cleanLeftoverFiles(&n, &freed);
        detail = "freed " + fmtKB(freed) + " (" + std::to_string(n) + " files)";
    } else if (act == FIX_BOOT) {
        g_job.phase.store(BG_FIX, std::memory_order_release);
        if (!preparePayloadFile(&err)) { jobFail(0, err.empty() ? std::string("prepare payload failed") : err); return; }
        detail = "reboot_payload.bin + bootwait=15";
    } else if (act == FIX_EMPTYDIR) {
        // 3.7.2：重新扫一遍再删（扫描到执行之间目录可能已变），只 rmdir 空目录
        g_job.phase.store(BG_FIX, std::memory_order_release);
        EdScanResult eds = edScan(R, 3);
        std::vector<std::string> paths;
        for (size_t i = 0; i < eds.dirs.size(); i++) paths.push_back(eds.dirs[i].path);
        std::vector<std::string> failed;
        int removedN = edRemove(paths, nullptr, &failed);
        g_emptyHits = removedN;
        detail = "removed " + std::to_string(removedN) + " empty dirs";
        if (removedN == 0 && !paths.empty()) jobFail(0, "rmdir failed (dir no longer empty?)");
    } else if (act == FIX_CRASH) {
        g_job.phase.store(BG_FIX, std::memory_order_release);
        int moved = 0;
        backupCrashReports(&moved);
        if (moved <= 0) { jobFail(0, "no crash report backed up"); return; }
        detail = std::to_string(moved) + " reports -> backup/crash";
    } else {
        jobFail(0, "unknown fix action");
        return;
    }
    g_job.installMsg = detail;
    g_job.phase.store(BG_DONE_OK, std::memory_order_release);
}

// ------------------------------------------------------------------ 后台任务线程
static bool jobCancelCb(void* user)
{
    (void)user;
    return g_job.cancel.load(std::memory_order_acquire);
}

static bool jobProgressCb(size_t now, size_t total, void* user)
{
    (void)user;
    if (g_job.cancel.load(std::memory_order_acquire)) return false;
    g_job.now.store(now, std::memory_order_relaxed);
    if (total > 0) g_job.total.store(total, std::memory_order_relaxed);
    return true;
}

static void jobRouteCb(const char* name, void* user)
{
    (void)user;
    if (!name || !*name) return;
    int cur = g_job.routeIdx.load(std::memory_order_relaxed);
    int next = (cur == 0) ? 1 : 0;
    snprintf(g_job.routeBuf[next], sizeof(g_job.routeBuf[next]), "%s", name);
    g_job.routeIdx.store(next, std::memory_order_release);
}

static void jobFail(int code, const std::string& msg)
{
    g_job.errCode = code;
    g_job.err = msg;
    g_job.phase.store(BG_DONE_FAIL, std::memory_order_release);
}

// 自更新：下载最新 PluginManager.nro 到 .nro.new，备份旧版后替换自身文件（运行中的 NRO 已载入内存，可安全覆盖）
static void runSelfUpdJob()
{
    NetCallbacks cb;
    cb.progress = jobProgressCb;
    cb.cancelled = jobCancelCb;
    cb.route = jobRouteCb;
    cb.user = nullptr;
    if (g_job.assetUrl.empty()) { jobFail(2, "no asset"); return; }
    std::string newPath = std::string(ROOT) + "/switch/PluginManager.nro.new";
    remove(newPath.c_str());
    remove((newPath + ".part").c_str());
    std::string expectedSha = coreNormalizeSha256(g_job.expectedSha256);
    if (expectedSha.empty() && !g_job.sidecarUrl.empty()) {
        std::string serr;
        std::string dir = std::string(ROOT) + "/switch/PluginManager";
        mkdirP(dir);
        if (!downloadSidecarHash(g_job.sidecarUrl, g_job.sidecarSize, g_job.sidecarName, dir,
                                 &cb, &expectedSha, &serr)) {
            jobFail(0, serr.empty() ? std::string("sha256 asset failed") : serr);
            return;
        }
        g_job.expectedSha256 = expectedSha;
    }
    g_job.phase.store(BG_DOWNLOAD, std::memory_order_release);
    g_job.now.store(0);
    g_job.total.store((size_t)g_job.assetSize);
    std::string srcLine, derr, actualSha;
    if (!netDownload(g_job.assetUrl, newPath, g_job.assetSize, &cb, &srcLine, &derr, &actualSha)) {
        if (g_job.cancel.load() || derr == "cancelled") {
            remove(newPath.c_str());
            remove((newPath + ".part").c_str());
            g_job.phase.store(BG_IDLE, std::memory_order_release);
            return;
        }
        jobFail(0, derr.empty() ? std::string("download failed") : derr);
        return;
    }
    g_job.sha256 = actualSha;
    if (!expectedSha.empty() && coreLower(actualSha) != coreLower(expectedSha)) {
        remove(newPath.c_str());
        remove((newPath + ".part").c_str());
        jobFail(0, "sha256 mismatch");
        return;
    }
    g_job.source = srcLine;
    long long sz = fileSize(newPath);
    if (sz < 65536) { remove(newPath.c_str()); jobFail(0, "downloaded file too small"); return; }
    g_job.phase.store(BG_INSTALL, std::memory_order_release);
    std::string self = std::string(ROOT) + "/switch/PluginManager.nro";
    std::string bakDir = std::string(ROOT) + "/switch/PluginManager/backup";
    mkdirP(bakDir);
    char ts[32];
    time_t tt = time(nullptr);
    struct tm tmv;
    localtime_r(&tt, &tmv);
    strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", &tmv);
    std::string bak = bakDir + "/PluginManager.nro.before-v" PM_VERSION "-" + ts;
    for (int n = 2; fileExists(bak) && n < 1000; n++)
        bak = bakDir + "/PluginManager.nro.before-v" PM_VERSION "-" + ts + "-" + std::to_string(n);
    if (fileExists(self) && !copyFileAtomic(self, bak)) {
        remove(newPath.c_str());
        jobFail(0, "backup PluginManager.nro failed");
        return;
    }
    remove(self.c_str());
    bool ok = (rename(newPath.c_str(), self.c_str()) == 0);
    if (!ok) {
        ok = copyFileAtomic(newPath, self);
        if (ok) remove(newPath.c_str());
    }
    if (!ok) { jobFail(0, "replace PluginManager.nro failed"); return; }
    g_job.installMsg = g_job.ver;
    if (!g_job.sha256.empty()) g_job.installMsg += " (sha256 " + shortSha(g_job.sha256) + ")";
    g_job.phase.store(BG_DONE_OK, std::memory_order_release);
}

static void jobEntry(void* arg)
{
    (void)arg;
    if (g_job.jobKind == JOB_FIX) { runFixJob(); return; }
    if (g_job.jobKind == JOB_SELFUPD) { runSelfUpdJob(); return; }
    int di = g_job.dbIndex;
    if (di < 0 || di >= kDbCount) { jobFail(0, "bad index"); return; }
    const DbEntry& e = kDb[di];
    NetCallbacks cb;
    cb.progress = jobProgressCb;
    cb.cancelled = jobCancelCb;
    cb.route = jobRouteCb;
    cb.user = nullptr;

    std::string filePath = g_job.dlPath;
    std::string assetName = g_job.assetName;

    if (!g_job.fromCache) {
        if (g_job.cancel.load(std::memory_order_acquire)) { g_job.phase.store(BG_IDLE); return; }
        ReleaseInfo ri;
        if (!netFetchLatest(e.repo, &ri, &cb)) {
            if (g_job.cancel.load() || ri.err == "cancelled") { g_job.phase.store(BG_IDLE); return; }
            jobFail(1, ri.err.empty() ? std::string("network failed") : ri.err);
            return;
        }
        g_job.ver = ri.tag.empty() ? (e.latest ? std::string(e.latest) : std::string()) : ri.tag;
        g_job.source = ri.source;

        AssetInfo a;
        if (!pickAsset(e, ri, &a)) { jobFail(2, "no asset"); return; }
        g_job.assetName = a.name;
        g_job.assetUrl = a.url;
        assetName = a.name;

        std::string dir = cacheDirOf(di);
        mkdirP(dir);
        // 3.6 P0-1：优先用 API digest，其次下载 <asset>.sha256 资产校验；上游没有则下载后记录本地 SHA-256
        std::string expectedSha, shaErr;
        if (!fetchExpectedSha(ri, a, dir, &cb, &expectedSha, &shaErr)) {
            jobFail(0, shaErr.empty() ? std::string("sha256 asset failed") : shaErr);
            return;
        }
        g_job.expectedSha256 = expectedSha;
        g_job.sha256.clear();
        std::string path = dir + "/" + a.name;
        bool cachedOk = false;
        if (fileExists(path)) {
            long long sz = fileSize(path);
            if (sz > 0 && (a.size == 0 || (unsigned long long)sz == a.size)) {
                std::string cachedSha;
                if (coreSha256File(path, &cachedSha) && (expectedSha.empty() || coreLower(cachedSha) == coreLower(expectedSha))) {
                    cachedOk = true;
                    g_job.sha256 = cachedSha;
                } else {
                    remove(path.c_str());   // 缓存内容与期望摘要不符：删除后重新下载
                }
            } else {
                remove(path.c_str());
            }
        }
        filePath = path;
        g_job.dlPath = path;

        if (!cachedOk) {
            g_job.now.store(0);
            g_job.total.store((size_t)a.size);
            g_job.phase.store(BG_DOWNLOAD, std::memory_order_release);
            std::string srcLine, derr, actualSha;
            if (!netDownload(a.url, path, a.size, &cb, &srcLine, &derr, &actualSha)) {
                if (g_job.cancel.load() || derr == "cancelled") {
                    remove((path + ".part").c_str());
                    g_job.phase.store(BG_IDLE);
                    return;
                }
                jobFail(0, derr.empty() ? std::string("download failed") : derr);
                return;
            }
            g_job.sha256 = actualSha;
            if (!expectedSha.empty() && coreLower(actualSha) != coreLower(expectedSha)) {
                remove(path.c_str());
                remove((path + ".part").c_str());
                jobFail(0, "sha256 mismatch");
                return;
            }
            g_job.source = srcLine;
            long long sz = fileSize(path);
            g_job.dlSize = sz > 0 ? (unsigned long long)sz : a.size;
        } else {
            long long sz = fileSize(path);
            g_job.dlSize = sz > 0 ? (unsigned long long)sz : a.size;
        }

        writeCacheMeta(di, a.name, g_job.ver, g_job.dlSize, g_job.source, g_job.sha256);
        g_job.now.store((size_t)g_job.dlSize);
        if (g_job.total.load() == 0 || g_job.total.load() > (size_t)g_job.dlSize)
            g_job.total.store((size_t)g_job.dlSize);
        g_job.phase.store(BG_WAIT, std::memory_order_release);

        // 等待主线程决定：1=安装 2=稍后；cancel 则保留已下载缓存直接退出
        while (!g_job.cancel.load(std::memory_order_acquire) &&
               g_job.decide.load(std::memory_order_acquire) == 0) {
            svcSleepThread(50000000LL);   // 50ms
        }
        if (g_job.cancel.load(std::memory_order_acquire) ||
            g_job.decide.load(std::memory_order_acquire) != 1) {
            g_job.phase.store(BG_IDLE, std::memory_order_release);
            return;
        }
    } else {
        if (g_job.assetName.empty() || g_job.dlPath.empty()) { jobFail(0, "cache missing"); return; }
        filePath = g_job.dlPath;
        assetName = g_job.assetName;
        if (g_job.sha256.empty()) {
            std::string h;
            if (coreSha256File(filePath, &h)) g_job.sha256 = h;
        }
    }

    g_job.phase.store(BG_INSTALL, std::memory_order_release);
    g_job.now.store(0);
    g_job.total.store(0);

    std::string detail;
    bool ok = installFromFile(di, filePath, assetName, &detail);
    if (ok) {
        if (!g_job.sha256.empty()) detail += ", sha256 " + shortSha(g_job.sha256);
        if (!g_job.expectedSha256.empty()) detail += " (verified)";
        cleanCache(di);   // 安装成功后删除缓存与 meta（备份由 installFromFile 负责）
        g_job.installMsg = detail;
        g_job.phase.store(BG_DONE_OK, std::memory_order_release);
    } else {
        jobFail(0, detail.empty() ? std::string("install failed") : detail);
    }
}

static void jobReapThread()
{
    if (!g_jobThreadRunning) return;
    threadWaitForExit(&g_jobThread);
    threadClose(&g_jobThread);
    g_jobThreadRunning = false;
}

// 主线程每帧调用：处理状态迁移、回收线程、弹完成框 / toast
static void pollJobCore()
{
    if (g_jobErrT > 0) g_jobErrT--;
    if (!g_jobThreadRunning) return;
    int ph = g_job.phase.load(std::memory_order_acquire);
    bool isFix = (g_job.jobKind == JOB_FIX);
    bool isSelf = (g_job.jobKind == JOB_SELFUPD);
    if (ph == BG_WAIT && !isFix && !isSelf && !g_jobDialog) {
        g_jobDialog = true;
        g_waitDialog = false;
        g_detailKind = 0;
        g_confirmReboot = false;
    }
    if (ph == BG_DONE_OK) {
        jobReapThread();
        g_jobDialog = false;
        if (isSelf) {
            std::string msg = std::string(L(S_SELFUPD_DONE));
            if (!g_job.installMsg.empty()) msg = std::string(L(S_SELFUPD_DONE)) + "  v" + g_job.installMsg;
            toast(msg);
            g_job.jobKind = JOB_INSTALL;
            g_job.fixAct = FIX_NONE;
            g_job.phase.store(BG_IDLE, std::memory_order_release);
            return;
        }
        scanCard();
        enqueueShaMissing();   // 3.6.1：新装/修复后的文件补进指纹队列
        std::string msg = isFix ? std::string(L(S_FIX_DONE)) : std::string(L(S_INSTALL_OK));
        if (!g_job.installMsg.empty()) msg += " (" + g_job.installMsg + ")";
        toast(msg);
        g_job.jobKind = JOB_INSTALL;
        g_job.fixAct = FIX_NONE;
        g_job.phase.store(BG_IDLE, std::memory_order_release);
        if (isFix) { runDiag(); g_diagDone = true; }
    } else if (ph == BG_DONE_FAIL) {
        jobReapThread();
        g_jobDialog = false;
        std::string et = jobErrorText();
        g_jobErrName = g_job.name;
        g_jobErrText = et;
        g_jobErrT = 420;   // 约 7 秒
        const char* failPrefix = isSelf ? L(S_SELFUPD_FAIL) : (isFix ? L(S_FIX_FAIL) : L(S_INSTALL_FAIL));
        toast(std::string(failPrefix) + "  " + g_job.name + ": " + et);
        g_job.jobKind = JOB_INSTALL;
        g_job.fixAct = FIX_NONE;
        g_job.phase.store(BG_IDLE, std::memory_order_release);
    } else if (ph == BG_IDLE) {
        jobReapThread();
        g_jobDialog = false;
    }
}

static bool waitPoolContains(int di);
static void ensureDepsQueued(int di);

static void startInstallNow(int di, bool fromCache)
{
    if (di < 0 || di >= kDbCount) return;
    ensureDepsQueued(di);   // 3.5：覆盖菜单类插件先把缺失的 nx-ovlloader / SaltyNX 等依赖排进队列
    const DbEntry& e = kDb[di];

    if (jobIsActive()) {
        // 已有任务在跑：加入等待池（FIFO），当前任务结束后自动开始
        if (waitPoolContains(di) || (g_job.jobKind == JOB_INSTALL && g_job.dbIndex == di)) {
            toast(std::string(L(S_WAIT_DUP)) + "  " + (e.name ? e.name : ""));
            return;
        }
        WaitItem w;
        w.dbIndex = di;
        w.fromCache = fromCache;
        w.name = e.name ? e.name : "";
        w.ver = e.latest ? e.latest : "";
        g_waitPool.push_back(w);
        toast(std::string(L(S_WAIT_ADDED)) + " (" + std::to_string((int)g_waitPool.size()) + ")  " + w.name);
        return;
    }
    if (g_jobThreadRunning) {
        pollJobCore();   // 回收刚结束的线程
        if (g_jobThreadRunning) return;
    }
    stopUpdThreadAndJoin();

    CacheInfo ci;
    if (fromCache) {
        if (!readCache(di, &ci)) { toast(L(S_NO_CACHE)); return; }
        g_job.fromCache = true;
        g_job.assetName = ci.asset;
        g_job.dlPath = ci.path;
        g_job.ver = ci.ver;
        g_job.source = ci.source;
        g_job.dlSize = ci.size;
        g_job.sha256 = ci.sha256;
        g_job.expectedSha256.clear();
        g_job.sidecarName.clear(); g_job.sidecarUrl.clear(); g_job.sidecarSize = 0;
    } else {
        if (!e.repo || !e.repo[0]) {
            toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + ": " + L(S_NOENTRY));
            return;
        }
        if (!netInit()) { toast(L(S_NETFAIL)); return; }
        g_job.fromCache = false;
        g_job.assetName.clear();
        g_job.dlPath.clear();
        g_job.ver.clear();
        g_job.source.clear();
        g_job.dlSize = 0;
        g_job.sha256.clear();
        g_job.expectedSha256.clear();
        g_job.sidecarName.clear(); g_job.sidecarUrl.clear(); g_job.sidecarSize = 0;
    }

    g_job.dbIndex = di;
    g_job.name = e.name ? e.name : "";
    if (g_job.ver.empty() && e.latest) g_job.ver = e.latest;
    g_job.err.clear();
    g_job.errCode = 0;
    g_job.installMsg.clear();
    g_job.now.store(0);
    g_job.total.store(0);
    g_job.cancel.store(false);
    g_job.decide.store(0);
    g_job.routeIdx.store(-1, std::memory_order_release);
    g_jobDialog = false;
    g_jobErrT = 0;
    g_job.phase.store(fromCache ? BG_INSTALL : BG_FETCH, std::memory_order_release);

    // 立刻关闭详情层，主界面恢复可操作
    g_detailKind = 0;
    g_confirmReboot = false;

    Result rc = threadCreate(&g_jobThread, jobEntry, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) {
        g_job.phase.store(BG_IDLE);
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + g_job.name + ": thread create failed");
        return;
    }
    rc = threadStart(&g_jobThread);
    if (R_FAILED(rc)) {
        threadClose(&g_jobThread);
        g_job.phase.store(BG_IDLE);
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + g_job.name + ": thread start failed");
        return;
    }
    g_jobThreadRunning = true;
    toast(fromCache ? L(S_INSTALLING) : L(S_BG_STARTED));
}

static bool waitPoolContains(int di)
{
    for (size_t i = 0; i < g_waitPool.size(); i++)
        if (g_waitPool[i].dbIndex == di) return true;
    return false;
}

static void buildInstalledSnapshot(std::vector<bool>* installed)
{
    installed->assign((size_t)kDbCount, false);
    for (size_t i = 0; i < g_inst.size(); i++)
        if (g_inst[i].db >= 0 && g_inst[i].db < kDbCount) (*installed)[g_inst[i].db] = true;
}

// 3.5：依赖前置——安装某插件前，把未安装且在等待池/当前任务里都没有的依赖先排进去
static void ensureDepsQueued(int di)
{
    static bool inEnsure = false;
    if (inEnsure) return;
    if (di < 0 || di >= kDbCount) return;
    std::vector<bool> installed;
    buildInstalledSnapshot(&installed);
    std::vector<int> deps = presetDepPlan(di, installed);
    if (deps.empty()) return;
    inEnsure = true;
    int added = 0;
    for (size_t i = 0; i < deps.size(); i++) {
        int dd = deps[i];
        if (waitPoolContains(dd)) continue;
        if (jobIsActive() && g_job.jobKind == JOB_INSTALL && g_job.dbIndex == dd) continue;
        CacheInfo ci;
        startInstallNow(dd, readCache(dd, &ci));
        added++;
    }
    inEnsure = false;
    if (added > 0) toast(std::string(L(S_PRESET_DEPS)) + ": +" + std::to_string(added));
}

// 3.5：一键套餐——把套餐里未安装的插件（连同缺失依赖）按顺序排进下载队列
static void presetApply(int idx)
{
    if (idx < 0 || idx >= kPresetCount) return;
    std::vector<bool> installed;
    buildInstalledSnapshot(&installed);
    std::vector<int> plan = presetPlan(idx, installed);
    g_presetDialog = false;
    if (plan.empty()) { toast(L(S_PRESET_NONE)); return; }
    int added = 0, skipped = 0;
    bool needNet = false;
    for (size_t i = 0; i < plan.size(); i++) {
        int di = plan[i];
        if (compatStatusForKey(kDb[di].key) == COMPAT_BAD) { skipped++; continue; }
        CacheInfo ci;
        bool fc = readCache(di, &ci);
        if (!fc) needNet = true;
    }
    if (needNet && !netInit()) { toast(L(S_NETFAIL)); return; }
    for (size_t i = 0; i < plan.size(); i++) {
        int di = plan[i];
        if (compatStatusForKey(kDb[di].key) == COMPAT_BAD) continue;
        bool dup = waitPoolContains(di) ||
                   (jobIsActive() && g_job.jobKind == JOB_INSTALL && g_job.dbIndex == di);
        if (dup) continue;
        CacheInfo ci;
        startInstallNow(di, readCache(di, &ci));
        added++;
    }
    if (added == 0) toast(L(S_PRESET_NONE));
    else {
        std::string msg = std::string(L(S_PRESET_ADDED)) + ": " + std::to_string(added);
        if (skipped > 0) msg += std::string("  ·  ") + L(S_COMPAT_BAD) + " " + std::to_string(skipped);
        toast(msg);
    }
}

// 3.5：一键全部更新——已安装页按 Y，把所有可更新插件排进等待池
static void updateAllInstalled()
{
    if (g_updRunning.load()) { toast(L(S_CHECKING)); return; }   // 检查未完成时别误报「已是最新」
    std::vector<int> targets;
    for (size_t i = 0; i < g_inst.size(); i++) {
        const Item& it = g_inst[i];
        if (it.db < 0 || it.verdict != VER_UPDATE) continue;
        if (compatStatusForKey(kDb[it.db].key) == COMPAT_BAD) continue;
        bool dup = waitPoolContains(it.db) ||
                   (jobIsActive() && g_job.jobKind == JOB_INSTALL && g_job.dbIndex == it.db);
        if (dup) continue;
        targets.push_back(it.db);
    }
    if (targets.empty()) { toast(L(S_UPD_ALL_NONE)); return; }
    bool needNet = false;
    for (size_t i = 0; i < targets.size(); i++) {
        CacheInfo ci;
        if (!readCache(targets[i], &ci)) { needNet = true; break; }
    }
    if (needNet && !netInit()) { toast(L(S_NETFAIL)); return; }
    int added = 0;
    for (size_t i = 0; i < targets.size(); i++) {
        CacheInfo ci;
        bool fc = readCache(targets[i], &ci);
        startInstallNow(targets[i], fc);
        added++;
    }
    toast(std::string(L(S_UPD_ALL_QUEUED)) + " (" + std::to_string(added) + ")");
}

// 等待池驱动：当前没有活动任务时，从队首取一个开始安装/下载；若该项直接失败（缓存缺失等）继续取下一个
static void waitPoolPump()
{
    static bool inPump = false;
    if (inPump) return;
    inPump = true;
    while (!g_waitPool.empty() && !jobIsActive() && !g_jobThreadRunning) {
        WaitItem w = g_waitPool.front();
        g_waitPool.erase(g_waitPool.begin());
        if (g_waitSel >= (int)g_waitPool.size()) g_waitSel = g_waitPool.empty() ? 0 : (int)g_waitPool.size() - 1;
        if (g_waitSel < 0) g_waitSel = 0;
        startInstallNow(w.dbIndex, w.fromCache);
        if (jobIsActive() || g_jobThreadRunning) break;
    }
    inPump = false;
}

// 主线程每帧调用：状态迁移 / 回收线程，并驱动等待池自动开始下一个
static void pollJob()
{
    pollJobCore();
    waitPoolPump();
}

// 安装前拦截：不适配 / 注意 / 未验证先弹确认框（默认取消）；明确不适配需用户手动选「仍要下载」二次确认
static void startInstall(int di, bool fromCache)
{
    if (di < 0 || di >= kDbCount) return;
    CompatStatus st = compatStatusForKey(kDb[di].key);
    if (st != COMPAT_OK) {
        g_compatConfirm = true;
        g_compatSel = 0;             // 默认选中取消
        g_compatDi = di;
        g_compatFromCache = fromCache;
        g_detailKind = 0;
        return;
    }
    startInstallNow(di, fromCache);
}

static void startFix(int act)
{
    if (act == FIX_NONE) return;
    if (jobIsActive()) {
        toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
        return;
    }
    if (g_jobThreadRunning) {
        pollJobCore();
        if (g_jobThreadRunning) return;
    }
    stopUpdThreadAndJoin();
    const char* nm = "fix";
    if (act == FIX_HBL) nm = "hbl.nsp / hbmenu.nro";
    else if (act == FIX_FUSEE) nm = "fusee.bin";
    else if (act == FIX_PATCH) nm = "exefs_patches";
    else if (act == FIX_CLEAN) nm = "dl / cache";
    else if (act == FIX_BOOT) nm = "reboot_payload.bin";
    else if (act == FIX_CRASH) nm = "crash reports";
    else if (act == FIX_EMPTYDIR) nm = "empty dirs";

    g_job.jobKind = JOB_FIX;
    g_job.fixAct = act;
    g_job.dbIndex = -1;
    g_job.fromCache = false;
    g_job.name = nm;
    g_job.ver.clear();
    g_job.assetName.clear();
    g_job.assetUrl.clear();
    g_job.dlPath.clear();
    g_job.source.clear();
    g_job.err.clear();
    g_job.errCode = 0;
    g_job.installMsg.clear();
    g_job.dlSize = 0;
    g_job.sha256.clear();
    g_job.expectedSha256.clear();
    g_job.sidecarName.clear(); g_job.sidecarUrl.clear(); g_job.sidecarSize = 0;
    g_job.now.store(0);
    g_job.total.store(0);
    g_job.cancel.store(false);
    g_job.decide.store(0);
    g_job.routeIdx.store(-1, std::memory_order_release);
    g_jobDialog = false;
    g_jobErrT = 0;
    g_job.phase.store(BG_FETCH, std::memory_order_release);

    g_detailKind = 0;
    g_confirmReboot = false;
    g_confirmEmpty = false;
    g_umsDialog = false;
    g_compatConfirm = false;

    Result rc = threadCreate(&g_jobThread, jobEntry, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) {
        g_job.phase.store(BG_IDLE);
        g_job.jobKind = JOB_INSTALL;
        toast(std::string(L(S_FIX_FAIL)) + ": thread create failed");
        return;
    }
    rc = threadStart(&g_jobThread);
    if (R_FAILED(rc)) {
        threadClose(&g_jobThread);
        g_job.phase.store(BG_IDLE);
        g_job.jobKind = JOB_INSTALL;
        toast(std::string(L(S_FIX_FAIL)) + ": thread start failed");
        return;
    }
    g_jobThreadRunning = true;
    toast(L(S_FIX_RUN));
}

// 退出 / 离开应用：设置 cancel 让 curl 中止，等线程回收（最多等 curl 超时）
static void cancelJobAndJoin()
{
    if (!g_jobThreadRunning) return;
    g_job.cancel.store(true, std::memory_order_release);
    g_job.decide.store(2, std::memory_order_release);
    g_jobDialog = false;
    jobReapThread();
    g_job.phase.store(BG_IDLE, std::memory_order_release);
}

// 自我更新：下载最新 PluginManager.nro 并替换自身文件
static void startSelfUpdate()
{
    if (g_appUpdateVer.empty()) { toast(L(S_APP_UP_TO_DATE)); return; }
    if (g_jobThreadRunning) {
        toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
        return;
    }
    if (g_appUpdateAssetUrl.empty()) { toast(std::string(L(S_SELFUPD_FAIL)) + "  (no asset)"); return; }
    stopUpdThreadAndJoin();
    g_job.jobKind = JOB_SELFUPD;
    g_job.fixAct = FIX_NONE;
    g_job.dbIndex = -1;
    g_job.fromCache = false;
    g_job.name = "PluginManager";
    g_job.ver = g_appUpdateVer;
    g_job.assetName = "PluginManager.nro";
    g_job.assetUrl = g_appUpdateAssetUrl;
    g_job.assetSize = g_appUpdateAssetSize;
    g_job.expectedSha256 = g_appUpdateAssetSha256;
    g_job.sha256.clear();
    g_job.sidecarName = g_appUpdateSidecarName;
    g_job.sidecarUrl = g_appUpdateSidecarUrl;
    g_job.sidecarSize = g_appUpdateSidecarSize;
    g_job.dlPath = std::string(ROOT) + "/switch/PluginManager.nro.new";
    g_job.source.clear();
    g_job.err.clear();
    g_job.errCode = 0;
    g_job.installMsg.clear();
    g_job.dlSize = 0;
    g_job.now.store(0);
    g_job.total.store((size_t)g_appUpdateAssetSize);
    g_job.cancel.store(false);
    g_job.decide.store(0);
    g_job.routeIdx.store(-1, std::memory_order_release);
    g_jobDialog = false;
    g_jobErrT = 0;
    g_waitDialog = false;
    g_detailKind = 0;
    g_confirmReboot = false;
    g_umsDialog = false;
    g_compatConfirm = false;
    g_selfUpdDialog = false;
    g_job.phase.store(BG_DOWNLOAD, std::memory_order_release);

    Result rc = threadCreate(&g_jobThread, jobEntry, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) {
        g_job.phase.store(BG_IDLE);
        g_job.jobKind = JOB_INSTALL;
        toast(std::string(L(S_SELFUPD_FAIL)) + ": thread create failed");
        return;
    }
    rc = threadStart(&g_jobThread);
    if (R_FAILED(rc)) {
        threadClose(&g_jobThread);
        g_job.phase.store(BG_IDLE);
        g_job.jobKind = JOB_INSTALL;
        toast(std::string(L(S_SELFUPD_FAIL)) + ": thread start failed");
        return;
    }
    g_jobThreadRunning = true;
    toast(std::string(L(S_SELFUPD_AVAIL)) + " v" + g_appUpdateVer + "  ·  " + L(S_BG_STARTED));
}

// ------------------------------------------------------------------ 诊断
static void scanNcaDir(const std::string& dir, const std::string& base, int* cnt, long long* bytes, int* zero,
                       std::vector<std::string>* zeroList)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { scanNcaDir(p, base, cnt, bytes, zero, zeroList); continue; }
        if (!endsWith(e->d_name, ".nca")) continue;
        (*cnt)++;
        *bytes += (long long)st.st_size;
        if (st.st_size == 0) {
            (*zero)++;
            if (zeroList && zeroList->size() < 64) {
                std::string rel = p;
                if (p.size() > base.size() + 1 && p.compare(0, base.size(), base) == 0) rel = p.substr(base.size() + 1);
                zeroList->push_back(rel);
            }
        }
    }
    closedir(d);
}

static long newestMTimeIn(const std::string& dir)
{
    long best = 0;
    std::vector<std::string> fl = listDir(dir);
    for (size_t i = 0; i < fl.size(); i++) {
        long t = fileMTime(dir + "/" + fl[i]);
        if (t > best) best = t;
    }
    return best;
}

static bool bootPayloadSourceExists()
{
    std::string R = ROOT;
    const char* names[] = {
        "/hekate_ctcaer_6.5.6.bin", "/hekate.bin", "/payload.bin",
        "/bootloader/payloads/hekate.bin", "/bootloader/payloads/hekate_ctcaer_6.5.6.bin",
        "/payloads/hekate.bin", "/bootloader/update.bin"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (payloadSizeOk(fileSize(R + names[i]))) return true;
    }
    std::vector<std::string> fl = listDir(R + "/");
    for (size_t i = 0; i < fl.size(); i++) {
        std::string f = toLower(fl[i]);
        if (f.size() > 7 && f.compare(0, 6, "hekate") == 0 && endsWith(f, ".bin") &&
            payloadSizeOk(fileSize(R + "/" + fl[i]))) return true;
    }
    return false;
}

static void runDiag()
{
    g_diag.clear();
    g_zeroNcas.clear();
    std::string R = ROOT;

    long p3  = fileMTime(R + "/atmosphere/package3");
    long fus = fileMTime(R + "/bootloader/payloads/fusee.bin");
    long hbl = fileMTime(R + "/atmosphere/hbl.nsp");
    long hbm = fileMTime(R + "/hbmenu.nro");

    std::vector<std::string> cleanList;

    // 1 主包
    {
        Diag d; d.title = S_D_PKG; d.advice = -1; d.fix = FIX_NONE;
        if (p3 <= 0) { d.level = 2; d.detail = "atmosphere/package3 缺失"; d.advice = S_A_PKG; }
        else { d.level = 0; d.detail = "package3  " + fmtDate(p3) + "   固件 " + g_fw; }
        g_diag.push_back(d);
    }

    // 2 fusee.bin
    {
        Diag d; d.title = S_D_FUSEE; d.advice = -1; d.fix = FIX_NONE;
        long diff = (fus > 0 && p3 > 0) ? labs(fus - p3) / 86400 : 0;
        if (fus <= 0) {
            d.level = 1; d.detail = "bootloader/payloads/fusee.bin 缺失";
            d.advice = S_A_FUSEE; d.fix = FIX_FUSEE;
        } else if (diff > 7) {
            d.level = 1;
            char b[160];
            snprintf(b, sizeof(b), "fusee %s   主包 %s   差 %ld 天", fmtDate(fus).c_str(), fmtDate(p3).c_str(), diff);
            d.detail = b; d.advice = S_A_FUSEE; d.fix = FIX_FUSEE;
        } else { d.level = 0; d.detail = "fusee " + fmtDate(fus); }
        g_diag.push_back(d);
    }

    // 3 hbl.nsp / hbmenu.nro
    {
        Diag d; d.title = S_D_HBL; d.advice = -1; d.fix = FIX_NONE;
        if (hbl <= 0 || hbm <= 0) {
            d.level = 2;
            d.detail = "hbl.nsp " + fmtDate(hbl) + "   hbmenu.nro " + fmtDate(hbm);
            d.advice = S_A_HBL; d.fix = FIX_HBL;
        } else {
            long oldest = hbl < hbm ? hbl : hbm;
            long days = p3 > 0 ? (p3 - oldest) / 86400 : 0;
            if (days > 60) {
                d.level = 2;
                char b[192];
                snprintf(b, sizeof(b), "hbl.nsp %s   hbmenu.nro %s   比主包旧 %ld 天", fmtDate(hbl).c_str(), fmtDate(hbm).c_str(), days);
                d.detail = b; d.advice = S_A_HBL; d.fix = FIX_HBL;
            } else {
                d.level = 0;
                d.detail = "hbl.nsp " + fmtDate(hbl) + "   hbmenu.nro " + fmtDate(hbm) + "   与主包同代";
            }
        }
        g_diag.push_back(d);
    }

    // 4 exefs_patches（仅当已装 sys-patch 时才给「一键停用旧补丁目录」按钮，否则只给搜索提示）
    {
        Diag d; d.title = S_D_PATCH; d.advice = -1; d.fix = FIX_NONE;
        long np = newestMTimeIn(R + "/atmosphere/exefs_patches");
        int sysDi = dbFind("420000000000000B");
        Item* sysp = (sysDi >= 0) ? installedByDb(sysDi) : nullptr;
        if (np <= 0) { d.level = 1; d.detail = "atmosphere/exefs_patches 目录缺失或为空"; d.advice = S_A_PATCH; }
        else if (p3 > 0 && (p3 - np) / 86400 > 60) {
            d.level = 1;
            char b[128];
            snprintf(b, sizeof(b), "补丁 %s   比主包旧 %ld 天", fmtDate(np).c_str(), (p3 - np) / 86400);
            d.detail = b; d.advice = S_A_PATCH;
        } else { d.level = 0; d.detail = "补丁日期 " + fmtDate(np); }
        if (d.advice == S_A_PATCH) {
            if (sysp) {
                d.fix = FIX_PATCH;
                if (dirExists(R + "/atmosphere/exefs_patches")) { }
                else d.fix = FIX_NONE;   // 目录本身不存在则无可停用项，只给提示
            }
        }
        g_diag.push_back(d);
    }

    // 5 引导准备：reboot_payload.bin + bootwait=15
    {
        Diag d; d.title = S_D_BOOT; d.advice = -1; d.fix = FIX_NONE;
        long long psz = fileSize(R + "/atmosphere/reboot_payload.bin");
        std::string ini = readFileSmall(R + "/bootloader/hekate_ipl.ini", 16384);
        std::string bw = iniValue(ini, "bootwait");
        bool payloadOk = payloadSizeOk(psz);
        bool waitOk = (bw == "15");
        if (payloadOk && waitOk) {
            d.level = 0;
            d.detail = "reboot_payload.bin " + fmtDate(fileMTime(R + "/atmosphere/reboot_payload.bin")) + "   bootwait=15";
        } else {
            d.level = 1;
            std::string det;
            if (!payloadOk) det = "atmosphere/reboot_payload.bin 缺失或大小异常";
            else det = "bootloader/hekate_ipl.ini bootwait=" + (bw.empty() ? std::string("(未设置)") : bw);
            if (!payloadOk && !waitOk) det += "；bootwait=" + (bw.empty() ? std::string("(未设置)") : bw);
            d.detail = det;
            d.advice = S_A_BOOT;
            if (bootPayloadSourceExists()) d.fix = FIX_BOOT;
            else d.extra = (g_lang == LNG_EN) ? "No hekate payload found on the SD root (hekate*.bin / payload.bin); copy one first."
                           : (g_lang == LNG_RU) ? "На SD нет payload hekate (hekate*.bin / payload.bin); сначала скопируйте его."
                                                : "SD 根目录未找到可用的 hekate payload（hekate*.bin / payload.bin），请先拷入一个。";
        }
        g_diag.push_back(d);
    }

    // 6 系统模块
    {
        Diag d; d.title = S_D_MODS; d.advice = -1; d.fix = FIX_NONE;
        int on = 0, off = 0;
        for (size_t i = 0; i < g_inst.size(); i++) {
            if (g_inst[i].kind != KIND_SYS) continue;
            if (g_inst[i].enabled) on++; else off++;
        }
        d.level = 0;
        char b[128];
        snprintf(b, sizeof(b), "%d 个模块   启用 %d / 停用 %d", on + off, on, off);
        d.detail = b;
        g_diag.push_back(d);
    }

    // 7 NCA（依次探测 emuMMC SD00/SD01/SD02，最后退回真实 NAND）
    {
        Diag d; d.title = S_D_NCA; d.advice = -1; d.fix = FIX_NONE;
        std::string base;
        const char* emus[3] = { "/emuMMC/SD00", "/emuMMC/SD01", "/emuMMC/SD02" };
        for (int i = 0; i < 3; i++) {
            if (fileExists(R + emus[i])) {
                base = R + emus[i] + "/Nintendo/Contents/registered";
                break;
            }
        }
        if (base.empty()) base = R + "/Nintendo/Contents/registered";
        int cnt = 0, zero = 0;
        long long bytes = 0;
        scanNcaDir(base, base, &cnt, &bytes, &zero, &g_zeroNcas);
        if (cnt == 0) {
            d.level = 1;
            d.detail = "未找到 " + base.substr(5) + "（emuMMC 未挂载？）";
        } else {
            char b[192];
            snprintf(b, sizeof(b), "%d 个 NCA   共 %.1f GB   0 字节 %d 个", cnt, (double)bytes / 1073741824.0, zero);
            d.detail = b;
            if (zero > 0) {
                d.level = 2; d.advice = S_A_NCA;
                std::string lst = (g_lang == LNG_EN) ? "Affected files:\n" : (g_lang == LNG_RU) ? "Затронутые файлы:\n" : "受影响文件：\n";
                for (size_t i = 0; i < g_zeroNcas.size() && i < 6; i++) lst += "  " + g_zeroNcas[i] + "\n";
                if (g_zeroNcas.size() > 6) lst += "  ...\n";
                d.extra = lst;
            } else d.level = 0;
        }
        g_diag.push_back(d);
    }

    // 8 剩余空间（同时收集可清理残留清单）
    {
        Diag d; d.title = S_D_FREE; d.advice = -1; d.fix = FIX_NONE;
        unsigned long long cleanBytes = 0;
        std::string pbase = std::string(ROOT) + "/switch/PluginManager";
        collectCleanables(dlStageDir(), true, &cleanList, &cleanBytes);
        collectCleanables(pbase + "/dl", true, &cleanList, &cleanBytes);
        collectCleanables(pbase + "/cache", false, &cleanList, &cleanBytes);
        struct statvfs sv;
        if (statvfs((R + "/").c_str(), &sv) == 0 && sv.f_blocks > 0) {
            double totalGb = (double)sv.f_blocks * (double)sv.f_frsize / 1073741824.0;
            double freeGb  = (double)sv.f_bavail * (double)sv.f_frsize / 1073741824.0;
            char b[160];
            snprintf(b, sizeof(b), "剩余 %.1f GB / 总 %.1f GB   可清理 %d 项 (%s)", freeGb, totalGb,
                     (int)cleanList.size(), fmtKB(cleanBytes).c_str());
            d.detail = b;
            if (freeGb < 2.0) {
                d.level = 1; d.advice = S_A_FREE;
                if (!cleanList.empty()) d.fix = FIX_CLEAN;
            } else d.level = 0;
            if (!cleanList.empty()) {
                std::string lst = (g_lang == LNG_EN) ? "Cleanable leftovers (X cleans them):\n"
                                 : (g_lang == LNG_RU) ? "Что можно очистить (X очистит):\n" : "可清理项（按 X 一键清理）：\n";
                for (size_t i = 0; i < cleanList.size() && i < 6; i++) {
                    std::string rel = cleanList[i];
                    if (rel.compare(0, pbase.size(), pbase) == 0) rel = "switch/PluginManager" + rel.substr(pbase.size());
                    lst += "  " + rel + "\n";
                }
                if (cleanList.size() > 6) lst += "  ...\n";
                d.extra = lst;
                // 让 0 字节 NCA 项也共享同一清理按钮
                for (size_t i = 0; i < g_diag.size(); i++) if (g_diag[i].title == S_D_NCA && g_diag[i].advice == S_A_NCA) g_diag[i].fix = FIX_CLEAN;
            }
        } else { d.level = 1; d.detail = "读取 SD 卡剩余空间失败"; }
        g_diag.push_back(d);
    }

    // 8.5 空文件夹（3.7.2）：SD 卡根目录一级 + switch 下，深度≤3，白名单保护
    {
        EdScanResult eds = edScan(ROOT, 3);
        g_emptyHits = (int)eds.dirs.size();
        if (!eds.dirs.empty()) {
            Diag d; d.title = S_D_EMPTYDIR; d.advice = S_A_EMPTYDIR; d.fix = FIX_EMPTYDIR; d.level = 0;
            d.detail = std::to_string((int)eds.dirs.size()) + " 个空文件夹   深度≤3   白名单跳过 " +
                       std::to_string(eds.guarded) + " 个   访问 " + std::to_string(eds.scanned) + " 个目录";
            std::string lst = (g_lang == LNG_EN) ? "Will be removed by A:\n"
                            : (g_lang == LNG_RU) ? "Будет удалено по A:\n" : "按 A 将删除：\n";
            std::string rootPfx = std::string(ROOT);
            for (size_t i = 0; i < eds.dirs.size() && i < 6; i++) {
                std::string rel = eds.dirs[i].path;
                if (rel.compare(0, rootPfx.size(), rootPfx) == 0) rel = rel.substr(rootPfx.size());
                lst += "  " + rel + "\n";
            }
            if (eds.dirs.size() > 6) lst += "  ...\n";
            lst += (g_lang == LNG_EN) ? "Non-empty / hidden / structural dirs are never touched.\n"
                 : (g_lang == LNG_RU) ? "Непустые, скрытые и структурные каталоги не затрагиваются.\n"
                                      : "非空目录、隐藏目录与结构目录一律不碰。\n";
            d.extra = lst;
            g_diag.push_back(d);
        }
    }

    // 9 DNS
    {
        Diag d; d.title = S_D_DNS; d.advice = -1; d.fix = FIX_NONE;
        const char* paths[2] = { "/atmosphere/logs/dns_mitm_startup.log", "/atmosphere/dns_mitm_startup.log" };
        int rules = -1;
        for (int i = 0; i < 2 && rules < 0; i++) {
            std::string s = readFileSmall(R + paths[i], 128 * 1024);
            if (s.empty()) continue;
            rules = 0;
            size_t p = 0;
            while ((p = s.find("127.0.0.1", p)) != std::string::npos) { rules++; p += 9; }
        }
        if (rules < 0) { d.level = 1; d.detail = "未找到 dns_mitm_startup.log"; }
        else {
            char b[96];
            snprintf(b, sizeof(b), "%d 条规则指向 127.0.0.1", rules);
            d.detail = b;
            d.level = 0;
        }
        g_diag.push_back(d);
    }

    // 10 崩溃报告
    {
        Diag d; d.title = S_D_CRASH; d.advice = -1; d.fix = FIX_NONE;
        char b[64];
        snprintf(b, sizeof(b), "%d 份报告", (int)g_crash.size());
        d.detail = b;
        d.level = g_crash.empty() ? 0 : 1;
        if (!g_crash.empty()) {
            d.fix = FIX_CRASH;
            std::string lst;
            for (size_t i = 0; i < g_crash.size() && i < 6; i++) {
                std::string fn = g_crash[i];
                size_t sl = fn.find_last_of('/');
                if (sl != std::string::npos) fn = fn.substr(sl + 1);
                lst += "  " + fn + "\n";
            }
            d.extra = lst;
        }
        g_diag.push_back(d);
    }

    // 11 插件固件适配（已安装但不适配 / 需注意）
    {
        Diag d; d.title = S_D_COMPAT; d.advice = -1; d.fix = FIX_NONE;
        std::string bad, note, unk;
        int nBad = 0, nNote = 0, nUnk = 0;
        for (size_t i = 0; i < g_inst.size(); i++) {
            if (g_inst[i].db < 0) continue;
            CompatStatus st = compatStatusForKey(kDb[g_inst[i].db].key);
            std::string nm = kDb[g_inst[i].db].name;
            if (st == COMPAT_BAD) { if (nBad++) bad += ", "; bad += nm; }
            else if (st == COMPAT_NOTE) { if (nNote++) note += ", "; note += nm; }
            else if (st == COMPAT_UNKNOWN) { if (nUnk++) unk += ", "; unk += nm; }
        }
        if (nBad > 0) {
            d.level = 2;
            d.detail = std::string((g_lang == LNG_EN) ? "Unsupported on firmware " : (g_lang == LNG_RU) ? "Не подходят для прошивки " : "不适配当前固件 ") + g_fw + ": " + bad;
            d.advice = S_A_COMPAT;
        } else if (nNote > 0) {
            d.level = 1;
            d.detail = std::string((g_lang == LNG_EN) ? "Caution on firmware " : (g_lang == LNG_RU) ? "Внимание для прошивки " : "需注意（当前固件 ") + g_fw + "): " + note;
        } else {
            d.level = 0;
            d.detail = std::string((g_lang == LNG_EN) ? "Installed plugins fit firmware " : (g_lang == LNG_RU) ? "Установленные плагины подходят к " : "已安装插件适配固件 ") + g_fw;
        }
        if (nNote > 0 && nBad > 0) d.extra += std::string(L(S_COMPAT_NOTE)) + ": " + note + "\n";
        if (nUnk > 0) {
            d.extra += std::string((g_lang == LNG_EN) ? "Unverified (no declared range): " : (g_lang == LNG_RU) ? "Не проверены (диапазон не заявлен): " : "未验证（未声明范围）: ") + unk;
        }
        g_diag.push_back(d);
    }

    // 12 错误码对照
    {
        Diag d; d.title = S_D_ERR; d.advice = S_A_ERRTABLE; d.isErrtable = true;
        d.level = 3;   // 参考项（非检测结论）
        g_diag.push_back(d);
    }

    g_diagDone = true;
}

// ------------------------------------------------------------------ 绘制：框架
static void drawHeader()
{
    // 半透明「玻璃」顶栏：顶部带一点蓝调、向下渐隐，透出背景图的星空
    vGradBlend(0, 0, SCR_W, HEAD_H, C_RGB(16, 24, 58), 238, C_RGB(10, 13, 30), 126);
    fillRect(0, HEAD_H - 1, SCR_W, 1, C_LINE);

    roundRect(24, 20, 56, 56, 14, C_ACCENT);
    int lw = textW("PM");
    drawT(24 + (56 - lw) / 2, 20 + (56 - FONT_ASCENT) / 2, "PM", C_HEAD, true);

    drawT(96, 14, L(S_APP), C_HEAD, true);
    drawTH(99, 60, L(S_SUB), C_DIM);
    char b[96];
    snprintf(b, sizeof(b), "%s %s", L(S_FW), g_fw.c_str());
    int w1 = pillWidth(b);
    int x = SCR_W - 24 - w1;
    roundRectBlend(x, 28, w1, 40, 20, C_PANEL, 200);
    roundRectOutline(x, 28, w1, 40, 20, C_LINE, 1);
    drawT(x + 12, 32, b, C_TEXT);

    // 更新进度：右对齐到固件 pill 左边（原来固定 x=360 会压住标题）
    if (g_updRunning.load()) {
        char ub[128];
        snprintf(ub, sizeof(ub), "%s  %d/%d", L(S_UPD_AUTO), g_updDoneCnt.load(), g_updTotalCnt.load());
        int uw = textW(ub);
        int ux = x - 20 - uw;
        if (ux > 380) drawT(ux, 34, ub, C_ACCENT);
    }

    const char* langName = (g_lang == LNG_ZH) ? "中文" : (g_lang == LNG_EN) ? "EN" : "RU";
    int w2 = pillWidth(langName);
    int x2 = x - 10 - w2;
    roundRectBlend(x2, 28, w2, 40, 20, C_PANEL2, 224);
    roundRectOutline(x2, 28, w2, 40, 20, C_ACCENT, 1);
    drawT(x2 + 12, 32, langName, C_ACCENT);
    addHot(x2 - 6, 22, w2 + 12, 52, HOT_LANG, 0);
}

static void drawSidebar()
{
    // 按侧栏显示顺序排列（= TAB_* 编号）：已安装 / 推荐 / 诊断 / MCP / 关于 / 重启引导（固定最下面）
    const int ids[TAB_COUNT] = { S_T_INST, S_T_REC, S_T_DIAG, S_T_MCP, S_T_ABOUT, S_T_BOOT };
    int y0 = HEAD_H + 10;
    int sideH = SCR_H - HEAD_H - FOOT_H;
    blendRect(0, HEAD_H, SIDE_W - 1, sideH, C_RGB(7, 10, 26), 150);
    fillRect(SIDE_W - 1, HEAD_H, 1, sideH, C_LINE);

    for (int i = 0; i < TAB_COUNT; i++) {
        int y = y0 + i * 72;
        bool act = (g_tab == i);
        if (act) {
            roundRectBlend(16, y, SIDE_W - 32, 60, 14, C_PANEL2, 228);
            roundRectOutline(16, y, SIDE_W - 32, 60, 14, C_LINE, 1);
            roundRect(22, y + 12, 4, 36, 2, C_ACCENT);
        }
        drawIconBadge(40, y + 11, 38, i, act ? C_HEAD : C_TEXT, act ? C_ACCENT : C_PANEL2);
        drawT(94, y + 13, L(ids[i]), act ? C_HEAD : C_TEXT, act);

        int n = -1;
        if (i == TAB_INST) n = (int)g_inst.size();
        else if (i == TAB_REC) n = (int)g_rec.size();
        else if (i == TAB_DIAG) n = (int)g_diag.size();
        if (n >= 0) {
            char cb[16];
            snprintf(cb, sizeof(cb), "%d", n);
            int bw = textWH(cb) + 22;
            int bx = SIDE_W - 40 - bw;
            if (94 + textW(L(ids[i])) + 10 <= bx) {
                roundRectBlend(bx, y + 14, bw, 32, 16, act ? C_PANEL3 : C_PANEL, act ? 236 : 208);
                drawTH(bx + 11, y + 23, cb, act ? C_HEAD : C_DIM);
            }
        }
        addHot(16, y, SIDE_W - 32, 60, HOT_TAB, i);
    }

    int by = SCR_H - FOOT_H - 96;
    drawTH(28, by, L(S_DBDATE), C_DIM);
    drawT(28, by + 28, DB_DATE, C_TEXT);
}

// ------------------------------------------------------------------ MCP 页（3.2 内置局域网 MCP 服务）
static void listArea(int& x, int& y, int& w, int& h);
static void handleHot(const Hot& h);
static void drawMcpPage()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    roundRectBlend(x, y, w, h, 18, C_PANEL, 204);
    roundRectOutline(x, y, w, h, 18, C_LINE, 1);
    roundRect(x + 24, y + 1, w - 48, 4, 2, C_ACCENT);

    McpStatus st;
    mcpGetStatus(&st);

    int ix = x + 30, iw = w - 60;
    int cy = y + 16;
    drawT(ix, cy, "MCP", C_HEAD, true);
    {
        const char* sp = st.running ? L(S_MCP_RUNNING) : L(S_MCP_STOPPED);
        int pw = pillWidth(sp);
        int px = ix + textW("MCP") + 16;
        drawPill(px, cy - 3, sp, st.running ? C_OK : C_DIM);
        if (st.running) {
            std::string ep = "POST /mcp  ·  " + st.ip + ":" + std::to_string(st.port);
            drawFit(px + pw + 14, cy + 1, iw - (px - ix) - pw - 14, ep, C_DIM);
        }
    }
    cy += 42;

    // MCP 地址（可直接贴进客户端的 URL）
    drawT(ix, cy, L(S_MCP_URL), C_DIM);
    drawT(ix + textW(L(S_MCP_URL)) + 16, cy, st.url, st.running ? C_ACCENT : C_DIM, true);
    cy += 40;

    // 用法说明（在 Claude / Codex / WorkBuddy 里添加 Streamable HTTP 服务器）
    cy = drawWrapped(ix, cy, iw, L(S_MCP_USAGE), C_DIM) + 6;

    std::string tok = st.token.empty() ? std::string(L(S_MCP_TOKEN_NONE)) : st.token;
    drawFit(ix, cy, iw, std::string(L(S_MCP_TOKEN)) + ": " + tok, st.token.empty() ? C_WARN : C_TEXT);
    cy += 30;
    // 3.5：MCP 默认开启令牌鉴权
    drawFit(ix, cy, iw, L(S_MCP_AUTH_NOTE), st.token.empty() ? C_WARN : C_DIM);
    cy += 30;

    std::string mode = st.readOnly ? L(S_MCP_RO) : L(S_MCP_RW);
    std::string ml = std::string(L(S_MCP_MODE)) + ": " + mode + "     " + L(S_MCP_REQUESTS) + ": " + std::to_string(st.requests);
    if (st.allowReboot) ml += "     reboot_to_hekate: on";
    drawFit(ix, cy, iw, ml, st.readOnly ? C_ACCENT : C_TEXT);
    cy += 30;

    if (!st.lastError.empty()) {
        drawFit(ix, cy, iw, std::string(L(S_MCP_FAILED)) + ": " + st.lastError, C_DANGER);
        cy += 30;
    }

    int by = y + h - 76;
    drawT(ix, cy, L(S_MCP_LOG), C_ACCENT, true);
    cy += 32;
    if (st.log.empty()) {
        if (cy < by - 8) drawFit(ix, cy, iw, L(S_MCP_LOG_EMPTY), C_DIM);
    } else {
        int n = (int)st.log.size();
        for (int i = n - 1; i >= 0 && cy + 26 <= by; i--) {
            const McpLogEntry& e = st.log[i];
            std::string ln = e.time + "  " + (e.ok ? "OK" : "ERR") + "  " + e.tool + "  " + std::to_string(e.ms) + "ms  " + e.summary;
            drawFit(ix, cy, iw, ln, e.ok ? C_TEXT : C_DANGER);
            cy += 28;
        }
    }

    int bh = 54, bw = 360, gap = 24;
    int bx1 = ix, bx2 = ix + bw + gap;
    const char* aT = st.running ? L(S_MCP_STOP) : L(S_MCP_START);
    roundRect(bx1, by, bw, bh, 16, st.running ? C_PANEL2 : C_ACCENT);
    roundRectOutline(bx1, by, bw, bh, 16, st.running ? C_DANGER : C_ACCENT, 1);
    int ka = textW("A") + 18;
    roundRect(bx1 + 12, by + 9, ka, 36, 10, st.running ? C_PANEL3 : C_ACCENT_D);
    drawT(bx1 + 12 + 9, by + 13, "A", C_HEAD, true);
    drawFit(bx1 + 12 + ka + 12, by + 13, bw - ka - 36, aT, C_HEAD, true);
    addHot(bx1, by, bw, bh, HOT_MCP_TOGGLE, 0);

    roundRect(bx2, by, bw, bh, 16, C_PANEL2);
    roundRectOutline(bx2, by, bw, bh, 16, C_LINE, 1);
    int kx = textW("X") + 18;
    roundRect(bx2 + 12, by + 9, kx, 36, 10, C_PANEL3);
    drawT(bx2 + 12 + 9, by + 13, "X", C_ACCENT, true);
    drawFit(bx2 + 12 + kx + 12, by + 13, bw - kx - 36, L(S_MCP_RO_TOGGLE), C_TEXT, true);
    addHot(bx2, by, bw, bh, HOT_MCP_RO, 0);
}


static void drawPanelBg(int x, int y, int w, int h, uint32_t accent);

// 等待池：移除一项
static void waitPoolRemove(int idx)
{
    if (idx < 0 || idx >= (int)g_waitPool.size()) return;
    g_waitPool.erase(g_waitPool.begin() + idx);
    if (g_waitSel >= (int)g_waitPool.size()) g_waitSel = g_waitPool.empty() ? 0 : (int)g_waitPool.size() - 1;
    if (g_waitSel < 0) g_waitSel = 0;
    toast(L(S_WAIT_REMOVED));
}

static void openWaitDialog()
{
    g_waitDialog = true;
    g_detailKind = 0;
    g_confirmReboot = false;
    g_umsDialog = false;
    g_compatConfirm = false;
    if (g_waitSel >= (int)g_waitPool.size()) g_waitSel = g_waitPool.empty() ? 0 : (int)g_waitPool.size() - 1;
    if (g_waitSel < 0) g_waitSel = 0;
}

static void drawWaitDialog()
{
    if (!g_waitDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);

    const int pw = 980;
    const int rowH = 68, rowGap = 10, maxRows = 5;
    int n = (int)g_waitPool.size();
    int rows = n < maxRows ? n : maxRows;
    int listH = rows > 0 ? rows * (rowH + rowGap) - rowGap : 92;
    int ph = 190 + 72 + 16 + listH + 86;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    if (y < 12) y = 12;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    // 标题 + 数量徽章
    drawT(x + 36, y + 24, L(S_WAIT_TITLE), C_HEAD, true);
    {
        char cb[24];
        snprintf(cb, sizeof(cb), "%d", n);
        int bw = pillWidth(cb);
        int bx = x + pw - 36 - bw;
        roundRect(bx, y + 18, bw, 38, 19, n > 0 ? C_PANEL2 : C_PANEL);
        roundRectOutline(bx, y + 18, bw, 38, 19, C_LINE, 1);
        drawT(bx + 12, y + 22, cb, n > 0 ? C_ACCENT : C_DIM, true);
    }

    // 当前任务
    int cy = y + 78;
    roundRectBlend(x + 36, cy, pw - 72, 72, 14, C_PANEL2, 226);
    roundRectOutline(x + 36, cy, pw - 72, 72, 14, C_LINE, 1);
    int ix = x + 54;
    int phj = g_job.phase.load(std::memory_order_acquire);
    bool act = jobIsActive() || jobBarState() == 1;
    if (act) {
        const char* icon = "↓";
        uint32_t icol = C_ACCENT;
        if (g_job.jobKind == JOB_FIX) { icon = "X"; }
        else if (g_job.dbIndex >= 0 && g_job.dbIndex < kDbCount) { icon = kDb[g_job.dbIndex].icon; icol = kDb[g_job.dbIndex].color; }
        drawBadge(ix, cy + 12, 48, icon, icol);

        drawT(ix + 60, cy + 6, L(S_WAIT_CURRENT), C_DIM);
        drawFit(ix + 60, cy + 32, pw - 72 - 60 - 440, g_job.name, C_HEAD, true);

        std::string st;
        if (phj == BG_FETCH) st = L(S_BG_FETCH);
        else if (phj == BG_DOWNLOAD) st = L(S_BG_DOWNLOAD);
        else if (phj == BG_INSTALL) st = L(S_BG_INSTALL);
        else if (phj == BG_FIX) st = L(S_FIX_RUN);
        else if (phj == BG_WAIT) st = L(S_DL_DONE_TITLE);
        else st = L(S_BG_DOWNLOAD);
        if (phj == BG_DOWNLOAD) {
            size_t now = g_job.now.load(std::memory_order_relaxed);
            size_t tot = g_job.total.load(std::memory_order_relaxed);
            if (tot > 0) {
                if (now > tot) now = tot;
                int pct = (int)((unsigned long long)now * 100ULL / (unsigned long long)tot);
                st += "  " + std::to_string(pct) + "%";
            }
        }
        drawFit(x + pw - 36 - 400, cy + 36, 390, st, C_ACCENT, true);
    } else {
        drawT(ix, cy + 22, L(S_WAIT_NONE), C_DIM);
    }

    // 等待列表
    int ly = cy + 72 + 16;
    if (n == 0) {
        roundRectBlend(x + 36, ly, pw - 72, 92, 14, C_PANEL, 190);
        roundRectOutline(x + 36, ly, pw - 72, 92, 14, C_LINE, 1);
        drawT(x + 56, ly + 16, L(S_WAIT_EMPTY), C_TEXT, true);
        drawFit(x + 56, ly + 52, pw - 112, L(S_WAIT_EMPTY_HINT), C_DIM);
    } else {
        int first = 0;
        if (g_waitSel >= first + rows) first = g_waitSel - rows + 1;
        if (first > n - rows) first = n - rows;
        if (first < 0) first = 0;
        for (int k = 0; k < rows; k++) {
            int idx = first + k;
            if (idx >= n) break;
            const WaitItem& w = g_waitPool[idx];
            int ry = ly + k * (rowH + rowGap);
            bool seld = (idx == g_waitSel);
            roundRectBlend(x + 36, ry, pw - 72, rowH, 14, seld ? C_PANEL2 : C_PANEL, seld ? 236 : 205);
            roundRectOutline(x + 36, ry, pw - 72, rowH, 14, seld ? C_ACCENT : C_LINE, seld ? 2 : 1);

            drawBadge(x + 54, ry + 10, 48,
                      (w.dbIndex >= 0 && w.dbIndex < kDbCount) ? kDb[w.dbIndex].icon : "?",
                      (w.dbIndex >= 0 && w.dbIndex < kDbCount) ? kDb[w.dbIndex].color : C_PANEL3);

            int kbw = textW("X") + 18;
            int kbx = x + pw - 36 - 12 - kbw;
            int qw = textW(L(S_WAIT_QUEUED)) + 28;
            int textMax = (kbx - 12 - qw - 16) - (x + 116);

            drawFit(x + 116, ry + 8, textMax, w.name, C_HEAD, true);
            std::string sub = w.fromCache ? std::string(L(S_DL_CACHED)) : std::string(L(S_WAIT_QUEUED));
            if (!w.ver.empty()) {
                std::string v = w.ver;
                if (v[0] != 'v' && v[0] != 'V') v = "v" + v;
                sub = v + "   ·   " + (w.fromCache ? std::string(L(S_DL_CACHED)) : std::string(L(S_WAIT_QUEUED)));
            }
            drawFit(x + 116, ry + 36, textMax, sub, C_DIM);

            {
                int qx = kbx - 12 - qw;
                roundRect(qx, ry + 17, qw, 34, 17, C_PANEL2);
                roundRectOutline(qx, ry + 17, qw, 34, 17, C_ACCENT, 1);
                drawT(qx + 14, ry + 20, L(S_WAIT_QUEUED), C_ACCENT);
            }

            roundRect(kbx, ry + 16, kbw, 36, 10, C_PANEL3);
            roundRectOutline(kbx, ry + 16, kbw, 36, 10, C_LINE, 1);
            drawT(kbx + 9, ry + 20, "X", C_ACCENT, true);
            addHot(kbx - 6, ry + 6, kbw + 12, 56, HOT_WAIT_DEL, idx);

            addHot(x + 36, ry, pw - 72 - 70, rowH, HOT_WAIT_ROW, idx);
        }
        if (n > rows) {
            std::string more = "+" + std::to_string(n - rows);
            drawT(x + pw - 36 - textW(more.c_str()), y + ph - 46, more, C_DIM);
        }
    }
}

static void presetApply(int idx);

// 3.5：一键套餐弹框
static void drawPresetDialog()
{
    if (!g_presetDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);
    const int pw = 980;
    const int rowH = 112, rowGap = 10;
    int rows = kPresetCount;
    int ph = 110 + rows * (rowH + rowGap) - rowGap + 40;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    if (y < 12) y = 12;
    drawPanelBg(x, y, pw, ph, C_ACCENT);
    drawT(x + 36, y + 24, L(S_PRESET_TITLE), C_HEAD, true);
    // 右上角关闭（触摸用户此前只能靠 B 键）
    {
        int bx = x + pw - 56, by = y + 18;
        roundRect(bx, by, 36, 36, 12, C_PANEL3);
        roundRectOutline(bx, by, 36, 36, 12, C_LINE, 1);
        drawT(bx + (36 - textW("X")) / 2, by + (36 - FONT_ASCENT) / 2, "X", C_DIM);
        addHot(bx, by, 36, 36, HOT_PRESET_CLOSE, 0);
    }

    // 已安装快照每帧只算一次（原来在 4 个套餐的循环里各算一遍）
    std::vector<bool> installed;
    buildInstalledSnapshot(&installed);
    int cy = y + 84;
    for (int i = 0; i < rows; i++) {
        const Preset& p = kPresets[i];
        bool sel = (i == g_presetSel);
        roundRectBlend(x + 30, cy, pw - 60, rowH, 14, sel ? C_PANEL2 : C_PANEL, sel ? 230 : 200);
        roundRectOutline(x + 30, cy, pw - 60, rowH, 14, sel ? C_ACCENT : C_LINE, sel ? 2 : 1);
        drawBadge(x + 46, cy + 22, 56, (p.id && p.id[0]) ? "◆" : "P", sel ? C_ACCENT_D : C_PANEL3);
        drawT(x + 118, cy + 10, p.name[g_lang], C_HEAD, true);
        // 统计该套餐待安装数量（已安装的不计）
        std::vector<int> plan = presetPlan(i, installed);
        // "待装 N · 共 M"：三语模板都含两个 %d，这里一次性安全格式化
        // 三语模板都含两个 %d，但仍先校验再格式化，避免 -Wformat-security 与坏模板
        char cnt[96];
        const char* fmt = L(S_PRESET_STAT);
        if (fmt && strchr(fmt, '%')) snprintf(cnt, sizeof(cnt), fmt, (int)plan.size(), (int)presetResolveKeys(p.keys).size());
        else snprintf(cnt, sizeof(cnt), "%s", fmt ? fmt : "");
        int cw = textW(cnt);
        drawT(x + pw - 46 - cw, cy + 14, cnt, plan.empty() ? C_DIM : C_ACCENT);
        drawFit(x + 118, cy + 46, pw - 160, p.desc[g_lang], C_TEXT);
        std::string pl;
        if (plan.empty()) pl = L(S_PRESET_NONE);
        else {
            pl = std::string(L(S_PRESET_DEPS)) + ": ";
            for (size_t k = 0; k < plan.size() && k < 6; k++) {
                if (k) pl += ", ";
                pl += kDb[plan[k]].name ? kDb[plan[k]].name : "?";
            }
            if (plan.size() > 6) pl += " …";
        }
        drawFit(x + 118, cy + 78, pw - 160, pl, C_DIM);
        addHot(x + 30, cy, pw - 60, rowH, HOT_PRESET_ROW, i);
        cy += rowH + rowGap;
    }
}

// 3.5：固件变化体检弹框
static void drawFwCheckDialog()
{
    if (!g_fwDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);
    const int pw = 940;
    int n = (int)g_fwChkLines.size();
    int ph = 170 + (n + 2) * 34 + 70;
    if (ph > 640) ph = 640;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    if (y < 10) y = 10;
    drawPanelBg(x, y, pw, ph, C_WARN);
    drawT(x + 36, y + 24, L(S_FWCHK_TITLE), C_HEAD, true);
    std::string sub = g_fwOld + "  →  " + g_fw;
    drawT(x + pw - 36 - textW(sub), y + 28, sub, C_WARN, true);
    int cy = y + 82;
    drawFit(x + 36, cy, pw - 72, L(S_FWCHK_HEAD), C_TEXT);
    cy += 40;
    if (n == 0) {
        drawT(x + 36, cy, L(S_FWCHK_EMPTY), C_ACCENT, true);
    } else {
        for (int i = 0; i < n && cy + 28 < y + ph - 70; i++) {
            drawFit(x + 36, cy, pw - 72, "· " + g_fwChkLines[i], C_WARN);
            cy += 34;
        }
    }
    int bh = 50, bw = 320;
    int bx = x + pw - 36 - bw, by = y + ph - 68;
    roundRect(bx, by, bw, bh, 14, C_ACCENT);
    drawT(bx + 22, by + 11, "A", C_HEAD, true);
    drawT(bx + 56, by + 11, L(S_FWCHK_OK), C_HEAD, true);
    addHot(x, y, pw, ph, HOT_FWCHK_OK, 0);
}

static void drawFooter()
{
    int y = SCR_H - FOOT_H;
    blendRect(0, y, SCR_W, FOOT_H, C_BG, 204);
    fillRect(0, y, SCR_W, 1, C_LINE);

    if (g_waitDialog) {
        HintSpec hs[2]; int n = 0;
        if (!g_waitPool.empty()) hs[n++] = { "X", L(S_WAIT_REMOVE), HOT_WAIT_DEL, g_waitSel };
        hs[n++] = { "B", L(S_FIXTXT_CLOSE), HOT_WAIT_CLOSE, 0 };
        drawKeyHints(hs, n, y + 12);
        return;
    }
    if (g_umsDialog) {
        const char* t = L(S_FIXTXT_HINT);
        drawT((SCR_W - textW(t)) / 2, y + 14, t, C_DIM);
        return;
    }
    if (g_jobDialog) {
        const char* t = L(S_DL_HINT_JOBDLG);
        drawT((SCR_W - textW(t)) / 2, y + 14, t, C_DIM);
        return;
    }
    if (g_compatConfirm) {
        const char* t = (g_lang == LNG_ZH) ? "←→ 选择   A 确认   B 取消"
                      : (g_lang == LNG_EN) ? "←→ select   A confirm   B cancel"
                                           : "←→ выбор   A подтвердить   B отмена";
        drawT((SCR_W - textW(t)) / 2, y + 14, t, C_DIM);
        return;
    }
    if (g_presetDialog) {
        const char* t = L(S_PRESET_HINT);
        drawT((SCR_W - textW(t)) / 2, y + 14, t, C_DIM);
        return;
    }
    if (g_fwDialog) {
        HintSpec hs[2]; int n = 0;
        hs[n++] = { "A", L(S_FWCHK_OK), HOT_FWCHK_OK, 0 };
        hs[n++] = { "B", L(S_BACK), HOT_FWCHK_OK, 0 };
        drawKeyHints(hs, n, y + 12);
        return;
    }

    if (g_confirmReboot) {
        const char* t = (g_lang == LNG_ZH) ? "←→ 选择   A 确认   B 取消"
                      : (g_lang == LNG_EN) ? "←→ select   A confirm   B cancel"
                                           : "←→ выбор   A подтвердить   B отмена";
        drawT((SCR_W - textW(t)) / 2, y + 14, t, C_DIM);
        return;
    }

    if (g_detailKind == 1) {
        HintSpec hs[2]; int n = 0;
        hs[n++] = { "B", L(S_BACK), HOT_BACK, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_inst.size() && g_inst[g_detailIdx].kind == KIND_SYS)
            hs[n++] = { "X", L(S_ON_OFF), HOT_TOGGLE, 0 };
        drawKeyHints(hs, n, y + 12);
        return;
    }
    if (g_detailKind == 2) {
        HintSpec hs[4]; int n = 0;
        hs[n++] = { "B", L(S_BACK), HOT_BACK, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
            int di = g_rec[g_detailIdx];
            const DbEntry& e = kDb[di];
            CacheInfo ci;
            bool cached = readCache(di, &ci);
            if (cached) hs[n++] = { "X", L(S_DL_CLEAN_CACHE), HOT_CLEAN_CACHE, 0 };
            if (e.repo && e.repo[0])
                hs[n++] = { "A", cached ? L(S_DL_INSTALL_CACHE) : L(S_INSTALL), HOT_INSTALL, 0 };
        }
        drawKeyHints(hs, n, y + 12);
        return;
    }
    if (g_detailKind == 3) {
        if (g_crash.size() > 1) drawT(28, y + 14, L(S_CRASH_MORE), C_DIM);
        HintSpec hs[2];
        hs[0] = { "B", L(S_BACK), HOT_BACK, 0 };
        hs[1] = { "X", (g_lang == LNG_ZH) ? "导出报告" : (g_lang == LNG_EN) ? "export" : "экспорт", HOT_EXPORT, 0 };
        drawKeyHints(hs, 2, y + 12);
        return;
    }
    if (g_detailKind == 4) {
        HintSpec hs[3]; int n = 0;
        hs[n++] = { "B", L(S_BACK), HOT_BACK, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_diag.size() &&
            g_diag[g_detailIdx].title == S_D_CRASH && !g_crash.empty())
            hs[n++] = { "A", L(S_CRASH_VIEW), HOT_CRASH_VIEW, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_diag.size() && g_diag[g_detailIdx].fix != FIX_NONE)
            hs[n++] = { "X", L(S_FIX_HINT), HOT_DIAG_FIX, 0 };
        hs[n++] = { "Y", L(S_FIXTXT_EXPORT), HOT_EXPORT_FIX, 0 };
        drawKeyHints(hs, n, y + 12);
        return;
    }

    const char* leftHint = L(S_HINT_MAIN);
    if (g_tab == TAB_BOOT) leftHint = L(S_HINT_BOOT);
    else if (g_tab == TAB_DIAG) leftHint = L(S_HINT_DIAG);
    else if (g_tab == TAB_MCP) leftHint = L(S_MCP_HINT);
    else if (g_tab == TAB_ABOUT) leftHint = L(S_HINT_ABOUT);
    else if (g_tab == TAB_REC) leftHint = L(S_HINT_REC);
    else if (g_tab == TAB_INST) leftHint = L(S_HINT_INST);
    drawT(28, y + 14, leftHint, C_DIM);

    const char* ex = (g_lang == LNG_ZH) ? "退出" : (g_lang == LNG_EN) ? "exit" : "выход";
    char wl[64];
    snprintf(wl, sizeof(wl), "%s %d", L(S_WAIT_TITLE), (int)g_waitPool.size());
    bool showPool = !g_waitPool.empty() || jobIsActive();
    HintSpec hs[2]; int hn = 0;
    if (showPool) hs[hn++] = { "-", wl, HOT_WAITPOOL, 0 };
    hs[hn++] = { "+", ex, HOT_EXIT, 0 };
    drawKeyHints(hs, hn, y + 12);
}

static void drawToast()
{
    if (g_toastT <= 0 || g_toast.empty()) return;
    int y = SCR_H - FOOT_H - (jobBarState() ? 148 : 84);
    int maxw = 1100;
    int tw = textW(g_toast);
    if (tw <= maxw) {
        int w = tw + 56, h = 58;
        int x = (SCR_W - w) / 2;
        roundRectBlend(x - 4, y + 8, w + 8, h, 18, C_BLACK, 100);
        roundRect(x, y, w, h, 18, C_PANEL2);
        roundRectOutline(x, y, w, h, 18, C_ACCENT, 1);
        drawT(x + 28, y + 13, g_toast, C_HEAD);
    } else {
        int w = maxw + 56;
        int x = (SCR_W - w) / 2;
        int lines = wrapLineCount(g_toast, maxw);
        int h = lines * 32 + 30;
        if (y + h > SCR_H - FOOT_H - 8) y = SCR_H - FOOT_H - 8 - h;
        if (y < 8) y = 8;
        roundRectBlend(x - 4, y + 8, w + 8, h, 18, C_BLACK, 100);
        roundRect(x, y, w, h, 18, C_PANEL2);
        roundRectOutline(x, y, w, h, 18, C_ACCENT, 1);
        drawWrappedLH(x + 28, y + 15, maxw, g_toast, C_HEAD, 32);
    }
    g_toastT--;
}

static uint32_t verdictColor(int v)
{
    if (v == VER_OK) return C_OK;
    if (v == VER_UPDATE) return C_WARN;
    return C_DIM;
}

static const char* verdictText(int v)
{
    if (v == VER_OK) return L(S_UPTODATE);
    if (v == VER_UPDATE) return L(S_UPDATE);
    return L(S_UNKNOWN);
}

static const char* kindText(int kind)
{
    if (kind == KIND_SYS) return L(S_KIND_SYS);
    if (kind == KIND_OVL) return L(S_KIND_OVL);
    return L(S_KIND_TOOL);
}

static void listArea(int& x, int& y, int& w, int& h)
{
    x = SIDE_W + 22;
    y = HEAD_H + 14;
    w = SCR_W - SIDE_W - 44;
    h = SCR_H - FOOT_H - y - 14 - (jobBarState() ? 74 : 0);
}

static int visibleRows(int h)
{
    int v = (h + ROW_GAP) / (ROW_H + ROW_GAP);
    return v < 1 ? 1 : v;
}

static void clampScroll(int tab, int total, int vis)
{
    int& s = g_sel[tab];
    int& sc = g_scroll[tab];
    if (total <= 0) { s = 0; sc = 0; return; }
    if (s >= total) s = total - 1;
    if (s < 0) s = 0;
    if (s < sc) sc = s;
    if (s >= sc + vis) sc = s - vis + 1;
    if (sc < 0) sc = 0;
}

static void drawScrollbar(int x, int y, int h, int total, int vis, int first)
{
    if (total <= vis || total <= 0) return;
    roundRect(x, y, 6, h, 3, C_PANEL2);
    int bh = h * vis / total;
    if (bh < 28) bh = 28;
    int span = total - vis;
    int by = y + (span > 0 ? (h - bh) * first / span : 0);
    roundRect(x, by, 6, bh, 3, C_ACCENT);
}

static void drawRowBg(int x, int y, int w, bool sel)
{
    if (sel) {
        roundRectBlend(x, y, w, ROW_H, 16, C_PANEL2, 222);
        roundRectOutline(x, y, w, ROW_H, 16, C_ACCENT, 2);
        roundRect(x + 5, y + 16, 4, ROW_H - 32, 2, C_ACCENT);
    } else {
        roundRectBlend(x, y, w, ROW_H, 16, C_PANEL, 194);
        roundRectOutline(x, y, w, ROW_H, 16, C_LINE, 1);
    }
}

// 空状态：居中版式 —— 大图标 + 主标题 + 13px 说明，纵向按视区居中
static void drawEmptyState(int x, int y, int w, int h)
{
    int cx = x + w / 2;
    int cy = y + h / 2 - 24;

    // 图标底板（96×96 圆角），内画"空列表"符号
    int s = 96;
    roundRect(cx - s / 2, cy - 96, s, s, 26, C_PANEL);
    roundRectOutline(cx - s / 2, cy - 96, s, s, 26, C_LINE, 1);
    roundRectOutline(cx - 24, cy - 74, 48, 40, 9, C_DIM, 3);
    fillRect(cx - 13, cy - 62, 26, 3, C_DIM);
    fillRect(cx - 13, cy - 53, 16, 3, C_DIM);

    // 主标题（26px，加粗，水平居中）
    std::string title = L(S_EMPTY);
    drawT(cx - textW(title) / 2, cy + 12, title, C_TEXT, true);

    // 说明（13px，单行截断，水平居中）
    std::string hint = L(S_EMPTY_HINT);
    int mw = w - 160;
    if (mw > 0) hint = fitTextHalf(hint, mw);
    drawTH(cx - textWH(hint) / 2, cy + 56, hint, C_TEXT);
}

// ------------------------------------------------------------------ 页：已安装
static void drawInstalled()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_inst.empty()) { drawEmptyState(x, y, w, h); return; }
    int vis = visibleRows(h);
    int total = (int)g_inst.size();
    clampScroll(0, total, vis);
    int rw = w - 18;

    for (int r = 0; r < vis && g_scroll[0] + r < total; r++) {
        int i = g_scroll[0] + r;
        const Item& it = g_inst[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[0]);
        drawRowBg(x, ry, rw, sel);

        const char* lbl = (it.db >= 0) ? kDb[it.db].icon : kindText(it.kind);
        uint32_t col = (it.db >= 0) ? kDb[it.db].color : C_PANEL3;
        drawBadge(x + 18, ry + 13, 60, lbl, col);

        std::string vt = verdictText(it.verdict);
        std::string lv = std::string(L(S_LATEST)) + " " + (it.vLatest.empty() ? std::string("-") : it.vLatest);
        CompatStatus cst = COMPAT_UNKNOWN;
        bool hasCompat = (it.db >= 0);
        if (hasCompat) cst = compatStatusForKey(kDb[it.db].key);
        const char* ct = compatText(cst);
        int vw = pillWidth(vt.c_str());
        int cw = hasCompat ? pillWidth(ct) : 0;
        int cgap = hasCompat ? 8 : 0;
        int lw = textW(lv);
        int blockW = std::max(vw + cgap + cw, lw);
        int vx = x + rw - 16 - vw;
        int cx = vx - cgap - cw;
        int lx = x + rw - 16 - lw;
        int textMax = (x + rw - 16 - blockW - 14) - (x + 92);

        drawFit(x + 92, ry + 8, textMax, it.name, cst == COMPAT_BAD ? C_DANGER : C_HEAD, true);

        std::string sub = it.sub;
        if (it.kind == KIND_SYS) sub += std::string("  ·  ") + (it.enabled ? L(S_ON) : L(S_OFF));
        if (!it.verLocal.empty()) sub += std::string("  ·  ") + L(S_LOCAL) + " " + it.verLocal;
        uint32_t subCol = (cst == COMPAT_BAD) ? C_DANGER : ((it.kind == KIND_SYS && !it.enabled) ? C_WARN : C_TEXT);
        drawFit(x + 92, ry + 46, textMax, sub, subCol);

        uint32_t vc = verdictColor(it.verdict);
        if (hasCompat) drawPill(cx, ry + 10, ct, compatColor(cst));
        drawPill(vx, ry + 10, vt.c_str(), vc);
        drawT(lx, ry + 52, lv, C_DIM);

        addHot(x, ry, rw, ROW_H, HOT_ROW_INST, i);
    }
    drawScrollbar(x + w - 6, y, h, total, vis, g_scroll[0]);
}

// ------------------------------------------------------------------ 页：推荐
static const char* recFilterLabel()
{
    switch (g_recFilter) {
    case REC_FILTER_OK:      return L(S_FILTER_OK);
    case REC_FILTER_INST:    return L(S_FILTER_INST);
    case REC_FILTER_UPD:     return L(S_FILTER_UPD);
    case REC_FILTER_NOTINST: return L(S_FILTER_NOTINST);
    default:                 return L(S_FILTER_ALL);
    }
}

// 3.5：按 UTF-8 字符边界截断（按字节 substr 会把中文切成半个字，字库查不到就显示空白/方块）
static std::string utf8Trunc(const std::string& s, int maxBytes)
{
    if (maxBytes >= (int)s.size()) return s;
    if (maxBytes <= 0) return std::string();
    int cut = maxBytes;
    while (cut > 0 && ((unsigned char)s[cut] & 0xC0) == 0x80) cut--;   // 回退到字符起始字节
    return s.substr(0, cut);   // cut 可能为 0：宁可显示空/省略号，也不显示半个汉字
}

// 3.5：按像素宽度截断（逐个 UTF-8 字符累加，放不下就换成省略号）
static std::string fitStrEllipsis(const std::string& s, int maxW, const char* ellip)
{
    if (textW(s) <= maxW) return s;
    int ew = textW(ellip);
    std::string acc;
    const char* p = s.c_str();
    size_t remain = s.size();
    while (remain > 0) {
        unsigned char c = (unsigned char)*p;
        size_t n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        if (n > remain) n = remain;   // 截断在字符中间时只取剩余长度，绝不越界读
        std::string one(p, n);
        if (textW(acc + one) + ew > maxW) break;
        acc += one;
        p += n;
        remain -= n;
    }
    if (acc.empty()) return std::string(ellip);
    return acc + ellip;
}

// 3.5：推荐页顶部筛选/搜索条（返回占用高度）
static int drawRecFilterBar(int x, int y, int w)
{
    const int barH = 46;
    int bw = w - 18;
    roundRect(x, y, bw, 42, 12, C_PANEL);
    roundRectOutline(x, y, bw, 42, 12, C_LINE, 1);

    std::string f = std::string(L(S_FILTER)) + ": " + recFilterLabel();
    int fw = pillWidth(f.c_str());
    drawPill(x + 6, y + 3, f.c_str(), g_recFilter == REC_FILTER_ALL ? C_TEXT : C_ACCENT);
    addHot(x + 6, y + 3, fw, 36, HOT_REC_FILTER, 0);

    int sx = x + 6 + fw + 8;
    std::string q = g_recQuery.empty() ? std::string(L(S_SEARCH)) : (std::string(L(S_SEARCH)) + ": " + g_recQuery);
    int avail = x + bw - 8 - sx - 96;
    if (avail < 60) avail = 60;
    int clearW = g_recQuery.empty() ? 0 : 30;
    q = fitStrEllipsis(q, avail - 24 - clearW, "…");
    int qw = textW(q) + 24;
    if (qw > avail) qw = avail;
    if (qw < 60) qw = 60;
    roundRect(sx, y + 3, qw, 36, 18, C_PANEL2);
    roundRectOutline(sx, y + 3, qw, 36, 18, g_recQuery.empty() ? C_DIM : C_WARN, 1);
    drawFit(sx + 12, y + 6, qw - 24, q, g_recQuery.empty() ? C_DIM : C_WARN);
    addHot(sx, y + 3, qw, 36, HOT_REC_SEARCH, 0);
    if (clearW) {
        int cx = sx + qw + 4;
        roundRect(cx, y + 3, 26, 36, 13, C_PANEL3);
        roundRectOutline(cx, y + 3, 26, 36, 13, C_WARN, 1);
        drawT(cx + (26 - textW("X")) / 2, y + (36 - FONT_ASCENT) / 2 + 1, "X", C_WARN);
        addHot(cx, y + 3, 26, 36, HOT_REC_CLEAR, 0);
    }

    char cnt[48];
    snprintf(cnt, sizeof(cnt), "%d/%d", (int)g_rec.size(), kDbCount);
    int cw = textW(cnt);
    drawT(x + bw - 12 - cw, y + 9, cnt, C_DIM);
    return barH;
}

static void drawRecommend()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    int barH = drawRecFilterBar(x, y, w);
    y += barH; h -= barH;
    if (g_rec.empty()) {
        const char* t = L(S_NO_RESULT);
        drawT(x + 24, y + 40, t, C_DIM);
        return;
    }
    int vis = visibleRows(h);
    int total = (int)g_rec.size();
    clampScroll(1, total, vis);
    int rw = w - 18;

    for (int r = 0; r < vis && g_scroll[1] + r < total; r++) {
        int i = g_scroll[1] + r;
        const DbEntry& e = kDb[g_rec[i]];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[1]);
        drawRowBg(x, ry, rw, sel);

        drawBadge(x + 18, ry + 13, 60, e.icon, e.color);

        bool inst = installedByDb(g_rec[i]) != nullptr;
        std::string vt = inst ? L(S_INSTALLED) : L(S_NOTINST);
        CompatStatus cst = compatStatusForKey(e.key);
        const char* ct = compatText(cst);
        int vw = pillWidth(vt.c_str());
        int cw = pillWidth(ct);
        int cgap = 8;
        int textMax = (x + rw - 16 - vw - cgap - cw - 14) - (x + 92);

        drawFit(x + 92, ry + 8, textMax, e.name, cst == COMPAT_BAD ? C_DIM : C_HEAD, true);

        std::string sub;
        if (e.essential) sub += std::string(L(S_ESSENTIAL)) + "  ·  ";
        sub += std::string(L(S_LATEST)) + " " + e.latest + "  ·  " + e.date;
        drawFit(x + 92, ry + 46, textMax, sub, C_DIM);

        drawPill(x + rw - 16 - vw - cgap - cw, ry + 10, ct, compatColor(cst));
        drawPill(x + rw - 16 - vw, ry + 10, vt.c_str(), inst ? C_ACCENT : C_DIM);
        addHot(x, ry, rw, ROW_H, HOT_ROW_REC, i);
    }
    drawScrollbar(x + w - 6, y, h, total, vis, g_scroll[1]);
}

// ------------------------------------------------------------------ 引导 / 重启到 hekate
struct PayloadPick {
    std::string path;
    long long size = -1;
    bool ok = false;
    bool sawOversize = false;
    bool sawInvalid = false;
    std::string lastErr;
};

static bool payloadSizeOk(long long sz)
{
    return corePayloadSizeOk(sz, (long long)IRAM_PAYLOAD_MAX_SIZE);
}

static bool validatePayloadFileContent(const std::string& path, long long sz,
                                       std::string* kindOut, std::string* errOut)
{
    if (sz <= 0 || sz > (long long)IRAM_PAYLOAD_MAX_SIZE) {
        if (errOut) *errOut = "payload size invalid";
        return false;
    }
    std::vector<unsigned char> buf((size_t)sz);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { if (errOut) *errOut = "open payload failed"; return false; }
    size_t got = fread(buf.data(), 1, (size_t)sz, f);
    bool ferr = ferror(f) != 0;
    fclose(f);
    if (ferr || got != (size_t)sz) { if (errOut) *errOut = "read payload failed"; return false; }
    CorePayloadCheck c = coreValidatePayload(buf.data(), got, (size_t)IRAM_PAYLOAD_MAX_SIZE);
    if (!c.ok) { if (errOut) *errOut = c.err.empty() ? std::string("payload invalid") : c.err; return false; }
    if (kindOut) *kindOut = c.kind;
    return true;
}

static void considerPayload(const std::string& p, PayloadPick& out)
{
    if (out.ok) return;
    long long sz = fileSize(p);
    if (sz < 0) return;
    if (sz > (long long)IRAM_PAYLOAD_MAX_SIZE) { out.sawOversize = true; return; }
    if (!payloadSizeOk(sz)) {
        out.sawInvalid = true;
        if (out.lastErr.empty()) out.lastErr = "payload too small (<1024 bytes)";
        return;
    }
    // 缓存最近一次文件内容校验结果，避免 boot 页每帧读盘/算哈希
    static std::string cPath;
    static long long cSize = -1;
    static long cMtime = -1;
    static bool cOk = false;
    static std::string cErr;
    long mt = fileMTime(p);
    if (p == cPath && sz == cSize && mt == cMtime) {
        if (cOk) { out.path = p; out.size = sz; out.ok = true; }
        else { out.sawInvalid = true; if (out.lastErr.empty()) out.lastErr = cErr; }
        return;
    }
    std::string err, kind;
    bool ok = validatePayloadFileContent(p, sz, &kind, &err);
    cPath = p; cSize = sz; cMtime = mt; cOk = ok; cErr = err;
    if (ok) { out.path = p; out.size = sz; out.ok = true; }
    else {
        out.sawInvalid = true;
        if (out.lastErr.empty()) out.lastErr = err;
    }
}

static PayloadPick findHekatePayload()
{
    PayloadPick out;
    const char* names[] = {
        "/hekate_ctcaer_6.5.6.bin", "/hekate.bin", "/payload.bin",
        "/bootloader/payloads/hekate.bin", "/bootloader/payloads/hekate_ctcaer_6.5.6.bin",
        "/payloads/hekate.bin"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        considerPayload(std::string(ROOT) + names[i], out);

    if (!out.ok) {
        std::vector<std::string> fl = listDir(std::string(ROOT) + "/");
        for (size_t i = 0; i < fl.size() && !out.ok; i++) {
            std::string f = toLower(fl[i]);
            if (f.size() > 7 && f.compare(0, 6, "hekate") == 0 && endsWith(f, ".bin"))
                considerPayload(std::string(ROOT) + "/" + fl[i], out);
        }
    }
    if (!out.ok)
        considerPayload(std::string(ROOT) + "/bootloader/update.bin", out);
    return out;
}

static bool setBootwait(const char* val)
{
    std::string p = std::string(ROOT) + "/bootloader/hekate_ipl.ini";
    if (!fileExists(p)) {
        mkdirP(std::string(ROOT) + "/bootloader");
        std::string content = std::string("[config]\nbootwait=") + val + "\n";
        return writeFileAtomic(p, content);
    }
    std::string s = readFileSmall(p, 16384);
    if (s.empty()) return false;

    if (!copyFile(p, p + ".bak")) return false;   // 每次覆盖前刷新备份，保证可回滚

    std::string out;
    size_t pos = 0;
    bool done = false;
    bool hasConfig = (s.find("[config]") != std::string::npos);
    while (pos <= s.size()) {
        size_t nl = s.find('\n', pos);
        std::string line = (nl == std::string::npos) ? s.substr(pos) : s.substr(pos, nl - pos);
        std::string trimmed = line;
        while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == ' ' || trimmed.back() == '\t'))
            trimmed.pop_back();
        if (!done && trimmed.compare(0, 9, "bootwait=") == 0) {
            line = std::string("bootwait=") + val;
            done = true;
        }
        out += line;
        if (nl == std::string::npos) break;
        out += "\n";
        pos = nl + 1;
    }
    if (!done) {
        if (!out.empty() && out.back() != '\n') out += "\n";
        size_t c = out.find("[config]");
        if (c != std::string::npos) {
            size_t e = out.find('\n', c);
            if (e != std::string::npos) out.insert(e + 1, std::string("bootwait=") + val + "\n");
            else out += std::string("bootwait=") + val + "\n";
        } else if (!hasConfig) {
            out += std::string("[config]\nbootwait=") + val + "\n";
        }
    }
    return writeFileAtomic(p, out);
}

static void drawBootPage()
{
    int x, y, w, h;
    listArea(x, y, w, h);

    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    bool dstExists = fileExists(dst);
    PayloadPick pk = findHekatePayload();
    bool ready = pk.ok;

    // 卡 1：状态与说明
    int c1 = y, h1 = 228;
    roundRectBlend(x, c1, w, h1, 18, C_PANEL, 200);
    roundRectOutline(x, c1, w, h1, 18, ready ? C_ACCENT : C_WARN, 1);

    drawFit(x + 24, c1 + 14, w - 240, L(S_RB_TITLE), C_HEAD, true);
    const char* st = ready ? L(S_RB_OK) : L(S_RB_NONE);
    uint32_t stc = ready ? C_ACCENT : C_WARN;
    int sw = pillWidth(st);
    drawPill(x + w - sw - 20, c1 + 10, st, stc);

    drawT(x + 24, c1 + 58, "atmosphere/reboot_payload.bin", C_ACCENT);
    if (dstExists) {
        long long sz = fileSize(dst);
        std::string dinfo = fmtKB((unsigned long long)(sz > 0 ? sz : 0)) + "  " + fmtDate(fileMTime(dst));
        drawT(x + w - 24 - textW(dinfo), c1 + 58, dinfo, C_DIM);
    }
    drawWrapped(x + 24, c1 + 100, w - 48, L(S_RB_HINT), C_TEXT);

    // 卡 2：操作按钮 + 来源信息
    int c2 = c1 + h1 + 10;
    int h2 = 166;
    roundRectBlend(x, c2, w, h2, 18, C_PANEL, 200);
    roundRectOutline(x, c2, w, h2, 18, C_LINE, 1);

    int bx = x + 24, by = c2 + 18, bw = w - 48, bh = 56;
    roundRect(bx, by, bw, bh, 16, C_ACCENT);
    int kw = textW("A") + 18;
    roundRect(bx + 14, by + 10, kw, 36, 10, C_ACCENT_D);
    drawT(bx + 14 + 9, by + 14, "A", C_HEAD, true);
    drawT(bx + 14 + kw + 16, by + 14, L(S_RB_ACTION), C_HEAD, true);
    addHot(bx, by, bw, bh, HOT_BOOT_REBOOT, 0);

    int px = x + 24, py = c2 + 88;
    roundRect(px, py - 4, textW("X") + 18, 36, 10, C_PANEL2);
    roundRectOutline(px, py - 4, textW("X") + 18, 36, 10, C_LINE, 1);
    drawT(px + 9, py, "X", C_ACCENT, true);
    drawT(px + textW("X") + 18 + 12, py, L(S_RB_PREP), C_TEXT);
    addHot(px - 8, py - 12, 40 + textW(L(S_RB_PREP)) + 20, 52, HOT_BOOT_PREP, 0);

    std::string srcShow = std::string("-");
    if (pk.ok) {
        std::string rootStr = ROOT;
        if (pk.path.compare(0, rootStr.size(), rootStr) == 0) srcShow = pk.path.substr(rootStr.size());
        else srcShow = pk.path;
    }
    std::string srcLine = std::string(L(S_RB_SRC)) + "   " + srcShow;
    if (pk.ok) srcLine += "   " + fmtKB((unsigned long long)pk.size);
    uint32_t srcCol = pk.ok ? C_TEXT : (pk.sawOversize ? C_WARN : C_DIM);
    drawFit(x + 24, c2 + 128, w - 48, srcLine, srcCol);

    // 卡 3：U 盘模式说明
    int c3 = c2 + h2 + 10;
    int h3 = y + h - c3;
    if (h3 > 70) {
        roundRectBlend(x, c3, w, h3, 18, C_PANEL, 200);
        roundRectOutline(x, c3, w, h3, 18, C_LINE, 1);
        drawWrapped(x + 24, c3 + (h3 - 70) / 2 + 4, w - 48, L(S_RB_UMS), C_TEXT);
    }
}

// 写入 payload：无条件备份旧 dst → 写 .tmp 校验 → 替换
// bootwait 只在配置里完全没有时补一个；玩家自己设过就尊原值，不每次强改 15
static bool setBootwaitKeepExisting(const char* val)
{
    std::string p = std::string(ROOT) + "/bootloader/hekate_ipl.ini";
    if (fileExists(p)) {
        std::string s = readFileSmall(p, 16384);
        if (!s.empty() && s.find("bootwait=") != std::string::npos) return true;
    }
    return setBootwait(val);
}

static bool preparePayloadFile(std::string* err)
{
    // 引导文件已经可用：直接返回，不覆盖文件、不改 bootwait
    // （玩家反馈：以前每次确认重启都会重写 atmosphere/reboot_payload.bin 并强写 bootwait=15）
    {
        std::string dst0 = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
        long long sz0 = fileSize(dst0);
        if (sz0 > 0 && payloadSizeOk(sz0)) {
            std::string kind0, verr0;
            if (validatePayloadFileContent(dst0, sz0, &kind0, &verr0)) return true;
        }
    }
    PayloadPick pk = findHekatePayload();
    if (!pk.ok) {
        if (pk.sawInvalid && !pk.lastErr.empty()) *err = pk.lastErr;
        else *err = pk.sawOversize ? "payload > 147456 bytes" : "payload missing";
        return false;
    }
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    mkdirP(std::string(ROOT) + "/atmosphere");

    std::string tmp = dst + ".tmp";
    if (!copyFile(pk.path, tmp)) { remove(tmp.c_str()); *err = "copy payload failed"; return false; }
    long long tsz = fileSize(tmp);
    if (!payloadSizeOk(tsz) || tsz != pk.size) { remove(tmp.c_str()); *err = "payload verify failed"; return false; }
    {
        std::string kind, verr;
        if (!validatePayloadFileContent(tmp, tsz, &kind, &verr)) {
            remove(tmp.c_str());
            *err = verr.empty() ? std::string("payload verify failed") : verr;
            return false;
        }
    }
    // 3.6 P0-3：setBootwait 返回值必须检查；失败即中止（此时旧 payload 尚未替换）
    if (!setBootwaitKeepExisting("15")) {
        remove(tmp.c_str());
        *err = "set bootwait failed (hekate_ipl.ini)";
        return false;
    }
    if (fileExists(dst)) {
        if (!copyFile(dst, dst + ".bak")) { remove(tmp.c_str()); *err = "backup dst failed"; return false; }
    }
    if (rename(tmp.c_str(), dst.c_str()) != 0) {
        remove(dst.c_str());
        if (rename(tmp.c_str(), dst.c_str()) != 0) {
            if (fileExists(dst + ".bak")) copyFile(dst + ".bak", dst);
            remove(tmp.c_str());
            *err = "replace payload failed";
            return false;
        }
    }
    return true;
}

static std::string hex32(Result rc)
{
    char b[24];
    snprintf(b, sizeof(b), "0x%08X", (unsigned)rc);
    return std::string(b);
}

// 按 Atmosphère troposphere/reboot_to_payload 上游实现：必须经 bpc:ams 65001 设置 payload，
// 再 spsmShutdown(true) 重启；普通 bpcRebootSystem 不会加载 reboot_payload.bin。
static bool rebootToPayloadNow(std::string* err)
{
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    long long sz = fileSize(dst);
    if (!payloadSizeOk(sz)) { *err = "payload invalid"; return false; }

    memset(g_rebootPayload, 0, sizeof(g_rebootPayload));
    FILE* f = fopen(dst.c_str(), "rb");
    if (!f) { *err = "open payload failed"; return false; }
    size_t got = fread(g_rebootPayload, 1, IRAM_PAYLOAD_MAX_SIZE, f);
    bool ferr = ferror(f) != 0;
    fclose(f);
    if (ferr || got == 0 || (long long)got != sz) { *err = "read payload failed"; return false; }
    {
        CorePayloadCheck pc = coreValidatePayload(g_rebootPayload, got, (size_t)IRAM_PAYLOAD_MAX_SIZE);
        if (!pc.ok) { *err = pc.err.empty() ? std::string("payload invalid") : pc.err; return false; }
    }

    Result rc = setsysInitialize();
    if (R_FAILED(rc)) { *err = "setsys " + hex32(rc); return false; }

    bool can = true;
    SetSysProductModel model = SetSysProductModel_Nx;
    rc = setsysGetProductModel(&model);
    if (R_FAILED(rc)) {
        *err = "model " + hex32(rc);
        can = false;
    } else if (model != SetSysProductModel_Nx && model != SetSysProductModel_Copper) {
        *err = std::string(L(S_RB_MODEL)) + " [" + std::to_string((int)model) + "]";
        can = false;
    }

    bool spsmOk = false, bpcOk = false;
    if (can) {
        rc = spsmInitialize();
        if (R_FAILED(rc)) { *err = "spsm " + hex32(rc); can = false; }
        else spsmOk = true;
    }
    if (can) {
        rc = bpcInitialize();
        if (R_SUCCEEDED(rc)) bpcOk = true;   // 仅作 spsm 失败时的兜底，失败本身不致命
    }
    if (can) {
        smExit();   // 连接 bpc:ams 前必须退出 sm 会话

        Handle h = 0;
        rc = svcConnectToNamedPort(&h, "bpc:ams");
        if (R_SUCCEEDED(rc)) {
            Service srv;
            serviceCreate(&srv, h);
            rc = serviceDispatch(&srv, 65001,
                    .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcMapAlias },
                    .buffers = { { g_rebootPayload, IRAM_PAYLOAD_MAX_SIZE } });
            serviceClose(&srv);
        }
        if (R_FAILED(rc)) { *err = "bpc:ams " + hex32(rc); can = false; }
    }
    if (can) {
        rc = spsmShutdown(true);
        if (R_SUCCEEDED(rc)) {
            svcSleepThread(1000000000LL);   // 正常不会返回；给系统时间完成重启
            *err = "shutdown returned";
        } else {
            *err = "shutdown " + hex32(rc);
            if (bpcOk) bpcRebootSystem();   // payload 已设置，尝试 bpc 兜底
        }
    }

    if (bpcOk) bpcExit();
    if (spsmOk) spsmExit();
    setsysExit();
    smInitialize();   // 失败返回 UI：恢复 sm 会话，避免后续联网等功能不可用
    return false;
}

static void doRebootConfirmed()
{
    g_confirmReboot = false;
    // 3.6 P0-3：后台任务未结束前禁止重启（MCP 请求也走这里兜底）
    CoreRebootCheck gate = coreRebootPrecondition(jobIsActive(), g_jobThreadRunning.load());
    if (!gate.ok) {
        toast(std::string(L(S_RB_BUSY)) + (g_job.name.empty() ? std::string() : ("  " + g_job.name)));
        return;
    }
    std::string err;
    if (!preparePayloadFile(&err)) {
        toast(std::string(L(S_RB_PREP_FAIL)) + ": " + err);
        return;
    }
    showBusy(L(S_RB_REBOOTING), "atmosphere/reboot_payload.bin", -1);
    std::string rerr;
    if (!rebootToPayloadNow(&rerr)) {
        toast(std::string(L(S_RB_FAIL)) + ": " + rerr);
        scanCard();
    }
}

static void preparePayloadOnly()
{
    std::string err;
    if (preparePayloadFile(&err)) toast(L(S_RB_PREPARED));
    else toast(std::string(L(S_RB_PREP_FAIL)) + ": " + err);
}

// ------------------------------------------------------------------ 页：诊断
static void drawDiag()
{
    int x, y, w, h;
    listArea(x, y, w, h);

    if (!g_diagDone) {
        drawT(x + 24, y + 40, L(S_DIAG_SCANNING), C_DIM);
        return;
    }

    int vis = visibleRows(h);
    int total = (int)g_diag.size();
    clampScroll(TAB_DIAG, total, vis);
    int rw = w - 18;

    for (int r = 0; r < vis && g_scroll[TAB_DIAG] + r < total; r++) {
        int i = g_scroll[TAB_DIAG] + r;
        const Diag& d = g_diag[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[TAB_DIAG]);
        drawRowBg(x, ry, rw, sel);

        uint32_t col = (d.level == 0) ? C_OK : (d.level == 1) ? C_WARN : (d.level == 2) ? C_DANGER : C_DIM;
        const char* lbl = (d.level == 0) ? "OK" : (d.level == 1) ? "!" : (d.level == 2) ? "X" : "i";
        drawSemBadge(x + 18, ry + 13, 60, lbl, col);

        std::string lv = (d.level == 0) ? L(S_LEVEL_OK) : (d.level == 1) ? L(S_LEVEL_WARN) : (d.level == 2) ? L(S_LEVEL_BAD) : L(S_LEVEL_INFO);
        int vw = pillWidth(lv.c_str());
        int textMax = (x + rw - 16 - vw - 14) - (x + 92);
        drawFit(x + 92, ry + 8, textMax, L(d.title), C_HEAD, true);
        if (!d.detail.empty()) drawFit(x + 92, ry + 46, textMax, d.detail, C_TEXT);
        drawPill(x + rw - 16 - vw, ry + 10, lv.c_str(), col);
        addHot(x, ry, rw, ROW_H, HOT_ROW_DIAG, i);
    }
    drawScrollbar(x + w - 6, y, h, total, vis, g_scroll[TAB_DIAG]);
}

// ------------------------------------------------------------------ 页：关于
static void drawAbout()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    roundRectBlend(x, y, w, h, 18, C_PANEL, 204);
    roundRectOutline(x, y, w, h, 18, C_LINE, 1);
    roundRect(x + 24, y + 1, w - 48, 4, 2, C_ACCENT);

    int innerX = x + 28, innerW = w - 56;
    int cy = y + 18;
    drawT(innerX, cy, std::string("Plugin Manager ") + PM_VERSION, C_HEAD, true);
    cy += 36;

    cy = drawWrapped(innerX, cy, innerW, L(S_ABOUT), C_TEXT) + 4;
    fillRect(innerX, cy, innerW, 1, C_LINE);
    cy += 6;

    // 3.6 P0-1：显式安全与 SHA-256 风险声明
    cy = drawWrapped(innerX, cy, innerW, L(S_ABOUT_SECURITY), C_WARN) + 4;
    fillRect(innerX, cy, innerW, 1, C_LINE);
    cy += 6;

    cy = drawWrapped(innerX, cy, innerW, L(S_HELP), C_ACCENT) + 4;
    fillRect(innerX, cy, innerW, 1, C_LINE);
    cy += 6;

    NetStatus ns;
    netGetStatus(&ns);
    std::string netLine = std::string(L(S_NET_CONFIG)) + "   " + L(S_NET_MIRRORS) + ": " +
                          (ns.mirrorsEnabled ? L(S_NET_ON) : L(S_NET_OFF)) + "  ·  " +
                          (ns.directFirst ? L(S_NET_DIRECT_FIRST) : L(S_NET_MIRROR_FIRST));
    drawFit(innerX, cy, innerW, netLine, C_TEXT);
    cy += 29;
    if (ns.mirrorsEnabled && !ns.mirrorList.empty()) {
        drawFit(innerX, cy, innerW, std::string(L(S_NET_MIRROR_LIST)) + ": " + ns.mirrorList, C_TEXT);
        cy += 29;
    }
    drawFit(innerX, cy, innerW, L(S_NET_CONFIG_PATH), C_DIM);
    cy += 28;
    {
        char capb[192];
        snprintf(capb, sizeof(capb), "github_token: %s  ·  API: %s  ·  %s: %llu MB",
                 ns.hasToken ? "on" : "off", ns.rateLimited ? "rate-limited" : "ok",
                 L(S_CAP_LINE), (unsigned long long)(backupCapBytes() / 1048576ULL));
        drawFit(innerX, cy, innerW, capb, ns.rateLimited ? C_WARN : C_DIM);
        cy += 28;
    }

    char b[256];
    snprintf(b, sizeof(b), "%s  %s     %s  %d     %s  %s",
             L(S_FW), g_fw.c_str(), L(S_PLUGINS), (int)g_inst.size(), L(S_DBDATE), DB_DATE);
    drawFit(innerX, cy, innerW, b, C_TEXT);
    cy += 29;

    // 固件适配摘要：当前固件 + 适配/注意/不适配/未验证计数 + 需要关注的名字
    int nOk = 0, nNote = 0, nBad = 0, nUnk = 0;
    std::string badNames, noteNames;
    for (int i = 0; i < kDbCount; i++) {
        CompatStatus st = compatStatusForKey(kDb[i].key);
        if (st == COMPAT_OK) nOk++;
        else if (st == COMPAT_NOTE) { nNote++; if (!noteNames.empty()) noteNames += ", "; noteNames += kDb[i].name; }
        else if (st == COMPAT_BAD) { nBad++; if (!badNames.empty()) badNames += ", "; badNames += kDb[i].name; }
        else nUnk++;
    }
    char cb[256];
    snprintf(cb, sizeof(cb), "%s %s:  %s %d · %s %d · %s %d · %s %d",
             L(S_COMPAT_SUM), g_fw.c_str(),
             L(S_COMPAT_OK), nOk, L(S_COMPAT_NOTE), nNote, L(S_COMPAT_BAD), nBad, L(S_COMPAT_UNKNOWN), nUnk);
    drawFit(innerX, cy, innerW, cb, C_ACCENT);
    cy += 27;
    if (!badNames.empty() || !noteNames.empty()) {
        std::string l = std::string(L(S_COMPAT_BAD)) + ": " + (badNames.empty() ? "-" : badNames) +
                        "   " + L(S_COMPAT_NOTE) + ": " + (noteNames.empty() ? "-" : noteNames);
        drawFit(innerX, cy, innerW, l, badNames.empty() ? C_WARN : C_DANGER);
        cy += 27;
    }
    drawFit(innerX, cy, innerW, L(S_ABOUT_MCP), C_TEXT);
    cy += 27;
    if (!g_appUpdateVer.empty()) {
        std::string up = std::string(L(S_SELFUPD_AVAIL)) + " v" + g_appUpdateVer + "  ·  " + L(S_SELFUPD_ACT);
        drawFit(innerX, cy, innerW, up, C_WARN, true);
        cy += 28;
    }
    drawFit(innerX, cy, innerW, L(S_UPDATE_SRC), C_TEXT);
    cy += 27;
    if (cy + 24 < y + h) drawFit(innerX, cy, innerW, L(S_TOUCH), C_DIM);
}

// ------------------------------------------------------------------ 详情面板
static void drawPanelBg(int x, int y, int w, int h, uint32_t accent)
{
    g_panelX = x; g_panelY = y; g_panelW = w; g_panelH = h;
    roundRectBlend(x - 10, y + 14, w + 20, h, 26, C_BLACK, 120);
    roundRectBlend(x, y, w, h, 22, C_PANEL, 240);
    roundRectOutline(x, y, w, h, 22, C_LINE, 1);
    vGrad(x + 24, y + 1, w - 48, 4, accent, C_ACCENT_D);
}

static void drawItemDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_inst.size()) { g_detailKind = 0; return; }
    const Item& it = g_inst[g_detailIdx];

    int pw = 1040, ph = 570;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    const char* lbl = (it.db >= 0) ? kDb[it.db].icon : kindText(it.kind);
    uint32_t col = (it.db >= 0) ? kDb[it.db].color : C_PANEL3;
    drawBadge(x + 32, y + 28, 64, lbl, col);
    drawFit(x + 114, y + 22, pw - 146, it.name, C_HEAD, true);
    drawFit(x + 114, y + 64, pw - 146, std::string(kindText(it.kind)) + "  ·  " + it.sub, C_DIM);

    int cy = y + 116;
    char b[384];
    snprintf(b, sizeof(b), "%s   %s", L(S_LOCAL_VER), it.verLocal.empty() ? "-" : it.verLocal.c_str());
    drawT(x + 32, cy, b, C_TEXT); cy += 38;

    snprintf(b, sizeof(b), "%s   %s   (%s)", L(S_LATEST_VER), it.vLatest.empty() ? "-" : it.vLatest.c_str(),
             it.rDate.empty() ? "-" : it.rDate.c_str());
    drawT(x + 32, cy, b, C_TEXT); cy += 38;

    if (it.db >= 0) {
        const CompatEntry* ce = nullptr;
        CompatStatus cst = compatStatusForKey(kDb[it.db].key, &ce);
        std::string rng = compatRangeText(ce);
        if (rng.empty()) rng = L(S_COMPAT_D_MISSING);
        std::string line = std::string(L(S_COMPAT_LINE)) + ": " + rng + "  [" + compatText(cst) + "]";
        drawT(x + 32, cy, line, compatColor(cst)); cy += 36;
        if (ce && ce->note[g_lang] && ce->note[g_lang][0]) { drawFit(x + 32, cy, pw - 64, ce->note[g_lang], C_DIM); cy += 30; }
        if (ce && ce->source && ce->source[0]) {
            drawFit(x + 32, cy, pw - 64, std::string(L(S_COMPAT_SRC)) + ": " + ce->source + "  (" + ce->checked + ")", C_DIM);
            cy += 30;
        }
    }

    if (it.kind == KIND_SYS) {
        snprintf(b, sizeof(b), "%s   %s %s", L(S_STATUS), it.enabled ? L(S_ON) : L(S_OFF),
                 it.enabled ? "" : L(S_REBOOT_NEEDED));
        drawT(x + 32, cy, b, it.enabled ? C_OK : C_WARN); cy += 38;
    }

    uint32_t vc = verdictColor(it.verdict);
    roundRect(x + 32, cy, pw - 64, 50, 14, C_PANEL2);
    roundRectOutline(x + 32, cy, pw - 64, 50, 14, vc, 1);
    drawT(x + 48, cy + 9, L(S_VERDICT), C_DIM);
    drawT(x + 150, cy + 9, verdictText(it.verdict), vc, true);
    cy += 66;

    if (it.db >= 0) {
        const DbEntry& e = kDb[it.db];
        cy = drawWrapped(x + 32, cy, pw - 64, e.desc[g_lang], C_TEXT) + 6;
        if (e.url && e.url[0] && cy + FONT_LINE_H < y + ph - 14) {
            drawFit(x + 32, cy, pw - 64, e.url, C_ACCENT);
        }
    }
}

static void drawRecDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_rec.size()) { g_detailKind = 0; return; }
    int di = g_rec[g_detailIdx];
    const DbEntry& e = kDb[di];
    bool inst = installedByDb(di) != nullptr;

    CacheInfo ci;
    bool cached = readCache(di, &ci);
    int pw = 1040, ph = cached ? 640 : 600;
    int x = (SCR_W - pw) / 2, y = (SCR_H - FOOT_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    drawBadge(x + 32, y + 28, 64, e.icon, e.color);
    drawFit(x + 114, y + 22, pw - 146, e.name, C_HEAD, true);
    std::string sub = kindText(e.kind);
    if (e.essential) sub += std::string("  ·  ") + L(S_ESSENTIAL);
    drawFit(x + 114, y + 64, pw - 146, sub, C_DIM);

    int cy = y + 116;
    char b[256];
    snprintf(b, sizeof(b), "%s   %s   ·   %s", L(S_LATEST), e.latest, e.date);
    drawFit(x + 32, cy, pw - 64, b, C_ACCENT); cy += 42;

    // 固件适配：声明范围 | 当前固件 | 状态；再给注意事项与依据
    const CompatEntry* ce = nullptr;
    CompatStatus cst = compatStatusForKey(e.key, &ce);
    std::string rng = compatRangeText(ce);
    if (rng.empty()) rng = L(S_COMPAT_D_MISSING);
    std::string cl = std::string(L(S_COMPAT_LINE)) + ": " + rng + "   ·   " + L(S_COMPAT_CURRENT) + " " + g_fw;
    drawFit(x + 32, cy, pw - 64, cl, compatColor(cst), true); cy += 36;
    if (ce && ce->note[g_lang] && ce->note[g_lang][0]) {
        drawFit(x + 32, cy, pw - 64, std::string(compatText(cst)) + ": " + ce->note[g_lang], C_TEXT);
        cy += 32;
    }
    if (ce && ce->source && ce->source[0]) {
        drawFit(x + 32, cy, pw - 64, std::string(L(S_COMPAT_SRC)) + ": " + ce->source + "  (" + ce->checked + ")", C_DIM);
    } else {
        drawFit(x + 32, cy, pw - 64, std::string(L(S_COMPAT_SRC)) + ": " + L(S_COMPAT_D_MISSING), C_DIM);
    }
    cy += 38;

    const char* pst = inst ? L(S_INSTALLED) : L(S_NOTINST);
    uint32_t pc = inst ? C_ACCENT : C_DIM;
    drawPill(x + 32, cy, pst, pc);
    int px = x + 32 + pillWidth(pst) + 10;
    drawPill(px, cy, compatText(cst), compatColor(cst));
    px += pillWidth(compatText(cst)) + 10;
    if (!e.repo || !e.repo[0]) {
        drawT(px + 6, cy + 6, L(S_NOENTRY), C_DIM);
    }
    if (cached) {
        const char* cstl = L(S_DL_CACHED);
        drawPill(px, cy, cstl, C_WARN);
    }
    cy += 54;

    if (cached) {
        std::string cline = std::string(L(S_DL_CACHED)) + "  v" + (ci.ver.empty() ? std::string("-") : ci.ver) +
                            "  ·  " + fmtKB(ci.size) + "  ·  " + L(S_BG_SOURCE) + ": " + sourceLabel(ci.source);
        drawFit(x + 32, cy, pw - 64, cline, C_TEXT);
        cy += 38;
    }

    cy = drawWrapped(x + 32, cy, pw - 64, e.desc[g_lang], C_TEXT) + 12;
    fillRect(x + 32, cy, pw - 64, 1, C_LINE);
    cy += 14;

    cy = drawWrapped(x + 32, cy, pw - 64, L(S_INSTALL_DESC), C_DIM) + 6;
    cy = drawWrapped(x + 32, cy, pw - 64, L(S_BAK_NOTE), C_DIM) + 6;
    if (e.url && e.url[0] && cy + FONT_LINE_H < y + ph - 12) {
        drawFit(x + 32, cy, pw - 64, e.url, C_ACCENT);
    }
}

static void crashParse(const std::string& path, std::string& tid, std::string& advice, std::string& raws)
{
    std::string data = readFileSmall(path, 256 * 1024);
    tid.clear();
    raws.clear();

    for (size_t i = 0; i + 16 <= data.size(); i++) {
        bool ok = true;
        for (int k = 0; k < 16; k++) {
            char c = data[i + k];
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) { ok = false; break; }
        }
        if (!ok) continue;
        if (data[i] != '0' || data[i + 1] != '1') continue;
        bool bl = (i == 0) || !((data[i - 1] >= '0' && data[i - 1] <= '9'));
        bool br = (i + 16 >= data.size()) || !((data[i + 16] >= '0' && data[i + 16] <= '9'));
        if (bl && br) { tid = data.substr(i, 16); break; }
    }

    std::string cur;
    for (size_t i = 0; i < data.size() && raws.size() < 600; i++) {
        unsigned char c = (unsigned char)data[i];
        if (c >= 32 && c < 127) cur += (char)c;
        else {
            if (cur.size() >= 5) {
                if (!raws.empty()) raws += " | ";
                raws += cur;
            }
            cur.clear();
        }
    }

    bool abortErr = data.find("std::abort") != std::string::npos;
    bool dataAbort = data.find("Data Abort") != std::string::npos;
    if (abortErr) advice = L(S_ADV_ABORT);
    else if (dataAbort) advice = L(S_ADV_DATAABORT);
    else if (!tid.empty()) advice = L(S_ADV_TID);
    else advice = L(S_ADV_GENERIC);
}

static void drawCrashDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_crash.size()) { g_detailKind = 0; return; }
    const std::string& p = g_crash[g_detailIdx];

    std::string tid, advice, raws;
    crashParse(p, tid, advice, raws);
    if (raws.size() > 420) raws = raws.substr(0, 420) + "…";   // raws 仅含 ASCII

    int pw = 1040, ph = 520;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_DANGER);

    std::string fn = p;
    size_t sl = p.find_last_of('/');
    if (sl != std::string::npos) fn = p.substr(sl + 1);
    drawFit(x + 32, y + 24, pw - 180, fn, C_HEAD, true);
    if (g_crash.size() > 1) {
        char ic[32];
        snprintf(ic, sizeof(ic), "%d / %d", g_detailIdx + 1, (int)g_crash.size());
        drawT(x + pw - 32 - textW(ic), y + 24, ic, C_DIM);
    }

    int cy = y + 82;
    drawT(x + 32, cy, std::string(L(S_CRASH_TID)) + "   " + (tid.empty() ? "-" : tid), tid.empty() ? C_DIM : C_WARN);
    cy += 42;

    drawT(x + 32, cy, L(S_ADVICE), C_ACCENT, true);
    cy += 40;
    cy = drawWrapped(x + 32, cy, pw - 64, advice, C_TEXT) + 8;

    fillRect(x + 32, cy, pw - 64, 1, C_LINE);
    cy += 14;
    drawWrapped(x + 32, cy, pw - 64, raws.empty() ? "-" : raws, C_DIM);
}

static const char* fixHintText(int act)
{
    if (act == FIX_HBL) return L(S_FIX_HBL);
    if (act == FIX_FUSEE) return L(S_FIX_FUSEE);
    if (act == FIX_PATCH) return L(S_FIX_PATCH);
    if (act == FIX_CLEAN) return L(S_FIX_CLEAN);
    if (act == FIX_BOOT) return L(S_FIX_BOOT);
    if (act == FIX_CRASH) return L(S_FIX_CRASH);
    if (act == FIX_EMPTYDIR) return L(S_FIX_EMPTYDIR);
    return "";
}

static void drawDiagDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_diag.size()) { g_detailKind = 0; return; }
    const Diag& d = g_diag[g_detailIdx];
    uint32_t col = (d.level == 0) ? C_OK : (d.level == 1) ? C_WARN : (d.level == 2) ? C_DANGER : C_DIM;
    uint32_t panelCol = d.isErrtable ? C_ACCENT : col;

    bool hasBox = (!d.isErrtable && (d.fix != FIX_NONE || !d.extra.empty()));
    int pw = 1040;
    int ph = d.isErrtable ? 630 : (hasBox ? 620 : 480);
    int x = (SCR_W - pw) / 2;
    int y = d.isErrtable ? 16 : (SCR_H - FOOT_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, panelCol);

    drawFit(x + 32, y + 24, pw - 220, L(d.title), C_HEAD, true);
    const char* lv = (d.level == 0) ? L(S_LEVEL_OK) : (d.level == 1) ? L(S_LEVEL_WARN) : (d.level == 2) ? L(S_LEVEL_BAD) : L(S_LEVEL_INFO);
    int lw = pillWidth(lv);
    drawPill(x + pw - lw - 32, y + 20, lv, col);

    int cy = y + 82;
    if (d.isErrtable) {
        drawWrappedLH(x + 32, cy, pw - 64, L(S_ERRTABLE_TXT), C_TEXT, 32);
        return;
    }

    if (!d.detail.empty()) {
        drawFit(x + 32, cy, pw - 64, d.detail, C_TEXT, true);
        cy += 42;
    }
    if (d.title == S_D_CRASH && !g_crash.empty()) {
        drawT(x + 32, cy, std::string(L(S_CRASH_VIEW)) + "   A", C_ACCENT);
        cy += 40;
    }
    if (!d.extra.empty()) {
        cy = drawWrappedLH(x + 32, cy, pw - 64, d.extra, C_TEXT, 28) + 6;
    }
    if (d.advice >= 0) {
        drawT(x + 32, cy, L(S_ADVICE), C_ACCENT, true);
        cy += 38;
        if (cy < y + ph - (d.fix != FIX_NONE ? 160 : 24)) {
            cy = drawWrapped(x + 32, cy, pw - 64, L(d.advice), C_TEXT) + 8;
        }
    }

    if (d.fix != FIX_NONE) {
        // 明确动作键：X 一键修复（仅程序能自动修的项才绘制，不画假按钮）
        int bh = 130, bx = x + 32, by = y + ph - bh - 14, bw = pw - 64;
        roundRect(bx, by, bw, bh, 16, C_PANEL2);
        roundRectOutline(bx, by, bw, bh, 16, C_ACCENT, 1);
        int kw = textW("X") + 18;
        roundRect(bx + 16, by + 12, kw, 36, 10, C_ACCENT);
        drawT(bx + 16 + 9, by + 16, "X", C_HEAD, true);
        drawT(bx + 16 + kw + 14, by + 16, L(S_FIX_HINT), C_HEAD, true);
        drawWrapped(bx + 16, by + 58, bw - 32, fixHintText(d.fix), C_TEXT);
        addHot(bx, by, bw, bh, HOT_DIAG_FIX, 0);
    }
}

static void drawDetail()
{
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 190);
    if (g_detailKind == 1) drawItemDetail();
    else if (g_detailKind == 2) drawRecDetail();
    else if (g_detailKind == 3) drawCrashDetail();
    else if (g_detailKind == 4) drawDiagDetail();
}

static void drawConfirm()
{
    bool ce = g_confirmEmpty;   // 3.7.2：复用同一个确认框，语义切到清理空文件夹
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 200);
    int pw = 780, ph = ce ? 340 : 300;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, ce ? C_WARN : C_ACCENT);

    drawT(x + 36, y + 28, L(ce ? S_CE_TITLE : S_RB_CONFIRM_TITLE), C_HEAD, true);
    if (ce) {
        std::string cnt = "共 " + std::to_string(g_emptyHits) + " 个";
        drawT(x + 36, y + 76, cnt.c_str(), C_WARN);
        drawWrapped(x + 36, y + 118, pw - 72, L(S_CE_BODY), C_TEXT);
    } else {
        drawWrapped(x + 36, y + 88, pw - 72, L(S_RB_CONFIRM_BODY), C_TEXT);
    }

    int bw = 230, bh = 58, gap = 28;
    int bx1 = x + pw / 2 - gap / 2 - bw;
    int bx2 = x + pw / 2 + gap / 2;
    int by = y + ph - 92;
    bool selNo = (g_confirmSel == 0);

    roundRect(bx1, by, bw, bh, 16, selNo ? C_PANEL2 : C_PANEL);
    roundRectOutline(bx1, by, bw, bh, 16, selNo ? C_ACCENT : C_LINE, selNo ? 2 : 1);
    const char* noT = L(S_RB_CONFIRM_NO);
    drawT(bx1 + (bw - textW(noT)) / 2, by + 14, noT, selNo ? C_HEAD : C_TEXT, selNo);
    addHot(bx1, by, bw, bh, HOT_CONFIRM_NO, 0);

    roundRect(bx2, by, bw, bh, 16, !selNo ? C_ACCENT : C_PANEL);
    roundRectOutline(bx2, by, bw, bh, 16, !selNo ? C_ACCENT : C_LINE, !selNo ? 2 : 1);
    const char* yesT = L(S_RB_CONFIRM_YES);
    drawT(bx2 + (bw - textW(yesT)) / 2, by + 14, yesT, C_HEAD, !selNo);
    addHot(bx2, by, bw, bh, HOT_CONFIRM_YES, 0);
}

// ------------------------------------------------------------------ 后台任务条 / 完成弹框（3.2）
static std::string jobRouteNow()
{
    int idx = g_job.routeIdx.load(std::memory_order_acquire);
    if (idx >= 0 && idx < 2) {
        char tmp[96];
        memcpy(tmp, g_job.routeBuf[idx], sizeof(tmp));
        tmp[sizeof(tmp) - 1] = 0;
        if (tmp[0]) return sourceLabel(std::string(tmp));
    }
    return std::string();
}

static void drawJobBar()
{
    int mode = jobBarState();
    if (!mode) return;
    int ph = g_job.phase.load(std::memory_order_acquire);
    bool errMode = (mode == 2);

    int x = 20, w = SCR_W - 40, h = 62;
    int y = SCR_H - FOOT_H - 70;
    uint32_t accent = errMode ? C_DANGER : (ph == BG_INSTALL ? C_WARN : C_ACCENT);

    roundRectBlend(x, y + 5, w, h, 18, C_BLACK, 100);
    roundRectBlend(x, y, w, h, 18, C_PANEL, 204);
    roundRectOutline(x, y, w, h, 18, accent, 1);
    vGrad(x + 20, y + 1, w - 40, 3, accent, C_ACCENT_D);

    const char* icon = errMode ? "!" : (ph == BG_INSTALL ? "↑" : "↓");
    roundRect(x + 14, y + 13, 36, 36, 10, C_PANEL2);
    roundRectOutline(x + 14, y + 13, 36, 36, 10, accent, 1);
    drawT(x + 14 + (36 - textW(icon)) / 2, y + 19, icon, accent, true);

    std::string name = errMode ? g_jobErrName : g_job.name;
    drawFit(x + 62, y + 5, w - 62 - 250, name, C_HEAD, true);

    if (errMode) {
        drawFit(x + 62, y + 33, w - 62 - 28, g_jobErrText, C_WARN);
        return;
    }

    size_t now = g_job.now.load(std::memory_order_relaxed);
    size_t total = g_job.total.load(std::memory_order_relaxed);
    if (total > 0 && now > total) now = total;

    std::string phaseText;
    std::string sizeText;
    if (ph == BG_FETCH) {
        phaseText = L(S_BG_FETCH);
    } else if (ph == BG_DOWNLOAD) {
        phaseText = L(S_BG_DOWNLOAD);
        sizeText = fmtKB((unsigned long long)now) + " / " + (total > 0 ? fmtKB((unsigned long long)total) : std::string("?"));
    } else if (ph == BG_FIX) {
        phaseText = L(S_FIX_RUN);
    } else {
        phaseText = L(S_BG_INSTALL);
    }
    std::string subLine = phaseText + (sizeText.empty() ? std::string() : "   " + sizeText);
    drawFit(x + 62, y + 33, 350, subLine, C_TEXT);

    // 右侧：线路 + 百分比 + 进度条；最右上角是等待池 pill（不遮挡百分比）
    int poolRight = x + w - 24;
    int pillW = 0;
    {
        int poolN = (int)g_waitPool.size();
        if (poolN > 0) {
            char pb[64];
            snprintf(pb, sizeof(pb), "%s %d", L(S_WAIT_TITLE), poolN);
            pillW = pillWidth(pb);
            int ppx = x + w - 24 - pillW;
            roundRectBlend(ppx, y + 7, pillW, 30, 15, C_PANEL2, 232);
            roundRectOutline(ppx, y + 7, pillW, 30, 15, C_ACCENT, 1);
            drawT(ppx + 12, y + 9, pb, C_ACCENT);
            addHot(ppx - 6, y + 2, pillW + 12, 42, HOT_WAITPOOL, 0);
            poolRight = ppx - 14;
        }
    }
    int rightEdge = poolRight - (pillW > 0 ? 6 : 0);
    int barX = x + 440;
    int pctReserve = 56;
    int barW = rightEdge - pctReserve - 10 - barX;
    if (barW < 160) barW = 160;
    int barY = y + 38;
    std::string route = jobRouteNow();
    if (route.empty() && (ph == BG_INSTALL || ph == BG_WAIT)) {
        // 安装阶段线路已稳定（worker 在 phase 切换前写好 source）
        if (!g_job.source.empty()) route = sourceLabel(g_job.source);
    }
    if (!route.empty()) {
        std::string rt = std::string(L(S_BG_SOURCE)) + ": " + route;
        drawFit(poolRight - 360, y + 8, 360, rt, C_DIM);
    }

    roundRect(barX, barY, barW, 10, 5, C_PANEL2);
    roundRectOutline(barX, barY, barW, 10, 5, C_LINE, 1);

    char pctBuf[16] = "";
    if (ph == BG_DOWNLOAD && total > 0) {
        int pct = (int)((unsigned long long)now * 100ULL / (unsigned long long)total);
        if (pct < 0) pct = 0;
        if (pct > 100) pct = 100;
        int fillW = barW > 10 ? (barW - 4) * pct / 100 : 0;
        if (fillW > 0) roundRect(barX + 2, barY + 2, fillW < 6 ? 6 : fillW, 6, 3, C_ACCENT);
        snprintf(pctBuf, sizeof(pctBuf), "%d%%", pct);
        drawT(rightEdge - textW(pctBuf), y + 30, pctBuf, C_ACCENT, true);
    } else {
        // 不确定进度：滑块来回移动（NEXUS 蓝，不使用第二强调色）
        int segW = 150;
        int span = barW - 4 - segW;
        if (span < 1) span = 1;
        int t = g_frameTick % 120;
        int off = (t < 60) ? (t * span / 60) : ((120 - t) * span / 60);
        roundRect(barX + 2 + off, barY + 2, segW, 6, 3, C_ACCENT);
    }
}

static void drawJobDialog()
{
    if (!g_jobDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 200);

    int pw = 820, ph = 356;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    drawT(x + 36, y + 26, L(S_DL_DONE_TITLE), C_HEAD, true);

    // 徽章 + 插件名
    const DbEntry& e = kDb[g_job.dbIndex >= 0 && g_job.dbIndex < kDbCount ? g_job.dbIndex : 0];
    drawBadge(x + 36, y + 82, 56, e.icon, e.color);
    drawFit(x + 108, y + 78, pw - 144, g_job.name, C_HEAD, true);

    std::string ver = g_job.ver.empty() ? std::string("-") : g_job.ver;
    if (!ver.empty() && ver[0] != 'v' && ver[0] != 'V') ver = "v" + ver;
    std::string info = ver + "   ·   " + fmtKB(g_job.dlSize);
    drawT(x + 108, y + 104, info, C_TEXT);

    std::string shaLine;
    if (!g_job.sha256.empty()) {
        shaLine = std::string("SHA-256: ") + shortSha(g_job.sha256);
        if (!g_job.expectedSha256.empty()) shaLine += "  ✓";
        else shaLine += "  (local)";
    } else if (g_job.expectedSha256.empty()) {
        shaLine = "SHA-256: not provided by upstream (risk)";
    } else {
        shaLine = std::string("SHA-256: ") + shortSha(g_job.expectedSha256);
    }
    drawFit(x + 108, y + 130, pw - 144, shaLine, g_job.expectedSha256.empty() ? C_WARN : C_ACCENT);

    std::string route = std::string(L(S_BG_SOURCE)) + ": " + sourceLabel(g_job.source);
    drawT(x + 36, y + 160, route, C_ACCENT);

    drawWrapped(x + 36, y + 198, pw - 72, L(S_DL_LATER_HINT), C_DIM);

    int bw = 292, bh = 60, gap = 28;
    int bx1 = x + pw / 2 - gap / 2 - bw;
    int bx2 = x + pw / 2 + gap / 2;
    int by = y + ph - 88;

    // A = 立即安装（主按钮）
    roundRect(bx1, by, bw, bh, 16, C_ACCENT);
    int kAw = textW("A") + 18;
    roundRect(bx1 + 14, by + 12, kAw, 36, 10, C_ACCENT_D);
    drawT(bx1 + 14 + 9, by + 16, "A", C_HEAD, true);
    drawT(bx1 + 14 + kAw + 14, by + 17, L(S_DL_INSTALL_NOW), C_HEAD, true);
    addHot(bx1, by, bw, bh, HOT_JOB_YES, 0);

    // B = 稍后
    roundRect(bx2, by, bw, bh, 16, C_PANEL2);
    roundRectOutline(bx2, by, bw, bh, 16, C_LINE, 1);
    int kBw = textW("B") + 18;
    roundRect(bx2 + 14, by + 12, kBw, 36, 10, C_PANEL3);
    drawT(bx2 + 14 + 9, by + 16, "B", C_ACCENT, true);
    drawT(bx2 + 14 + kBw + 14, by + 17, L(S_DL_LATER), C_TEXT, true);
    addHot(bx2, by, bw, bh, HOT_JOB_NO, 0);
}

// ------------------------------------------------------------------ fix.txt 导出后的 U 盘引导弹框（3.2）
static void drawUmsDialog()
{
    if (!g_umsDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);
    int pw = 920, ph = 440;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    drawT(x + 36, y + 28, L(S_FIXTXT_DONE_TITLE), C_HEAD, true);
    drawT(x + 36, y + 76, "sdmc:/fix.txt", C_ACCENT);
    drawWrapped(x + 36, y + 126, pw - 72, L(S_FIXTXT_BODY), C_TEXT);

    int by = y + ph - 92, bh = 60;
    int bwA = 510, bwB = 250, gap = 24;
    int bxA = x + 36;
    int bxB = bxA + bwA + gap;

    roundRect(bxA, by, bwA, bh, 16, C_ACCENT);
    int kAw = textW("A") + 18;
    roundRect(bxA + 14, by + 12, kAw, 36, 10, C_ACCENT_D);
    drawT(bxA + 14 + 9, by + 16, "A", C_HEAD, true);
    drawFit(bxA + 14 + kAw + 14, by + 17, bwA - kAw - 42, L(S_FIXTXT_UMS), C_HEAD, true);
    addHot(bxA, by, bwA, bh, HOT_UMS_YES, 0);

    roundRect(bxB, by, bwB, bh, 16, C_PANEL2);
    roundRectOutline(bxB, by, bwB, bh, 16, C_LINE, 1);
    int kBw = textW("B") + 18;
    roundRect(bxB + 14, by + 12, kBw, 36, 10, C_PANEL3);
    drawT(bxB + 14 + 9, by + 16, "B", C_ACCENT, true);
    drawT(bxB + 14 + kBw + 14, by + 17, L(S_FIXTXT_CLOSE), C_TEXT, true);
    addHot(bxB, by, bwB, bh, HOT_UMS_NO, 0);
}

// ------------------------------------------------------------------ 启动自检更新弹框（3.7.1）
static void drawSelfUpdDialog()
{
    if (!g_selfUpdDialog) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);
    int pw = 900, ph = 420;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    drawT(x + 36, y + 24, L(S_SELFUPD_AVAIL), C_HEAD, true);
    drawT(x + 36 + textW(L(S_SELFUPD_AVAIL)) + 16, y + 24, ("v" + g_appUpdateVer).c_str(), C_ACCENT, true);

    // 当前 → 最新
    std::string line = std::string("v") + PM_VERSION + "   →   v" + g_appUpdateVer;
    drawT(x + 36, y + 84, line.c_str(), C_TEXT);

    // 包大小 + 发布日期

    // 包大小 + 发布日期
    char b[160];
    if (g_appUpdateAssetSize > 0)
        snprintf(b, sizeof(b), "%s  ·  %s", coreFmtSize((unsigned long long)g_appUpdateAssetSize).c_str(),
                 g_appLive.date.empty() ? "" : g_appLive.date.c_str());
    else
        snprintf(b, sizeof(b), "%s", g_appLive.date.empty() ? "" : g_appLive.date.c_str());
    if (b[0]) drawT(x + 36, y + 132, b, C_TEXT);

    // 更新说明（自动折行）
    drawWrapped(x + 36, y + 176, pw - 72, L(S_SU_NOTE), C_TEXT);

    int by = y + ph - 92, bh = 60;
    int bw = 300, gap = 28;
    int bxA = x + pw - 36 - bw;            // 右：立即更新（默认选中）
    int bxB = bxA - gap - bw;              // 左：稍后
    bool selGo = (g_selfUpdSel == 1);

    roundRect(bxB, by, bw, bh, 16, selGo ? C_PANEL : C_PANEL2);
    roundRectOutline(bxB, by, bw, bh, 16, selGo ? C_LINE : C_ACCENT, selGo ? 1 : 2);
    int kBw = textW("B") + 18;
    roundRect(bxB + 14, by + 12, kBw, 36, 10, C_PANEL3);
    drawT(bxB + 14 + 9, by + 16, "B", C_ACCENT, true);
    drawT(bxB + 14 + kBw + 14, by + 17, L(S_DL_LATER), selGo ? C_TEXT : C_HEAD, !selGo);
    addHot(bxB, by, bw, bh, HOT_SU_LATER, 0);

    roundRect(bxA, by, bw, bh, 16, selGo ? C_ACCENT : C_PANEL);
    roundRectOutline(bxA, by, bw, bh, 16, selGo ? C_ACCENT : C_LINE, selGo ? 2 : 1);
    roundRect(bxA + 14, by + 12, kBw, 36, 10, selGo ? C_ACCENT_D : C_PANEL3);
    drawT(bxA + 14 + 9, by + 16, "A", C_HEAD, true);
    drawFit(bxA + 14 + kBw + 14, by + 17, bw - kBw - 42, L(S_SU_GO), C_HEAD, selGo);
    addHot(bxA, by, bw, bh, HOT_SU_GO, 0);
}

// ------------------------------------------------------------------ 固件不适配安装前确认框（默认取消）
static void drawCompatConfirm()
{
    if (!g_compatConfirm || g_compatDi < 0 || g_compatDi >= kDbCount) return;
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 205);
    const DbEntry& e = kDb[g_compatDi];
    const CompatEntry* ce = nullptr;
    CompatStatus cst = compatStatusForKey(e.key, &ce);
    uint32_t col = (cst == COMPAT_BAD) ? C_DANGER : C_WARN;

    int pw = 880, ph = 420;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, col);

    drawBadge(x + 36, y + 26, 56, e.icon, e.color);
    drawFit(x + 104, y + 24, pw - 140, e.name, C_HEAD, true);
    drawFit(x + 104, y + 64, pw - 140, std::string(L(S_COMPAT_CONFIRM_TITLE)) + "  [" + compatText(cst) + "]", col, true);

    std::string rng = compatRangeText(ce);
    if (rng.empty()) rng = L(S_COMPAT_D_MISSING);
    std::string rl = std::string(L(S_COMPAT_RANGE)) + ": " + rng + "      " + L(S_COMPAT_CURRENT) + ": " + g_fw;
    drawT(x + 36, y + 118, rl, C_HEAD, true);
    int cy = y + 160;
    if (ce && ce->note[g_lang] && ce->note[g_lang][0]) {
        cy = drawWrapped(x + 36, cy, pw - 72, ce->note[g_lang], C_TEXT) + 8;
    }
    drawWrapped(x + 36, cy, pw - 72, L(S_COMPAT_STILL_DL), C_DIM);

    int bw = 260, bh = 58, gap = 28;
    int bx1 = x + pw - 36 - bw - gap - bw;   // 取消（默认选中）
    int bx2 = x + pw - 36 - bw;              // 仍要下载
    int by = y + ph - 90;
    bool selNo = (g_compatSel == 0);

    roundRect(bx1, by, bw, bh, 16, selNo ? C_PANEL2 : C_PANEL);
    roundRectOutline(bx1, by, bw, bh, 16, selNo ? C_ACCENT : C_LINE, selNo ? 2 : 1);
    const char* noT = L(S_COMPAT_NO);
    drawT(bx1 + (bw - textW(noT)) / 2, by + 14, noT, selNo ? C_HEAD : C_TEXT, selNo);
    addHot(bx1, by, bw, bh, HOT_COMPAT_NO, 0);

    roundRect(bx2, by, bw, bh, 16, !selNo ? col : C_PANEL);
    roundRectOutline(bx2, by, bw, bh, 16, !selNo ? col : C_LINE, !selNo ? 2 : 1);
    const char* yesT = L(S_COMPAT_YES);
    drawT(bx2 + (bw - textW(yesT)) / 2, by + 14, yesT, C_HEAD, !selNo);
    addHot(bx2, by, bw, bh, HOT_COMPAT_YES, 0);
}

// ------------------------------------------------------------------ 总绘
static void renderFrame()
{
    g_frameTick++;
    drawBackdrop();
    g_hots.clear();
    g_panelW = 0; g_panelH = 0;

    drawHeader();
    drawSidebar();

    if (g_tab == TAB_INST) drawInstalled();
    else if (g_tab == TAB_REC) drawRecommend();
    else if (g_tab == TAB_DIAG) drawDiag();
    else if (g_tab == TAB_MCP) drawMcpPage();
    else if (g_tab == TAB_ABOUT) drawAbout();
    else if (g_tab == TAB_BOOT) drawBootPage();

    if (g_detailKind) drawDetail();
    if (g_confirmReboot) drawConfirm();
    drawJobBar();
    if (g_compatConfirm) drawCompatConfirm();
    drawJobDialog();
    if (g_umsDialog) drawUmsDialog();
    if (g_waitDialog) drawWaitDialog();
    if (g_presetDialog) drawPresetDialog();
    if (g_fwDialog) drawFwCheckDialog();
    if (g_selfUpdDialog) drawSelfUpdDialog();
    drawFooter();
    drawToast();
}

// ------------------------------------------------------------------ 动作
static void toggleModule(int idx)
{
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    Item& it = g_inst[idx];
    if (it.kind != KIND_SYS) return;

    std::string dir = std::string(ROOT) + "/atmosphere/contents/" + it.key + "/flags";
    mkdirP(dir);
    std::string on  = dir + "/boot2.flag";
    std::string off = dir + "/boot2.flag.off";

    if (it.enabled) {
        remove(off.c_str());
        if (rename(on.c_str(), off.c_str()) == 0 && !fileExists(on) && fileExists(off)) {
            it.enabled = false;
            toast(L(S_TOGGLED_OFF));
        } else {
            toast(L(S_EXPORT_FAIL));
        }
    } else {
        remove(on.c_str());
        bool ok = (rename(off.c_str(), on.c_str()) == 0) || writeFileAll(on, std::string());
        if (ok && fileExists(on)) {
            it.enabled = true;
            toast(L(S_TOGGLED_ON));
        } else {
            toast(L(S_EXPORT_FAIL));
        }
    }
}

static std::string crashStem(const std::string& p)
{
    std::string fn = p;
    size_t sl = p.find_last_of('/');
    if (sl != std::string::npos) fn = p.substr(sl + 1);
    size_t dot = fn.find_last_of('.');
    if (dot != std::string::npos) fn = fn.substr(0, dot);
    std::string out;
    for (size_t i = 0; i < fn.size() && out.size() < 40; i++) {
        char c = fn[i];
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_')
            out += c;
    }
    return out.empty() ? "report" : out;
}

static void exportCrash()
{
    if (g_crash.empty()) { toast(L(S_CRASH_EMPTY)); return; }
    int idx = g_detailIdx;
    if (g_detailKind != 3 || idx < 0 || idx >= (int)g_crash.size()) return;

    std::string tid, advice, raws;
    crashParse(g_crash[idx], tid, advice, raws);

    mkdirP(std::string(ROOT) + "/switch/PluginManager");
    std::string fname = "crash_" + crashStem(g_crash[idx]) + ".txt";
    std::string path = std::string(ROOT) + "/switch/PluginManager/" + fname;
    FILE* f = fopen(path.c_str(), "w");
    if (!f) { toast(L(S_EXPORT_FAIL)); return; }
    fprintf(f, "source: %s\n", g_crash[idx].c_str());
    fprintf(f, "fw: %s\n", g_fw.c_str());
    fprintf(f, "title_id: %s\n", tid.empty() ? "-" : tid.c_str());
    fprintf(f, "advice: %s\n\n", advice.c_str());
    fprintf(f, "raw:\n%s\n", raws.c_str());
    bool ok = fflush(f) == 0 && fclose(f) == 0;
    toast(ok ? (std::string(L(S_EXPORTED)) + "  " + fname) : L(S_EXPORT_FAIL));
}

// ------------------------------------------------------------------ 导出 fix.txt（3.2）
static std::string relFromRoot(const std::string& p)
{
    std::string R = ROOT;
    if (p.compare(0, R.size(), R) == 0) {
        std::string r = p.substr(R.size());
        while (!r.empty() && r[0] == '/') r = r.substr(1);
        return r;
    }
    return p;
}

static std::string buildDiagText()
{
    std::string o = "PluginManager diagnostics (" + std::to_string((int)g_diag.size()) + " items), firmware " + g_fw + ":\n";
    for (size_t i = 0; i < g_diag.size(); i++) {
        const Diag& d = g_diag[i];
        const char* lv = (d.level == 0) ? "OK" : (d.level == 1) ? "WARN" : (d.level == 2) ? "ERROR" : "INFO";
        o += std::string("[") + lv + "] " + L(d.title);
        if (!d.detail.empty()) o += ": " + d.detail;
        o += "\n";
        if (!d.extra.empty()) o += "    " + d.extra + "\n";
        if (d.advice >= 0) o += std::string("    advice: ") + L(d.advice) + "\n";
        if (d.fix != FIX_NONE) o += std::string("    fixable: yes - ") + fixHintText(d.fix) + "\n";
    }
    return o;
}

static std::string fixTxtContent()
{
    std::string o;
    char b[1024];
    o += "# Switch CFW fix.txt - generated by PluginManager v" PM_VERSION "\n";
    o += "# =====================================================================\n\n";
    o += "## [EN] PROMPT FOR AI\n";
    o += "You are an expert on Nintendo Switch CFW (Atmosphere, hekate, sys-patch, homebrew).\n";
    o += "This file is a diagnostic snapshot of a Switch SD card in a broken/partially working state.\n";
    o += "Task: read the diagnostics below, identify failing items, and repair the SD card contents.\n";
    o += "The SD card will be mounted as a USB drive: either plugged into a PC, or via\n";
    o += "hekate -> Tools -> USB Mass Storage. Use the paths relative to the SD root.\n";
    o += "Rules: (1) back up every file before modifying or deleting it; (2) never format the card;\n";
    o += "(3) do not touch Nintendo/ save data unless explicitly asked; (4) explain each change;\n";
    o += "(5) when downloading Atmosphere files, use official GitHub releases (Atmosphere-NX/Atmosphere).\n\n";
    o += "## [中文] 给 AI 的提示\n";
    o += "你是 Nintendo Switch CFW（Atmosphere / hekate / sys-patch / 自制软件）专家。\n";
    o += "本文件是 Switch SD 卡的诊断快照（含故障项）。请根据下面的「诊断结果」和「受影响文件」，\n";
    o += "在挂载为 U 盘的 SD 卡上直接修复（用户会把卡插到电脑，或在 hekate → Tools → USB Mass Storage 中开启 U 盘模式）。\n";
    o += "规则：(1) 修改或删除任何文件前先备份；(2) 不要格式化卡；(3) 不要动 Nintendo/ 下的存档；(4) 说明每步原因；\n";
    o += "(5) 需要下载 Atmosphere 文件时只用官方 GitHub release（Atmosphere-NX/Atmosphere）。\n\n";

    time_t nowt = time(nullptr);
    o += "# ==================== Context / 上下文 ====================\n";
    o += "model: Nintendo Switch (generic)\n";
    o += "serial: <redacted - not collected by PluginManager / 已隐去，未采集>\n";
    snprintf(b, sizeof(b), "firmware: %s\n", g_fw.c_str()); o += b;
    o += "plugin_manager_version: " PM_VERSION "\n";
    snprintf(b, sizeof(b), "generated: %s\n\n", fmtDate((long)nowt).c_str()); o += b;

    o += "# ==================== Atmosphere / boot files ====================\n";
    const char* files[] = {
        "/atmosphere/package3", "/bootloader/payloads/fusee.bin",
        "/atmosphere/hbl.nsp", "/hbmenu.nro", "/atmosphere/reboot_payload.bin",
        "/bootloader/hekate_ipl.ini"
    };
    for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        std::string p = std::string(ROOT) + files[i];
        long long sz = fileSize(p);
        if (sz >= 0) snprintf(b, sizeof(b), "%-38s exists  date=%s  size=%lld\n", files[i], fmtDate(fileMTime(p)).c_str(), sz);
        else snprintf(b, sizeof(b), "%-38s MISSING\n", files[i]);
        o += b;
    }
    {
        std::string pd = std::string(ROOT) + "/atmosphere/exefs_patches";
        long npt = newestMTimeIn(pd);
        std::vector<std::string> fl = listDir(pd);
        snprintf(b, sizeof(b), "%-38s %s  date=%s  entries=%d\n", "/atmosphere/exefs_patches/",
                 npt > 0 ? "exists" : "MISSING", fmtDate(npt).c_str(), (int)fl.size());
        o += b;
    }
    {
        std::string ini = readFileSmall(std::string(ROOT) + "/bootloader/hekate_ipl.ini", 16384);
        std::string bw = iniValue(ini, "bootwait");
        int sec = 0;
        for (size_t i = 0; i < ini.size(); i++) if (ini[i] == '[') sec++;
        snprintf(b, sizeof(b), "hekate_ipl.ini summary: bytes=%d  bootwait=%s  sections=%d\n\n",
                 (int)ini.size(), bw.empty() ? "(not set)" : bw.c_str(), sec);
        o += b;
    }

    o += "# ==================== System modules ====================\n";
    for (size_t i = 0; i < g_inst.size(); i++) {
        const Item& it = g_inst[i];
        if (it.kind != KIND_SYS) continue;
        std::string cst = "-";
        if (it.db >= 0) cst = compatText(compatStatusForKey(kDb[it.db].key));
        snprintf(b, sizeof(b), "- %s | %s | ver=%s | %s | compat=%s\n", it.key.c_str(), it.name.c_str(),
                 it.verLocal.empty() ? "?" : it.verLocal.c_str(), it.enabled ? "enabled" : "disabled", cst.c_str());
        o += b;
    }

    o += "\n# ==================== Overlays & NRO tools ====================\n";
    for (size_t i = 0; i < g_inst.size(); i++) {
        const Item& it = g_inst[i];
        if (it.kind == KIND_SYS) continue;
        std::string cst = "-";
        if (it.db >= 0) cst = compatText(compatStatusForKey(kDb[it.db].key));
        snprintf(b, sizeof(b), "- [%s] %s | %s | ver=%s | compat=%s\n", kindText(it.kind), it.name.c_str(),
                 relFromRoot(it.path).c_str(), it.verLocal.empty() ? "?" : it.verLocal.c_str(), cst.c_str());
        o += b;
    }

    snprintf(b, sizeof(b), "\n# ==================== Diagnostics (%d items) ====================\n", (int)g_diag.size());
    o += b;
    for (size_t i = 0; i < g_diag.size(); i++) {
        const Diag& d = g_diag[i];
        const char* lv = (d.level == 0) ? "OK" : (d.level == 1) ? "WARN" : (d.level == 2) ? "ERROR" : "INFO";
        o += "[" + std::string(lv) + "] ";
        o += L(d.title);
        if (!d.detail.empty()) o += ": " + d.detail;
        o += "\n";
        if (!d.extra.empty()) {
            std::string ex = d.extra;
            size_t pos = 0;
            while (pos < ex.size()) {
                size_t nl = ex.find('\n', pos);
                std::string ln = (nl == std::string::npos) ? ex.substr(pos) : ex.substr(pos, nl - pos);
                o += "    " + ln + "\n";
                if (nl == std::string::npos) break;
                pos = nl + 1;
            }
        }
        if (d.advice >= 0) { o += std::string("    advice: ") + L(d.advice) + "\n"; }
        if (d.fix != FIX_NONE) { o += std::string("    fixable: yes - ") + fixHintText(d.fix) + "\n"; }
    }

    o += "\n# ==================== Crash reports ====================\n";
    if (g_crash.empty()) o += "(none)\n";
    for (size_t i = 0; i < g_crash.size(); i++) {
        std::string tid, advice, raws;
        crashParse(g_crash[i], tid, advice, raws);
        if (raws.size() > 160) raws = raws.substr(0, 160) + "...";
        snprintf(b, sizeof(b), "- %s | size=%lld | title_id=%s\n    advice: %s\n    raw: %s\n",
                 relFromRoot(g_crash[i]).c_str(), fileSize(g_crash[i]), tid.empty() ? "-" : tid.c_str(),
                 advice.c_str(), raws.empty() ? "-" : raws.c_str());
        o += b;
    }

    o += "\n# ==================== SD space, NCA, cleanables ====================\n";
    {
        struct statvfs sv;
        if (statvfs((std::string(ROOT) + "/").c_str(), &sv) == 0 && sv.f_blocks > 0) {
            double totalGb = (double)sv.f_blocks * (double)sv.f_frsize / 1073741824.0;
            double freeGb  = (double)sv.f_bavail * (double)sv.f_frsize / 1073741824.0;
            snprintf(b, sizeof(b), "sd_free_gb: %.2f\nsd_total_gb: %.2f\n", freeGb, totalGb);
            o += b;
        }
    }
    for (size_t i = 0; i < g_diag.size(); i++) {
        if (g_diag[i].title == S_D_NCA || g_diag[i].title == S_D_FREE) {
            o += std::string("nca/storage: ") + g_diag[i].detail + "\n";
        }
    }
    snprintf(b, sizeof(b), "zero_byte_nca: %d\n", (int)g_zeroNcas.size()); o += b;
    for (size_t i = 0; i < g_zeroNcas.size(); i++) o += "  - " + g_zeroNcas[i] + "\n";
    {
        std::vector<std::string> fl;
        std::string pbase = std::string(ROOT) + "/switch/PluginManager";
        unsigned long long bytes = 0;
        collectCleanables(dlStageDir(), true, &fl, &bytes);
        collectCleanables(pbase + "/dl", true, &fl, &bytes);
        collectCleanables(pbase + "/cache", false, &fl, &bytes);
        snprintf(b, sizeof(b), "cleanable_leftovers: %d files, %s\n", (int)fl.size(), fmtKB(bytes).c_str()); o += b;
        for (size_t i = 0; i < fl.size() && i < 30; i++) o += "  - " + relFromRoot(fl[i]) + "\n";
    }

    o += "\n# ==================== Plugin x firmware compatibility ====================\n";
    o += "# checked: " + std::string(COMPAT_CHECKED) + " (current firmware " + g_fw + ")\n";
    for (int i = 0; i < kDbCount; i++) {
        const CompatEntry* ce = nullptr;
        CompatStatus st = compatStatusForKey(kDb[i].key, &ce);
        std::string rng = compatRangeText(ce);
        if (rng.empty()) rng = "undeclared";
        snprintf(b, sizeof(b), "- %s | %s | declared=%s | range=%s | source=%s\n", kDb[i].name, compatText(st),
                 (ce && ce->declared) ? "yes" : "no", rng.c_str(),
                 (ce && ce->source) ? ce->source : "(none)");
        o += b;
        if (ce && ce->note[g_lang] && ce->note[g_lang][0]) o += std::string("    note: ") + ce->note[g_lang] + "\n";
    }
    o += "\n# End of fix.txt\n";
    return o;
}

static void exportFixTxt()
{
    if (jobIsActive()) {
        toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
        return;
    }
    if (!g_diagDone) runDiag();
    std::string content = fixTxtContent();
    std::string path = std::string(ROOT) + "/fix.txt";
    if (!writeFileAtomic(path, content)) { toast(L(S_FIXTXT_FAIL)); return; }
    g_umsDialog = true;
}

static void openRecDetail(int idx)
{
    if (idx < 0 || idx >= (int)g_rec.size()) return;
    g_sel[TAB_REC] = idx;
    g_detailKind = 2;
    g_detailIdx = idx;
}

static void openInstDetail(int idx)
{
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    g_sel[TAB_INST] = idx;
    g_detailKind = 1;
    g_detailIdx = idx;
}

static void openDiagDetail(int idx)
{
    if (!g_diagDone || idx < 0 || idx >= (int)g_diag.size()) return;
    g_sel[TAB_DIAG] = idx;
    g_detailKind = 4;
    g_detailIdx = idx;
}

static void openDiagFromDetail()
{
    if (g_detailKind != 4 || g_detailIdx < 0 || g_detailIdx >= (int)g_diag.size()) return;
    if (g_diag[g_detailIdx].title != S_D_CRASH) return;
    if (g_crash.empty()) { toast(L(S_CRASH_EMPTY)); return; }
    g_detailKind = 3;
    g_detailIdx = 0;
}

static void moveSel(int delta)
{
    int total = 0;
    if (g_tab == TAB_INST) total = (int)g_inst.size();
    else if (g_tab == TAB_REC) total = (int)g_rec.size();
    else if (g_tab == TAB_DIAG) total = (int)g_diag.size();
    if (total <= 0) return;
    int& s = g_sel[g_tab];
    s += delta;
    if (s < 0) s = 0;
    if (s >= total) s = total - 1;
}

static void activate()
{
    if (g_tab == TAB_INST) {
        if (g_inst.empty()) { toast(L(S_EMPTY)); return; }
        openInstDetail(g_sel[TAB_INST]);
    } else if (g_tab == TAB_REC) {
        if (g_rec.empty()) { toast(L(S_EMPTY)); return; }
        openRecDetail(g_sel[TAB_REC]);
    } else if (g_tab == TAB_BOOT) {
        g_confirmSel = 0;
        g_confirmReboot = true;
    } else if (g_tab == TAB_DIAG) {
        if (!g_diagDone) return;
        if (g_diag.empty()) { toast(L(S_EMPTY)); return; }
        openDiagDetail(g_sel[TAB_DIAG]);
    } else if (g_tab == TAB_MCP) {
        handleHot(Hot{0, 0, 0, 0, HOT_MCP_TOGGLE, 0});
    } else if (g_tab == TAB_ABOUT) {
        startSelfUpdate();
    }
}

// 3.5：推荐页筛选循环 + 系统键盘搜索 + 套餐弹框
static void recFilterCycle()
{
    g_recFilter = (g_recFilter + 1) % REC_FILTER_COUNT;
    g_sel[TAB_REC] = 0;
    g_scroll[TAB_REC] = 0;
    rebuildRecView();
    toast(std::string(L(S_FILTER)) + ": " + recFilterLabel() + "  (" + std::to_string((int)g_rec.size()) + ")");
}

static void recOpenSearch()
{
#ifdef __SWITCH__
    SwkbdConfig kbd;
    if (R_SUCCEEDED(swkbdCreate(&kbd, 0))) {
        swkbdConfigMakePresetDefault(&kbd);
        swkbdConfigSetHeaderText(&kbd, L(S_SEARCH));
        swkbdConfigSetGuideText(&kbd, L(S_SEARCH_HINT));
        if (!g_recQuery.empty()) swkbdConfigSetInitialText(&kbd, g_recQuery.c_str());
        swkbdConfigSetStringLenMax(&kbd, 48);   // 与 buffer 容量匹配，避免超长输入被截断
        char buf[256];
        memset(buf, 0, sizeof(buf));
        Result rc = swkbdShow(&kbd, buf, sizeof(buf));
        swkbdClose(&kbd);
        if (R_SUCCEEDED(rc)) {
            g_recQuery = utf8Trunc(buf, 144);
            g_sel[TAB_REC] = 0;
            g_scroll[TAB_REC] = 0;
            rebuildRecView();
            toast(g_recQuery.empty() ? std::string(L(S_SEARCH_CLEAR)) : (std::string(L(S_SEARCH)) + ": " + g_recQuery));
        }
    }
#else
    toast(L(S_SEARCH_HINT));
#endif
}

static void presetOpen()
{
    g_presetDialog = true;
    g_presetSel = 0;
    g_detailKind = 0;
    g_confirmReboot = false;
    g_umsDialog = false;
    g_compatConfirm = false;
    g_waitDialog = false;
    g_fwDialog = false;
}

static void handleHot(const Hot& h)
{
    switch (h.act) {
    case HOT_TAB:
        if (h.arg >= 0 && h.arg < TAB_COUNT) g_tab = h.arg;
        break;
    case HOT_MCP_TOGGLE: {
        if (mcpIsRunning()) {
            mcpStop();
            toast(L(S_MCP_STOPPED_TOAST));
        } else {
            mcpReloadConfig();
            mcpStart();
            McpStatus st; mcpGetStatus(&st);
            if (st.running) toast(std::string(L(S_MCP_STARTED)) + "  " + st.url);
            else toast(std::string(L(S_MCP_FAILED)) + ": " + st.lastError);
        }
        break;
    }
    case HOT_MCP_RO:
        mcpToggleReadOnly();
        { McpStatus st; mcpGetStatus(&st); toast(st.readOnly ? L(S_MCP_RO_ON) : L(S_MCP_RO_OFF)); }
        break;
    case HOT_LANG:
        g_lang = (g_lang + 1) % LNG_COUNT;
        rebuildRecView();
        break;
    case HOT_EXIT:
        g_quit = true;
        break;
    case HOT_ROW_INST: openInstDetail(h.arg); break;
    case HOT_ROW_REC: openRecDetail(h.arg); break;
    case HOT_ROW_DIAG: openDiagDetail(h.arg); break;
    case HOT_SU_GO:
        g_selfUpdDialog = false;
        startSelfUpdate();
        break;
    case HOT_SU_LATER:
        g_selfUpdSnoozedVer = g_appUpdateVer;
        g_selfUpdDialog = false;
        break;
    case HOT_BOOT_REBOOT:
        g_confirmSel = 0;
        g_confirmReboot = true;
        break;
    case HOT_BOOT_PREP: preparePayloadOnly(); break;
    case HOT_BACK:
        if (g_confirmReboot) g_confirmReboot = false;
        else g_detailKind = 0;
        break;
    case HOT_INSTALL:
        if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
            int di = g_rec[g_detailIdx];
            CacheInfo ci;
            startInstall(di, readCache(di, &ci));
        }
        break;
    case HOT_CLEAN_CACHE:
        if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
            if (jobIsActive()) {
                toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
            } else {
                cleanCache(g_rec[g_detailIdx]);
                toast(L(S_DL_CACHE_CLEANED));
            }
        }
        break;
    case HOT_JOB_YES:
        if (g_jobDialog) {
            g_job.decide.store(1, std::memory_order_release);
            g_jobDialog = false;
        }
        break;
    case HOT_JOB_NO:
        if (g_jobDialog) {
            g_job.decide.store(2, std::memory_order_release);
            g_jobDialog = false;
            toast(L(S_DL_CACHE_SAVED));
        }
        break;
    case HOT_TOGGLE:
        if (g_detailKind == 1 && g_detailIdx >= 0 && g_detailIdx < (int)g_inst.size())
            toggleModule(g_detailIdx);
        break;
    case HOT_EXPORT:
        if (g_detailKind == 3) exportCrash();
        break;
    case HOT_CRASH_VIEW:
        openDiagFromDetail();
        break;
    case HOT_DIAG_FIX:
        if (g_detailKind == 4 && g_detailIdx >= 0 && g_detailIdx < (int)g_diag.size() &&
            g_diag[g_detailIdx].fix != FIX_NONE) {
            int act = g_diag[g_detailIdx].fix;
            if (act == FIX_EMPTYDIR) {          // 3.7.2：删目录前先二次确认，默认「取消」
                g_confirmSel = 0;
                g_confirmEmpty = true;
                g_confirmReboot = true;
            } else startFix(act);
        }
        break;
    case HOT_EXPORT_FIX:
        exportFixTxt();
        break;
    case HOT_UMS_NO:
        g_umsDialog = false;
        break;
    case HOT_UMS_YES:
        if (g_umsDialog) {
            g_umsDialog = false;
            g_confirmSel = 0;          // 默认仍是「取消」
            g_confirmReboot = true;    // 与 TAB_BOOT 一样必须二次确认
        }
        break;
    case HOT_COMPAT_NO:
        g_compatConfirm = false;
        break;
    case HOT_COMPAT_YES:
        if (g_compatConfirm) {
            g_compatConfirm = false;
            int di = g_compatDi;
            bool fc = g_compatFromCache;
            startInstallNow(di, fc);
        }
        break;
    case HOT_CONFIRM_NO:
        g_confirmReboot = false;
        g_confirmEmpty = false;
        break;
    case HOT_CONFIRM_YES:
        if (g_confirmEmpty) {
            g_confirmEmpty = false;
            g_confirmReboot = false;
            startFix(FIX_EMPTYDIR);
        } else doRebootConfirmed();
        break;
    case HOT_WAITPOOL:
        openWaitDialog();
        break;
    case HOT_WAIT_CLOSE:
        g_waitDialog = false;
        break;
    case HOT_WAIT_DEL:
        waitPoolRemove(h.arg);
        break;
    case HOT_WAIT_ROW:
        if (h.arg >= 0 && h.arg < (int)g_waitPool.size()) g_waitSel = h.arg;
        break;
    case HOT_REC_FILTER: recFilterCycle(); break;
    case HOT_REC_SEARCH: recOpenSearch(); break;
    case HOT_REC_CLEAR:
        g_recQuery.clear();
        g_sel[TAB_REC] = 0;
        g_scroll[TAB_REC] = 0;
        rebuildRecView();
        toast(L(S_SEARCH_CLEAR));
        break;
    case HOT_PRESET_ROW: presetApply(h.arg); break;
    case HOT_PRESET_CLOSE: g_presetDialog = false; break;
    case HOT_FWCHK_OK: g_fwDialog = false; break;
    default: break;
    }
}

static bool isDetailHot(int act)
{
    return act == HOT_BACK || act == HOT_INSTALL || act == HOT_TOGGLE || act == HOT_EXPORT ||
           act == HOT_CRASH_VIEW || act == HOT_CLEAN_CACHE || act == HOT_DIAG_FIX ||
           act == HOT_EXPORT_FIX;
}

static void handleTouch()
{
    static bool prevDown = false;
    HidTouchScreenState ts;
    memset(&ts, 0, sizeof(ts));
    hidGetTouchScreenStates(&ts, 1);
    bool down = (ts.count > 0);
    int tx = down ? (int)ts.touches[0].x : 0;
    int ty = down ? (int)ts.touches[0].y : 0;

    if (down && !prevDown) {
        bool handled = false;
        for (int i = (int)g_hots.size() - 1; i >= 0; i--) {
            const Hot& h = g_hots[i];
            if (g_umsDialog) {
                if (h.act != HOT_UMS_YES && h.act != HOT_UMS_NO) continue;
            } else if (g_jobDialog) {
                if (h.act != HOT_JOB_YES && h.act != HOT_JOB_NO) continue;
            } else if (g_compatConfirm) {
                if (h.act != HOT_COMPAT_NO && h.act != HOT_COMPAT_YES && h.act != HOT_BACK) continue;
            } else if (g_confirmReboot) {
                if (h.act != HOT_CONFIRM_NO && h.act != HOT_CONFIRM_YES && h.act != HOT_BACK) continue;
            } else if (g_waitDialog) {
                if (h.act != HOT_WAIT_CLOSE && h.act != HOT_WAIT_DEL && h.act != HOT_WAIT_ROW) continue;
            } else if (g_presetDialog) {
                if (h.act != HOT_PRESET_ROW && h.act != HOT_PRESET_CLOSE) continue;
            } else if (g_fwDialog) {
                if (h.act != HOT_FWCHK_OK) continue;
            } else if (g_detailKind) {
                if (!isDetailHot(h.act)) continue;
            }
            if (tx >= h.x && tx <= h.x + h.w && ty >= h.y && ty <= h.y + h.h) {
                handleHot(h);
                handled = true;
                break;
            }
        }
        if (!handled && (g_presetDialog || g_waitDialog || g_fwDialog)) {
            // 点遮罩空白处关闭非危险弹框（安装/卸载确认框保持显式选择，防误触）
            g_presetDialog = false;
            g_waitDialog = false;
            g_fwDialog = false;
            handled = true;
        }
        if (!handled && !g_umsDialog && !g_jobDialog && !g_compatConfirm && !g_confirmReboot && !g_waitDialog &&
            !g_presetDialog && !g_fwDialog && g_detailKind && g_panelH > 0) {
            // 点详情面板内部不关闭；点面板外关闭
            bool inside = tx >= g_panelX && tx <= g_panelX + g_panelW &&
                          ty >= g_panelY && ty <= g_panelY + g_panelH;
            if (!inside) g_detailKind = 0;
        }
    }
    prevDown = down;
}

// ------------------------------------------------------------------ main
int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysFirmwareVersion fwv;
        memset(&fwv, 0, sizeof(fwv));
        if (R_SUCCEEDED(setsysGetFirmwareVersion(&fwv))) {
            char b[64];
            snprintf(b, sizeof(b), "%d.%d.%d", (int)fwv.major, (int)fwv.minor, (int)fwv.micro);
            g_fw = b;
        }
        setsysExit();
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();

    framebufferCreate(&g_fb, nwindowGetDefault(), SCR_W, SCR_H, PIXEL_FORMAT_RGBA_8888, 2);
    framebufferMakeLinear(&g_fb);

    bgInit();   // 解码内嵌背景图（data/bg.jpg），失败则退回纯色底

    netSetRoot(ROOT);
    netReloadConfig();
    mcpSetRoot(ROOT);
    mcpSetSystem(g_fw, "Nintendo Switch (generic)");
    mcpSetRebootGate(rebootGateCb);

    loadVerCache();   // 上次在线检测到的最新版本（离线兜底），随后后台实时刷新
    loadVerHashCache();  // 3.6.1：本地哈希缓存 + 历史版本指纹台账
    scanCard();
    enqueueShaMissing(); // 队列为空则全部命中缓存，不产生 IO
    tidyEmptyDirs();         // 顺手清掉上次运行留下的空目录
    pruneStorage();          // 3.5：回收站 + 备份 超过 backup_cap_mb（默认 1 GB）自动清理最旧条目
    fwCheckupOnStartup();    // 3.5：固件号相对上次运行有变化 → 弹出适配体检报告
    // 3.7.1：先单独查一次本体（1 个请求，1~2 秒出结果 → 有新版立刻弹框），查完再跑全量刷新
    g_needFullRefresh = true;
    if (!startSelfCheck()) { g_needFullRefresh = false; startUpdThread(); }

    int holdDir = 0;
    int holdCnt = 0;

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 dn = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);

        pollJob();
        pollSelfCheck();   // 3.7.1：启动自检自身更新
        pollUpdates();
        pollShaQueue();
        {
            static int tidyTick = 0;
            if ((tidyTick++ % 600) == 0) tidyEmptyDirs();   // 单次仅 4 次 rmdir，空的才成功
        }
        // 空闲时自动刷新在线版本：启动已触发一次，之后缓存超过 6 小时自动再刷（3.5：配合 ETag 304，保护 API 配额）；
        // 失败 5 分钟退避，撞限流则 1 小时 / 15 分钟退避。判定逻辑在 core.cpp，与宿主单测共用一份实现
        {
            bool idleOk = !g_updRunning.load() && !g_selfChkRunning.load() && !jobIsActive() &&
                          (g_tab == TAB_INST || g_tab == TAB_REC) &&
                          g_detailKind == 0 && !g_waitDialog;
            if (coreShouldAutoRefresh(epochNow(), g_lastUpdAt, g_updAttemptAt, netRateLimited(), idleOk))
                startUpdThread();
        }

        if (mcpTakeRebootRequest()) {
            doRebootConfirmed();
        }
        {
            // MCP 快照每 5 秒刷新一次即可（原来每 45 帧≈0.75 秒就重跑一遍诊断并生成两份长文本，
            // 开着 MCP 时明显拖帧）
            static int mcpTick = 0;
            if (mcpIsRunning() && (mcpTick++ % 300) == 0) {
                if (!g_diagDone) runDiag();
                mcpSetSystem(g_fw, "Nintendo Switch (generic)");
                mcpUpdateSnapshot(buildDiagText(), fixTxtContent());
            }
        }

        if (g_quit) break;

        if (g_selfUpdDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & (HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_L | HidNpadButton_R))
                g_selfUpdSel = 1 - g_selfUpdSel;
            if (dn & (HidNpadButton_Up | HidNpadButton_Down | HidNpadButton_StickLUp | HidNpadButton_StickLDown))
                g_selfUpdSel = 1 - g_selfUpdSel;
            if (dn & HidNpadButton_B) {                 // 稍后：本次运行不再打扰
                g_selfUpdSnoozedVer = g_appUpdateVer;
                g_selfUpdDialog = false;
            }
            if (dn & HidNpadButton_A) {
                bool go = (g_selfUpdSel == 1);
                g_selfUpdDialog = false;
                if (go) startSelfUpdate();
                else g_selfUpdSnoozedVer = g_appUpdateVer;
            }
        } else if (g_jobDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_A) {
                g_job.decide.store(1, std::memory_order_release);
                g_jobDialog = false;
            } else if (dn & HidNpadButton_B) {
                g_job.decide.store(2, std::memory_order_release);
                g_jobDialog = false;
                toast(L(S_DL_CACHE_SAVED));
            }
        } else if (g_umsDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_B) g_umsDialog = false;
            else if (dn & HidNpadButton_A) {
                g_umsDialog = false;
                g_confirmSel = 0;        // 与触屏一致：必须再确认一次，默认取消
                g_confirmReboot = true;
            }
        } else if (g_compatConfirm) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_B) g_compatConfirm = false;
            if (dn & (HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_L | HidNpadButton_R))
                g_compatSel = 1 - g_compatSel;
            if (dn & HidNpadButton_A) {
                if (g_compatSel == 0) {
                    g_compatConfirm = false;
                } else {
                    g_compatConfirm = false;
                    int di = g_compatDi;
                    bool fc = g_compatFromCache;
                    startInstallNow(di, fc);
                }
            }
        } else if (g_confirmReboot) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_B) { g_confirmReboot = false; g_confirmEmpty = false; }
            if (dn & (HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_L | HidNpadButton_R))
                g_confirmSel = 1 - g_confirmSel;
            if (dn & HidNpadButton_A) {
                if (g_confirmSel == 0) { g_confirmReboot = false; g_confirmEmpty = false; }
                else if (g_confirmEmpty) { g_confirmEmpty = false; g_confirmReboot = false; startFix(FIX_EMPTYDIR); }
                else doRebootConfirmed();
            }
        } else if (g_presetDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & (HidNpadButton_B | HidNpadButton_Minus)) g_presetDialog = false;
            else {
                if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) g_presetSel = (g_presetSel + kPresetCount - 1) % kPresetCount;
                if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) g_presetSel = (g_presetSel + 1) % kPresetCount;
                if (dn & HidNpadButton_A) presetApply(g_presetSel);
            }
        } else if (g_fwDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & (HidNpadButton_A | HidNpadButton_B)) g_fwDialog = false;
        } else if (g_waitDialog) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & (HidNpadButton_B | HidNpadButton_Minus)) g_waitDialog = false;
            else if (!g_waitPool.empty()) {
                int wn = (int)g_waitPool.size();
                if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) g_waitSel = (g_waitSel + wn - 1) % wn;
                if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) g_waitSel = (g_waitSel + 1) % wn;
                if (dn & HidNpadButton_X) waitPoolRemove(g_waitSel);
            }
        } else if (g_detailKind) {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_B) g_detailKind = 0;
            else if (dn & HidNpadButton_A) {
                if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
                    int di = g_rec[g_detailIdx];
                    CacheInfo ci;
                    startInstall(di, readCache(di, &ci));
                } else if (g_detailKind == 4) {
                    openDiagFromDetail();
                }
            } else if (dn & HidNpadButton_X) {
                if (g_detailKind == 1 && g_detailIdx >= 0 && g_detailIdx < (int)g_inst.size())
                    toggleModule(g_detailIdx);
                else if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
                    if (jobIsActive()) {
                        toast(std::string(L(S_BG_BUSY)) + (g_job.name.empty() ? std::string("-") : g_job.name));
                    } else {
                        cleanCache(g_rec[g_detailIdx]);
                        toast(L(S_DL_CACHE_CLEANED));
                    }
                } else if (g_detailKind == 3) exportCrash();
                else if (g_detailKind == 4 && g_detailIdx >= 0 && g_detailIdx < (int)g_diag.size() &&
                         g_diag[g_detailIdx].fix != FIX_NONE)
                    startFix(g_diag[g_detailIdx].fix);
            } else if (dn & HidNpadButton_Y) {
                if (g_detailKind == 4) exportFixTxt();   // 与底部「Y 导出 fix.txt」提示保持一致
                else { g_lang = (g_lang + 1) % LNG_COUNT; rebuildRecView(); }
            } else if (g_detailKind == 3 && !g_crash.empty()) {
                if (dn & (HidNpadButton_Left | HidNpadButton_L)) {
                    g_detailIdx = (g_detailIdx + (int)g_crash.size() - 1) % (int)g_crash.size();
                }
                if (dn & (HidNpadButton_Right | HidNpadButton_R)) {
                    g_detailIdx = (g_detailIdx + 1) % (int)g_crash.size();
                }
            }
        } else {
            if (dn & HidNpadButton_Plus) { g_quit = true; break; }
            if (dn & HidNpadButton_Minus) { openWaitDialog(); }
            if (dn & HidNpadButton_Y) {
                if (g_tab == TAB_DIAG) exportFixTxt();
                else if (g_tab == TAB_REC) recFilterCycle();          // 3.5：推荐页筛选
                else if (g_tab == TAB_INST) updateAllInstalled();     // 3.5：一键全部更新
                else { g_lang = (g_lang + 1) % LNG_COUNT; rebuildRecView(); }
            }
            if (dn & HidNpadButton_ZR) { if (g_tab == TAB_REC) recOpenSearch(); }
            if (dn & HidNpadButton_ZL) { if (g_tab == TAB_REC) presetOpen(); }

            if (dn & (HidNpadButton_Right | HidNpadButton_R)) { g_tab = (g_tab + 1) % TAB_COUNT; holdDir = 0; }
            if (dn & (HidNpadButton_Left | HidNpadButton_L)) { g_tab = (g_tab + TAB_COUNT - 1) % TAB_COUNT; holdDir = 0; }

            if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) { moveSel(-1); holdDir = -1; holdCnt = 0; }
            if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) { moveSel(1); holdDir = 1; holdCnt = 0; }

            if (dn & HidNpadButton_A) activate();
            if (dn & HidNpadButton_X) {
                if (g_tab == TAB_BOOT) preparePayloadOnly();
                else if (g_tab == TAB_DIAG) { g_diagDone = false; runDiag(); toast(L(S_DONE)); }
                else if (g_tab == TAB_MCP) handleHot(Hot{0, 0, 0, 0, HOT_MCP_RO, 0});
                else if (g_tab == TAB_INST || g_tab == TAB_REC || g_tab == TAB_ABOUT) checkUpdates();
            }
        }

        if (!g_detailKind && !g_confirmReboot && holdDir != 0) {
            bool still = (holdDir < 0) ? ((held & (HidNpadButton_Up | HidNpadButton_StickLUp)) != 0)
                                       : ((held & (HidNpadButton_Down | HidNpadButton_StickLDown)) != 0);
            if (!still) { holdDir = 0; holdCnt = 0; }
            else {
                holdCnt++;
                if (holdCnt > 22 && (holdCnt % 4) == 0) moveSel(holdDir);
            }
        }

        handleTouch();

        if (!g_diagDone && g_tab == TAB_DIAG) {
            runDiag();
        }

        u32 stride = 0;
        void* base = framebufferBegin(&g_fb, &stride);
        g_buf = (uint8_t*)base;
        g_stride = (int)stride;
        renderFrame();
        framebufferEnd(&g_fb);

        svcSleepThread(16666666L);
    }

    mcpStop();            // 退出应用时停止 MCP 服务并回收线程
    stopUpdThreadAndJoin();
    cancelJobAndJoin();   // 退出前安全取消后台下载并回收线程，避免退出卡死
    netExit();
    tidyEmptyDirs();         // 退出前再清一次，别在卡上留空目录
    framebufferClose(&g_fb);
    return 0;
}
