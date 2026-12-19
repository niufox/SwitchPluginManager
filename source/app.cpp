// Plugin Manager for Nintendo Switch (homebrew, libnx only)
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

#if __has_include(<switch/display/framebuffer.h>)
#include <switch/display/framebuffer.h>
#endif

#define C_RGB(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | 0xFF000000u)

static const uint32_t C_BG        = C_RGB(14, 20, 32);
static const uint32_t C_PANEL     = C_RGB(22, 32, 46);
static const uint32_t C_PANEL2    = C_RGB(28, 40, 56);
static const uint32_t C_ACCENT    = C_RGB(64, 200, 255);
static const uint32_t C_TEXT      = C_RGB(230, 236, 245);
static const uint32_t C_DIM       = C_RGB(140, 156, 176);
static const uint32_t C_WARN      = C_RGB(255, 176, 64);
static const uint32_t C_OK        = C_RGB(96, 216, 140);
static const uint32_t C_BAD       = C_RGB(255, 108, 108);

static const int SCR_W = 1280;
static const int SCR_H = 720;
static const int ROW_H = 44;

static const char* DB_DATE = "2026-12-19";

// ---------------------------------------------------------------- 基础绘制
static uint8_t* g_buf = nullptr;
static int      g_stride = 0;
static int      g_lang = LNG_ZH;

static Framebuffer g_fb;
static PadState    g_pad;

static inline const char* L(int id) { return SZ[id][g_lang]; }

static void fillRect(int x, int y, int w, int h, uint32_t c)
{
    if (!g_buf) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCR_W) w = SCR_W - x;
    if (y + h > SCR_H) h = SCR_H - y;
    if (w <= 0 || h <= 0) return;
    for (int row = 0; row < h; row++) {
        uint32_t* p = (uint32_t*)(g_buf + (size_t)(y + row) * (size_t)g_stride) + x;
        for (int col = 0; col < w; col++) p[col] = c;
    }
}

// 让底层画面变暗（半透明遮罩的等价实现）
static void darken(int x, int y, int w, int h, int percent)
{
    if (!g_buf) return;
    for (int row = 0; row < h; row++) {
        int yy = y + row;
        if (yy < 0 || yy >= SCR_H) continue;
        uint32_t* p = (uint32_t*)(g_buf + (size_t)yy * (size_t)g_stride);
        for (int col = 0; col < w; col++) {
            int xx = x + col;
            if (xx < 0 || xx >= SCR_W) continue;
            uint32_t v = p[xx];
            uint32_t r = ((v >> 0) & 0xFF) * (100 - percent) / 100;
            uint32_t g = ((v >> 8) & 0xFF) * (100 - percent) / 100;
            uint32_t b = ((v >> 16) & 0xFF) * (100 - percent) / 100;
            p[xx] = r | (g << 8) | (b << 16) | 0xFF000000u;
        }
    }
}

static void txt(int x, int y, const char* s, uint32_t c){
    font_draw(g_buf, g_stride, SCR_W, SCR_H, x, y, s, c);
}

static int txtWrap(int x, int y, int maxw, const char* s, uint32_t c)
{
    return font_draw_wrapped(g_buf, g_stride, SCR_W, SCR_H, x, y, maxw, s, c);
}

// ---------------------------------------------------------------- 工具函数
static bool fileExists(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

static bool readWholeFile(const std::string& p, std::string& out, size_t cap = 256 * 1024)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char tmp[4096];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) {
        out.append(tmp, n);
        if (out.size() >= cap) break;
    }
    fclose(f);
    return true;
}

static std::string jsonValue(const std::string& js, const char* key)
{
    std::string pat = std::string("\"") + key + "\"";
    size_t k = js.find(pat);
    if (k == std::string::npos) return std::string();
    size_t c = js.find(':', k + pat.size());
    if (c == std::string::npos) return std::string();
    size_t q1 = js.find('"', c);
    if (q1 == std::string::npos) return std::string();
    size_t q2 = js.find('"', q1 + 1);
    if (q2 == std::string::npos) return std::string();
    return js.substr(q1 + 1, q2 - q1 - 1);
}

