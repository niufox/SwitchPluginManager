// Plugin Manager 2.0 — Nintendo Switch homebrew (pure libnx)
// 修复点：按键走 padUpdate/padGetButtonsDown 边沿触发、支持触屏、联网检查更新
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
#include <dirent.h>

#include "font.h"
#include "strings.h"
#include "net.h"

#if __has_include(<switch/display/framebuffer.h>)
#include <switch/display/framebuffer.h>
#endif

// ------------------------------------------------------------------ 基础
#define C_RGB(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | 0xFF000000u)

static const uint32_t C_BG      = C_RGB(11, 15, 22);
static const uint32_t C_PANEL   = C_RGB(19, 26, 36);
static const uint32_t C_PANEL2  = C_RGB(24, 34, 49);
static const uint32_t C_LINE    = C_RGB(34, 48, 63);
static const uint32_t C_TEXT    = C_RGB(232, 238, 247);
static const uint32_t C_DIM     = C_RGB(143, 163, 186);
static const uint32_t C_ACCENT  = C_RGB(79, 195, 247);
static const uint32_t C_ACCENT2 = C_RGB(124, 92, 255);
static const uint32_t C_OK      = C_RGB(74, 222, 128);
static const uint32_t C_WARN    = C_RGB(251, 191, 36);
static const uint32_t C_BAD     = C_RGB(248, 113, 113);
static const uint32_t C_BLACK   = C_RGB(0, 0, 0);

static const int SCR_W  = 1280;
static const int SCR_H  = 720;
static const int HEAD_H = 78;
static const int SIDE_W = 264;
static const int FOOT_H = 54;
static const int ROW_H  = 72;
static const int ROW_GAP = 10;

static uint8_t* g_buf = nullptr;
static int      g_stride = 0;
static int      g_lang = LNG_ZH;
static Framebuffer g_fb;

static inline const char* L(int id) { return SZ[id][g_lang]; }

// ------------------------------------------------------------------ 像素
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
    fillRect(x + r, y, w - 2 * r, h, c);
    for (int dy = 0; dy < r; dy++) {
        int dd = r - dy;
        int dx = r - isqrt_i(r * r - dd * dd);
        fillRect(x + dx, y + dy, w - 2 * dx, 1, c);
        fillRect(x + dx, y + h - 1 - dy, w - 2 * dx, 1, c);
    }
}

static void roundRectBlend(int x, int y, int w, int h, int r, uint32_t c, int a)
{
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
static int drawText(int x, int y, const char* s, uint32_t color, int scale)
{
    int penx = x;
    int peny = y;
    while (*s) {
        uint32_t cp = 0;
        int n = font_utf8_next(s, &cp);
        if (!n) break;
        s += n;
        if (cp == '\n') { penx = x; peny += FONT_LINE_H * scale; continue; }
        const GlyphInfo* g = font_find(cp);
        if (!g) { penx += (FONT_LINE_H / 2) * scale; continue; }
        int gx = penx + g->ox * scale;
        int gy = peny + g->oy * scale;
        int bpr = (g->w + 7) / 8;
        for (int row = 0; row < g->h; row++) {
            const uint8_t* src = g_glyph_bits + g->off + (size_t)row * bpr;
            for (int col = 0; col < g->w; col++) {
                if (src[col >> 3] & (0x80 >> (col & 7))) {
                    if (scale == 1) px(gx + col, gy + row, color);
                    else fillRect(gx + col * scale, gy + row * scale, scale, scale, color);
                }
            }
        }
        penx += g->adv * scale;
    }
    return penx;
}

static int textW(const char* s, int scale) { return font_width(s) * scale; }

static int drawWrapped(int x, int y, int maxw, const char* s, uint32_t color, int scale)
{
    std::string line;
    int penx = 0;
    int cy = y;
    const char* p = s;
    while (*p) {
        uint32_t cp = 0;
        int n = font_utf8_next(p, &cp);
        if (!n) break;
        if (cp == '\n') {
            p += n;
            if (!line.empty()) { drawText(x, cy, line.c_str(), color, scale); cy += FONT_LINE_H * scale; line.clear(); penx = 0; }
            continue;
        }
        const GlyphInfo* g = font_find(cp);
        int gw = (g ? g->adv : FONT_LINE_H / 2) * scale;
        if (penx + gw > maxw && !line.empty()) {
            drawText(x, cy, line.c_str(), color, scale);
            cy += FONT_LINE_H * scale;
            line.clear();
            penx = 0;
            if (cp == ' ') { p += n; continue; }
        }
        for (int i = 0; i < n; i++) line += p[i];
        penx += gw;
        p += n;
    }
    if (!line.empty()) { drawText(x, cy, line.c_str(), color, scale); cy += FONT_LINE_H * scale; }
    return cy;
}

static void drawKeyHint(int rightX, int y, const char* key, const char* label)
{
    int kw = textW(key, 1) + 16;
    int lw = textW(label, 1);
    int x = rightX - lw - kw - 8;
    roundRect(x, y - 2, kw, 24, 8, C_PANEL2);
    roundRectOutline(x, y - 2, kw, 24, 8, C_LINE, 1);
    drawText(x + 8, y + 2, key, C_ACCENT, 1);
    drawText(x + kw + 8, y + 2, label, C_DIM, 1);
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
    p = js.find('"', js.find(':', p));
    if (p == std::string::npos) return std::string();
    size_t q = js.find('"', p + 1);
    if (q == std::string::npos) return std::string();
    return js.substr(p + 1, q - p - 1);
}

// ------------------------------------------------------------------ 数据
enum { VER_UNKNOWN = 0, VER_OK = 1, VER_UPDATE = 2 };

struct Item {
    std::string key;
    std::string name;
    std::string path;
    std::string sub;
    std::string verLocal;
    int kind;
    bool enabled;
    long mtime;
    int db;
    int verdict;
    std::string vLatest, rDate, rUrl;
    Item() : kind(KIND_SYS), enabled(true), mtime(0), db(-1), verdict(VER_UNKNOWN) {}
};

static std::vector<Item> g_inst;
static std::vector<int> g_rec;
static std::vector<std::string> g_crash;

static int  g_tab = 0;
static std::string g_launchNext;
static int  g_sel[5] = { 0, 0, 0, 0, 0 };
static int  g_scroll[5] = { 0, 0, 0, 0, 0 };
static bool g_detail = false;
static bool g_detailCrash = false;
static int  g_detailIdx = 0;
static std::string g_toast;
static int  g_toastT = 0;
static std::string g_fw = "?";

static const char* ROOT = "sdmc:";

static void toast(const char* s)
{
    g_toast = s ? s : "";
    g_toastT = 150;
}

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
            it.enabled = fileExists(dir + "/flags/boot2.flag") && !fileExists(dir + "/flags/boot2.flag.off");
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
            if (f.size() < 5) continue;
            std::string ext = f.substr(f.size() - 4);
            if (ext != ".ovl" && ext != "ovls") continue;
            if (f == "ovlmenu.ovl") continue;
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
            if (f.size() < 5) continue;
            if (f.substr(f.size() - 4) != ".nro") continue;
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
            if (f.size() > 4 && f.substr(f.size() - 4) == ".bin") g_crash.push_back(d + "/" + f);
        }
    }
}

