// Plugin Manager 3.1 — Nintendo Switch homebrew (pure libnx)
// 已装插件管理 / 模块启停 / 推荐+简介+图标+在线安装 / 重启到 hekate / 磁盘与崩溃诊断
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

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <unistd.h>

#include "font.h"
#include "strings.h"
#include "net.h"
#include "unzip.h"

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
static int  g_confirmSel = 0;       // 0 = 取消（默认安全），1 = 重启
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

static void mkdirP(const std::string& p)
{
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i] == '/' && i > 2) mkdir(p.substr(0, i).c_str(), 0777);
    }
    mkdir(p.c_str(), 0777);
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

static std::string fmtKB(unsigned long long b)
{
    char t[64];
    if (b < 1024ULL * 1024ULL) snprintf(t, sizeof(t), "%llu KB", b / 1024ULL);
    else snprintf(t, sizeof(t), "%.1f MB", (double)b / 1048576.0);
    return std::string(t);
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
};

struct Diag {
    int level = 0;        // 0 正常 1 注意 2 异常
    int title = 0;        // S_ id
    int advice = -1;      // S_ id，-1 无
    std::string detail;
    bool isErrtable = false;
};

static std::vector<Item>        g_inst;
static std::vector<int>         g_rec;
static std::vector<std::string> g_crash;
static std::vector<Diag>        g_diag;
static bool                     g_diagDone = false;

static int  g_tab = 0;
static int  g_sel[5] = { 0, 0, 0, 0, 0 };
static int  g_scroll[5] = { 0, 0, 0, 0, 0 };

// 详情层：0 无 1 已装项 2 推荐项 3 崩溃报告 4 诊断项
static int  g_detailKind = 0;
static int  g_detailIdx = 0;

static std::string g_toast;
static int         g_toastT = 0;
static std::string g_fw = "?";
static std::string g_busySub;

static const char* ROOT = "sdmc:";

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
    const char* pa = a.c_str();
    const char* pb = b.c_str();
    for (int seg = 0; seg < 4; seg++) {
        while (*pa && (*pa < '0' || *pa > '9')) pa++;
        while (*pb && (*pb < '0' || *pb > '9')) pb++;
        int va = 0, vb = 0;
        bool ha = false, hb = false;
        while (*pa >= '0' && *pa <= '9') { va = va * 10 + (*pa - '0'); pa++; ha = true; }
        while (*pb >= '0' && *pb <= '9') { vb = vb * 10 + (*pb - '0'); pb++; hb = true; }
        if (!ha && !hb) break;
        if (va != vb) return va < vb ? -1 : 1;
    }
    return 0;
}

static int dbFind(const std::string& key)
{
    for (int i = 0; i < kDbCount; i++)
        if (key == kDb[i].key) return i;
    return -1;
}

static void computeVerdict(Item& it)
{
    if (it.db < 0) { it.verdict = VER_UNKNOWN; return; }
    const DbEntry& e = kDb[it.db];
    if (it.vLatest.empty()) it.vLatest = e.latest ? e.latest : "";
    if (it.rDate.empty())   it.rDate = e.date ? e.date : "";
    if (it.rUrl.empty())    it.rUrl = e.url ? e.url : "";
    if (it.verLocal.empty() || it.vLatest.empty()) { it.verdict = VER_UNKNOWN; return; }
    it.verdict = (cmpVer(it.verLocal, it.vLatest) >= 0) ? VER_OK : VER_UPDATE;
}

