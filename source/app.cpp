// Plugin Manager 3.0 — Nintendo Switch homebrew (pure libnx)
// 已装插件管理 / 模块启停 / 推荐+简介+图标+在线安装 / hekate 引导 / 磁盘与崩溃诊断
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

// ------------------------------------------------------------------ 配色
#define C_RGB(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | 0xFF000000u)

static const uint32_t C_BG      = C_RGB(10, 14, 21);
static const uint32_t C_PANEL   = C_RGB(18, 25, 36);
static const uint32_t C_PANEL2  = C_RGB(25, 35, 51);
static const uint32_t C_LINE    = C_RGB(36, 52, 70);
static const uint32_t C_TEXT    = C_RGB(235, 240, 248);
static const uint32_t C_DIM     = C_RGB(146, 167, 191);
static const uint32_t C_ACCENT  = C_RGB(83, 198, 255);
static const uint32_t C_ACCENT2 = C_RGB(138, 105, 255);
static const uint32_t C_OK      = C_RGB(74, 222, 128);
static const uint32_t C_WARN    = C_RGB(251, 191, 36);
static const uint32_t C_BAD     = C_RGB(248, 113, 113);
static const uint32_t C_BLACK   = C_RGB(0, 0, 0);

static const int SCR_W   = 1280;
static const int SCR_H   = 720;
static const int HEAD_H  = 96;
static const int SIDE_W  = 300;
static const int FOOT_H  = 60;
static const int ROW_H   = 86;
static const int ROW_GAP = 10;

static uint8_t*    g_buf = nullptr;
static int         g_stride = 0;
static int         g_lang = LNG_ZH;
static Framebuffer g_fb;

static inline const char* L(int id) { return SZ[id][g_lang]; }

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

// ------------------------------------------------------------------ 文字（带重载）
static int drawT(int x, int y, const char* s, uint32_t color, bool bold)
{
    if (!s) return x;
    if (bold) return font_draw_bold(g_buf, g_stride, SCR_W, SCR_H, x, y, s, color);
    return font_draw(g_buf, g_stride, SCR_W, SCR_H, x, y, s, color);
}
static int drawT(int x, int y, const char* s, uint32_t color)
{
    return drawT(x, y, s, color, false);
}
static int drawT(int x, int y, const std::string& s, uint32_t color, bool bold = false)
{
    return drawT(x, y, s.c_str(), color, bold);
}

static int textW(const char* s) { return s ? font_width(s) : 0; }
static int textW(const std::string& s) { return font_width(s.c_str()); }

static int drawWrapped(int x, int y, int maxw, const char* s, uint32_t color)
{
    if (!s) return y;
    return font_draw_wrapped(g_buf, g_stride, SCR_W, SCR_H, x, y, maxw, s, color);
}
static int drawWrapped(int x, int y, int maxw, const std::string& s, uint32_t color)
{
    return drawWrapped(x, y, maxw, s.c_str(), color);
}

static void drawKeyHint(int rightX, int y, const char* key, const char* label)
{
    int kw = textW(key) + 18;
    int lw = label ? textW(label) : 0;
    int x = rightX - lw - kw - 8;
    roundRect(x, y - 4, kw, 36, 10, C_PANEL2);
    roundRectOutline(x, y - 4, kw, 36, 10, C_LINE, 1);
    drawT(x + 9, y, key, C_ACCENT, true);
    if (label && label[0]) drawT(x + kw + 10, y, label, C_DIM);
}

// 图标方块：圆角底 + 居中标签
static void drawBadge(int x, int y, int size, const char* label, uint32_t color)
{
    roundRect(x, y, size, size, size / 4, color);
    blendRect(x + 4, y + 3, size - 8, size / 3, C_RGB(255, 255, 255), 26);
    int tw = textW(label);
    drawT(x + (size - tw) / 2, y + (size - FONT_ASCENT) / 2, label, C_RGB(10, 14, 21), true);
}

static int pillWidth(const char* text) { return textW(text) + 24; }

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
    fclose(f);
    return ok;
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
    fclose(fi);
    fclose(fo);
    return ok;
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
    p = js.find('"', js.find(':', p));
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
    if (b < 1024ULL * 1024ULL) snprintf(t, sizeof(t), "%.0f KB", (double)b / 1024.0);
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
    g_toastT = 170;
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
    int pw = 720, ph = 240;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2;
    roundRectBlend(x - 6, y + 12, pw + 12, ph, 24, C_ACCENT2, 50);
    roundRect(x, y, pw, ph, 22, C_PANEL);
    roundRectOutline(x, y, pw, ph, 22, C_LINE, 1);
    vGrad(x + 22, y + 1, pw - 44, 4, C_ACCENT, C_ACCENT2);

    drawT(x + 32, y + 30, title, C_TEXT, true);
    drawT(x + 32, y + 76, sub, C_ACCENT);

    int bx = x + 32, by = y + 160, bw = pw - 64;
    roundRect(bx, by, bw, 14, 7, C_PANEL2);
    if (frac < 0) {
        static int spin = 0;
        spin = (spin + 37) % (bw - 90);
        roundRect(bx + spin, by, 90, 14, 7, C_ACCENT);
        return;
    }
    if (frac > 1) frac = 1;
    int w = (int)(bw * frac);
    if (w > 6) roundRect(bx, by, w, 14, 7, C_ACCENT);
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
    std::string sub = g_busySub + "   " + fmtKB((unsigned long long)now);
    double frac = total ? ((double)now / (double)total) : -1.0;
    showBusy(L(S_DOWNLOADING), sub, frac);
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

    int okCnt = 0;
    for (int n = 0; n < total; n++) {
        int idx = targets[n];
        showBusy(L(S_CHECKING), g_inst[idx].name, (double)n / (double)total);

        ReleaseInfo ri;
        if (netFetchLatest(kDb[g_inst[idx].db].repo, &ri)) {
            g_inst[idx].vLatest = ri.tag;
            g_inst[idx].rDate = ri.date;
            g_inst[idx].rUrl = ri.url;
            computeVerdict(g_inst[idx]);
            okCnt++;
        }
    }
    showBusy(L(S_CHECKING), L(S_DONE), 1.0);

    char b[128];
    snprintf(b, sizeof(b), "%s %d/%d", L(S_DONE), okCnt, total);
    toast(b);
}