static bool installedWithKey(const std::string& key)
{
    for (size_t i = 0; i < g_inst.size(); i++)
        if (g_inst[i].key == key) return true;
    return false;
}

// ------------------------------------------------------------------ 进度 / 联网
static void renderProgress(int done, int total, const std::string& cur)
{
    u32 stride = 0;
    void* base = framebufferBegin(&g_fb, &stride);
    g_buf = (uint8_t*)base;
    g_stride = (int)stride;

    fillRect(0, 0, SCR_W, SCR_H, C_BG);
    int pw = 660, ph = 230;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    roundRectBlend(x - 6, y + 10, pw + 12, ph, 22, C_ACCENT2, 45);
    roundRect(x, y, pw, ph, 20, C_PANEL);
    roundRectOutline(x, y, pw, ph, 20, C_LINE, 1);
    vGrad(x + 1, y + 1, pw - 2, 4, C_ACCENT, C_ACCENT2);

    drawText(x + 30, y + 28, L(S_CHECKING), C_TEXT, 2);

    char b[64];
    snprintf(b, sizeof(b), "%d / %d", done, total);
    drawText(x + 30, y + 100, b, C_DIM, 1);
    drawText(x + 30, y + 128, cur.c_str(), C_ACCENT, 1);

    int bx = x + 30, by = y + 168, bw = pw - 60;
    roundRect(bx, by, bw, 10, 5, C_PANEL2);
    int w = (total > 0) ? (bw * done) / total : 0;
    if (w > 2) roundRect(bx, by, w, 10, 5, C_ACCENT);

    framebufferEnd(&g_fb);
}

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

    int okCnt = 0;
    for (int n = 0; n < total; n++) {
        int idx = targets[n];
        renderProgress(n, total, g_inst[idx].name);

        ReleaseInfo ri;
        if (netFetchLatest(kDb[g_inst[idx].db].repo, &ri)) {
            g_inst[idx].vLatest = ri.tag;
            g_inst[idx].rDate = ri.date;
            g_inst[idx].rUrl = ri.url;
            computeVerdict(g_inst[idx]);
            okCnt++;
        }
    }
    renderProgress(total, total, "");

    char b[128];
    snprintf(b, sizeof(b), "%s %d/%d", L(S_DONE), okCnt, total);
    toast(b);
}