static void clampSelections()
{
    int totals[5] = { (int)g_inst.size(), (int)g_rec.size(), 0, (int)g_diag.size(), 0 };
    for (int t = 0; t < 5; t++) {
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
    }

    g_rec.clear();
    for (int i = 0; i < kDbCount; i++) g_rec.push_back(i);
    std::sort(g_rec.begin(), g_rec.end(), [](int a, int b) {
        if (kDb[a].essential != kDb[b].essential) return kDb[a].essential > kDb[b].essential;
        return a < b;
    });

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

// ------------------------------------------------------------------ 忙碌 / 进度
static void renderBusy(const char* title, const std::string& sub, double frac)
{
    fillRect(0, 0, SCR_W, SCR_H, C_BG);
    int pw = 760, ph = 264;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    roundRectBlend(x - 8, y + 14, pw + 16, ph, 26, C_BLACK, 120);
    roundRect(x, y, pw, ph, 22, C_PANEL);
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

static void dlProgress(size_t now, size_t total)
{
    char b[200];
    if (total > 0) {
        snprintf(b, sizeof(b), "%s   %s / %s", g_busySub.c_str(),
                 fmtKB((unsigned long long)now).c_str(), fmtKB((unsigned long long)total).c_str());
        double frac = (double)now / (double)total;
        showBusy(L(S_DOWNLOADING), b, frac);
    } else {
        snprintf(b, sizeof(b), "%s   %s", g_busySub.c_str(), fmtKB((unsigned long long)now).c_str());
        showBusy(L(S_DOWNLOADING), b, -1.0);
    }
}

// ------------------------------------------------------------------ 检查更新
static void checkUpdates()
{
    if (!netInit()) { toast(L(S_NETFAIL)); return; }

    std::vector<int> targets;
    for (size_t i = 0; i < g_inst.size(); i++) {
        int di = g_inst[i].db;
        if (di >= 0 && kDb[di].repo && kDb[di].repo[0]) targets.push_back((int)i);
    }
    int total = (int)targets.size();
    if (total == 0) { toast(L(S_NOENTRY)); return; }

    int okCnt = 0, failCnt = 0;
    std::string lastErr;
    for (int n = 0; n < total; n++) {
        int idx = targets[n];
        char sub[160];
        snprintf(sub, sizeof(sub), "%s  (%d/%d)", g_inst[idx].name.c_str(), n + 1, total);
        showBusy(L(S_CHECKING), sub, (double)n / (double)total);

        ReleaseInfo ri;
        if (netFetchLatest(kDb[g_inst[idx].db].repo, &ri)) {
            g_inst[idx].vLatest = ri.tag;
            g_inst[idx].rDate = ri.date;
            g_inst[idx].rUrl = ri.url;
            computeVerdict(g_inst[idx]);
            okCnt++;
        } else {
            failCnt++;
            if (lastErr.empty()) lastErr = ri.err;
        }
    }
    showBusy(L(S_CHECKING), L(S_DONE), 1.0);

    char b[360];
    if (failCnt > 0) {
        snprintf(b, sizeof(b), "%s %d/%d  ·  %s %d: %s", L(S_DONE), okCnt, total,
                 L(S_FAIL), failCnt, lastErr.empty() ? "-" : lastErr.c_str());
    } else {
        snprintf(b, sizeof(b), "%s %d/%d", L(S_DONE), okCnt, total);
    }
    toast(b);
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

    // 1) 名字含 hint 的 zip（保留完整目录结构里的语言包等附加文件）
    if (!hint.empty()) {
        for (size_t i = 0; i < ri.assets.size(); i++) {
            std::string n = toLower(ri.assets[i].name);
            if (isZip(n) && n.find(hint) != std::string::npos) { *out = ri.assets[i]; return true; }
        }
    }
    // 2) 名字含 hint 的 ovl / nro 直链
    if (!hint.empty()) {
        for (size_t i = 0; i < ri.assets.size(); i++) {
            std::string n = toLower(ri.assets[i].name);
            if (isBin(n) && n.find(hint) != std::string::npos) { *out = ri.assets[i]; return true; }
        }
    }
    // 3) 任意 ovl / nro 直链
    for (size_t i = 0; i < ri.assets.size(); i++) {
        if (isBin(ri.assets[i].name)) { *out = ri.assets[i]; return true; }
    }
    // 4) 任意 zip（排除源码包 / latest.zip）
    for (size_t i = 0; i < ri.assets.size(); i++) {
        if (isZip(ri.assets[i].name)) { *out = ri.assets[i]; return true; }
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

static void installEntry(int di)
{
    if (di < 0 || di >= kDbCount) return;
    const DbEntry& e = kDb[di];
    if (!e.repo || !e.repo[0]) {
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + ": " + L(S_NOENTRY));
        return;
    }
    if (!netInit()) { toast(L(S_NETFAIL)); return; }

    g_busySub = e.name;
    showBusy(L(S_CHECKING), e.name, -1);

    ReleaseInfo ri;
    if (!netFetchLatest(e.repo, &ri)) {
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + ": " + L(S_NETFAIL) + " (" + ri.err + ")");
        return;
    }

    AssetInfo a;
    if (!pickAsset(e, ri, &a)) {
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + ": " + L(S_NOASSET));
        return;
    }

    std::string dlDir = std::string(ROOT) + "/switch/PluginManager/dl";
    mkdirP(dlDir);
    std::string tmp = dlDir + "/" + a.name;

    g_busySub = std::string(e.name) + "   " + a.name;
    showBusy(L(S_DOWNLOADING), g_busySub, 0.0);

    std::string err;
    if (!netDownload(a.url, tmp, dlProgress, &err)) {
        remove(tmp.c_str());
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + ": " + err);
        return;
    }

    g_busySub = e.name;
    showBusy(L(S_INSTALLING), e.name, -1);

    std::string keyName = (e.key && e.key[0]) ? e.key : "misc";
    std::string backupRoot = std::string(ROOT) + "/switch/PluginManager/backup/" + keyName;
    bool ok = false;
    std::string detail;

    if (endsWith(a.name, ".zip")) {
        UnzipResult ur;
        ok = zipExtract(tmp, ROOT, &ur, backupRoot);
        if (!ok) detail = ur.err.empty() ? "unzip failed" : ur.err;
        else if (ur.skipped > 0) detail = "skipped " + std::to_string(ur.skipped);
    } else if (endsWith(a.name, ".ovl") || endsWith(a.name, ".ovls")) {
        mkdirP(std::string(ROOT) + "/switch/.overlays");
        bool keyOvl = e.key && strstr(e.key, ".ovl") != nullptr;
        std::string fname = keyOvl ? std::string(e.key) : a.name;
        std::string dst = std::string(ROOT) + "/switch/.overlays/" + fname;
        if (!backupExisting(dst, backupRoot, fname)) {
            detail = "backup failed";
        } else {
            ok = copyFileAtomic(tmp, dst);
            if (!ok) detail = "copy failed";
        }
    } else if (endsWith(a.name, ".nro")) {
        mkdirP(std::string(ROOT) + "/switch");
        bool keyNro = e.key && strstr(e.key, ".nro") != nullptr;
        std::string fname = keyNro ? std::string(e.key) : a.name;
        std::string dst = std::string(ROOT) + "/switch/" + fname;
        if (!backupExisting(dst, backupRoot, fname)) {
            detail = "backup failed";
        } else {
            ok = copyFileAtomic(tmp, dst);
            if (!ok) detail = "copy failed";
        }
    } else {
        detail = "unsupported file";
    }
    remove(tmp.c_str());

    scanCard();
    showBusy(L(S_INSTALLING), e.name, 1.0);
    if (ok) toast(std::string(L(S_INSTALL_OK)) + (detail.empty() ? std::string() : " (" + detail + ")"));
    else toast(std::string(L(S_INSTALL_FAIL)) + "  " + e.name + (detail.empty() ? std::string() : ": " + detail));
}