static std::string fmtDate(time_t t)
{
    struct tm tmv;
    gmtime_r(&t, &tmv);
    char b[32];
    snprintf(b, sizeof(b), "%04d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday);
    return b;
}

static std::string fmtSize(long long n)
{
    char b[32];
    if (n >= 1024 * 1024) snprintf(b, sizeof(b), "%.1f MB", (double)n / (1024.0 * 1024.0));
    else snprintf(b, sizeof(b), "%.0f KB", (double)n / 1024.0);
    return b;
}

static int dateKey(const std::string& d)
{
    int y = 0, m = 0, dd = 0;
    if (sscanf(d.c_str(), "%d-%d-%d", &y, &m, &dd) != 3) return 0;
    return y * 10000 + m * 100 + dd;
}

static const char* kindName(int k)
{
    switch (k) {
        case KIND_SYSMOD:  return "sysmodule";
        case KIND_OVERLAY: return "overlay";
        default:           return "tool";
    }
}

// ---------------------------------------------------------------- 数据模型
struct InstalledMod {
    std::string tid;
    std::string name;
    std::string path;
    long long   size = 0;
    time_t      mtime = 0;
    int         enabled = -1;   // 1 启用 0 停用 -1 未知
    const DbEntry* db = nullptr;
};

struct CrashRep {
    std::string path;
    std::string name;
    long long   size = 0;
    time_t      mtime = 0;
};

static std::vector<InstalledMod> g_mods;
static std::vector<CrashRep>     g_crashes;
static int g_ovlCount = 0;
static int g_nroCount = 0;

static const DbEntry* findDbByTid(const std::string& tid)
{
    for (int i = 0; i < kDbCount; i++) {
        if (kDb[i].tid[0] && tid == kDb[i].tid) return &kDb[i];
    }
    return nullptr;
}

static const DbEntry* findDbByName(const std::string& name)
{
    for (int i = 0; i < kDbCount; i++) {
        if (name == kDb[i].name) return &kDb[i];
    }
    return nullptr;
}

static bool dbInstalled(const DbEntry* e)
{
    for (auto& m : g_mods) {
        if (e->tid[0] && m.tid == e->tid) return true;
        if (m.db == e) return true;
    }
    // overlay / 工具按文件判断
    if (e->kind == KIND_OVERLAY) {
        std::string f = std::string("sdmc:/switch/.overlays/") + e->name + ".ovl";
        if (fileExists(f)) return true;
        if (strstr(e->name, "Ultrahand") && fileExists("sdmc:/switch/.overlays/ovlmenu.ovl")) return true;
        if (strstr(e->name, "Status") && fileExists("sdmc:/switch/.overlays/Status-Monitor-Overlay.ovl")) return true;
        if (strstr(e->name, "Reverse") && fileExists("sdmc:/switch/.overlays/ReverseNX-RT-ovl.ovl")) return true;
    }
    if (e->kind == KIND_TOOL) {
        if (strstr(e->name, "ftpd") && fileExists("sdmc:/switch/ftpd/ftpd.nro")) return true;
    }
    return false;
}

static void scanModules()
{
    g_mods.clear();
    g_ovlCount = 0;
    g_nroCount = 0;

    DIR* d = opendir("sdmc:/atmosphere/contents");
    if (d) {
        struct dirent* e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            std::string dir = std::string("sdmc:/atmosphere/contents/") + e->d_name;
            struct stat st;
            if (stat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) continue;

            InstalledMod m;
            m.tid = e->d_name;
            m.path = dir;

            std::string js;
            if (readWholeFile(dir + "/toolbox.json", js, 8192)) {
                std::string n = jsonValue(js, "name");
                if (!n.empty()) m.name = n;
            }
            if (m.name.empty()) m.name = m.tid;

            std::string exe = dir + "/exefs.nsp";
            if (stat(exe.c_str(), &st) == 0) {
                m.size = (long long)st.st_size;
                m.mtime = st.st_mtime;
            }

            if (fileExists(dir + "/flags/boot2.flag")) m.enabled = 1;
            else if (fileExists(dir + "/flags/boot2.flag.off")) m.enabled = 0;

            m.db = findDbByTid(m.tid);
            if (!m.db) m.db = findDbByName(m.name);
            g_mods.push_back(m);
        }
        closedir(d);
    }

    std::sort(g_mods.begin(), g_mods.end(), [](const InstalledMod& a, const InstalledMod& b) {
        return a.name < b.name;
    });

    DIR* o = opendir("sdmc:/switch/.overlays");
    if (o) {
        struct dirent* e;
        while ((e = readdir(o))) {
            size_t l = strlen(e->d_name);
            if (l > 4 && strcmp(e->d_name + l - 4, ".ovl") == 0) g_ovlCount++;
        }
        closedir(o);
    }

    DIR* t = opendir("sdmc:/switch");
    if (t) {
        struct dirent* e;
        while ((e = readdir(t))) {
            size_t l = strlen(e->d_name);
            if (l > 4 && strcmp(e->d_name + l - 4, ".nro") == 0) g_nroCount++;
        }
        closedir(t);
    }
}