// ------------------------------------------------------------------ 绘制：框架
static void drawHeader()
{
    vGrad(0, 0, SCR_W, HEAD_H, C_RGB(18, 26, 38), C_RGB(11, 15, 22));
    vGrad(24, 17, 44, 44, C_ACCENT, C_ACCENT2);
    roundRect(24, 17, 44, 44, 12, C_ACCENT);
    roundRect(27, 20, 38, 38, 10, C_RGB(18, 24, 36));
    drawText(35, 30, "PM", C_TEXT, 2);

    drawText(84, 16, L(S_APP), C_TEXT, 2);
    drawText(86, 52, L(S_SUB), C_DIM, 1);

    char b[96];
    snprintf(b, sizeof(b), "%s %s", L(S_FW), g_fw.c_str());
    int w1 = textW(b, 1) + 26;
    int x = SCR_W - 28 - w1;
    roundRect(x, 24, w1, 30, 15, C_PANEL);
    roundRectOutline(x, 24, w1, 30, 15, C_LINE, 1);
    drawText(x + 13, 30, b, C_DIM, 1);

    const char* langName = (g_lang == LNG_ZH) ? "中" : (g_lang == LNG_EN) ? "EN" : "RU";
    int x2 = x - 12 - 56;
    roundRect(x2, 24, 56, 30, 15, C_PANEL2);
    roundRectOutline(x2, 24, 56, 30, 15, C_ACCENT, 1);
    drawText(x2 + 18, 30, langName, C_ACCENT, 1);
}

static void drawSidebar()
{
    int y0 = HEAD_H + 16;
    const int ids[5] = { S_T_INST, S_T_REC, S_T_TRANS, S_T_CRASH, S_T_ABOUT };
    const char* icons[5] = { "1", "2", "<", "3", "i" };

    for (int i = 0; i < 5; i++) {
        int y = y0 + i * 68;
        bool act = (g_tab == i);
        if (act) {
            roundRect(16, y, SIDE_W - 32, 58, 14, C_PANEL2);
            roundRect(18, y + 10, 4, 38, 2, C_ACCENT);
        }
        roundRect(36, y + 13, 32, 32, 9, act ? C_ACCENT : C_PANEL);
        drawText(48, y + 21, icons[i], act ? C_RGB(10, 14, 20) : C_DIM, 1);
        drawText(82, y + 20, L(ids[i]), act ? C_TEXT : C_DIM, 1);

        if (i != 4 && i != 2) {
            int n = (i == 0) ? (int)g_inst.size() : (i == 1) ? (int)g_rec.size() : (int)g_crash.size();
            char cb[16];
            snprintf(cb, sizeof(cb), "%d", n);
            int bw = textW(cb, 1) + 18;
            int bx = SIDE_W - 40 - bw;
            roundRect(bx, y + 16, bw, 26, 13, C_PANEL);
            drawText(bx + 9, y + 20, cb, act ? C_ACCENT : C_DIM, 1);
        }
    }

    int by = SCR_H - FOOT_H - 84;
    drawText(28, by, L(S_DBDATE), C_DIM, 1);
    drawText(28, by + 22, DB_DATE, C_TEXT, 1);
    drawText(28, by + 50, L(S_TOUCH), C_DIM, 1);
}

static void drawFooter()
{
    int y = SCR_H - FOOT_H;
    vGrad(0, y, SCR_W, FOOT_H, C_RGB(14, 19, 28), C_RGB(9, 12, 18));
    fillRect(0, y, SCR_W, 1, C_LINE);

    if (g_detail) {
        drawText(28, y + 18, L(S_HINT_DETAIL), C_DIM, 1);
        drawKeyHint(SCR_W - 24, y + 16, "B", L(S_BACK));
        return;
    }
    drawText(28, y + 18, L(S_HINT_MAIN), C_DIM, 1);
    drawKeyHint(SCR_W - 24, y + 16, "+", (g_lang == LNG_ZH) ? "退出" : (g_lang == LNG_EN) ? "exit" : "выход");
}