// ------------------------------------------------------------------ 诊断
static void scanNcaDir(const std::string& dir, int* cnt, long long* bytes, int* zero)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) { scanNcaDir(p, cnt, bytes, zero); continue; }
        if (!endsWith(e->d_name, ".nca")) continue;
        (*cnt)++;
        *bytes += (long long)st.st_size;
        if (st.st_size == 0) (*zero)++;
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

static void runDiag()
{
    g_diag.clear();
    std::string R = ROOT;

    long p3  = fileMTime(R + "/atmosphere/package3");
    long fus = fileMTime(R + "/bootloader/payloads/fusee.bin");
    long hbl = fileMTime(R + "/atmosphere/hbl.nsp");
    long hbm = fileMTime(R + "/hbmenu.nro");

    // 1 主包
    {
        Diag d; d.title = S_D_PKG; d.advice = -1;
        if (p3 <= 0) { d.level = 2; d.detail = "atmosphere/package3 缺失"; }
        else { d.level = 0; d.detail = "package3  " + fmtDate(p3) + "   固件 " + g_fw; }
        g_diag.push_back(d);
    }

    // 2 fusee.bin
    {
        Diag d; d.title = S_D_FUSEE; d.advice = -1;
        long diff = (fus > 0 && p3 > 0) ? labs(fus - p3) / 86400 : 0;
        if (fus <= 0) { d.level = 1; d.detail = "bootloader/payloads/fusee.bin 缺失"; d.advice = S_A_FUSEE; }
        else if (diff > 7) {
            d.level = 1;
            char b[160];
            snprintf(b, sizeof(b), "fusee %s   主包 %s   差 %ld 天", fmtDate(fus).c_str(), fmtDate(p3).c_str(), diff);
            d.detail = b; d.advice = S_A_FUSEE;
        } else { d.level = 0; d.detail = "fusee " + fmtDate(fus); }
        g_diag.push_back(d);
    }

    // 3 hbl.nsp / hbmenu.nro
    {
        Diag d; d.title = S_D_HBL; d.advice = -1;
        if (hbl <= 0 || hbm <= 0) {
            d.level = 2;
            d.detail = "hbl.nsp " + fmtDate(hbl) + "   hbmenu.nro " + fmtDate(hbm);
            d.advice = S_A_HBL;
        } else {
            long oldest = hbl < hbm ? hbl : hbm;
            long days = p3 > 0 ? (p3 - oldest) / 86400 : 0;
            if (days > 60) {
                d.level = 2;
                char b[192];
                snprintf(b, sizeof(b), "hbl.nsp %s   hbmenu.nro %s   比主包旧 %ld 天", fmtDate(hbl).c_str(), fmtDate(hbm).c_str(), days);
                d.detail = b; d.advice = S_A_HBL;
            } else {
                d.level = 0;
                d.detail = "hbl.nsp " + fmtDate(hbl) + "   hbmenu.nro " + fmtDate(hbm) + "   与主包同代";
            }
        }
        g_diag.push_back(d);
    }

    // 4 exefs_patches
    {
        Diag d; d.title = S_D_PATCH; d.advice = -1;
        long np = newestMTimeIn(R + "/atmosphere/exefs_patches");
        if (np <= 0) { d.level = 1; d.detail = "atmosphere/exefs_patches 目录缺失或为空"; d.advice = S_A_PATCH; }
        else if (p3 > 0 && (p3 - np) / 86400 > 60) {
            d.level = 1;
            char b[128];
            snprintf(b, sizeof(b), "补丁 %s   比主包旧 %ld 天", fmtDate(np).c_str(), (p3 - np) / 86400);
            d.detail = b; d.advice = S_A_PATCH;
        } else { d.level = 0; d.detail = "补丁日期 " + fmtDate(np); }
        g_diag.push_back(d);
    }

    // 5 系统模块
    {
        Diag d; d.title = S_D_MODS; d.advice = -1;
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

    // 6 NCA（依次探测 emuMMC SD00/SD01/SD02，最后退回真实 NAND）
    {
        Diag d; d.title = S_D_NCA; d.advice = -1;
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
        scanNcaDir(base, &cnt, &bytes, &zero);
        if (cnt == 0) {
            d.level = 1;
            d.detail = "未找到 " + base.substr(5) + "（emuMMC 未挂载？）";
        } else {
            char b[192];
            snprintf(b, sizeof(b), "%d 个 NCA   共 %.1f GB   0 字节 %d 个", cnt, (double)bytes / 1073741824.0, zero);
            d.detail = b;
            if (zero > 0) { d.level = 2; d.advice = S_A_NCA; }
            else d.level = 0;
        }
        g_diag.push_back(d);
    }

    // 7 剩余空间
    {
        Diag d; d.title = S_D_FREE; d.advice = -1;
        struct statvfs sv;
        if (statvfs((R + "/").c_str(), &sv) == 0 && sv.f_blocks > 0) {
            double totalGb = (double)sv.f_blocks * (double)sv.f_frsize / 1073741824.0;
            double freeGb  = (double)sv.f_bavail * (double)sv.f_frsize / 1073741824.0;
            char b[128];
            snprintf(b, sizeof(b), "剩余 %.1f GB / 总 %.1f GB", freeGb, totalGb);
            d.detail = b;
            if (freeGb < 2.0) { d.level = 1; d.advice = S_A_FREE; } else d.level = 0;
        } else { d.level = 1; d.detail = "读取 SD 卡剩余空间失败"; }
        g_diag.push_back(d);
    }

    // 8 DNS
    {
        Diag d; d.title = S_D_DNS; d.advice = -1;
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

    // 9 崩溃报告
    {
        Diag d; d.title = S_D_CRASH; d.advice = -1;
        char b[64];
        snprintf(b, sizeof(b), "%d 份报告", (int)g_crash.size());
        d.detail = b;
        d.level = g_crash.empty() ? 0 : 1;
        g_diag.push_back(d);
    }

    // 10 错误码对照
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
    fillRect(0, 0, SCR_W, HEAD_H, C_BG);
    vGrad(0, 0, SCR_W, HEAD_H, C_RGB(13, 18, 42), C_BG);
    fillRect(0, HEAD_H - 1, SCR_W, 1, C_LINE);

    roundRect(24, 20, 56, 56, 14, C_ACCENT);
    int lw = textW("PM");
    drawT(24 + (56 - lw) / 2, 20 + (56 - FONT_ASCENT) / 2, "PM", C_HEAD, true);

    drawT(96, 14, L(S_APP), C_HEAD, true);
    drawT(98, 54, L(S_SUB), C_DIM);

    char b[96];
    snprintf(b, sizeof(b), "%s %s", L(S_FW), g_fw.c_str());
    int w1 = pillWidth(b);
    int x = SCR_W - 24 - w1;
    roundRect(x, 28, w1, 40, 20, C_PANEL);
    roundRectOutline(x, 28, w1, 40, 20, C_LINE, 1);
    drawT(x + 12, 32, b, C_TEXT);

    const char* langName = (g_lang == LNG_ZH) ? "中文" : (g_lang == LNG_EN) ? "EN" : "RU";
    int w2 = pillWidth(langName);
    int x2 = x - 10 - w2;
    roundRect(x2, 28, w2, 40, 20, C_PANEL2);
    roundRectOutline(x2, 28, w2, 40, 20, C_ACCENT, 1);
    drawT(x2 + 12, 32, langName, C_ACCENT);
    addHot(x2 - 6, 22, w2 + 12, 52, HOT_LANG, 0);
}

static void drawSidebar()
{
    const int ids[5] = { S_T_INST, S_T_REC, S_T_BOOT, S_T_DIAG, S_T_ABOUT };
    const char* icons[5] = { "1", "2", "3", "4", "i" };
    int y0 = HEAD_H + 14;
    fillRect(SIDE_W - 1, HEAD_H, 1, SCR_H - HEAD_H - FOOT_H, C_LINE);

    for (int i = 0; i < 5; i++) {
        int y = y0 + i * 84;
        bool act = (g_tab == i);
        if (act) {
            roundRect(16, y, SIDE_W - 32, 70, 16, C_PANEL2);
            roundRectOutline(16, y, SIDE_W - 32, 70, 16, C_LINE, 1);
            roundRect(22, y + 16, 4, 38, 2, C_ACCENT);
        }
        drawBadge(40, y + 15, 40, icons[i], act ? C_ACCENT : C_PANEL2);
        drawT(94, y + 18, L(ids[i]), act ? C_HEAD : C_TEXT, act);

        if (i == 0 || i == 1 || i == 3) {
            int n = (i == 0) ? (int)g_inst.size() : (i == 1) ? (int)g_rec.size() : (int)g_diag.size();
            char cb[16];
            snprintf(cb, sizeof(cb), "%d", n);
            int bw = pillWidth(cb);
            int bx = SIDE_W - 40 - bw;
            if (94 + textW(L(ids[i])) + 10 <= bx) {
                roundRect(bx, y + 17, bw, 36, 18, act ? C_PANEL3 : C_PANEL);
                drawT(bx + 12, y + 20, cb, act ? C_HEAD : C_DIM);
            }
        }
        addHot(16, y, SIDE_W - 32, 70, HOT_TAB, i);
    }

    int by = SCR_H - FOOT_H - 96;
    drawT(28, by, L(S_DBDATE), C_DIM);
    drawT(28, by + 32, DB_DATE, C_TEXT);
}

static void drawFooter()
{
    int y = SCR_H - FOOT_H;
    fillRect(0, y, SCR_W, FOOT_H, C_BG);
    fillRect(0, y, SCR_W, 1, C_LINE);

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
        HintSpec hs[2]; int n = 0;
        hs[n++] = { "B", L(S_BACK), HOT_BACK, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size()) {
            const DbEntry& e = kDb[g_rec[g_detailIdx]];
            if (e.repo && e.repo[0]) hs[n++] = { "A", L(S_INSTALL), HOT_INSTALL, 0 };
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
        HintSpec hs[2]; int n = 0;
        hs[n++] = { "B", L(S_BACK), HOT_BACK, 0 };
        if (g_detailIdx >= 0 && g_detailIdx < (int)g_diag.size() &&
            g_diag[g_detailIdx].title == S_D_CRASH && !g_crash.empty())
            hs[n++] = { "A", L(S_CRASH_VIEW), HOT_CRASH_VIEW, 0 };
        drawKeyHints(hs, n, y + 12);
        return;
    }

    const char* leftHint = L(S_HINT_MAIN);
    if (g_tab == 2) leftHint = L(S_HINT_BOOT);
    else if (g_tab == 3) leftHint = L(S_HINT_DIAG);
    else if (g_tab == 4) leftHint = L(S_HINT_ABOUT);
    drawT(28, y + 14, leftHint, C_DIM);

    const char* ex = (g_lang == LNG_ZH) ? "退出" : (g_lang == LNG_EN) ? "exit" : "выход";
    HintSpec hs[1] = { { "+", ex, HOT_EXIT, 0 } };
    drawKeyHints(hs, 1, y + 12);
}

static void drawToast()
{
    if (g_toastT <= 0 || g_toast.empty()) return;
    int y = SCR_H - FOOT_H - 84;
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
    h = SCR_H - FOOT_H - y - 14;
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
        roundRect(x, y, w, ROW_H, 16, C_PANEL2);
        roundRectOutline(x, y, w, ROW_H, 16, C_ACCENT, 2);
        roundRect(x + 5, y + 16, 4, ROW_H - 32, 2, C_ACCENT);
    } else {
        roundRect(x, y, w, ROW_H, 16, C_PANEL);
        roundRectOutline(x, y, w, ROW_H, 16, C_LINE, 1);
    }
}

static void drawEmptyState(int x, int y, int w, int h)
{
    (void)h;
    std::string t = std::string(L(S_EMPTY)) + "  ·  " + L(S_EMPTY_HINT);
    int tw = textW(t);
    if (tw > w - 60) t = fitText(t, w - 60);
    drawT(x + 24, y + 40, t, C_DIM);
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
        int vw = pillWidth(vt.c_str());
        int lw = textW(lv);
        int blockW = std::max(vw, lw);
        int vx = x + rw - 16 - vw;
        int lx = x + rw - 16 - lw;
        int textMax = (x + rw - 16 - blockW - 14) - (x + 92);

        drawFit(x + 92, ry + 8, textMax, it.name, C_HEAD, true);

        std::string sub = it.sub;
        if (it.kind == KIND_SYS) sub += std::string("  ·  ") + (it.enabled ? L(S_ON) : L(S_OFF));
        if (!it.verLocal.empty()) sub += std::string("  ·  ") + L(S_LOCAL) + " " + it.verLocal;
        uint32_t subCol = (it.kind == KIND_SYS && !it.enabled) ? C_WARN : C_TEXT;
        drawFit(x + 92, ry + 46, textMax, sub, subCol);

        uint32_t vc = verdictColor(it.verdict);
        drawPill(vx, ry + 10, vt.c_str(), vc);
        drawT(lx, ry + 52, lv, C_DIM);

        addHot(x, ry, rw, ROW_H, HOT_ROW_INST, i);
    }
    drawScrollbar(x + w - 6, y, h, total, vis, g_scroll[0]);
}