// ------------------------------------------------------------------ 在线下载安装
static bool pickAsset(const DbEntry& e, const ReleaseInfo& ri, AssetInfo* out)
{
    std::string hint = e.asset_hint ? toLower(e.asset_hint) : "";
    // 1) 名字含 hint 且是 zip
    for (size_t i = 0; i < ri.assets.size(); i++) {
        std::string n = toLower(ri.assets[i].name);
        if (!hint.empty() && n.find(hint) != std::string::npos && endsWith(n, ".zip")) { *out = ri.assets[i]; return true; }
    }
    // 2) 任意 zip
    for (size_t i = 0; i < ri.assets.size(); i++)
        if (endsWith(ri.assets[i].name, ".zip")) { *out = ri.assets[i]; return true; }
    // 3) 名字含 hint 的 ovl / nro
    for (size_t i = 0; i < ri.assets.size(); i++) {
        std::string n = toLower(ri.assets[i].name);
        if (!hint.empty() && n.find(hint) != std::string::npos && (endsWith(n, ".ovl") || endsWith(n, ".nro"))) { *out = ri.assets[i]; return true; }
    }
    // 4) 任意 ovl / nro
    for (size_t i = 0; i < ri.assets.size(); i++)
        if (endsWith(ri.assets[i].name, ".ovl") || endsWith(ri.assets[i].name, ".nro")) { *out = ri.assets[i]; return true; }

    return false;
}

static void installEntry(int di)
{
    if (di < 0 || di >= kDbCount) return;
    const DbEntry& e = kDb[di];
    if (!e.repo || !e.repo[0]) { toast(L(S_NOENTRY)); return; }
    if (!netInit()) { toast(L(S_NETFAIL)); return; }

    g_busySub = e.name;
    showBusy(L(S_CHECKING), e.name, -1);

    ReleaseInfo ri;
    if (!netFetchLatest(e.repo, &ri)) { toast(L(S_NETFAIL)); return; }

    AssetInfo a;
    if (!pickAsset(e, ri, &a)) { toast(L(S_NOASSET)); return; }

    std::string dlDir = std::string(ROOT) + "/switch/PluginManager/dl";
    mkdirP(dlDir);
    std::string tmp = dlDir + "/" + a.name;

    g_busySub = std::string(e.name) + "   " + a.name;
    showBusy(L(S_DOWNLOADING), g_busySub, 0.0);

    std::string err;
    if (!netDownload(a.url, tmp, dlProgress, &err)) {
        toast(std::string(L(S_INSTALL_FAIL)) + "  " + err);
        return;
    }

    g_busySub = e.name;
    showBusy(L(S_INSTALLING), e.name, -1);

    bool ok = false;
    if (endsWith(a.name, ".zip")) {
        UnzipResult ur;
        ok = zipExtract(tmp, ROOT, &ur);
    } else if (endsWith(a.name, ".ovl")) {
        mkdirP(std::string(ROOT) + "/switch/.overlays");
        bool keyOvl = e.key && strstr(e.key, ".ovl") != nullptr;
        std::string dst = std::string(ROOT) + "/switch/.overlays/" + (keyOvl ? std::string(e.key) : a.name);
        ok = copyFile(tmp, dst);
    } else if (endsWith(a.name, ".nro")) {
        mkdirP(std::string(ROOT) + "/switch");
        bool keyNro = e.key && strstr(e.key, ".nro") != nullptr;
        std::string dst = std::string(ROOT) + "/switch/" + (keyNro ? std::string(e.key) : a.name);
        ok = copyFile(tmp, dst);
    }
    remove(tmp.c_str());

    scanCard();
    showBusy(L(S_INSTALLING), e.name, 1.0);
    toast(ok ? L(S_INSTALL_OK) : L(S_INSTALL_FAIL));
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

    // 6 NCA
    {
        Diag d; d.title = S_D_NCA; d.advice = -1;
        std::string base = R + "/emuMMC/SD00/Nintendo/Contents/registered";
        if (!fileExists(R + "/emuMMC/SD00")) base = R + "/Nintendo/Contents/registered";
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
        } else { d.level = 1; d.detail = "statvfs 失败"; }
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
        int lv = 0;
        for (size_t i = 0; i < g_diag.size(); i++) if (g_diag[i].level > lv) lv = g_diag[i].level;
        d.level = lv;
        g_diag.push_back(d);
    }

    g_diagDone = true;
}