static void drawToast()
{
    if (g_toastT <= 0 || g_toast.empty()) return;
    int a = (g_toastT > 30) ? 235 : (g_toastT * 235) / 30;
    int w = textW(g_toast.c_str(), 1) + 48;
    int x = SCR_W - w - 28, y = HEAD_H + 10;
    roundRectBlend(x - 4, y + 6, w + 8, 46, 14, C_BLACK, a / 3);
    roundRect(x, y, w, 46, 14, C_PANEL2);
    roundRectOutline(x, y, w, 46, 14, C_ACCENT, 1);
    drawText(x + 22, y + 14, g_toast.c_str(), C_TEXT, 1);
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

static const char* kindBadge(int kind)
{
    if (kind == KIND_SYS) return L(S_KIND_SYS);
    if (kind == KIND_OVL) return L(S_KIND_OVL);
    return L(S_KIND_TOOL);
}

static void listArea(int& x, int& y, int& w, int& h)
{
    x = SIDE_W + 24;
    y = HEAD_H + 18;
    w = SCR_W - SIDE_W - 48;
    h = SCR_H - FOOT_H - y - 14;
}

static int visibleRows(int h)
{
    int v = (h + ROW_GAP) / (ROW_H + ROW_GAP);
    return v < 1 ? 1 : v;
}

static void drawScrollbar(int x, int y, int h, int total, int vis, int first)
{
    if (total <= vis || total <= 0) return;
    roundRect(x, y, 4, h, 2, C_PANEL2);
    int bh = h * vis / total;
    if (bh < 24) bh = 24;
    int by = y + (h - bh) * first / (total - vis);
    roundRect(x, by, 4, bh, 2, C_ACCENT);
}

static void drawRowBg(int x, int y, int w, bool sel)
{
    if (sel) {
        roundRect(x, y, w, ROW_H, 14, C_PANEL2);
        roundRectOutline(x, y, w, ROW_H, 14, C_ACCENT, 2);
        roundRect(x + 2, y + 14, 4, ROW_H - 28, 2, C_ACCENT);
    } else {
        roundRect(x, y, w, ROW_H, 14, C_PANEL);
    }
}

// ------------------------------------------------------------------ 页：已装
static void drawInstalled()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_inst.empty()) {
        drawText(x, y + 40, L(S_EMPTY), C_DIM, 2);
        return;
    }
    int vis = visibleRows(h);
    int total = (int)g_inst.size();
    if (g_sel[0] >= total) g_sel[0] = total - 1;
    if (g_sel[0] < 0) g_sel[0] = 0;
    if (g_sel[0] < g_scroll[0]) g_scroll[0] = g_sel[0];
    if (g_sel[0] >= g_scroll[0] + vis) g_scroll[0] = g_sel[0] - vis + 1;

    for (int r = 0; r < vis && g_scroll[0] + r < total; r++) {
        int i = g_scroll[0] + r;
        Item& it = g_inst[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[0]);
        drawRowBg(x, ry, w, sel);

        roundRect(x + 18, ry + 24, 58, 24, 8, sel ? C_ACCENT : C_LINE);
        drawText(x + 26, ry + 28, kindBadge(it.kind), sel ? C_RGB(10, 14, 20) : C_DIM, 1);

        drawText(x + 90, ry + 8, it.name.c_str(), C_TEXT, 2);

        std::string sub = it.sub;
        if (it.kind == KIND_SYS) sub += it.enabled ? ("  ·  " + std::string(L(S_ON))) : ("  ·  " + std::string(L(S_OFF)));
        if (!it.verLocal.empty()) sub += "  ·  " + std::string(L(S_LOCAL)) + " " + it.verLocal;
        drawText(x + 90, ry + 44, sub.c_str(), it.enabled ? C_DIM : C_BAD, 1);

        const char* vt = verdictText(it.verdict);
        int vw = textW(vt, 1) + 24;
        int vx = x + w - vw - 18;
        uint32_t vc = verdictColor(it.verdict);
        roundRect(vx, ry + 12, vw, 26, 13, C_PANEL);
        roundRectOutline(vx, ry + 12, vw, 26, 13, vc, 1);
        drawText(vx + 12, ry + 16, vt, vc, 1);

        std::string lv = std::string(L(S_LATEST)) + " " + (it.vLatest.empty() ? std::string("-") : it.vLatest);
        drawText(vx, ry + 44, lv.c_str(), C_DIM, 1);
    }
    drawScrollbar(x + w - 8, y, h, total, vis, g_scroll[0]);
}

// ------------------------------------------------------------------ 页：推荐
static void drawRecommend()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_rec.empty()) { drawText(x, y + 40, L(S_EMPTY), C_DIM, 2); return; }

    int vis = visibleRows(h);
    int total = (int)g_rec.size();
    if (g_sel[1] >= total) g_sel[1] = total - 1;
    if (g_sel[1] < 0) g_sel[1] = 0;
    if (g_sel[1] < g_scroll[1]) g_scroll[1] = g_sel[1];
    if (g_sel[1] >= g_scroll[1] + vis) g_scroll[1] = g_sel[1] - vis + 1;

    for (int r = 0; r < vis && g_scroll[1] + r < total; r++) {
        int i = g_scroll[1] + r;
        const DbEntry& e = kDb[g_rec[i]];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[1]);
        drawRowBg(x, ry, w, sel);

        roundRect(x + 18, ry + 24, 58, 24, 8, sel ? C_ACCENT : C_LINE);
        drawText(x + 26, ry + 28, kindBadge(e.kind), sel ? C_RGB(10, 14, 20) : C_DIM, 1);

        drawText(x + 90, ry + 8, e.name, C_TEXT, 2);

        std::string sub = std::string(L(S_LATEST)) + " " + e.latest + "  ·  " + e.date;
        if (e.essential) sub = std::string(L(S_ESSENTIAL)) + "  ·  " + sub;
        drawText(x + 90, ry + 44, sub.c_str(), C_DIM, 1);

        bool inst = installedWithKey(e.key);
        const char* vt = inst ? ((g_lang == LNG_ZH) ? "已安装" : (g_lang == LNG_EN) ? "installed" : "установлено")
                              : L(S_NOTINST);
        uint32_t vc = inst ? C_OK : C_WARN;
        int vw = textW(vt, 1) + 24;
        int vx = x + w - vw - 18;
        roundRect(vx, ry + 12, vw, 26, 13, C_PANEL);
        roundRectOutline(vx, ry + 12, vw, 26, 13, vc, 1);
        drawText(vx + 12, ry + 16, vt, vc, 1);
    }
    drawScrollbar(x + w - 8, y, h, total, vis, g_scroll[1]);
}