static void scanCrashes()
{
    g_crashes.clear();
    const char* dirs[] = {
        "sdmc:/atmosphere/fatal_errors",
        "sdmc:/atmosphere/fatal_reports",
        "sdmc:/atmosphere/crash_reports",
    };
    for (const char* base : dirs) {
        DIR* d = opendir(base);
        if (!d) continue;
        struct dirent* e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            std::string p = std::string(base) + "/" + e->d_name;
            struct stat st;
            if (stat(p.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) continue;
            CrashRep c;
            c.path = p;
            c.name = e->d_name;
            c.size = (long long)st.st_size;
            c.mtime = st.st_mtime;
            g_crashes.push_back(c);
        }
        closedir(d);
    }
    std::sort(g_crashes.begin(), g_crashes.end(),
              [](const CrashRep& a, const CrashRep& b) { return a.mtime > b.mtime; });

    // 同时清掉上次遗留的崩溃详情
}

// 从崩溃报告里抽出可读 ASCII 串
static void extractStrings(const std::string& buf, std::vector<std::string>& out, size_t maxLines)
{
    std::string cur;
    for (size_t i = 0; i < buf.size() && out.size() < maxLines; i++) {
        unsigned char ch = (unsigned char)buf[i];
        if (ch >= 0x20 && ch < 0x7F) {
            cur.push_back((char)ch);
        } else {
            if (cur.size() >= 5) {
                bool dup = false;
                for (auto& s : out) if (s == cur) { dup = true; break; }
                if (!dup) out.push_back(cur);
            }
            cur.clear();
        }
    }
    if (cur.size() >= 5 && out.size() < maxLines) out.push_back(cur);
}

static int adviceFor(const std::string& buf, std::string& titleId)
{
    titleId.clear();
    // 提取 Title ID：报告里形如 010041544D530000
    for (size_t i = 0; i + 16 <= buf.size(); i++) {
        bool ok = true;
        for (int k = 0; k < 16; k++) {
            char c = buf[i + k];
            bool hex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f');
            if (!hex) { ok = false; break; }
        }
        if (ok) {
            // 前后要是非十六进制边界，避免误取
            char prev = (i > 0) ? buf[i - 1] : ' ';
            char next = (i + 16 < buf.size()) ? buf[i + 16] : ' ';
            bool prevHex = (prev >= '0' && prev <= '9') || (prev >= 'A' && prev <= 'F') || (prev >= 'a' && prev <= 'f');
            if (!prevHex) {
                titleId = buf.substr(i, 16);
                (void)next;
                break;
            }
        }
    }

    if (buf.find("std::abort") != std::string::npos) return S_ADV_ABORT;
    if (buf.find("Data Abort") != std::string::npos || buf.find("data abort") != std::string::npos)
        return S_ADV_DATAABORT;
    if (!titleId.empty()) return S_ADV_SYSMOD;
    return S_ADV_SAFE;
}

// ---------------------------------------------------------------- 界面状态
static int  g_tab = 0;
static int  g_sel = 0;
static int  g_scroll = 0;
static bool g_detail = false;
static std::string g_exportMsg;

static int listCount()
{
    if (g_tab == 0) return (int)g_mods.size();
    if (g_tab == 1) return kDbCount;
    if (g_tab == 2) return (int)g_crashes.size();
    return 0;
}

static void moveSel(int delta)
{
    int n = listCount();
    if (n <= 0) { g_sel = 0; return; }
    g_sel += delta;
    if (g_sel < 0) g_sel = n - 1;
    if (g_sel >= n) g_sel = 0;
}