// ------------------------------------------------------------------ 绘制：框架
static void drawHeader()
{
    vGrad(0, 0, SCR_W, HEAD_H, C_RGB(20, 30, 46), C_RGB(10, 14, 21));

    vGrad(24, 20, 56, 56, C_ACCENT, C_ACCENT2);
    roundRect(28, 24, 48, 48, 11, C_RGB(15, 21, 32));
    drawT(36, 32, "PM", C_TEXT, true);

    drawT(94, 14, L(S_APP), C_TEXT, true);
    drawT(96, 54, L(S_SUB), C_DIM);

    char b[96];
    snprintf(b, sizeof(b), "%s %s", L(S_FW), g_fw.c_str());
    int w1 = pillWidth(b);
    int x = SCR_W - 24 - w1;
    roundRect(x, 28, w1, 40, 20, C_PANEL);
    roundRectOutline(x, 28, w1, 40, 20, C_LINE, 1);
    drawT(x + 12, 31, b, C_DIM);

    const char* langName = (g_lang == LNG_ZH) ? "中文" : (g_lang == LNG_EN) ? "EN" : "RU";
    int w2 = pillWidth(langName);
    int x2 = x - 10 - w2;
    roundRect(x2, 28, w2, 40, 20, C_PANEL2);
    roundRectOutline(x2, 28, w2, 40, 20, C_ACCENT, 1);
    drawT(x2 + 12, 31, langName, C_ACCENT);
}

static void drawSidebar()
{
    const int ids[5] = { S_T_INST, S_T_REC, S_T_BOOT, S_T_DIAG, S_T_ABOUT };
    const char* icons[5] = { "1", "2", "3", "4", "i" };
    const uint32_t cols[5] = { C_RGB(83, 198, 255), C_RGB(138, 105, 255), C_RGB(52, 211, 153),
                               C_RGB(251, 191, 36), C_RGB(148, 163, 184) };
    int y0 = HEAD_H + 14;

    for (int i = 0; i < 5; i++) {
        int y = y0 + i * 84;
        bool act = (g_tab == i);
        if (act) {
            roundRect(16, y, SIDE_W - 32, 70, 16, C_PANEL2);
            roundRect(20, y + 14, 5, 42, 2, cols[i]);
        }
        drawBadge(38, y + 15, 40, icons[i], act ? cols[i] : C_LINE);
        drawT(92, y + 17, L(ids[i]), act ? C_TEXT : C_DIM, act);

        if (i == 0 || i == 1 || i == 3) {
            int n = (i == 0) ? (int)g_inst.size() : (i == 1) ? (int)g_rec.size() : (int)g_diag.size();
            char cb[16];
            snprintf(cb, sizeof(cb), "%d", n);
            int bw = pillWidth(cb);
            int bx = SIDE_W - 40 - bw;
            if (92 + textW(L(ids[i])) + 10 <= bx) {
                roundRect(bx, y + 17, bw, 36, 18, C_PANEL);
                drawT(bx + 12, y + 19, cb, act ? cols[i] : C_DIM);
            }
        }
    }

    int by = SCR_H - FOOT_H - 96;
    drawT(28, by, L(S_DBDATE), C_DIM);
    drawT(28, by + 32, DB_DATE, C_TEXT);
}

static void drawFooter()
{
    int y = SCR_H - FOOT_H;
    vGrad(0, y, SCR_W, FOOT_H, C_RGB(15, 21, 31), C_RGB(8, 11, 17));
    fillRect(0, y, SCR_W, 1, C_LINE);

    if (g_detailKind == 1) {
        drawKeyHint(SCR_W - 24, y + 12, "B", L(S_BACK));
        const Item& it = g_inst[g_detailIdx];
        if (it.kind == KIND_SYS) drawKeyHint(SCR_W - 24 - 220, y + 12, "X", L(S_ON_OFF));
        return;
    }
    if (g_detailKind == 2) {
        drawKeyHint(SCR_W - 24, y + 12, "B", L(S_BACK));
        drawKeyHint(SCR_W - 24 - 220, y + 12, "A", L(S_INSTALL));
        return;
    }
    if (g_detailKind == 3) {
        char ex[64];
        snprintf(ex, sizeof(ex), "%s", (g_lang == LNG_ZH) ? "导出报告" : (g_lang == LNG_EN) ? "export" : "экспорт");
        drawKeyHint(SCR_W - 24, y + 12, "B", L(S_BACK));
        drawKeyHint(SCR_W - 24 - 220, y + 12, "X", ex);
        return;
    }
    if (g_detailKind == 4) {
        drawKeyHint(SCR_W - 24, y + 12, "B", L(S_BACK));
        return;
    }

    drawT(28, y + 12, L(S_HINT_MAIN), C_DIM);
    drawKeyHint(SCR_W - 24, y + 12, "+", (g_lang == LNG_ZH) ? "退出" : (g_lang == LNG_EN) ? "exit" : "выход");
}