// ------------------------------------------------------------------ 页：崩溃
static void drawCrashList()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_crash.empty()) {
        drawText(x, y + 40, L(S_CRASH_EMPTY), C_DIM, 2);
        drawText(x, y + 92, "atmosphere/fatal_errors", C_DIM, 1);
        return;
    }
    int vis = visibleRows(h);
    int total = (int)g_crash.size();
    if (g_sel[3] >= total) g_sel[3] = total - 1;
    if (g_sel[3] < 0) g_sel[3] = 0;
    if (g_sel[3] < g_scroll[3]) g_scroll[3] = g_sel[3];
    if (g_sel[3] >= g_scroll[3] + vis) g_scroll[3] = g_sel[3] - vis + 1;

    for (int r = 0; r < vis && g_scroll[2] + r < total; r++) {
        int i = g_scroll[3] + r;
        const std::string& p = g_crash[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[3]);
        drawRowBg(x, ry, w, sel);

        std::string fn = p;
        size_t sl = p.find_last_of('/');
        if (sl != std::string::npos) fn = p.substr(sl + 1);

        roundRect(x + 18, ry + 24, 58, 24, 8, sel ? C_BAD : C_LINE);
        drawText(x + 26, ry + 28, "BIN", sel ? C_RGB(10, 14, 20) : C_DIM, 1);

        drawText(x + 90, ry + 8, fn.c_str(), C_TEXT, 2);

        std::string sub = fmtDate(fileMTime(p));
        struct stat st;
        if (stat(p.c_str(), &st) == 0) {
            char b[64];
            snprintf(b, sizeof(b), "  ·  %ld KB", (long)(st.st_size / 1024));
            sub += b;
        }
        drawText(x + 90, ry + 44, sub.c_str(), C_DIM, 1);
    }
    drawScrollbar(x + w - 8, y, h, total, vis, g_scroll[3]);
}

// ------------------------------------------------------------------ 页：引导 hekate
static void drawCard(int x, int y, int w, int h, bool accent)
{
    roundRect(x, y, w, h, 16, C_PANEL);
    roundRectOutline(x, y, w, h, 16, accent ? C_ACCENT : C_LINE, accent ? 2 : 1);
}

static void drawReboot()
{
    int x, y, w, h;
    listArea(x, y, w, h);

    int cardH = 156;
    int gap = 16;

    // 卡 1：重启到 hekate
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    bool ready = fileExists(dst);
    int c1 = y;
    drawCard(x, c1, w, cardH, ready);
    drawText(x + 24, c1 + 18, L(S_RB_TITLE), C_TEXT, 2);

    const char* st = ready ? L(S_RB_OK) : L(S_RB_MISS);
    uint32_t stc = ready ? C_OK : C_WARN;
    int sw = textW(st, 1) + 24;
    roundRect(x + w - sw - 24, c1 + 20, sw, 26, 13, C_PANEL2);
    roundRectOutline(x + w - sw - 24, c1 + 20, sw, 26, 13, stc, 1);
    drawText(x + w - sw - 12, c1 + 24, st, stc, 1);

    drawText(x + 24, c1 + 56, "atmosphere/reboot_payload.bin", C_ACCENT, 2);

    if (ready) {
        struct stat sb;
        char b[160];
        long sz = 0;
        if (stat(dst.c_str(), &sb) == 0) sz = (long)sb.st_size;
        snprintf(b, sizeof(b), "%ld KB   %s", sz / 1024, fmtDate(fileMTime(dst)).c_str());
        drawText(x + 24, c1 + 96, b, C_DIM, 1);
        drawWrapped(x + 24, c1 + 122, w - 200, L(S_RB_HINT), C_DIM, 1);
    } else {
        drawWrapped(x + 24, c1 + 96, w - 200, L(S_RB_MISS), C_WARN, 1);
    }

    int aw = textW("A", 1) + 16;
    roundRect(x + w - 148, c1 + 110, aw, 26, 8, C_PANEL2);
    drawText(x + w - 140, c1 + 114, "A", C_ACCENT, 1);
    drawText(x + w - 148 + aw + 8, c1 + 114, L(S_LAUNCH), C_TEXT, 1);

    // 卡 2：U 盘模式说明
    int c2 = c1 + cardH + gap;
    if (c2 + 150 <= y + h) {
        drawCard(x, c2, w, 150, false);
        drawText(x + 24, c2 + 18, L(S_UMS_TITLE), C_TEXT, 2);
        drawWrapped(x + 24, c2 + 60, w - 48, L(S_UMS_HINT), C_TEXT, 1);
    }

    // 卡 3：当前 payload 候选
    int c3 = c2 + 150 + gap;
    if (c3 + 96 <= y + h) {
        drawCard(x, c3, w, 96, false);
        drawText(x + 24, c3 + 16, L(S_RB_SRC), C_DIM, 1);
        std::string cand;
        const char* names[4] = { "hekate_ctcaer_6.5.6.bin", "payload.bin", "bootloader/payloads/hekate.bin", "boot.dat" };
        for (int i = 0; i < 4 && cand.empty(); i++) {
            std::string q = std::string(ROOT) + "/" + names[i];
            if (fileExists(q)) cand = names[i];
        }
        drawText(x + 24, c3 + 46, cand.empty() ? "-" : cand.c_str(), cand.empty() ? C_BAD : C_ACCENT, 1);
    }
}