// ------------------------------------------------------------------ 页：推荐
static void drawRecommend()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_rec.empty()) { drawEmptyState(x, y, w, h); return; }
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
        int vw = pillWidth(vt.c_str());
        int textMax = (x + rw - 16 - vw - 14) - (x + 92);

        drawFit(x + 92, ry + 8, textMax, e.name, C_HEAD, true);

        std::string sub;
        if (e.essential) sub += std::string(L(S_ESSENTIAL)) + "  ·  ";
        sub += std::string(L(S_LATEST)) + " " + e.latest + "  ·  " + e.date;
        drawFit(x + 92, ry + 46, textMax, sub, C_DIM);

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
};

static bool payloadSizeOk(long long sz)
{
    return sz > 0 && sz <= (long long)IRAM_PAYLOAD_MAX_SIZE;
}

static void considerPayload(const std::string& p, PayloadPick& out)
{
    if (out.ok) return;
    long long sz = fileSize(p);
    if (sz < 0) return;
    if (payloadSizeOk(sz)) { out.path = p; out.size = sz; out.ok = true; }
    else if (sz > (long long)IRAM_PAYLOAD_MAX_SIZE) out.sawOversize = true;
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

    copyFile(p, p + ".bak");   // 每次覆盖前刷新备份，保证可回滚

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
    roundRect(x, c1, w, h1, 18, C_PANEL);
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
    roundRect(x, c2, w, h2, 18, C_PANEL);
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
        roundRect(x, c3, w, h3, 18, C_PANEL);
        roundRectOutline(x, c3, w, h3, 18, C_LINE, 1);
        drawWrapped(x + 24, c3 + (h3 - 70) / 2 + 4, w - 48, L(S_RB_UMS), C_TEXT);
    }
}