static void drawToast()
{
    if (g_toastT <= 0 || g_toast.empty()) return;
    int a = (g_toastT > 30) ? 240 : (g_toastT * 240) / 30;
    int w = textW(g_toast) + 48;
    if (w > 900) w = 900;
    int x = (SCR_W - w) / 2, y = SCR_H - FOOT_H - 72;
    roundRectBlend(x - 4, y + 6, w + 8, 54, 18, C_BLACK, a / 3);
    roundRect(x, y, w, 54, 18, C_PANEL2);
    roundRectOutline(x, y, w, 54, 18, C_ACCENT, 1);
    drawT(x + 22, y + 10, g_toast, C_TEXT);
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
    if (s >= total) s = total - 1;
    if (s < 0) s = 0;
    if (s < sc) sc = s;
    if (s >= sc + vis) sc = s - vis + 1;
    if (sc < 0) sc = 0;
}

static void drawScrollbar(int x, int y, int h, int total, int vis, int first)
{
    if (total <= vis || total <= 0) return;
    roundRect(x, y, 5, h, 2, C_PANEL2);
    int bh = h * vis / total;
    if (bh < 28) bh = 28;
    int by = y + (h - bh) * first / (total - vis);
    roundRect(x, by, 5, bh, 2, C_ACCENT);
}

static void drawRowBg(int x, int y, int w, bool sel)
{
    if (sel) {
        roundRect(x, y, w, ROW_H, 16, C_PANEL2);
        roundRectOutline(x, y, w, ROW_H, 16, C_ACCENT, 2);
        roundRect(x + 4, y + 16, 5, ROW_H - 32, 2, C_ACCENT);
    } else {
        roundRect(x, y, w, ROW_H, 16, C_PANEL);
    }
}

// ------------------------------------------------------------------ 页：已安装
static void drawInstalled()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_inst.empty()) {
        drawT(x + 20, y + 40, L(S_EMPTY), C_DIM);
        return;
    }
    int vis = visibleRows(h);
    int total = (int)g_inst.size();
    clampScroll(0, total, vis);

    for (int r = 0; r < vis && g_scroll[0] + r < total; r++) {
        int i = g_scroll[0] + r;
        const Item& it = g_inst[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[0]);
        drawRowBg(x, ry, w, sel);

        const char* lbl = (it.db >= 0) ? kDb[it.db].icon : kindText(it.kind);
        uint32_t col = (it.db >= 0) ? kDb[it.db].color : C_LINE;
        drawBadge(x + 16, ry + 13, 60, lbl, col);

        drawT(x + 88, ry + 8, it.name, C_TEXT, true);

        std::string sub = it.sub;
        if (it.kind == KIND_SYS) sub += it.enabled ? ("  ·  " + std::string(L(S_ON))) : ("  ·  " + std::string(L(S_OFF)));
        if (!it.verLocal.empty()) sub += "  ·  " + std::string(L(S_LOCAL)) + " " + it.verLocal;
        drawT(x + 88, ry + 46, sub, it.enabled ? C_DIM : C_BAD);

        const char* vt = verdictText(it.verdict);
        int vw = pillWidth(vt);
        int vx = x + w - vw - 16;
        uint32_t vc = verdictColor(it.verdict);
        roundRect(vx, ry + 12, vw, 36, 18, C_PANEL);
        roundRectOutline(vx, ry + 12, vw, 36, 18, vc, 1);
        drawT(vx + 12, ry + 15, vt, vc);

        std::string lv = std::string(L(S_LATEST)) + " " + (it.vLatest.empty() ? std::string("-") : it.vLatest);
        drawT(vx, ry + 50, lv, C_DIM);
    }
    drawScrollbar(x + w - 10, y, h, total, vis, g_scroll[0]);
}

// ------------------------------------------------------------------ 页：推荐
static void drawRecommend()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    if (g_rec.empty()) { drawT(x + 20, y + 40, L(S_EMPTY), C_DIM); return; }

    int vis = visibleRows(h);
    int total = (int)g_rec.size();
    clampScroll(1, total, vis);

    for (int r = 0; r < vis && g_scroll[1] + r < total; r++) {
        int i = g_scroll[1] + r;
        const DbEntry& e = kDb[g_rec[i]];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[1]);
        drawRowBg(x, ry, w, sel);

        drawBadge(x + 16, ry + 13, 60, e.icon, e.color);
        drawT(x + 88, ry + 8, e.name, C_TEXT, true);

        std::string sub = std::string(L(S_LATEST)) + " " + e.latest + "  ·  " + e.date;
        if (e.essential) sub = std::string(L(S_ESSENTIAL)) + "  ·  " + sub;
        drawT(x + 88, ry + 46, sub, C_DIM);

        bool inst = installedByDb(g_rec[i]) != nullptr;
        const char* vt = inst ? L(S_INSTALLED) : L(S_NOTINST);
        uint32_t vc = inst ? C_OK : C_WARN;
        int vw = pillWidth(vt);
        int vx = x + w - vw - 16;
        roundRect(vx, ry + 12, vw, 36, 18, C_PANEL);
        roundRectOutline(vx, ry + 12, vw, 36, 18, vc, 1);
        drawT(vx + 12, ry + 15, vt, vc);
    }
    drawScrollbar(x + w - 10, y, h, total, vis, g_scroll[1]);
}