static void preparePayload(bool doReboot);

// ------------------------------------------------------------------ 页：关于// ------------------------------------------------------------------ 页：关于
static void drawAbout()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    roundRect(x, y, w, h, 16, C_PANEL);
    roundRectOutline(x, y, w, h, 16, C_LINE, 1);

    int cy = y + 28;
    drawText(x + 28, cy, "Plugin Manager 2.0.0", C_TEXT, 2);
    cy += 48;

    cy = drawWrapped(x + 28, cy, w - 56, L(S_ABOUT), C_DIM, 1) + 16;
    fillRect(x + 28, cy, w - 56, 1, C_LINE);
    cy += 20;

    drawText(x + 28, cy, L(S_HELP), C_ACCENT, 1);
    cy += 30;
    cy = drawWrapped(x + 28, cy, w - 56, L(S_HELP), C_TEXT, 1) + 16;

    fillRect(x + 28, cy, w - 56, 1, C_LINE);
    cy += 20;

    char b[200];
    snprintf(b, sizeof(b), "%s: %s     %s: %d     %s: %s",
             L(S_FW), g_fw.c_str(), L(S_PLUGINS), (int)g_inst.size(), L(S_DBDATE), DB_DATE);
    drawText(x + 28, cy, b, C_DIM, 1);
}