// 写入 payload：无条件备份旧 dst → 写 .tmp 校验 → 替换
static bool preparePayloadFile(std::string* err)
{
    PayloadPick pk = findHekatePayload();
    if (!pk.ok) {
        *err = pk.sawOversize ? "payload > 147456 bytes" : "payload missing";
        return false;
    }
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    mkdirP(std::string(ROOT) + "/atmosphere");

    if (fileExists(dst)) {
        if (!copyFile(dst, dst + ".bak")) { *err = "backup dst failed"; return false; }
    }
    std::string tmp = dst + ".tmp";
    if (!copyFile(pk.path, tmp)) { remove(tmp.c_str()); *err = "copy payload failed"; return false; }
    long long tsz = fileSize(tmp);
    if (!payloadSizeOk(tsz) || tsz != pk.size) { remove(tmp.c_str()); *err = "payload verify failed"; return false; }
    if (rename(tmp.c_str(), dst.c_str()) != 0) {
        remove(dst.c_str());
        if (rename(tmp.c_str(), dst.c_str()) != 0) { remove(tmp.c_str()); *err = "replace payload failed"; return false; }
    }
    setBootwait("15");     // 非致命：he Kate 菜单停 15 秒方便进 Tools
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
    clampScroll(3, total, vis);
    int rw = w - 18;

    for (int r = 0; r < vis && g_scroll[3] + r < total; r++) {
        int i = g_scroll[3] + r;
        const Diag& d = g_diag[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[3]);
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
    drawScrollbar(x + w - 6, y, h, total, vis, g_scroll[3]);
}

// ------------------------------------------------------------------ 页：关于
static void drawAbout()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    roundRect(x, y, w, h, 18, C_PANEL);
    roundRectOutline(x, y, w, h, 18, C_LINE, 1);
    roundRect(x + 24, y + 1, w - 48, 4, 2, C_ACCENT);

    int innerX = x + 28, innerW = w - 56;
    int cy = y + 28;
    drawT(innerX, cy, std::string("Plugin Manager ") + PM_VERSION, C_HEAD, true);
    cy += 46;

    cy = drawWrapped(innerX, cy, innerW, L(S_ABOUT), C_TEXT) + 8;
    fillRect(innerX, cy, innerW, 1, C_LINE);
    cy += 16;

    cy = drawWrapped(innerX, cy, innerW, L(S_HELP), C_ACCENT) + 14;
    fillRect(innerX, cy, innerW, 1, C_LINE);
    cy += 16;

    char b[256];
    snprintf(b, sizeof(b), "%s  %s     %s  %d     %s  %s",
             L(S_FW), g_fw.c_str(), L(S_PLUGINS), (int)g_inst.size(), L(S_DBDATE), DB_DATE);
    drawFit(innerX, cy, innerW, b, C_TEXT);
    cy += 40;
    drawFit(innerX, cy, innerW, L(S_TOUCH), C_DIM);
}