// ------------------------------------------------------------------ 页：引导 hekate
static std::string findHekatePayload()
{
    const char* names[] = {
        "/hekate_ctcaer_6.5.6.bin", "/hekate.bin", "/payload.bin",
        "/bootloader/payloads/hekate.bin", "/bootloader/payloads/hekate_ctcaer_6.5.6.bin",
        "/payloads/hekate.bin"
    };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        std::string q = std::string(ROOT) + names[i];
        if (fileExists(q)) return q;
    }
    std::vector<std::string> fl = listDir(std::string(ROOT) + "/");
    for (size_t i = 0; i < fl.size(); i++) {
        std::string f = toLower(fl[i]);
        if (f.size() > 7 && f.compare(0, 6, "hekate") == 0 && endsWith(f, ".bin"))
            return std::string(ROOT) + "/" + fl[i];
    }
    return std::string();
}

static void drawBootPage()
{
    int x, y, w, h;
    listArea(x, y, w, h);

    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";
    bool ready = fileExists(dst);
    std::string src = findHekatePayload();

    // 卡 1：重启到 hekate
    int c1 = y, h1 = 216;
    roundRect(x, c1, w, h1, 18, C_PANEL);
    roundRectOutline(x, c1, w, h1, 18, ready ? C_OK : C_WARN, 2);

    drawT(x + 24, c1 + 12, L(S_RB_TITLE), C_TEXT, true);

    const char* st = ready ? L(S_RB_OK) : L(S_RB_NONE);
    uint32_t stc = ready ? C_OK : C_WARN;
    int sw = pillWidth(st);
    int sx = x + w - sw - 20;
    roundRect(sx, c1 + 10, sw, 36, 18, C_PANEL2);
    roundRectOutline(sx, c1 + 10, sw, 36, 18, stc, 1);
    drawT(sx + 12, c1 + 13, st, stc);

    drawT(x + 24, c1 + 52, "atmosphere/reboot_payload.bin", C_ACCENT);

    if (ready) {
        long long sz = fileSize(dst);
        char b[160];
        snprintf(b, sizeof(b), "%s   %s", fmtKB((unsigned long long)(sz > 0 ? sz : 0)).c_str(), fmtDate(fileMTime(dst)).c_str());
        drawT(x + 24, c1 + 86, b, C_DIM);
    }
    drawWrapped(x + 24, c1 + 122, w - 48, L(S_RB_HINT), C_DIM);

    // 卡 2：动作说明
    int c2 = c1 + h1 + 10;
    int h2 = 112;
    roundRect(x, c2, w, h2, 18, C_PANEL);
    roundRectOutline(x, c2, w, h2, 18, C_LINE, 1);

    int kw = textW("A") + 18;
    roundRect(x + 24, c2 + 12, kw, 36, 10, C_PANEL2);
    roundRectOutline(x + 24, c2 + 12, kw, 36, 10, C_LINE, 1);
    drawT(x + 33, c2 + 16, "A", C_ACCENT, true);
    drawT(x + 24 + kw + 14, c2 + 12, L(S_RB_ACTION), C_TEXT, true);

    std::string srcShow = src.empty() ? std::string("-") : src.substr(5);
    drawT(x + 24, c2 + 58, std::string(L(S_RB_SRC)) + "   " + srcShow, src.empty() ? C_BAD : C_DIM);
    drawT(x + 24, c2 + 90, std::string("X  ") + L(S_RB_PREP), C_DIM);

    // 卡 3：U 盘模式说明
    int c3 = c2 + h2 + 10;
    int h3 = y + h - c3;
    if (h3 > 90) {
        roundRect(x, c3, w, h3, 18, C_PANEL);
        roundRectOutline(x, c3, w, h3, 18, C_ACCENT2, 1);
        drawWrapped(x + 24, c3 + 16, w - 48, L(S_RB_UMS), C_TEXT);
    }
}

static void setBootwait(const char* val)
{
    std::string p = std::string(ROOT) + "/bootloader/hekate_ipl.ini";
    std::string s = readFileSmall(p, 16384);
    if (s.empty()) return;
    if (!fileExists(p + ".bak")) copyFile(p, p + ".bak");

    std::string out;
    size_t pos = 0;
    bool done = false;
    while (pos <= s.size()) {
        size_t nl = s.find('\n', pos);
        std::string line = (nl == std::string::npos) ? s.substr(pos) : s.substr(pos, nl - pos);
        std::string trimmed = line;
        while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == ' ')) trimmed.pop_back();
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
        size_t c = out.find("[config]");
        if (c != std::string::npos) {
            size_t e = out.find('\n', c);
            if (e != std::string::npos) out.insert(e + 1, std::string("bootwait=") + val + "\n");
        }
    }
    writeFileAll(p, out);
}

static void preparePayload(bool doReboot)
{
    std::string dst = std::string(ROOT) + "/atmosphere/reboot_payload.bin";

    if (!fileExists(dst)) {
        std::string src = findHekatePayload();
        if (src.empty()) { toast(L(S_RB_MISS)); return; }
        if (!copyFile(src, dst)) { toast(L(S_EXPORT_FAIL)); return; }
    }

    if (!doReboot) { toast(L(S_RB_OK)); return; }

    setBootwait("15");

    if (R_FAILED(bpcInitialize())) { toast(L(S_EXPORT_FAIL)); return; }
    bpcRebootSystem();
}