// ------------------------------------------------------------------ 详情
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
    for (size_t i = 0; i < data.size() && raws.size() < 700; i++) {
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

static void drawItemDetail(const Item& it)
{
    int pw = 980, ph = 560;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2 + 4;

    roundRectBlend(x - 8, y + 10, pw + 16, ph, 24, C_BLACK, 95);
    roundRect(x, y, pw, ph, 20, C_PANEL);
    roundRectOutline(x, y, pw, ph, 20, C_LINE, 1);
    vGrad(x + 1, y + 1, pw - 2, 4, C_ACCENT, C_ACCENT2);

    drawText(x + 32, y + 26, it.name.c_str(), C_TEXT, 2);

    roundRect(x + 32, y + 74, 58, 24, 8, C_LINE);
    drawText(x + 40, y + 78, kindBadge(it.kind), C_DIM, 1);

    int cy = y + 118;
    char b[320];

    snprintf(b, sizeof(b), "%s   %s", L(S_PATH), it.sub.c_str());
    drawText(x + 32, cy, b, C_DIM, 1); cy += 30;

    snprintf(b, sizeof(b), "%s   %s%s", L(S_LOCAL),
             it.verLocal.empty() ? "-" : it.verLocal.c_str(),
             (it.kind == KIND_SYS) ? (it.enabled ? "   (启用)" : "   (停用)") : "");
    drawText(x + 32, cy, b, C_TEXT, 1); cy += 30;

    snprintf(b, sizeof(b), "%s   %s", L(S_LATEST), it.vLatest.empty() ? "-" : it.vLatest.c_str());
    drawText(x + 32, cy, b, C_TEXT, 1); cy += 30;

    snprintf(b, sizeof(b), "%s   %s", L(S_RELEASE), it.rDate.empty() ? "-" : it.rDate.c_str());
    drawText(x + 32, cy, b, C_DIM, 1); cy += 36;

    uint32_t vc = verdictColor(it.verdict);
    roundRect(x + 32, cy, pw - 64, 46, 12, C_PANEL2);
    roundRectOutline(x + 32, cy, pw - 64, 46, 12, vc, 1);
    drawText(x + 48, cy + 14, L(S_VERDICT), C_DIM, 1);
    drawText(x + 150, cy + 14, verdictText(it.verdict), vc, 1);
    cy += 66;

    if (it.db >= 0) {
        const DbEntry& e = kDb[it.db];
        cy = drawWrapped(x + 32, cy, pw - 64, e.desc[g_lang], C_TEXT, 1) + 10;
        if (e.url && e.url[0]) drawText(x + 32, cy, e.url, C_ACCENT, 1);
    }
}

static void drawCrashDetail()
{
    int idx = g_sel[3];
    if (idx < 0 || idx >= (int)g_crash.size()) { g_detail = false; return; }

    std::string tid, advice, raws;
    crashParse(g_crash[idx], tid, advice, raws);

    int pw = 1020, ph = 580;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2 + 4;

    roundRectBlend(x - 8, y + 10, pw + 16, ph, 24, C_BLACK, 95);
    roundRect(x, y, pw, ph, 20, C_PANEL);
    roundRectOutline(x, y, pw, ph, 20, C_LINE, 1);
    vGrad(x + 1, y + 1, pw - 2, 4, C_BAD, C_WARN);

    std::string p = g_crash[idx];
    std::string fn = p;
    size_t sl = p.find_last_of('/');
    if (sl != std::string::npos) fn = p.substr(sl + 1);
    drawText(x + 32, y + 26, fn.c_str(), C_TEXT, 2);

    int cy = y + 84;
    char b[320];
    snprintf(b, sizeof(b), "%s   %s", L(S_CRASH_TID), tid.empty() ? "-" : tid.c_str());
    drawText(x + 32, cy, b, tid.empty() ? C_DIM : C_WARN, 1);
    cy += 34;

    drawText(x + 32, cy, L(S_ADVICE), C_ACCENT, 1);
    cy += 28;
    cy = drawWrapped(x + 32, cy, pw - 64, advice.c_str(), C_TEXT, 1) + 14;

    fillRect(x + 32, cy, pw - 64, 1, C_LINE);
    cy += 16;
    drawText(x + 32, cy, "raw", C_DIM, 1);
    cy += 26;
    drawWrapped(x + 32, cy, pw - 64, raws.empty() ? "-" : raws.c_str(), C_DIM, 1);
}

static void drawDetail()
{
    blendRect(0, 0, SCR_W, SCR_H, C_BLACK, 175);
    if (g_detailCrash) drawCrashDetail();
    else if (g_detailIdx >= 0 && g_detailIdx < (int)g_inst.size()) drawItemDetail(g_inst[g_detailIdx]);
}

// ------------------------------------------------------------------ 总绘
static void renderFrame()
{
    fillRect(0, 0, SCR_W, SCR_H, C_BG);
    drawHeader();
    drawSidebar();

    if (g_tab == 0) drawInstalled();
    else if (g_tab == 1) drawRecommend();
    else if (g_tab == 2) drawReboot();
    else if (g_tab == 3) drawCrashList();
    else drawAbout();

    drawFooter();
    drawToast();
    if (g_detail) drawDetail();
}

// ------------------------------------------------------------------ 动作
static void openDetailInst(int idx)
{
    g_detail = true;
    g_detailCrash = false;
    g_detailIdx = idx;
}

static void saveLinks()
{
    mkdir((std::string(ROOT) + "/switch/PluginManager").c_str(), 0777);
    std::string path = std::string(ROOT) + "/switch/PluginManager/links.txt";
    FILE* f = fopen(path.c_str(), "w");
    if (!f) { toast(L(S_EXPORT_FAIL)); return; }
    for (size_t i = 0; i < g_rec.size(); i++) {
        const DbEntry& e = kDb[g_rec[i]];
        fprintf(f, "%-22s %-10s %s\n", e.name, e.latest, (e.url && e.url[0]) ? e.url : "-");
    }
    fclose(f);
    toast(L(S_LINK_SAVED));
}

static void exportCrash()
{
    if (g_crash.empty()) { toast(L(S_CRASH_EMPTY)); return; }
    int idx = g_sel[3];
    if (idx < 0 || idx >= (int)g_crash.size()) return;

    std::string tid, advice, raws;
    crashParse(g_crash[idx], tid, advice, raws);

    mkdir((std::string(ROOT) + "/switch/PluginManager").c_str(), 0777);
    std::string path = std::string(ROOT) + "/switch/PluginManager/crash_report.txt";
    FILE* f = fopen(path.c_str(), "w");
    if (!f) { toast(L(S_EXPORT_FAIL)); return; }
    fprintf(f, "source: %s\n", g_crash[idx].c_str());
    fprintf(f, "fw: %s\n", g_fw.c_str());
    fprintf(f, "title_id: %s\n", tid.empty() ? "-" : tid.c_str());
    fprintf(f, "advice: %s\n\n", advice.c_str());
    fprintf(f, "raw:\n%s\n", raws.c_str());
    fclose(f);
    toast(L(S_EXPORTED));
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
    fclose(fi);
    fclose(fo);
    return ok;
}

static void preparePayload(bool doReboot)
{
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";

    if (!fileExists(dst)) {
        const char* names[5] = { "hekate_ctcaer_6.5.6.bin", "hekate.bin", "payload.bin",
                                 "bootloader/payloads/hekate.bin", "payloads/hekate.bin" };
        std::string src;
        for (int i = 0; i < 5 && src.empty(); i++) {
            std::string q = std::string(ROOT) + "/" + names[i];
            if (fileExists(q)) src = q;
        }
        if (src.empty()) {
            // 根目录扫 hekate*.bin
            std::vector<std::string> fl = listDir(std::string(ROOT) + "/");
            for (size_t i = 0; i < fl.size(); i++) {
                const std::string& f = fl[i];
                if (f.size() > 7 && f.compare(0, 6, "hekate") == 0 && f.substr(f.size() - 4) == ".bin") {
                    src = std::string(ROOT) + "/" + f;
                    break;
                }
            }
        }
        if (src.empty()) { toast(L(S_RB_MISS)); return; }
        if (!copyFile(src, dst)) { toast(L(S_EXPORT_FAIL)); return; }
    }

    if (!doReboot) { toast(L(S_RB_OK)); return; }

    if (R_FAILED(bpcInitialize())) { toast(L(S_EXPORT_FAIL)); return; }
    bpcRebootSystem();
}

static void moveSel(int delta)
{
    int total = (g_tab == 0) ? (int)g_inst.size()
              : (g_tab == 1) ? (int)g_rec.size()
              : (g_tab == 3) ? (int)g_crash.size() : 0;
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
        openDetailInst(g_sel[0]);
    } else if (g_tab == 1) {
        saveLinks();
    } else if (g_tab == 2) {
        preparePayload(true);
    } else if (g_tab == 3) {
        if (g_crash.empty()) { toast(L(S_CRASH_EMPTY)); return; }
        g_detail = true;
        g_detailCrash = true;
    }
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
        if (g_detail) { g_detail = false; prevDown = down; return; }

        if (tx < SIDE_W) {
            for (int i = 0; i < 5; i++) {
                int y = HEAD_H + 16 + i * 68;
                if (ty >= y && ty <= y + 58) { g_tab = i; break; }
            }
        } else {
            int x, y, w, h;
            listArea(x, y, w, h);
            if (ty >= y) {
                int row = (ty - y) / (ROW_H + ROW_GAP);
                int vis = visibleRows(h);
                if (row >= 0 && row < vis) {
                    if (g_tab == 0) {
                        int idx = g_scroll[0] + row;
                        if (idx < (int)g_inst.size()) { g_sel[0] = idx; openDetailInst(idx); }
                    } else if (g_tab == 1) {
                        int idx = g_scroll[1] + row;
                        if (idx < (int)g_rec.size()) { g_sel[1] = idx; saveLinks(); }
                    } else if (g_tab == 2) {
                        preparePayload(true);
                    } else if (g_tab == 3) {
                        int idx = g_scroll[3] + row;
                        if (idx < (int)g_crash.size()) { g_sel[3] = idx; g_detail = true; g_detailCrash = true; }
                    }
                }
            }
        }
    }
    prevDown = down;
}