// ------------------------------------------------------------------ 详情面板
static void drawPanelBg(int x, int y, int w, int h, uint32_t accent)
{
    g_panelX = x; g_panelY = y; g_panelW = w; g_panelH = h;
    roundRectBlend(x - 10, y + 14, w + 20, h, 26, C_BLACK, 120);
    roundRect(x, y, w, h, 22, C_PANEL);
    roundRectOutline(x, y, w, h, 22, C_LINE, 1);
    vGrad(x + 24, y + 1, w - 48, 4, accent, C_ACCENT_D);
}

static void drawItemDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_inst.size()) { g_detailKind = 0; return; }
    const Item& it = g_inst[g_detailIdx];

    int pw = 1040, ph = 450;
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
    const DbEntry& e = kDb[g_rec[g_detailIdx]];
    bool inst = installedByDb(g_rec[g_detailIdx]) != nullptr;

    int pw = 1040, ph = 540;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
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

    const char* pst = inst ? L(S_INSTALLED) : L(S_NOTINST);
    uint32_t pc = inst ? C_ACCENT : C_DIM;
    drawPill(x + 32, cy, pst, pc);
    if (!e.repo || !e.repo[0]) {
        drawT(x + 32 + pillWidth(pst) + 16, cy + 6, L(S_NOENTRY), C_DIM);
    }
    cy += 54;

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