// ------------------------------------------------------------------ 页：诊断
static void drawDiag()
{
    int x, y, w, h;
    listArea(x, y, w, h);

    if (!g_diagDone) {
        drawT(x + 20, y + 40, L(S_DIAG_SCANNING), C_DIM);
        return;
    }

    int vis = visibleRows(h);
    int total = (int)g_diag.size();
    clampScroll(3, total, vis);

    for (int r = 0; r < vis && g_scroll[3] + r < total; r++) {
        int i = g_scroll[3] + r;
        const Diag& d = g_diag[i];
        int ry = y + r * (ROW_H + ROW_GAP);
        bool sel = (i == g_sel[3]);
        drawRowBg(x, ry, w, sel);

        uint32_t col = (d.level == 0) ? C_OK : (d.level == 1) ? C_WARN : C_BAD;
        const char* lbl = (d.level == 0) ? "OK" : (d.level == 1) ? "!" : "X";
        drawBadge(x + 16, ry + 13, 60, lbl, col);

        drawT(x + 88, ry + 8, L(d.title), C_TEXT, true);
        if (!d.detail.empty()) drawT(x + 88, ry + 46, d.detail, C_DIM);

        const char* lv = (d.level == 0) ? L(S_LEVEL_OK) : (d.level == 1) ? L(S_LEVEL_WARN) : L(S_LEVEL_BAD);
        int vw = pillWidth(lv);
        int vx = x + w - vw - 16;
        roundRect(vx, ry + 12, vw, 36, 18, C_PANEL);
        roundRectOutline(vx, ry + 12, vw, 36, 18, col, 1);
        drawT(vx + 12, ry + 15, lv, col);
    }
    drawScrollbar(x + w - 10, y, h, total, vis, g_scroll[3]);
}

// ------------------------------------------------------------------ 页：关于
static void drawAbout()
{
    int x, y, w, h;
    listArea(x, y, w, h);
    roundRect(x, y, w, h, 18, C_PANEL);
    roundRectOutline(x, y, w, h, 18, C_LINE, 1);

    int cy = y + 24;
    drawT(x + 28, cy, "Plugin Manager 3.0.0", C_TEXT, true);
    cy += 48;

    cy = drawWrapped(x + 28, cy, w - 56, L(S_ABOUT), C_DIM) + 12;
    fillRect(x + 28, cy, w - 56, 1, C_LINE);
    cy += 16;

    cy = drawWrapped(x + 28, cy, w - 56, L(S_HELP), C_ACCENT) + 10;
    cy = drawWrapped(x + 28, cy, w - 56, L(S_RB_UMS), C_TEXT) + 12;

    fillRect(x + 28, cy, w - 56, 1, C_LINE);
    cy += 16;

    char b[256];
    snprintf(b, sizeof(b), "%s  %s     %s  %d     %s  %s",
             L(S_FW), g_fw.c_str(), L(S_PLUGINS), (int)g_inst.size(), L(S_DBDATE), DB_DATE);
    drawT(x + 28, cy, b, C_DIM);
    cy += 38;
    drawT(x + 28, cy, L(S_TOUCH), C_DIM);
}

// ------------------------------------------------------------------ 详情面板
static void drawPanelBg(int x, int y, int w, int h, uint32_t accent)
{
    roundRectBlend(x - 10, y + 12, w + 20, h, 26, C_BLACK, 110);
    roundRect(x, y, w, h, 22, C_PANEL);
    roundRectOutline(x, y, w, h, 22, C_LINE, 1);
    vGrad(x + 24, y + 1, w - 48, 4, accent, C_ACCENT2);
}

static void drawItemDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_inst.size()) { g_detailKind = 0; return; }
    const Item& it = g_inst[g_detailIdx];

    int pw = 1040, ph = 470;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2 + 4;
    drawPanelBg(x, y, pw, ph, C_ACCENT);

    const char* lbl = (it.db >= 0) ? kDb[it.db].icon : kindText(it.kind);
    uint32_t col = (it.db >= 0) ? kDb[it.db].color : C_LINE;
    drawBadge(x + 32, y + 28, 64, lbl, col);
    drawT(x + 112, y + 22, it.name, C_TEXT, true);
    drawT(x + 112, y + 64, std::string(kindText(it.kind)) + "  ·  " + it.sub, C_DIM);

    int cy = y + 116;
    char b[384];

    snprintf(b, sizeof(b), "%s   %s", L(S_LOCAL_VER), it.verLocal.empty() ? "-" : it.verLocal.c_str());
    drawT(x + 32, cy, b, C_TEXT); cy += 38;

    snprintf(b, sizeof(b), "%s   %s   (%s)", L(S_LATEST_VER), it.vLatest.empty() ? "-" : it.vLatest.c_str(),
             it.rDate.empty() ? "-" : it.rDate.c_str());
    drawT(x + 32, cy, b, C_TEXT); cy += 38;

    if (it.kind == KIND_SYS) {
        snprintf(b, sizeof(b), "%s   %s %s", L(S_STATUS), it.enabled ? L(S_ON) : L(S_OFF), it.enabled ? "" : L(S_REBOOT_NEEDED));
        drawT(x + 32, cy, b, it.enabled ? C_OK : C_BAD); cy += 38;
    }

    uint32_t vc = verdictColor(it.verdict);
    roundRect(x + 32, cy, pw - 64, 50, 14, C_PANEL2);
    roundRectOutline(x + 32, cy, pw - 64, 50, 14, vc, 1);
    drawT(x + 48, cy + 8, L(S_VERDICT), C_DIM);
    drawT(x + 150, cy + 8, verdictText(it.verdict), vc, true);
    cy += 66;

    if (it.db >= 0) {
        const DbEntry& e = kDb[it.db];
        cy = drawWrapped(x + 32, cy, pw - 64, e.desc[g_lang], C_TEXT) + 8;
        if (e.url && e.url[0]) drawT(x + 32, cy, e.url, C_ACCENT);
    }
}