// ------------------------------------------------------------------ main
int main(int argc, char** argv)
{
    (void)argc;
    (void)argv;

    setsysInitialize();
    SetSysFirmwareVersion fwv;
    memset(&fwv, 0, sizeof(fwv));
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&fwv))) {
        char b[64];
        snprintf(b, sizeof(b), "%d.%d.%d", (int)fwv.major, (int)fwv.minor, (int)fwv.micro);
        g_fw = b;
    }
    setsysExit();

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

        if (g_detail) {
            if (dn & HidNpadButton_Plus) break;
            if (dn & (HidNpadButton_B | HidNpadButton_A)) g_detail = false;
            if (g_detailCrash && (dn & HidNpadButton_X)) exportCrash();
        } else {
            if (dn & HidNpadButton_Plus) break;

            if (dn & (HidNpadButton_Right | HidNpadButton_R)) { g_tab = (g_tab + 1) % 5; holdDir = 0; }
            if (dn & (HidNpadButton_Left | HidNpadButton_L)) { g_tab = (g_tab + 3) % 5; holdDir = 0; }

            if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) { moveSel(-1); holdDir = -1; holdCnt = 0; }
            if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) { moveSel(1); holdDir = 1; holdCnt = 0; }

            if (dn & HidNpadButton_A) activate();
            if (dn & HidNpadButton_X) {
                if (g_tab == 3) exportCrash();
                else if (g_tab == 2) preparePayload(false);
                else checkUpdates();
            }
            if (dn & HidNpadButton_Y) g_lang = (g_lang + 1) % LNG_COUNT;
        }

        if (!g_detail && holdDir != 0) {
            bool still = (holdDir < 0) ? ((held & (HidNpadButton_Up | HidNpadButton_StickLUp)) != 0)
                                       : ((held & (HidNpadButton_Down | HidNpadButton_StickLDown)) != 0);
            if (!still) { holdDir = 0; holdCnt = 0; }
            else {
                holdCnt++;
                if (holdCnt > 22 && (holdCnt % 4) == 0) moveSel(holdDir);
            }
        }

        handleTouch();

        if (!g_launchNext.empty()) break;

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

    if (!g_launchNext.empty()) {
        envSetNextLoad(g_launchNext.c_str(), g_launchNext.c_str());
    }
    return 0;
}