static void drawDiagDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_diag.size()) { g_detailKind = 0; return; }
    const Diag& d = g_diag[g_detailIdx];
    uint32_t col = (d.level == 0) ? C_OK : (d.level == 1) ? C_WARN : (d.level == 2) ? C_DANGER : C_DIM;
    uint32_t panelCol = d.isErrtable ? C_ACCENT : col;

    int pw = 1040;
    int ph = d.isErrtable ? 630 : 460;
    int x = (SCR_W - pw) / 2;
    int y = d.isErrtable ? 16 : (SCR_H - ph) / 2;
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
        cy += 44;
    }
    if (d.title == S_D_CRASH && !g_crash.empty()) {
        drawT(x + 32, cy, std::string(L(S_CRASH_VIEW)) + "   A", C_ACCENT);
        cy += 44;
    }
    if (d.advice >= 0) {
        drawT(x + 32, cy, L(S_ADVICE), C_ACCENT, true);
        cy += 40;
        drawWrapped(x + 32, cy, pw - 64, L(d.advice), C_TEXT);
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
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 200);
    int pw = 780, ph = 300;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    drawT(x + 36, y + 28, L(S_RB_CONFIRM_TITLE), C_HEAD, true);
    drawWrapped(x + 36, y + 88, pw - 72, L(S_RB_CONFIRM_BODY), C_TEXT);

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

// ------------------------------------------------------------------ 总绘
static void renderFrame()
{
    fillRect(0, 0, SCR_W, SCR_H, C_BG);
    g_hots.clear();
    g_panelW = 0; g_panelH = 0;

    drawHeader();
    drawSidebar();

    if (g_tab == 0) drawInstalled();
    else if (g_tab == 1) drawRecommend();
    else if (g_tab == 2) drawBootPage();
    else if (g_tab == 3) drawDiag();
    else drawAbout();

    if (g_detailKind) drawDetail();
    if (g_confirmReboot) drawConfirm();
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

static void openRecDetail(int idx)
{
    if (idx < 0 || idx >= (int)g_rec.size()) return;
    g_sel[1] = idx;
    g_detailKind = 2;
    g_detailIdx = idx;
}

static void openInstDetail(int idx)
{
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    g_sel[0] = idx;
    g_detailKind = 1;
    g_detailIdx = idx;
}

static void openDiagDetail(int idx)
{
    if (!g_diagDone || idx < 0 || idx >= (int)g_diag.size()) return;
    g_sel[3] = idx;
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
    if (g_tab == 0) total = (int)g_inst.size();
    else if (g_tab == 1) total = (int)g_rec.size();
    else if (g_tab == 3) total = (int)g_diag.size();
    if (total <= 0) return;
    int& s = g_sel[g_tab];
    s += delta;
    if (s < 0) s = 0;
    if (s >= total) s = total - 1;
}

static void activate()
{
    if (g_tab == 0) {
        if (g_inst.empty()) { toast(L(S_EMPTY)); return; }
        openInstDetail(g_sel[0]);
    } else if (g_tab == 1) {
        if (g_rec.empty()) { toast(L(S_EMPTY)); return; }
        openRecDetail(g_sel[1]);
    } else if (g_tab == 2) {
        g_confirmSel = 0;
        g_confirmReboot = true;
    } else if (g_tab == 3) {
        if (!g_diagDone) return;
        if (g_diag.empty()) { toast(L(S_EMPTY)); return; }
        openDiagDetail(g_sel[3]);
    }
}

static void handleHot(const Hot& h)
{
    switch (h.act) {
    case HOT_TAB:
        if (h.arg >= 0 && h.arg < 5) g_tab = h.arg;
        break;
    case HOT_LANG:
        g_lang = (g_lang + 1) % LNG_COUNT;
        break;
    case HOT_EXIT:
        g_quit = true;
        break;
    case HOT_ROW_INST: openInstDetail(h.arg); break;
    case HOT_ROW_REC: openRecDetail(h.arg); break;
    case HOT_ROW_DIAG: openDiagDetail(h.arg); break;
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
        if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size())
            installEntry(g_rec[g_detailIdx]);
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
    case HOT_CONFIRM_NO:
        g_confirmReboot = false;
        break;
    case HOT_CONFIRM_YES:
        doRebootConfirmed();
        break;
    default: break;
    }
}