static void drawRecDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_rec.size()) { g_detailKind = 0; return; }
    const DbEntry& e = kDb[g_rec[g_detailIdx]];
    bool inst = installedByDb(g_rec[g_detailIdx]) != nullptr;

    int pw = 1040, ph = 560;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2 + 4;
    drawPanelBg(x, y, pw, ph, e.color);

    drawBadge(x + 32, y + 28, 64, e.icon, e.color);
    drawT(x + 112, y + 22, e.name, C_TEXT, true);
    drawT(x + 112, y + 64, std::string(kindText(e.kind)) + (e.essential ? ("  ·  " + std::string(L(S_ESSENTIAL))) : ""), C_DIM);

    int cy = y + 116;
    char b[256];
    snprintf(b, sizeof(b), "%s   %s   ·   %s", L(S_LATEST), e.latest, e.date);
    drawT(x + 32, cy, b, C_ACCENT); cy += 42;

    const char* pst = inst ? L(S_INSTALLED) : L(S_NOTINST);
    uint32_t pc = inst ? C_OK : C_WARN;
    int psw = pillWidth(pst);
    roundRect(x + 32, cy, psw, 36, 18, C_PANEL2);
    roundRectOutline(x + 32, cy, psw, 36, 18, pc, 1);
    drawT(x + 44, cy + 3, pst, pc);
    cy += 54;

    cy = drawWrapped(x + 32, cy, pw - 64, e.desc[g_lang], C_TEXT) + 14;
    fillRect(x + 32, cy, pw - 64, 1, C_LINE);
    cy += 16;

    cy = drawWrapped(x + 32, cy, pw - 64, L(S_INSTALL_DESC), C_DIM) + 10;
    if (e.url && e.url[0]) drawT(x + 32, cy, e.url, C_ACCENT);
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

    int pw = 1040, ph = 580;
    int x = (SCR_W - pw) / 2, y = (SCR_H - ph) / 2 + 4;
    drawPanelBg(x, y, pw, ph, C_BAD);

    std::string fn = p;
    size_t sl = p.find_last_of('/');
    if (sl != std::string::npos) fn = p.substr(sl + 1);
    drawT(x + 32, y + 24, fn, C_TEXT, true);

    int cy = y + 82;
    drawT(x + 32, cy, std::string(L(S_CRASH_TID)) + "   " + (tid.empty() ? "-" : tid), tid.empty() ? C_DIM : C_WARN);
    cy += 42;

    drawT(x + 32, cy, L(S_ADVICE), C_ACCENT, true);
    cy += 40;
    cy = drawWrapped(x + 32, cy, pw - 64, advice, C_TEXT) + 10;

    fillRect(x + 32, cy, pw - 64, 1, C_LINE);
    cy += 14;
    drawWrapped(x + 32, cy, pw - 64, raws.empty() ? "-" : raws, C_DIM);
}