// ---------------------------------------------------------------- 绘制：框架
static void drawHeader()
{
    fillRect(0, 0, SCR_W, 64, C_PANEL);
    fillRect(0, 62, SCR_W, 2, C_ACCENT);

    txt(24, 15, L(S_TITLE), C_TEXT);

    char right[160];
    uint32_t v = hosversionGet();
    snprintf(right, sizeof(right), "%s %d.%d.%d   %s %s   %s",
             L(S_FW), (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF,
             L(S_DB_DATE), DB_DATE,
             g_lang == LNG_ZH ? "中文" : (g_lang == LNG_EN ? "English" : "Русский"));
    int w = font_width(right);
    txt(SCR_W - 24 - w, 15, right, C_DIM);
}

static void drawTabs()
{
    static const int ids[4] = { S_TAB_INSTALLED, S_TAB_RECOMMEND, S_TAB_CRASH, S_TAB_ABOUT };
    int x = 24;
    for (int i = 0; i < 4; i++) {
        int w = font_width(L(ids[i])) + 32;
        uint32_t bg = (i == g_tab) ? C_ACCENT : C_PANEL2;
        uint32_t fg = (i == g_tab) ? C_BG : C_DIM;
        fillRect(x, 76, w, 34, bg);
        txt(x + 16, 84, L(ids[i]), fg);
        x += w + 10;
    }
}

static void drawFooter(const char* extra)
{
    fillRect(0, SCR_H - 50, SCR_W, 50, C_PANEL);
    txt(24, SCR_H - 38, L(S_HINT_KEYS), C_DIM);
    if (extra && extra[0]) {
        int w = font_width(extra);
        txt(SCR_W - 24 - w, SCR_H - 38, extra, C_OK);
    }
}

// 列表滚动窗口
static void clampScroll(int visible)
{
    if (g_sel < g_scroll) g_scroll = g_sel;
    if (g_sel >= g_scroll + visible) g_scroll = g_sel - visible + 1;
    if (g_scroll < 0) g_scroll = 0;
}

// ---------------------------------------------------------------- 页：已装
static void drawInstalled()
{
    int top = 126;
    int bottom = SCR_H - 60;
    int visible = (bottom - top) / ROW_H;
    if (visible < 1) visible = 1;
    clampScroll(visible);

    if (g_mods.empty()) {
        txt(24, top + 10, L(S_NO_DATA), C_DIM);
    }

    for (int i = 0; i < visible; i++) {
        int idx = g_scroll + i;
        if (idx >= (int)g_mods.size()) break;
        const InstalledMod& m = g_mods[idx];
        int y = top + i * ROW_H;
        bool sel = (idx == g_sel);
        if (sel) fillRect(16, y, SCR_W - 32, ROW_H - 4, C_PANEL2);

        txt(28, y + 10, m.name.c_str(), sel ? C_TEXT : C_TEXT);

        // 状态
        const char* st = (m.enabled == 1) ? L(S_ENABLED) : (m.enabled == 0 ? L(S_DISABLED) : L(S_UNKNOWN));
        uint32_t stc = (m.enabled == 1) ? C_OK : (m.enabled == 0 ? C_WARN : C_DIM);

        // 版本判断
        std::string verInfo;
        uint32_t vc = C_DIM;
        if (m.db) {
            if (m.db->latest[0]) {
                int instKey = dateKey(fmtDate(m.mtime));
                int dbKey = dateKey(m.db->date);
                if (dbKey > 0 && instKey > 0 && instKey + 40 < dbKey) {
                    verInfo = std::string("v") + m.db->latest + "  " + L(S_OUTDATED);
                    vc = C_WARN;
                } else {
                    verInfo = std::string("v") + m.db->latest + "  " + L(S_MATCH_DB);
                    vc = C_OK;
                }
            } else {
                verInfo = L(S_UNKNOWN);
            }
        } else {
            verInfo = L(S_NOT_IN_DB);
        }

        int w = font_width(verInfo.c_str());
        txt(SCR_W - 200 - w, y + 10, verInfo.c_str(), vc);
        txt(SCR_W - 180, y + 10, st, stc);
    }

    char extra[160];
    snprintf(extra, sizeof(extra), "%d %s · %d %s · %d %s",
             (int)g_mods.size(), L(S_COUNT_MODS), g_ovlCount, L(S_COUNT_OVL), g_nroCount, L(S_COUNT_NRO));
    drawFooter(extra);
}

// ---------------------------------------------------------------- 页：推荐
static void drawRecommend()
{
    int top = 126;
    int bottom = SCR_H - 60;
    int visible = (bottom - top) / ROW_H;
    if (visible < 1) visible = 1;
    clampScroll(visible);

    for (int i = 0; i < visible; i++) {
        int idx = g_scroll + i;
        if (idx >= kDbCount) break;
        const DbEntry& e = kDb[idx];
        int y = top + i * ROW_H;
        bool sel = (idx == g_sel);
        if (sel) fillRect(16, y, SCR_W - 32, ROW_H - 4, C_PANEL2);

        uint32_t nc = e.essential ? C_ACCENT : C_TEXT;
        txt(28, y + 10, e.name, nc);

        char meta[96];
        snprintf(meta, sizeof(meta), "%s %s · %s", kindName(e.kind),
                 e.latest[0] ? e.latest : L(S_UNKNOWN),
                 e.date[0] ? e.date : L(S_UNKNOWN));
        int mw = font_width(meta);
        txt(SCR_W - 320 - mw, y + 10, meta, C_DIM);

        bool inst = dbInstalled(&e);
        const char* tag = inst ? L(S_INSTALLED_TAG) : L(S_NOT_INSTALLED_TAG);
        int tw = font_width(tag);
        txt(SCR_W - 24 - tw, y + 10, tag, inst ? C_OK : C_WARN);
    }

    char extra[128];
    snprintf(extra, sizeof(extra), "%d / %d", g_sel + 1, kDbCount);
    drawFooter(extra);
}

// ---------------------------------------------------------------- 页：崩溃
static void drawCrash()
{
    int top = 126;
    int bottom = SCR_H - 60;
    int visible = (bottom - top) / ROW_H;
    if (visible < 1) visible = 1;
    clampScroll(visible);

    if (g_crashes.empty()) {
        txtWrap(24, top + 10, SCR_W - 60, L(S_CRASH_NONE), C_DIM);
    }

    for (int i = 0; i < visible; i++) {
        int idx = g_scroll + i;
        if (idx >= (int)g_crashes.size()) break;
        const CrashRep& c = g_crashes[idx];
        int y = top + i * ROW_H;
        bool sel = (idx == g_sel);
        if (sel) fillRect(16, y, SCR_W - 32, ROW_H - 4, C_PANEL2);

        txt(28, y + 10, c.name.c_str(), C_TEXT);
        std::string meta = fmtDate(c.mtime) + "  " + fmtSize(c.size);
        int w = font_width(meta.c_str());
        txt(SCR_W - 40 - w, y + 10, meta.c_str(), C_DIM);
    }

    char extra[128];
    snprintf(extra, sizeof(extra), "%d %s", (int)g_crashes.size(), L(S_CRASH_FOUND));
    drawFooter(extra);
}

// ---------------------------------------------------------------- 页：关于
static void drawAbout()
{
    txtWrap(40, 140, SCR_W - 80, L(S_ABOUT_TEXT), C_TEXT);
    drawFooter("");
}

// ---------------------------------------------------------------- 详情面板
static void drawPanelBox(int x, int y, int w, int h)
{
    fillRect(x, y, w, h, C_PANEL);
    fillRect(x, y, w, 3, C_ACCENT);
    fillRect(x, y + h - 1, w, 1, C_PANEL2);
}

static void drawDetailInstalled()
{
    if (g_sel < 0 || g_sel >= (int)g_mods.size()) return;
    const InstalledMod& m = g_mods[g_sel];
    int x = 120, y = 120, w = SCR_W - 240, h = SCR_H - 240;
    drawPanelBox(x, y, w, h);

    int yy = y + 20;
    txt(x + 24, yy, L(S_DETAIL), C_ACCENT); yy += 30;

    txt(x + 24, yy, m.name.c_str(), C_TEXT); yy += 26;
    txt(x + 24, yy, (std::string("Title ID  ") + m.tid).c_str(), C_DIM); yy += 24;
    txt(x + 24, yy, (std::string("Path  ") + m.path).c_str(), C_DIM); yy += 24;

    char line[256];
    snprintf(line, sizeof(line), "%s %s   %s %s",
             L(S_INSTALLED_ON), fmtDate(m.mtime).c_str(), "size", fmtSize(m.size).c_str());
    txt(x + 24, yy, line, C_DIM); yy += 24;

    const char* st = (m.enabled == 1) ? L(S_ENABLED) : (m.enabled == 0 ? L(S_DISABLED) : L(S_UNKNOWN));
    txt(x + 24, yy, st, (m.enabled == 1) ? C_OK : C_WARN); yy += 30;

    if (m.db) {
        snprintf(line, sizeof(line), "%s  %s   %s  %s",
                 L(S_LATEST), m.db->latest[0] ? m.db->latest : "-", L(S_DB_DATE), m.db->date[0] ? m.db->date : "-");
        txt(x + 24, yy, line, C_TEXT); yy += 24;
        if (m.db->url[0]) {
            txt(x + 24, yy, m.db->url, C_ACCENT); yy += 28;
        }
        yy = txtWrap(x + 24, yy, w - 48, m.db->desc[g_lang], C_TEXT);
    } else {
        txt(x + 24, yy, L(S_NOT_IN_DB), C_WARN); yy += 28;
    }
}

static void drawDetailRecommend()
{
    const DbEntry& e = kDb[g_sel];
    int x = 120, y = 120, w = SCR_W - 240, h = SCR_H - 240;
    drawPanelBox(x, y, w, h);

    int yy = y + 20;
    txt(x + 24, yy, L(S_DETAIL), C_ACCENT); yy += 30;
    txt(x + 24, yy, e.name, C_TEXT); yy += 26;

    char line[256];
    snprintf(line, sizeof(line), "%s   %s %s   %s %s",
             kindName(e.kind),
             L(S_LATEST), e.latest[0] ? e.latest : "-",
             L(S_DB_DATE), e.date[0] ? e.date : "-");
    txt(x + 24, yy, line, C_DIM); yy += 26;

    bool inst = dbInstalled(&e);
    txt(x + 24, yy, inst ? L(S_INSTALLED_TAG) : L(S_NOT_INSTALLED_TAG), inst ? C_OK : C_WARN);
    yy += 30;

    if (e.url[0]) { txt(x + 24, yy, e.url, C_ACCENT); yy += 30; }
    yy = txtWrap(x + 24, yy, w - 48, e.desc[g_lang], C_TEXT);
}

static void drawDetailCrash()
{
    if (g_sel < 0 || g_sel >= (int)g_crashes.size()) return;
    const CrashRep& c = g_crashes[g_sel];

    int x = 90, y = 110, w = SCR_W - 180, h = SCR_H - 220;
    drawPanelBox(x, y, w, h);

    int yy = y + 18;
    txt(x + 24, yy, c.name.c_str(), C_TEXT); yy += 24;
    txt(x + 24, yy, (std::string(L(S_INSTALLED_ON)) + " " + fmtDate(c.mtime)).c_str(), C_DIM); yy += 28;

    std::string buf;
    if (!readWholeFile(c.path, buf, 512 * 1024)) {
        txt(x + 24, yy, "read failed", C_BAD);
        return;
    }

    std::string tid;
    int adv = adviceFor(buf, tid);

    if (!tid.empty()) {
        txt(x + 24, yy, (std::string("Title ID  ") + tid).c_str(), C_WARN); yy += 24;
    }

    txt(x + 24, yy, L(S_CRASH_ADVICE), C_ACCENT); yy += 24;
    yy = txtWrap(x + 24, yy, w - 48, L(adv), C_TEXT);
    yy = txtWrap(x + 24, yy, w - 48, L(S_ADV_SAFE), C_DIM);
    yy += 6;

    if (!g_exportMsg.empty()) {
        txt(x + 24, yy, g_exportMsg.c_str(), C_OK);
        yy += FONT_LINE_H + 4;
    }

    // 可读文本
    txt(x + 24, yy, L(S_CRASH_RAWTEXT), C_ACCENT); yy += 24;
    std::vector<std::string> lines;
    extractStrings(buf, lines, 8);
    for (auto& s : lines) {
        if (yy > y + h - 60) break;
        txt(x + 24, yy, s.c_str(), C_DIM);
        yy += FONT_LINE_H + 2;
    }
}

static void drawDetail()
{
    darken(0, 0, SCR_W, SCR_H, 45);
    if (g_tab == 0) drawDetailInstalled();
    else if (g_tab == 1) drawDetailRecommend();
    else if (g_tab == 2) drawDetailCrash();
}

// ---------------------------------------------------------------- 崩溃导出
static bool exportCrashText()
{
    if (g_sel < 0 || g_sel >= (int)g_crashes.size()) return false;
    const CrashRep& c = g_crashes[g_sel];
    std::string buf;
    if (!readWholeFile(c.path, buf, 512 * 1024)) return false;

    std::string tid;
    int adv = adviceFor(buf, tid);
    std::vector<std::string> lines;
    extractStrings(buf, lines, 60);

    mkdir("sdmc:/switch/PluginManager", 0777);

    std::string out = c.name;
    size_t dot = out.rfind('.');
    if (dot != std::string::npos) out = out.substr(0, dot);
    std::string path = "sdmc:/switch/PluginManager/crash_" + out + ".txt";

    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;

    fprintf(f, "Plugin Manager crash export\n");
    fprintf(f, "file      : %s\n", c.name.c_str());
    fprintf(f, "date      : %s\n", fmtDate(c.mtime).c_str());
    fprintf(f, "size      : %s\n", fmtSize(c.size).c_str());
    fprintf(f, "title id  : %s\n", tid.empty() ? "(not found)" : tid.c_str());
    fprintf(f, "advice    : %s\n", L(adv));
    fprintf(f, "search    : https://github.com/search?q=atmosphere+panic+%s\n\n",
            tid.empty() ? "" : tid.c_str());
    fprintf(f, "--- readable strings ---\n");
    for (auto& s : lines) fprintf(f, "%s\n", s.c_str());
    fclose(f);
    return true;
}

// ---------------------------------------------------------------- main
int main(int argc, char** argv)
{
    (void)argc; (void)argv;

    framebufferCreate(&g_fb, nwindowGetDefault(), SCR_W, SCR_H, PIXEL_FORMAT_RGBA_8888, 2);
    framebufferMakeLinear(&g_fb);

    padInitializeDefault(&g_pad);

    scanModules();
    scanCrashes();

    while (appletMainLoop()) {
        padUpdate(&g_pad);
        u64 down = padGetButtonsDown(&g_pad);

        if (down & HidNpadButton_Plus) break;

        if (down & HidNpadButton_Y) {
            g_lang = (g_lang + 1) % LNG_COUNT;
        }

        if (!g_detail) {
            if (down & HidNpadButton_Left) {
                g_tab = (g_tab + 3) % 4; g_sel = 0; g_scroll = 0;
                if (g_tab == 0) scanModules();
                if (g_tab == 2) scanCrashes();
            }
            if (down & HidNpadButton_Right) {
                g_tab = (g_tab + 1) % 4; g_sel = 0; g_scroll = 0;
                if (g_tab == 0) scanModules();
                if (g_tab == 2) scanCrashes();
            }
            if (down & HidNpadButton_Up)   moveSel(-1);
            if (down & HidNpadButton_Down) moveSel(1);
            if (down & HidNpadButton_A) {
                if (listCount() > 0) {
                    g_detail = true;
                    g_exportMsg.clear();
                    if (g_tab == 2) {
                        if (exportCrashText()) {
                            g_exportMsg = std::string(L(S_CRASH_SAVED)) + " switch/PluginManager/";
                        } else {
                            g_exportMsg = L(S_CRASH_SAVE_FAIL);
                        }
                    }
                }
            }
        } else {
            if ((down & HidNpadButton_B) || (down & HidNpadButton_A)) g_detail = false;
        }

        u32 stride = 0;
        g_buf = (uint8_t*)framebufferBegin(&g_fb, &stride);
        g_stride = (int)stride;
        if (g_buf) {
            fillRect(0, 0, SCR_W, SCR_H, C_BG);
            drawHeader();
            drawTabs();
            if (g_tab == 0) drawInstalled();
            else if (g_tab == 1) drawRecommend();
            else if (g_tab == 2) drawCrash();
            else drawAbout();
            if (g_detail) drawDetail();
        }
        framebufferEnd(&g_fb);
    }

    framebufferClose(&g_fb);
    return 0;
}