static bool isDetailHot(int act)
{
    return act == HOT_BACK || act == HOT_INSTALL || act == HOT_TOGGLE || act == HOT_EXPORT || act == HOT_CRASH_VIEW;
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
            if (g_confirmReboot) {
                if (h.act != HOT_CONFIRM_NO && h.act != HOT_CONFIRM_YES && h.act != HOT_BACK) continue;
            } else if (g_detailKind) {
                if (!isDetailHot(h.act)) continue;
            }
            if (tx >= h.x && tx <= h.x + h.w && ty >= h.y && ty <= h.y + h.h) {
                handleHot(h);
                handled = true;
                break;
            }
        }
        if (!handled && !g_confirmReboot && g_detailKind && g_panelH > 0) {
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

    scanCard();

    int holdDir = 0;
    int holdCnt = 0;

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 dn = padGetButtonsDown(&pad);
        u64 held = padGetButtons(&pad);

        if (g_quit) break;

        if (g_confirmReboot) {
            if (dn & HidNpadButton_Plus) break;
            if (dn & HidNpadButton_B) g_confirmReboot = false;
            if (dn & (HidNpadButton_Left | HidNpadButton_Right | HidNpadButton_L | HidNpadButton_R))
                g_confirmSel = 1 - g_confirmSel;
            if (dn & HidNpadButton_A) {
                if (g_confirmSel == 0) g_confirmReboot = false;
                else doRebootConfirmed();
            }
        } else if (g_detailKind) {
            if (dn & HidNpadButton_Plus) break;
            if (dn & HidNpadButton_B) g_detailKind = 0;
            else if (dn & HidNpadButton_A) {
                if (g_detailKind == 2 && g_detailIdx >= 0 && g_detailIdx < (int)g_rec.size())
                    installEntry(g_rec[g_detailIdx]);
                else if (g_detailKind == 4)
                    openDiagFromDetail();
            } else if (dn & HidNpadButton_X) {
                if (g_detailKind == 1 && g_detailIdx >= 0 && g_detailIdx < (int)g_inst.size())
                    toggleModule(g_detailIdx);
                else if (g_detailKind == 3) exportCrash();
            } else if (dn & HidNpadButton_Y) {
                g_lang = (g_lang + 1) % LNG_COUNT;
            } else if (g_detailKind == 3 && !g_crash.empty()) {
                if (dn & (HidNpadButton_Left | HidNpadButton_L)) {
                    g_detailIdx = (g_detailIdx + (int)g_crash.size() - 1) % (int)g_crash.size();
                }
                if (dn & (HidNpadButton_Right | HidNpadButton_R)) {
                    g_detailIdx = (g_detailIdx + 1) % (int)g_crash.size();
                }
            }
        } else {
            if (dn & HidNpadButton_Plus) break;
            if (dn & HidNpadButton_Y) g_lang = (g_lang + 1) % LNG_COUNT;

            if (dn & (HidNpadButton_Right | HidNpadButton_R)) { g_tab = (g_tab + 1) % 5; holdDir = 0; }
            if (dn & (HidNpadButton_Left | HidNpadButton_L)) { g_tab = (g_tab + 4) % 5; holdDir = 0; }

            if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) { moveSel(-1); holdDir = -1; holdCnt = 0; }
            if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) { moveSel(1); holdDir = 1; holdCnt = 0; }

            if (dn & HidNpadButton_A) activate();
            if (dn & HidNpadButton_X) {
                if (g_tab == 2) preparePayloadOnly();
                else if (g_tab == 3) { g_diagDone = false; runDiag(); toast(L(S_DONE)); }
                else if (g_tab == 0 || g_tab == 1) checkUpdates();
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

        if (!g_diagDone && g_tab == 3) {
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

    netExit();
    framebufferClose(&g_fb);
    return 0;
}