static void drawDiagDetail()
{
    if (g_detailIdx < 0 || g_detailIdx >= (int)g_diag.size()) { g_detailKind = 0; return; }
    const Diag& d = g_diag[g_detailIdx];
    uint32_t col = (d.level == 0) ? C_OK : (d.level == 1) ? C_WARN : C_BAD;

    int pw = 1040, ph = d.isErrtable ? 640 : 480;
    int x = (SCR_W - pw) / 2, y = (d.isErrtable ? 40 : (SCR_H - ph) / 2 + 4);
    drawPanelBg(x, y, pw, ph, col);

    drawT(x + 32, y + 24, L(d.title), C_TEXT, true);

    int cy = y + 80;
    if (d.isErrtable) {
        drawWrapped(x + 32, cy, pw - 64, L(S_ERRTABLE_TXT), C_TEXT);
        return;
    }

    if (!d.detail.empty()) {
        drawT(x + 32, cy, d.detail, C_DIM);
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

// ------------------------------------------------------------------ 总绘
static void renderFrame()
{
    fillRect(0, 0, SCR_W, SCR_H, C_BG);
    drawHeader();
    drawSidebar();

    if (g_tab == 0) drawInstalled();
    else if (g_tab == 1) drawRecommend();
    else if (g_tab == 2) drawBootPage();
    else if (g_tab == 3) drawDiag();
    else drawAbout();

    drawFooter();
    drawToast();
    if (g_detailKind) { drawDetail(); drawFooter(); }
}

// ------------------------------------------------------------------ 动作
static void toggleModule(int idx)
{
    if (idx < 0 || idx >= (int)g_inst.size()) return;
    Item& it = g_inst[idx];
    if (it.kind != KIND_SYS) { toast(L(S_EMPTY)); return; }

    std::string dir = std::string(ROOT) + "/atmosphere/contents/" + it.key + "/flags";
    std::string on  = dir + "/boot2.flag";
    std::string off = dir + "/boot2.flag.off";

    if (it.enabled) {
        if (rename(on.c_str(), off.c_str()) == 0) { it.enabled = false; toast(L(S_TOGGLED_OFF)); }
        else toast(L(S_EXPORT_FAIL));
    } else {
        if (rename(off.c_str(), on.c_str()) == 0) { it.enabled = true; toast(L(S_TOGGLED_ON)); }
        else toast(L(S_EXPORT_FAIL));
    }
}

static void exportCrash()
{
    if (g_crash.empty()) { toast(L(S_CRASH_EMPTY)); return; }
    int idx = g_detailIdx;
    if (idx < 0 || idx >= (int)g_crash.size()) return;

    std::string tid, advice, raws;
    crashParse(g_crash[idx], tid, advice, raws);

    mkdirP(std::string(ROOT) + "/switch/PluginManager");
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
        g_detailKind = 1; g_detailIdx = g_sel[0];
    } else if (g_tab == 1) {
        if (g_rec.empty()) { toast(L(S_EMPTY)); return; }
        g_detailKind = 2; g_detailIdx = g_sel[1];
    } else if (g_tab == 2) {
        preparePayload(true);
    } else if (g_tab == 3) {
        if (!g_diagDone) return;
        if (g_diag.empty()) { toast(L(S_EMPTY)); return; }
        g_detailKind = 4; g_detailIdx = g_sel[3];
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
        if (g_detailKind) {
            g_detailKind = 0;
            prevDown = down;
            return;
        }

        if (tx < SIDE_W) {
            int y0 = HEAD_H + 14;
            for (int i = 0; i < 5; i++) {
                int yy = y0 + i * 84;
                if (ty >= yy && ty <= yy + 70) { g_tab = i; break; }
            }
        } else if (g_tab == 0 || g_tab == 1 || g_tab == 3) {
            int x, y, w, h;
            listArea(x, y, w, h);
            if (ty >= y) {
                int row = (ty - y) / (ROW_H + ROW_GAP);
                int vis = visibleRows(h);
                if (row >= 0 && row < vis) {
                    if (g_tab == 0) {
                        int idx = g_scroll[0] + row;
                        if (idx < (int)g_inst.size()) { g_sel[0] = idx; g_detailKind = 1; g_detailIdx = idx; }
                    } else if (g_tab == 1) {
                        int idx = g_scroll[1] + row;
                        if (idx < (int)g_rec.size()) { g_sel[1] = idx; g_detailKind = 2; g_detailIdx = idx; }
                    } else {
                        int idx = g_scroll[3] + row;
                        if (idx < (int)g_diag.size()) { g_sel[3] = idx; g_detailKind = 4; g_detailIdx = idx; }
                    }
                }
            }
        } else if (g_tab == 2) {
            int x, y, w, h;
            listArea(x, y, w, h);
            // 只认第一张卡（重启到 hekate），避免误触重启
            if (tx >= x && tx <= x + w && ty >= y && ty <= y + 196) preparePayload(true);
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

        if (g_detailKind) {
            if (dn & HidNpadButton_Plus) break;
            if (dn & HidNpadButton_B) g_detailKind = 0;
            else if (dn & HidNpadButton_A) {
                if (g_detailKind == 2) installEntry(g_rec[g_detailIdx]);
            } else if (dn & HidNpadButton_X) {
                if (g_detailKind == 1) toggleModule(g_detailIdx);
                else if (g_detailKind == 3) exportCrash();
            }
        } else {
            if (dn & HidNpadButton_Plus) break;

            if (dn & (HidNpadButton_Right | HidNpadButton_R)) { g_tab = (g_tab + 1) % 5; holdDir = 0; }
            if (dn & (HidNpadButton_Left | HidNpadButton_L)) { g_tab = (g_tab + 4) % 5; holdDir = 0; }

            if (dn & (HidNpadButton_Up | HidNpadButton_StickLUp)) { moveSel(-1); holdDir = -1; holdCnt = 0; }
            if (dn & (HidNpadButton_Down | HidNpadButton_StickLDown)) { moveSel(1); holdDir = 1; holdCnt = 0; }

            if (dn & HidNpadButton_A) activate();
            if (dn & HidNpadButton_X) {
                if (g_tab == 2) preparePayload(false);
                else if (g_tab == 3) { g_diagDone = false; }
                else if (g_tab == 0 || g_tab == 1) checkUpdates();
            }
            if (dn & HidNpadButton_Y) g_lang = (g_lang + 1) % LNG_COUNT;
        }

        if (!g_detailKind && holdDir != 0) {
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
            u32 stride = 0;
            void* base = framebufferBegin(&g_fb, &stride);
            g_buf = (uint8_t*)base; g_stride = (int)stride;
            renderFrame();
            framebufferEnd(&g_fb);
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