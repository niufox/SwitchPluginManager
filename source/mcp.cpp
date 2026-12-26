#include "mcp.h"
#include "net.h"
#include "unzip.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <unistd.h>

#ifdef __SWITCH__
#include <switch.h>
#else
#include <thread>
#endif

// ====================================================================== 全局状态
static std::mutex g_mx;
static std::string g_root = "sdmc:";
static std::string g_fw = "?";
static std::string g_model = "Nintendo Switch (generic)";
static int g_port = 8765;
static std::string g_token;
static bool g_readOnly = false;
static bool g_allowReboot = false;
static bool g_cfgForced = false;
static std::string g_ipOverride;
static std::atomic<bool> g_running(false);
static std::atomic<bool> g_rebootReq(false);
static bool (*g_rebootGate)(std::string*) = nullptr;
static std::string g_lastError;
static unsigned long long g_requests = 0;
static std::vector<McpLogEntry> g_logs;
static std::string g_diagText, g_fixText;
static std::string g_sessionId = "spm-3.6.1-session";

#ifdef __SWITCH__
static Thread g_srvThread;
static bool g_srvThreadCreated = false;
// 注意：libnx 的 threadCreate 要求自备栈地址 0x1000 对齐（否则返回 LibnxError_BadInput），
// 这里不再自备静态栈，改为传 NULL 由 libnx 分配（与后台下载线程的做法一致）。
#else
static std::thread g_srvThread;
static bool g_srvThreadCreated = false;
#endif

#define MCP_VERSION "3.6.1"

static std::string lowerStr(std::string s)
{
    for (size_t i = 0; i < s.size(); i++) s[i] = (char)tolower((unsigned char)s[i]);
    return s;
}
static bool startsWith(const std::string& s, const char* p)
{
    size_t n = strlen(p);
    return s.size() >= n && s.compare(0, n, p) == 0;
}
static bool startsWith(const std::string& s, const std::string& p) { return startsWith(s, p.c_str()); }
static bool endsWith(const std::string& s, const char* suf)
{
    size_t n = strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}
static std::string trimStr(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

// ====================================================================== 极简 JSON
struct MJ {
    enum T { NUL, BOOL, NUM, STR, ARR, OBJ } t = NUL;
    bool b = false;
    std::string s;       // STR 值 / NUM 原始文本
    std::vector<MJ> a;
    std::vector<std::pair<std::string, MJ>> o;
    const MJ* get(const char* k) const
    {
        if (t != OBJ) return nullptr;
        for (size_t i = 0; i < o.size(); i++) if (o[i].first == k) return &o[i].second;
        return nullptr;
    }
};

struct MJParser {
    const std::string& s;
    size_t p = 0;
    int depth = 0;
    bool err = false;
    explicit MJParser(const std::string& src) : s(src) {}
    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++; }
    static void utf8(std::string& o, uint32_t cp)
    {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) { o += (char)(0xC0 | (cp >> 6)); o += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { o += (char)(0xE0 | (cp >> 12)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
        else { o += (char)(0xF0 | (cp >> 18)); o += (char)(0x80 | ((cp >> 12) & 0x3F)); o += (char)(0x80 | ((cp >> 6) & 0x3F)); o += (char)(0x80 | (cp & 0x3F)); }
    }
    bool hex4(size_t at, uint32_t* out)
    {
        if (at + 4 > s.size()) return false;
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            char c = s[at + i]; v <<= 4;
            if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
            else return false;
        }
        *out = v; return true;
    }
    bool parseStr(std::string& out)
    {
        if (p >= s.size() || s[p] != '"') { err = true; return false; }
        p++; out.clear();
        while (p < s.size()) {
            unsigned char c = (unsigned char)s[p++];
            if (c == '"') return true;
            if (c < 0x20) { err = true; return false; }
            if (c != '\\') { out += (char)c; continue; }
            if (p >= s.size()) { err = true; return false; }
            char e = s[p++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t cp = 0;
                if (!hex4(p, &cp)) { err = true; return false; }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                    uint32_t lo = 0;
                    if (hex4(p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
                utf8(out, cp);
                break;
            }
            default: err = true; return false;
            }
        }
        err = true; return false;
    }
    bool parseVal(MJ& v)
    {
        if (++depth > 64) { err = true; return false; }
        ws();
        if (p >= s.size()) { err = true; return false; }
        char c = s[p];
        if (c == '"') { v.t = MJ::STR; if (!parseStr(v.s)) return false; }
        else if (c == '{') {
            v.t = MJ::OBJ; p++; ws();
            if (p < s.size() && s[p] == '}') { p++; depth--; return true; }
            while (p < s.size()) {
                ws(); std::string k;
                if (!parseStr(k)) return false;
                ws(); if (p >= s.size() || s[p] != ':') { err = true; return false; }
                p++; MJ val;
                if (!parseVal(val)) return false;
                v.o.push_back(std::make_pair(k, val));
                ws();
                if (p < s.size() && s[p] == ',') { p++; continue; }
                if (p < s.size() && s[p] == '}') { p++; depth--; return true; }
                err = true; return false;
            }
            err = true; return false;
        } else if (c == '[') {
            v.t = MJ::ARR; p++; ws();
            if (p < s.size() && s[p] == ']') { p++; depth--; return true; }
            while (p < s.size()) {
                MJ val;
                if (!parseVal(val)) return false;
                v.a.push_back(val);
                ws();
                if (p < s.size() && s[p] == ',') { p++; continue; }
                if (p < s.size() && s[p] == ']') { p++; depth--; return true; }
                err = true; return false;
            }
            err = true; return false;
        } else if (c == 't' && s.compare(p, 4, "true") == 0) { v.t = MJ::BOOL; v.b = true; p += 4; }
        else if (c == 'f' && s.compare(p, 5, "false") == 0) { v.t = MJ::BOOL; v.b = false; p += 5; }
        else if (c == 'n' && s.compare(p, 4, "null") == 0) { v.t = MJ::NUL; p += 4; }
        else {
            size_t q = p;
            if (s[p] == '-') p++;
            while (p < s.size() && (isdigit((unsigned char)s[p]) || s[p] == '.' || s[p] == 'e' || s[p] == 'E' || s[p] == '+' || s[p] == '-')) p++;
            if (p == q) { err = true; return false; }
            v.t = MJ::NUM; v.s = s.substr(q, p - q);
        }
        depth--; return true;
    }
};

static bool mjParse(const std::string& src, MJ& out)
{
    MJParser ps(src);
    if (!ps.parseVal(out)) return false;
    ps.ws();
    return !ps.err && ps.p == src.size();
}

static std::string jEsc(const std::string& s)
{
    std::string o; o.reserve(s.size() + 16);
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        case '\b': o += "\\b"; break;
        case '\f': o += "\\f"; break;
        default:
            if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
            else o += (char)c;
        }
    }
    return o;
}
static std::string jq(const std::string& s) { return "\"" + jEsc(s) + "\""; }

static std::string argStr(const MJ* args, const char* k, const std::string& def = "")
{
    const MJ* v = args ? args->get(k) : nullptr;
    if (!v) return def;
    if (v->t == MJ::STR) return v->s;
    if (v->t == MJ::NUM) return v->s;
    if (v->t == MJ::BOOL) return v->b ? "true" : "false";
    return def;
}
static long long argInt(const MJ* args, const char* k, long long def)
{
    const MJ* v = args ? args->get(k) : nullptr;
    if (!v) return def;
    if (v->t == MJ::NUM) return strtoll(v->s.c_str(), nullptr, 10);
    if (v->t == MJ::STR) return strtoll(v->s.c_str(), nullptr, 10);
    if (v->t == MJ::BOOL) return v->b ? 1 : 0;
    return def;
}
static bool argBool(const MJ* args, const char* k, bool def)
{
    const MJ* v = args ? args->get(k) : nullptr;
    if (!v) return def;
    if (v->t == MJ::BOOL) return v->b;
    if (v->t == MJ::NUM) return v->s != "0";
    if (v->t == MJ::STR) { std::string s = lowerStr(v->s); return !(s == "0" || s == "false" || s == "" || s == "no"); }
    return def;
}

// ====================================================================== 基础工具
static std::string rootStr()
{
    std::lock_guard<std::mutex> lk(g_mx);
    return g_root;
}
static std::string baseDir(const std::string& root) { return root + "/switch/PluginManager"; }

static std::string tsNow()
{
    static std::atomic<unsigned long long> seq(0);   // 同秒多次备份不能覆盖
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char b[32];
    strftime(b, sizeof(b), "%Y%m%d-%H%M%S", &tmv);
    return std::string(b) + "-" + std::to_string(seq.fetch_add(1));
}
static std::string clockNow()
{
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char b[16];
    strftime(b, sizeof(b), "%H:%M:%S", &tmv);
    return b;
}

static long long fileSizeOf(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return -1;
    return (long long)st.st_size;
}
static bool isDirOf(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}
static std::string fmtDate(long long t)
{
    if (t <= 0) return "-";
    time_t tt = (time_t)t;
    struct tm tmv;
    localtime_r(&tt, &tmv);
    char b[32];
    strftime(b, sizeof(b), "%Y-%m-%d %H:%M", &tmv);
    return b;
}
static bool mkdirsP(const std::string& dir)
{
    if (dir.empty()) return false;
    std::string cur;
    size_t i = 0;
    if (dir[0] == '/') { cur = "/"; i = 1; }
    while (i <= dir.size()) {
        size_t sl = dir.find('/', i);
        std::string part = (sl == std::string::npos) ? dir.substr(i) : dir.substr(i, sl - i);
        if (!part.empty()) {
            if (!cur.empty() && cur.back() != '/') cur += "/";
            cur += part;
            if (!isDirOf(cur)) { if (mkdir(cur.c_str(), 0777) != 0 && errno != EEXIST) return false; }
        }
        if (sl == std::string::npos) break;
        i = sl + 1;
    }
    return true;
}
static std::string parentDir(const std::string& p)
{
    size_t sl = p.find_last_of('/');
    if (sl == std::string::npos) return "";
    return p.substr(0, sl);
}
static bool copyFileChunked(const std::string& src, const std::string& dst)
{
    FILE* in = fopen(src.c_str(), "rb");
    if (!in) return false;
    mkdirsP(parentDir(dst));
    FILE* out = fopen(dst.c_str(), "wb");
    if (!out) { fclose(in); return false; }
    char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    }
    if (ferror(in)) ok = false;
    fflush(out);
    fclose(out);
    fclose(in);
    if (!ok) remove(dst.c_str());
    return ok;
}

// 路径规范化：只允许 SD 根（sdmc:）下，拒绝 .. / 盘符 / 控制字符；返回相对路径（无前导 /）
static bool normalizeRel(const std::string& raw, std::string& rel, std::string& err)
{
    std::string s = raw;
    if (trimStr(s) == "/" || trimStr(s) == "sdmc:" || trimStr(s) == "sdmc:/" || trimStr(s).empty()) { rel.clear(); return true; }
    for (size_t i = 0; i < s.size(); i++) if ((unsigned char)s[i] < 0x20) { err = "path contains control characters"; return false; }
    if (startsWith(lowerStr(s), "sdmc:")) s = s.substr(5);
    for (char& c : s) if (c == '\\') c = '/';
    if (!s.empty() && s[0] == '/') s = s.substr(1);
    // 拒绝盘符 / 其它设备前缀（nand:、emunand: 等）
    if (s.find(':') != std::string::npos) { err = "only paths under sdmc: are allowed"; return false; }
    std::vector<std::string> segs;
    size_t pos = 0;
    while (pos <= s.size()) {
        size_t sl = s.find('/', pos);
        std::string seg = (sl == std::string::npos) ? s.substr(pos) : s.substr(pos, sl - pos);
        pos = (sl == std::string::npos) ? s.size() + 1 : sl + 1;
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") { err = "path traversal (..) is not allowed"; return false; }
        segs.push_back(seg);
    }
    rel.clear();
    for (size_t i = 0; i < segs.size(); i++) { if (i) rel += "/"; rel += segs[i]; }
    if (rel.empty()) { err = "path resolves to SD root; specify a file or subdirectory"; return true; } // 允许列出根目录
    return true;
}
static std::string firstSegLower(const std::string& rel)
{
    size_t sl = rel.find('/');
    return lowerStr(sl == std::string::npos ? rel : rel.substr(0, sl));
}
static bool isKeysPath(const std::string& rel)
{
    std::string l = lowerStr(rel);
    std::string name = l;
    size_t sl = l.find_last_of('/');
    if (sl != std::string::npos) name = l.substr(sl + 1);
    if (endsWith(name, ".keys")) return true;
    if (name == "prod.keys" || name == "title.keys" || name == "dev.keys" || name == "console.keys") return true;
    return false;
}
static bool isDenyAll(const std::string& rel)
{
    // emuMMC 原始分区镜像：永远拒绝任何访问；*.keys：永远拒绝
    std::string f = firstSegLower(rel);
    return f == "emummc" || isKeysPath(rel);
}
static bool isCriticalPath(const std::string& rel)
{
    std::string l = lowerStr(rel);
    return startsWith(l, "atmosphere/") || startsWith(l, "bootloader/") || startsWith(l, "switch/pluginmanager/config.ini");
}

static std::string absOf(const std::string& root, const std::string& rel)
{
    if (rel.empty()) return root;
    return root + "/" + rel;
}

// 备份到 switch/PluginManager/backup/mcp/<ts>/<rel>；关键系统文件做两份（<ts> 与 <ts>_b）
static bool backupForMcp(const std::string& root, const std::string& rel, std::string* primary, std::string* second, std::string& err)
{
    std::string src = absOf(root, rel);
    if (!isDirOf(src) && fileSizeOf(src) < 0) return true;   // 目标不存在，无需备份
    std::string ts = tsNow();
    std::string dst = baseDir(root) + "/backup/mcp/" + ts + "/" + rel;
    if (isDirOf(src)) {
        // 目录备份：递归复制
        std::vector<std::string> stack;
        stack.push_back(src);
        bool ok = true;
        while (!stack.empty()) {
            std::string d = stack.back(); stack.pop_back();
            DIR* dp = opendir(d.c_str());
            if (!dp) { ok = false; break; }
            mkdirsP(dst + d.substr(src.size()));
            struct dirent* e;
            while ((e = readdir(dp)) != nullptr) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
                std::string cp = d + "/" + e->d_name;
                if (isDirOf(cp)) stack.push_back(cp);
                else if (!copyFileChunked(cp, dst + cp.substr(src.size()))) ok = false;
            }
            closedir(dp);
        }
        if (!ok) { err = "backup directory failed"; return false; }
    } else {
        if (!copyFileChunked(src, dst)) { err = "backup failed: " + rel; return false; }
    }
    *primary = "switch/PluginManager/backup/mcp/" + ts + "/" + rel;
    if (isCriticalPath(rel)) {
        std::string dst2 = baseDir(root) + "/backup/mcp/" + ts + "_b/" + rel;
        if (!isDirOf(src)) copyFileChunked(src, dst2);
        if (second) *second = "switch/PluginManager/backup/mcp/" + ts + "_b/" + rel;
    }
    return true;
}

static std::string humanSize(unsigned long long n)
{
    char b[64];
    if (n < 1024) snprintf(b, sizeof(b), "%llu B", n);
    else if (n < 1024ULL * 1024) snprintf(b, sizeof(b), "%.1f KB", (double)n / 1024.0);
    else if (n < 1024ULL * 1024 * 1024) snprintf(b, sizeof(b), "%.2f MB", (double)n / (1024.0 * 1024.0));
    else snprintf(b, sizeof(b), "%.2f GB", (double)n / (1024.0 * 1024.0 * 1024.0));
    return b;
}

static std::string base64Enc(const std::string& in)
{
    static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, bits = -6;
    for (size_t i = 0; i < in.size(); i++) {
        unsigned char c = (unsigned char)in[i];
        val = (val << 8) + c;
        bits += 8;
        while (bits >= 0) { out += T[(val >> bits) & 0x3F]; bits -= 6; }
    }
    if (bits > -6) out += T[((val << 8) >> (bits + 8)) & 0x3F];
    while (out.size() % 4) out += '=';
    return out;
}

static bool looksBinary(const std::string& data)
{
    size_t n = data.size() < 4096 ? data.size() : 4096;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)data[i];
        if (c == 0) return true;
        if (c < 0x09 || (c > 0x0D && c < 0x20)) return true;
    }
    return false;
}

static bool wildMatch(const char* pat, const char* str)
{
    // 大小写不敏感的 * ? 通配
    const char* star = nullptr; const char* ss = nullptr;
    while (*str) {
        if (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*str)) { pat++; str++; }
        else if (*pat == '*') { star = pat++; ss = str; }
        else if (star) { pat = star + 1; str = ++ss; }
        else return false;
    }
    while (*pat == '*') pat++;
    return *pat == 0;
}

// ====================================================================== MCP 配置
static void mcpReloadConfigImpl(bool force)
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (g_cfgForced && !force) return;
    int port = 8765;
    std::string token;
    bool ro = false, reboot = false;
    std::string path = baseDir(g_root) + "/config.ini";
    FILE* f = fopen(path.c_str(), "rb");
    if (f) {
        std::string content;
        char buf[1024]; size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) { if (content.size() + n > 65536) break; content.append(buf, n); }
        fclose(f);
        size_t pos = 0;
        while (pos <= content.size()) {
            size_t nl = content.find('\n', pos);
            std::string line = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
            pos = (nl == std::string::npos) ? content.size() + 1 : nl + 1;
            line = trimStr(line);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = lowerStr(trimStr(line.substr(0, eq)));
            std::string val = trimStr(line.substr(eq + 1));
            if (key == "mcp_port") {
                int v = atoi(val.c_str());
                if (v >= 1024 && v <= 65535) port = v;
            } else if (key == "mcp_token") token = val;
            else if (key == "mcp_ro") ro = !(val == "0" || lowerStr(val) == "false" || lowerStr(val) == "off");
            else if (key == "mcp_allow_reboot") reboot = !(val == "0" || lowerStr(val) == "false" || lowerStr(val) == "off");
        }
    }
    g_port = port; g_token = token; g_readOnly = ro; g_allowReboot = reboot;
}

static std::string detectIpNoLock(const std::string& ov)
{
    if (!ov.empty()) return ov;
    char host[128];
    memset(host, 0, sizeof(host));
    if (gethostname(host, sizeof(host) - 1) != 0) return "127.0.0.1";
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = nullptr;
    if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return "127.0.0.1";
    char ip[64] = {0};
    struct sockaddr_in* sin = (struct sockaddr_in*)res->ai_addr;
    if (!inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip))) ip[0] = 0;
    freeaddrinfo(res);
    std::string out = ip[0] ? ip : "127.0.0.1";
    if (out == "0.0.0.0") out = "127.0.0.1";
    return out;
}
static std::string detectIp()
{
    std::string ov;
    { std::lock_guard<std::mutex> lk(g_mx); ov = g_ipOverride; }
    return detectIpNoLock(ov);
}

void mcpSetRoot(const std::string& root) { std::lock_guard<std::mutex> lk(g_mx); g_root = root.empty() ? "sdmc:" : root; }
void mcpSetSystem(const std::string& fw, const std::string& model)
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (!fw.empty()) g_fw = fw;
    if (!model.empty()) g_model = model;
}
void mcpReloadConfig() { mcpReloadConfigImpl(false); }
void mcpSetConfigForTest(int port, const std::string& token, bool ro, bool allowReboot)
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_cfgForced = true; g_port = port; g_token = token; g_readOnly = ro; g_allowReboot = allowReboot;
}
void mcpSetIpForTest(const std::string& ip) { std::lock_guard<std::mutex> lk(g_mx); g_ipOverride = ip; }
void mcpSetRunningForTest(bool r) { g_running.store(r); }
void mcpSetRequestsForTest(unsigned long long n) { std::lock_guard<std::mutex> lk(g_mx); g_requests = n; }
void mcpSetReadOnly(bool ro) { std::lock_guard<std::mutex> lk(g_mx); g_readOnly = ro; }
void mcpToggleReadOnly() { std::lock_guard<std::mutex> lk(g_mx); g_readOnly = !g_readOnly; }
bool mcpTakeRebootRequest()
{
    if (g_rebootReq.load()) { g_rebootReq.store(false); return true; }
    return false;
}
void mcpSetRebootGate(bool (*fn)(std::string* reason))
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_rebootGate = fn;
}
void mcpUpdateSnapshot(const std::string& diagText, const std::string& fixText)
{
    std::lock_guard<std::mutex> lk(g_mx);
    g_diagText = diagText;
    g_fixText = fixText;
}
bool mcpIsRunning() { return g_running.load(); }

void mcpGetStatus(McpStatus* out)
{
    if (!out) return;
    std::lock_guard<std::mutex> lk(g_mx);
    out->running = g_running.load();
    out->port = g_port;
    out->ip = detectIpNoLock(g_ipOverride);
    char b[64];
    snprintf(b, sizeof(b), ":%d", g_port);
    out->url = "http://" + out->ip + b + "/mcp";
    out->urlWithKey = out->url + (g_token.empty() ? std::string() : ("?key=" + g_token));
    out->token = g_token;
    out->lastError = g_lastError;
    out->readOnly = g_readOnly;
    out->allowReboot = g_allowReboot;
    out->requests = g_requests;
    out->log = g_logs;
}

static void addLog(const std::string& tool, bool ok, int ms, const std::string& summary)
{
    std::lock_guard<std::mutex> lk(g_mx);
    McpLogEntry e;
    e.time = clockNow(); e.tool = tool; e.ok = ok; e.ms = ms;
    e.summary = summary.size() > 120 ? summary.substr(0, 120) + "…" : summary;
    g_logs.push_back(e);
    if (g_logs.size() > 8) g_logs.erase(g_logs.begin());
}

// ====================================================================== 工具实现
struct ToolResult {
    bool error = false;
    std::string text;
};

static ToolResult okText(const std::string& s) { ToolResult r; r.text = s; return r; }
static ToolResult errText(const std::string& s) { ToolResult r; r.error = true; r.text = s; return r; }

static std::string getSnapDiag() { std::lock_guard<std::mutex> lk(g_mx); return g_diagText; }
static std::string getSnapFix() { std::lock_guard<std::mutex> lk(g_mx); return g_fixText; }
static bool getRO() { std::lock_guard<std::mutex> lk(g_mx); return g_readOnly; }
static std::string getTokenCfg() { std::lock_guard<std::mutex> lk(g_mx); return g_token; }
static bool getAllowReboot() { std::lock_guard<std::mutex> lk(g_mx); return g_allowReboot; }

// 解析并校验可读路径
static bool resolveRead(const MJ* args, const char* key, std::string& root, std::string& rel, std::string& abs, std::string& err)
{
    root = rootStr();
    std::string raw = argStr(args, key);
    if (!normalizeRel(raw, rel, err)) return false;
    if (isDenyAll(rel)) { err = "access denied: emuMMC and *.keys (prod.keys/title.keys/dev.keys) are never readable"; return false; }
    abs = absOf(root, rel);
    return true;
}
// 解析并校验可写路径（只读模式 / Nintendo / emuMMC / keys 均拒绝）
static bool resolveWrite(const MJ* args, const char* key, std::string& root, std::string& rel, std::string& abs, std::string& err)
{
    if (getRO()) { err = "服务处于只读模式（read-only mode）：写操作已被拒绝，可在 MCP 页按 X 切回读写模式"; return false; }
    root = rootStr();
    std::string raw = argStr(args, key);
    if (!normalizeRel(raw, rel, err)) return false;
    if (rel.empty()) { err = "path must point to a file or directory under the SD root"; return false; }
    if (isKeysPath(rel)) { err = "access denied: *.keys files are never touched"; return false; }
    std::string f = firstSegLower(rel);
    if (f == "emummc") { err = "access denied: /emuMMC/** is read-only-protected"; return false; }
    if (f == "nintendo") { err = "access denied: writing or deleting under /Nintendo/** is not allowed"; return false; }
    abs = absOf(root, rel);
    return true;
}

static ToolResult toolSwitchInfo()
{
    std::string root, fw, model;
    { std::lock_guard<std::mutex> lk(g_mx); root = g_root; fw = g_fw; model = g_model; }
    long p3 = 0;
    struct stat st;
    if (stat((root + "/atmosphere/package3").c_str(), &st) == 0) p3 = (long)st.st_mtime;
    bool hekate = false;
    if (stat((root + "/bootloader/hekate_ipl.ini").c_str(), &st) == 0) hekate = true;
    bool emu = isDirOf(root + "/emuMMC/SD00");
    unsigned long long total = 0, freeb = 0;
    struct statvfs sv;
    if (statvfs((root + "/").c_str(), &sv) == 0) {
        total = (unsigned long long)sv.f_blocks * sv.f_frsize;
        freeb = (unsigned long long)sv.f_bavail * sv.f_frsize;
    }
    std::string o = "{";
    o += "\"model\":" + jq(model) + ",";
    o += "\"firmware\":" + jq(fw) + ",";
    o += "\"plugin_manager_version\":" + jq(MCP_VERSION) + ",";
    o += "\"atmosphere\":{\"package3_present\":" + std::string(p3 > 0 ? "true" : "false") + ",\"package3_mtime\":" + jq(fmtDate(p3)) +
         ",\"hekate_config_present\":" + std::string(hekate ? "true" : "false") + ",\"emummc_detected\":" + std::string(emu ? "true" : "false") + "},";
    char b[256];
    snprintf(b, sizeof(b), "\"sd\":{\"total_bytes\":%llu,\"total_human\":\"%s\",\"free_bytes\":%llu,\"free_human\":\"%s\"},",
             total, humanSize(total).c_str(), freeb, humanSize(freeb).c_str());
    o += b;
    o += "\"mcp\":{\"read_only\":" + std::string(getRO() ? "true" : "false") + ",\"allow_reboot\":" + std::string(getAllowReboot() ? "true" : "false") + "}";
    o += "}";
    return okText(o);
}

static ToolResult toolListDir(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveRead(args, "path", root, rel, abs, err)) return errText(err);
    if (fileSizeOf(abs) < 0) return errText("目录不存在 / not found: " + rel);
    if (!isDirOf(abs)) return errText("不是目录 / not a directory: " + rel);
    bool hidden = argBool(args, "include_hidden", false);
    long long limit = argInt(args, "max_entries", 200);
    if (limit < 1) limit = 1;
    if (limit > 1000) limit = 1000;
    DIR* d = opendir(abs.c_str());
    if (!d) return errText("无法打开目录 / cannot open dir: " + rel);
    struct Ent { std::string name; bool dir; long long size; long long mtime; };
    std::vector<Ent> es;
    struct dirent* e;
    bool truncated = false;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!hidden && e->d_name[0] == '.') continue;
        std::string r = rel.empty() ? std::string(e->d_name) : rel + "/" + e->d_name;
        if (isDenyAll(r)) continue;   // 不在列表暴露 *.keys / emuMMC
        std::string full = abs + "/" + e->d_name;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        Ent en; en.name = e->d_name; en.dir = S_ISDIR(st.st_mode); en.size = (long long)st.st_size; en.mtime = (long long)st.st_mtime;
        es.push_back(en);
        if ((long long)es.size() >= limit + 1) { truncated = true; break; }
    }
    closedir(d);
    std::sort(es.begin(), es.end(), [](const Ent& a, const Ent& b) { return lowerStr(a.name) < lowerStr(b.name); });
    if ((long long)es.size() > limit) { es.resize(limit); truncated = true; }
    std::string o = "{\"path\":" + jq(rel.empty() ? "/" : rel) + ",\"entries\":[";
    for (size_t i = 0; i < es.size(); i++) {
        if (i) o += ",";
        char b[128];
        snprintf(b, sizeof(b), "{\"name\":%s,\"type\":\"%s\",\"size\":%lld,\"mtime\":\"%s\",\"mtime_epoch\":%lld}",
                 jq(es[i].name).c_str(), es[i].dir ? "dir" : "file", es[i].size, fmtDate(es[i].mtime).c_str(), es[i].mtime);
        o += b;
    }
    o += "],\"truncated\":" + std::string(truncated ? "true" : "false") + "}";
    return okText(o);
}

static ToolResult toolStat(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveRead(args, "path", root, rel, abs, err)) return errText(err);
    struct stat st;
    if (stat(abs.c_str(), &st) != 0) return okText("{\"path\":" + jq(rel) + ",\"exists\":false}");
    char b[256];
    snprintf(b, sizeof(b), "{\"path\":%s,\"exists\":true,\"type\":\"%s\",\"size\":%lld,\"mtime\":\"%s\",\"mtime_epoch\":%lld}",
             jq(rel).c_str(), S_ISDIR(st.st_mode) ? "dir" : "file", (long long)st.st_size,
             fmtDate((long long)st.st_mtime).c_str(), (long long)st.st_mtime);
    return okText(b);
}

static ToolResult toolReadFile(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveRead(args, "path", root, rel, abs, err)) return errText(err);
    long long sz = fileSizeOf(abs);
    if (sz < 0) return errText("文件不存在 / not found: " + rel);
    if (isDirOf(abs)) return errText("这是目录，请用 sd_list_dir / is a directory: " + rel);
    long long off = argInt(args, "offset", 0);
    if (off < 0) off = 0;
    long long mx = argInt(args, "max_bytes", 65536);
    if (mx < 1) mx = 1;
    if (mx > 262144) mx = 262144;   // 单次最多 256 KB
    FILE* f = fopen(abs.c_str(), "rb");
    if (!f) return errText("无法打开文件 / cannot open: " + rel);
    if (fseek(f, (long)off, SEEK_SET) != 0) { fclose(f); return errText("offset 超出文件范围 / invalid offset"); }
    std::string data;
    data.resize((size_t)std::min<long long>(mx, std::max<long long>(0, sz - off)));
    size_t got = data.empty() ? 0 : fread(&data[0], 1, data.size(), f);
    fclose(f);
    data.resize(got);

    bool bin = looksBinary(data);
    if (bin && data.size() > 65536) { data.resize(65536); got = 65536; }   // 二进制单次最多 64 KB
    bool truncated = (off + (long long)got) < sz;
    std::string o = "{\"path\":" + jq(rel) + ",\"size\":" + std::to_string(sz) + ",\"offset\":" + std::to_string(off) +
                    ",\"returned\":" + std::to_string(got) + ",\"truncated\":" + std::string(truncated ? "true" : "false") +
                    ",\"encoding\":" + jq(bin ? "base64" : "utf-8") + ",\"content\":" + jq(bin ? base64Enc(data) : data) + "}";
    return okText(o);
}

static void searchWalk(const std::string& root, const std::string& relDir, const std::string& pat, int depth, int maxDepth,
                       long long limit, std::vector<std::string>& out, bool& truncated, int& visited)
{
    if ((int)out.size() >= limit || depth > maxDepth || visited > 20000) { truncated = true; return; }
    std::string abs = absOf(root, relDir);
    DIR* d = opendir(abs.c_str());
    if (!d) return;
    struct dirent* e;
    std::vector<std::string> dirs;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        visited++;
        std::string r = relDir.empty() ? std::string(e->d_name) : relDir + "/" + e->d_name;
        if (isDenyAll(r)) continue;
        std::string full = abs + "/" + e->d_name;
        struct stat st;
        if (stat(full.c_str(), &st) != 0) continue;
        bool dir = S_ISDIR(st.st_mode);
        if (!dir && wildMatch(pat.c_str(), e->d_name)) {
            char b[128];
            snprintf(b, sizeof(b), "{\"path\":%s,\"size\":%lld}", jq(r).c_str(), (long long)st.st_size);
            out.push_back(b);
            if ((long long)out.size() >= limit) { truncated = true; closedir(d); return; }
        }
        if (dir && depth < maxDepth) dirs.push_back(r);
    }
    closedir(d);
    for (size_t i = 0; i < dirs.size(); i++) {
        searchWalk(root, dirs[i], pat, depth + 1, maxDepth, limit, out, truncated, visited);
        if ((long long)out.size() >= limit) return;
    }
}

static ToolResult toolSearch(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveRead(args, "path", root, rel, abs, err)) return errText(err);
    std::string pat = argStr(args, "pattern", "*");
    if (pat.empty() || pat == "*") return errText("pattern 不能为空 / pattern required (e.g. *.ovl)");
    if (pat.find('/') != std::string::npos || pat.find("..") != std::string::npos) return errText("pattern 只能匹配文件名，不能包含路径 / pattern must be a filename glob");
    long long depth = argInt(args, "max_depth", 4);
    if (depth < 0) depth = 0;
    if (depth > 8) depth = 8;
    long long limit = argInt(args, "max_results", 100);
    if (limit < 1) limit = 1;
    if (limit > 500) limit = 500;
    std::vector<std::string> out;
    bool truncated = false;
    int visited = 0;
    searchWalk(root, rel, pat, 0, (int)depth, limit, out, truncated, visited);
    std::string o = "{\"path\":" + jq(rel.empty() ? "/" : rel) + ",\"pattern\":" + jq(pat) + ",\"results\":[";
    for (size_t i = 0; i < out.size(); i++) { if (i) o += ","; o += out[i]; }
    o += "],\"truncated\":" + std::string(truncated ? "true" : "false") + ",\"visited\":" + std::to_string(visited) + "}";
    return okText(o);
}

static ToolResult toolDiagSummary()
{
    std::string d = getSnapDiag();
    if (d.empty()) return errText("诊断快照尚未就绪（请确认 Plugin Manager 处于前台）/ diagnostics snapshot not ready yet");
    return okText(d);
}

static ToolResult toolExportFixTxt(const MJ* args)
{
    bool save = argBool(args, "save_to_sd", false);
    std::string fx = getSnapFix();
    if (fx.empty()) return errText("fix.txt 内容尚未生成 / fix.txt snapshot not ready yet");
    std::string saved;
    if (save) {
        if (getRO()) return errText("服务处于只读模式（read-only mode）：不能写入 fix.txt，但可把 save_to_sd 设为 false 直接返回内容");
        std::string root = rootStr();
        std::string dst = root + "/fix.txt";
        std::string tmp = dst + ".pmtmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return errText("无法写入 fix.txt / cannot write fix.txt");
        size_t n = fwrite(fx.data(), 1, fx.size(), f);
        fflush(f); fclose(f);
        if (n != fx.size()) { remove(tmp.c_str()); return errText("写入 fix.txt 不完整 / short write"); }
        remove(dst.c_str());
        if (rename(tmp.c_str(), dst.c_str()) != 0) { remove(tmp.c_str()); return errText("替换 fix.txt 失败 / rename failed"); }
        saved = "sdmc:/fix.txt";
    }
    std::string o = "{\"saved_to\":" + (saved.empty() ? std::string("null") : jq(saved)) + ",\"content\":" + jq(fx) + "}";
    return okText(o);
}

static ToolResult toolWriteFile(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveWrite(args, "path", root, rel, abs, err)) return errText(err);
    const MJ* cv = args ? args->get("content") : nullptr;
    if (!cv || cv->t != MJ::STR) {
        // 允许 content 为 JSON 里的其它标量
        if (cv && cv->t == MJ::NUM) { /* use raw */ } else return errText("缺少 content 字符串参数 / missing string argument 'content'");
    }
    std::string content = (cv->t == MJ::STR) ? cv->s : cv->s;
    if (content.size() > 512 * 1024) return errText("content 超过 512 KB 上限 / content exceeds 512 KB limit");
    std::string mode = lowerStr(argStr(args, "mode", "overwrite"));
    if (mode != "overwrite" && mode != "append" && mode != "create") return errText("mode 必须是 overwrite | append | create");
    bool exists = fileSizeOf(abs) >= 0;
    if (isDirOf(abs)) return errText("目标是目录 / target is a directory: " + rel);
    if (mode == "create" && exists) return errText("目标已存在（create 模式不覆盖）/ target exists (create mode)");

    std::string bak, bak2;
    if (exists) {
        if (!backupForMcp(root, rel, &bak, &bak2, err)) return errText(err);
    }
    mkdirsP(parentDir(abs));
    if (mode == "append" && exists) {
        FILE* f = fopen(abs.c_str(), "ab");
        if (!f) return errText("无法打开文件追加 / cannot open for append: " + rel);
        bool ok = true;
        const size_t CH = 16384;
        for (size_t off = 0; off < content.size(); off += CH) {
            size_t n = std::min(CH, content.size() - off);
            if (fwrite(content.data() + off, 1, n, f) != n) { ok = false; break; }
            fflush(f);
        }
        fclose(f);
        if (!ok) return errText("追加写入失败 / append write failed");
    } else {
        std::string tmp = abs + ".pmtmp";
        FILE* f = fopen(tmp.c_str(), "wb");
        if (!f) return errText("无法创建临时文件 / cannot create temp file: " + rel);
        bool ok = true;
        const size_t CH = 16384;
        for (size_t off = 0; off < content.size(); off += CH) {
            size_t n = std::min(CH, content.size() - off);
            if (fwrite(content.data() + off, 1, n, f) != n) { ok = false; break; }
            fflush(f);
        }
        fclose(f);
        if (!ok) { remove(tmp.c_str()); return errText("写入临时文件失败 / write failed"); }
        remove(abs.c_str());
        if (rename(tmp.c_str(), abs.c_str()) != 0) { remove(tmp.c_str()); return errText("原子替换失败 / rename failed"); }
    }
    long long newsz = fileSizeOf(abs);
    std::string o = "{\"ok\":true,\"path\":" + jq(rel) + ",\"mode\":" + jq(mode) + ",\"bytes\":" + std::to_string(content.size()) +
                    ",\"size\":" + std::to_string(newsz) + ",\"backup\":" + (bak.empty() ? std::string("null") : jq(bak)) +
                    ",\"backup2\":" + (bak2.empty() ? std::string("null") : jq(bak2)) + "}";
    return okText(o);
}

static ToolResult toolMkdir(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveWrite(args, "path", root, rel, abs, err)) return errText(err);
    if (isDirOf(abs)) return okText("{\"ok\":true,\"path\":" + jq(rel) + ",\"created\":false,\"note\":\"already exists\"}");
    if (!mkdirsP(abs) || !isDirOf(abs)) return errText("创建目录失败 / mkdir failed: " + rel);
    return okText("{\"ok\":true,\"path\":" + jq(rel) + ",\"created\":true}");
}

static ToolResult toolMove(const MJ* args, bool isRename)
{
    (void)isRename;
    std::string root, relS, absS, err, relD, absD;
    if (!resolveWrite(args, "src", root, relS, absS, err)) return errText("src: " + err);
    if (!resolveWrite(args, "dst", root, relD, absD, err)) return errText("dst: " + err);
    if (fileSizeOf(absS) < 0) return errText("源文件不存在 / source not found: " + relS);
    if (absS == absD) return errText("src 和 dst 相同 / source and destination are the same path");
    std::string bak, bak2;
    if (fileSizeOf(absD) >= 0 || isDirOf(absD)) {
        if (!backupForMcp(root, relD, &bak, &bak2, err)) return errText(err);
    }
    mkdirsP(parentDir(absD));
    remove(absD.c_str());
    if (rename(absS.c_str(), absD.c_str()) != 0) {
        // 跨分区兜底：复制后删除（仅文件）
        if (isDirOf(absS)) return errText("重命名目录失败 / rename dir failed");
        if (!copyFileChunked(absS, absD)) return errText("移动失败 / move failed");
        remove(absS.c_str());
    }
    std::string o = "{\"ok\":true,\"from\":" + jq(relS) + ",\"to\":" + jq(relD) +
                    ",\"backup_dst\":" + (bak.empty() ? std::string("null") : jq(bak)) + "}";
    return okText(o);
}

static ToolResult toolDelete(const MJ* args)
{
    std::string root, rel, abs, err;
    if (!resolveWrite(args, "path", root, rel, abs, err)) return errText(err);
    if (fileSizeOf(abs) < 0) {
        if (!isDirOf(abs)) return errText("目标不存在 / not found: " + rel);
    }
    if (!isDirOf(abs) && isCriticalPath(rel)) {
        // 系统关键二进制不做回收站移动以外的特殊处理；回收站本身可恢复，安全
    }
    std::string ts = tsNow();
    std::string trashRel = "switch/PluginManager/trash/" + ts + "/" + rel;
    std::string trashAbs = absOf(root, trashRel);
    mkdirsP(parentDir(trashAbs));
    if (rename(abs.c_str(), trashAbs.c_str()) != 0) {
        if (isDirOf(abs)) return errText("移入回收站失败（目录）/ move to trash failed");
        if (!copyFileChunked(abs, trashAbs)) return errText("移入回收站失败 / move to trash failed");
        remove(abs.c_str());
    }
    std::string o = "{\"ok\":true,\"deleted\":" + jq(rel) + ",\"moved_to_trash\":" + jq(trashRel) +
                    ",\"restore_hint\":\"调用 sd_restore(trash_path=... ) 可恢复到原位置；未物理删除任何数据\"}";
    return okText(o);
}

static ToolResult toolRestore(const MJ* args)
{
    std::string root = rootStr();
    std::string raw = argStr(args, "trash_path");
    std::string rel, err;
    if (!normalizeRel(raw, rel, err)) return errText("trash_path: " + err);
    const char* prefix = "switch/pluginmanager/trash/";
    if (!startsWith(lowerStr(rel), prefix)) return errText("trash_path 必须位于 switch/PluginManager/trash/ 下");
    // 去掉 trash/<ts>/ 得到原相对路径
    std::string rest = rel.substr(strlen(prefix));
    size_t sl = rest.find('/');
    if (sl == std::string::npos || sl + 1 >= rest.size()) return errText("trash_path 格式应为 switch/PluginManager/trash/<时间戳>/<原路径>");
    std::string origRel = rest.substr(sl + 1);
    std::string dstRaw = argStr(args, "dest");
    std::string dstRel = dstRaw.empty() ? origRel : dstRaw;
    if (getRO()) return errText("服务处于只读模式（read-only mode）：写操作已被拒绝，可在 MCP 页按 X 切回读写模式");
    {
        std::string dstNorm;
        if (!normalizeRel(dstRel, dstNorm, err) || dstNorm.empty()) return errText("dest: " + (err.empty() ? std::string("invalid destination") : err));
        dstRel = dstNorm;
    }
    if (isKeysPath(dstRel)) return errText("access denied: *.keys files are never touched");
    std::string f = firstSegLower(dstRel);
    if (f == "emummc" || f == "nintendo") return errText("access denied: cannot restore into /Nintendo/** or /emuMMC/**");
    std::string srcAbs = absOf(root, rel), dstAbs = absOf(root, dstRel);
    if (fileSizeOf(srcAbs) < 0 && !isDirOf(srcAbs)) return errText("回收站中找不到该文件 / trash item not found: " + rel);
    if (srcAbs == dstAbs) return errText("dest 指向回收站自身 / destination is the trash item itself");
    std::string bak, bak2;
    if (fileSizeOf(dstAbs) >= 0 || isDirOf(dstAbs)) {
        if (!backupForMcp(root, dstRel, &bak, &bak2, err)) return errText(err);
        remove(dstAbs.c_str());
    }
    mkdirsP(parentDir(dstAbs));
    if (rename(srcAbs.c_str(), dstAbs.c_str()) != 0) {
        if (isDirOf(srcAbs)) return errText("恢复目录失败 / restore dir failed");
        if (!copyFileChunked(srcAbs, dstAbs)) return errText("恢复失败 / restore failed");
        remove(srcAbs.c_str());
    }
    return okText("{\"ok\":true,\"restored_from\":" + jq(rel) + ",\"to\":" + jq(dstRel) +
                  ",\"backup\":" + (bak.empty() ? std::string("null") : jq(bak)) + "}");
}

static ToolResult toolUnzip(const MJ* args)
{
    std::string root, relZip, absZip, err, relDst, absDst;
    if (!resolveWrite(args, "dest_dir", root, relDst, absDst, err)) return errText("dest_dir: " + err);
    // zip 源只读路径校验（不要求可写）
    std::string relTmp, absTmp;
    if (!resolveRead(args, "zip_path", root, relTmp, absTmp, err)) return errText("zip_path: " + err);
    relZip = relTmp; absZip = absTmp;
    if (fileSizeOf(absZip) < 0) return errText("zip 文件不存在 / zip not found: " + relZip);
    mkdirsP(absDst);
    // 使用 unzip 模块（内部有路径穿越校验：拒绝绝对路径 / .. / 设备前缀）
    UnzipResult ur;
    std::string bakBase = baseDir(root) + "/backup/mcp/" + tsNow() + "/unzip";
    bool ok = zipExtract(absZip, absDst, &ur, bakBase, nullptr);
    if (!ok) return errText("解压失败 / unzip failed: " + (ur.err.empty() ? std::string("unknown error") : ur.err));
    char b[256];
    snprintf(b, sizeof(b), "{\"ok\":true,\"zip\":%s,\"dest_dir\":%s,\"files\":%d,\"dirs\":%d,\"skipped\":%d,\"overwritten_backed_up\":%d}",
             jq(relZip).c_str(), jq(relDst).c_str(), ur.files, ur.dirs, ur.skipped, ur.backedUp);
    return okText(b);
}

static ToolResult toolReboot(const MJ* args)
{
    (void)args;
    if (!getAllowReboot()) return errText("reboot_to_hekate 未启用（在 config.ini 设置 mcp_allow_reboot=1 并重启服务后才暴露）");
    if (getRO()) return errText("只读模式下禁止重启 / reboot is disabled in read-only mode");
    {
        bool (*gate)(std::string*) = nullptr;
        { std::lock_guard<std::mutex> lk(g_mx); gate = g_rebootGate; }
        if (gate) {
            std::string why;
            if (!gate(&why))
                return errText("后台任务进行中，暂不允许重启 / reboot refused: " + (why.empty() ? std::string("busy") : why));
        }
    }
    g_rebootReq.store(true);
    return okText("{\"ok\":true,\"queued\":true,\"note\":\"已请求主线程准备 reboot_payload.bin 并重启到 hekate；连接会随应用退出而断开\"}");
}

// 能力清单：MCP 能做什么 / 不能做什么（结构化，供智能体在 initialize 之后按需查询）
static std::string capabilitiesJson()
{
    bool ro = getRO();
    bool rb = getAllowReboot();
    std::string o = "{";
    o += "\"server\":\"Switch Plugin Manager MCP\",\"version\":\"" MCP_VERSION "\",";
    o += "\"transport\":\"Streamable HTTP, POST /mcp, JSON-RPC 2.0\",";
    o += "\"root\":\"sdmc: (Switch SD card)\","; 
    o += "\"paths\":\"relative to SD root without the sdmc: prefix, e.g. 'switch' or 'atmosphere/contents'\",";
    o += std::string("\"access_mode\":") + (ro ? "\"read-only\"" : "\"read-write\"") + ",";
    o += std::string("\"reboot_tool_enabled\":") + (rb ? "true" : "false") + ",";
    o += "\"can\":["
        "\"read Switch model, firmware, Atmosphere clues and SD total/free space (switch_info)\","
        "\"list directories, stat files, glob-search by name and read files on the SD card; text as UTF-8, binary as base64 (sd_list_dir, sd_stat, sd_search, sd_read_file)\","
        "\"read the 12-item diagnostics snapshot and export the fix.txt repair prompt, optionally saved as sdmc:/fix.txt (diag_summary, export_fix_txt)\","
        "\"write UTF-8 text files atomically (.pmtmp + rename) with automatic backup of the previous version (sd_write_file)\","
        "\"create directories, move/rename, unzip archives, safe-delete into switch/PluginManager/trash/ and restore (sd_mkdir, sd_move, sd_rename, sd_unzip, sd_delete, sd_restore)\","
        "\"reboot to hekate UMS mode, only when config mcp_allow_reboot=1 and not read-only (reboot_to_hekate)\","
        "\"return this capability list at any time (mcp_capabilities)\"],";
    o += "\"cannot\":["
        "\"access anything outside the SD card: no NAND/sysMMC, no PC files, no internet downloads\","
        "\"read *.keys (prod/title/dev keys) or anything under /emuMMC/**\","
        "\"write, create, move, rename, unzip into or delete /Nintendo/**, /emuMMC/** or *.keys\","
        "\"physically delete files: sd_delete only moves items into switch/PluginManager/trash/\","
        "\"perform any write while the MCP page is in read-only mode\","
        "\"upload binary content: sd_write_file accepts UTF-8 text only; binary files can only be read as base64\","
        "\"install plugins, download releases, change settings, launch titles or reboot from the UI: do that on the Switch screen\","
        "\"reboot unless reboot_to_hekate is exposed and the server is not read-only\","
        "\"run tools in parallel: requests are handled one at a time on a single background thread\","
        "\"work when the console is asleep, Plugin Manager is closed, MCP is stopped, or the client cannot reach the Switch LAN IP\"],";
    o += "\"limits\":{\"read_default_bytes\":65536,\"read_max_bytes\":262144,\"read_binary_max_bytes\":65536,"
         "\"write_max_bytes\":524288,\"request_body_max_bytes\":524288,\"list_default_entries\":200,"
         "\"search_default_depth\":4,\"search_max_depth\":8,\"search_default_results\":100,\"search_max_results\":500},";
    o += "\"safety\":\"Overwrites are backed up under switch/PluginManager/backup/mcp/<timestamp>/ (critical system files twice). Path traversal (..) and non-SD device prefixes are rejected. Optional token auth via config mcp_token (Authorization: Bearer or ?key=); foreign Origin headers get 403.\"";
    o += "}";
    return o;
}

static ToolResult toolCapabilities(const MJ* args)
{
    (void)args;
    return okText(capabilitiesJson());
}

static ToolResult dispatchTool(const std::string& name, const MJ* args)
{
    if (name == "mcp_capabilities") return toolCapabilities(args);
    if (name == "switch_info") return toolSwitchInfo();
    if (name == "sd_list_dir") return toolListDir(args);
    if (name == "sd_stat") return toolStat(args);
    if (name == "sd_read_file") return toolReadFile(args);
    if (name == "sd_search") return toolSearch(args);
    if (name == "diag_summary") return toolDiagSummary();
    if (name == "export_fix_txt") return toolExportFixTxt(args);
    if (name == "sd_write_file") return toolWriteFile(args);
    if (name == "sd_mkdir") return toolMkdir(args);
    if (name == "sd_move" || name == "sd_rename") return toolMove(args, name == "sd_rename");
    if (name == "sd_delete") return toolDelete(args);
    if (name == "sd_restore") return toolRestore(args);
    if (name == "sd_unzip") return toolUnzip(args);
    if (name == "reboot_to_hekate") return toolReboot(args);
    return errText("未知工具 / unknown tool: " + name);
}

static std::string toolsListJson(bool allowReboot)
{
    auto tool = [](const char* name, const char* desc, const char* schema, bool readOnly, bool destructive) {
        char b[64];
        snprintf(b, sizeof(b), ",\"readOnlyHint\":%s,\"destructiveHint\":%s}",
                 readOnly ? "true" : "false", destructive ? "true" : "false");
        // b 末尾的 } 关闭 annotations，再补一个 } 关闭整个工具对象
        return std::string("{\"name\":\"") + name + "\",\"description\":\"" + jEsc(desc) + "\",\"inputSchema\":" + schema + ",\"annotations\":{\"title\":\"" + name + "\"" + b + "}";
    };
    std::string t = "[";
    t += tool("mcp_capabilities", "Read-only: structured capability list of this MCP server - what it CAN do (read/write/search on the Switch SD card, diagnostics, backups, optional reboot) and what it CANNOT do (no NAND/network, protected paths, binary upload, parallel calls), plus limits and current access mode. Call this first when unsure how to use the server.",
              "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}", true, false);
    t += ",";
    t += tool("switch_info", "Read-only: Switch model, firmware, Atmosphere clues (package3/hekate/emuMMC) and SD total/free space.",
              "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}", true, false);
    t += ",";
    t += tool("sd_list_dir", "Read-only: list a directory on the SD card (sdmc:). Path is relative to the SD root, e.g. 'switch' or 'atmosphere/contents'.",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"include_hidden\":{\"type\":\"boolean\"},\"max_entries\":{\"type\":\"integer\",\"default\":200}},\"required\":[\"path\"]}", true, false);
    t += ",";
    t += tool("sd_stat", "Read-only: stat a file or directory on the SD card (exists/type/size/mtime).",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", true, false);
    t += ",";
    t += tool("sd_read_file", "Read-only: read a file on the SD card. Text is returned as UTF-8, binary as base64. max_bytes default 65536, max 262144; binary capped at 65536. *.keys and /emuMMC/** are always refused.",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"offset\":{\"type\":\"integer\",\"default\":0},\"max_bytes\":{\"type\":\"integer\",\"default\":65536}},\"required\":[\"path\"]}", true, false);
    t += ",";
    t += tool("sd_search", "Read-only: recursively search file names by glob pattern (* and ?) under a directory. Depth default 4 (max 8), results default 100 (max 500).",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"pattern\":{\"type\":\"string\"},\"max_depth\":{\"type\":\"integer\",\"default\":4},\"max_results\":{\"type\":\"integer\",\"default\":100}},\"required\":[\"path\",\"pattern\"]}", true, false);
    t += ",";
    t += tool("diag_summary", "Read-only: current Plugin Manager diagnostics snapshot (12 items with level, detail, advice and fix availability).",
              "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}", true, false);
    t += ",";
    t += tool("export_fix_txt", "Read-only unless save_to_sd=true: return the full fix.txt diagnostic text (bilingual AI prompt + diagnostics + crash summary + compatibility). save_to_sd=true writes sdmc:/fix.txt (blocked in read-only mode).",
              "{\"type\":\"object\",\"properties\":{\"save_to_sd\":{\"type\":\"boolean\",\"default\":false}}}", true, false);
    t += ",";
    t += tool("sd_write_file", "Write a text file on the SD card. Before overwriting/appending, the old file is backed up to switch/PluginManager/backup/mcp/<timestamp>/ (critical system files are backed up twice). Atomic .pmtmp + rename. Refused in read-only mode and for /Nintendo/**, /emuMMC/**, *.keys. content limit 512 KB.",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"},\"content\":{\"type\":\"string\"},\"mode\":{\"type\":\"string\",\"enum\":[\"overwrite\",\"append\",\"create\"],\"default\":\"overwrite\"}},\"required\":[\"path\",\"content\"]}", false, false);
    t += ",";
    t += tool("sd_mkdir", "Create a directory (recursively) on the SD card. Refused in read-only mode and for /Nintendo/**, /emuMMC/**.",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", false, false);
    t += ",";
    t += tool("sd_move", "Move or rename a file/directory on the SD card. Existing destination is backed up first. Refused in read-only mode and for /Nintendo/**, /emuMMC/**.",
              "{\"type\":\"object\",\"properties\":{\"src\":{\"type\":\"string\"},\"dst\":{\"type\":\"string\"}},\"required\":[\"src\",\"dst\"]}", false, true);
    t += ",";
    t += tool("sd_rename", "Alias of sd_move: rename a file/directory on the SD card (destination backed up if it exists).",
              "{\"type\":\"object\",\"properties\":{\"src\":{\"type\":\"string\"},\"dst\":{\"type\":\"string\"}},\"required\":[\"src\",\"dst\"]}", false, true);
    t += ",";
    t += tool("sd_delete", "Safe delete: never physically deletes; moves the file/directory into switch/PluginManager/trash/<timestamp>/<original path> and returns where it went (restore with sd_restore). Refused in read-only mode and for /Nintendo/**, /emuMMC/**, *.keys.",
              "{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}", false, true);
    t += ",";
    t += tool("sd_restore", "Restore an item previously moved by sd_delete from switch/PluginManager/trash/<timestamp>/<original path> back to its original location (or dest). Existing destination is backed up first.",
              "{\"type\":\"object\",\"properties\":{\"trash_path\":{\"type\":\"string\"},\"dest\":{\"type\":\"string\"}},\"required\":[\"trash_path\"]}", false, false);
    t += ",";
    t += tool("sd_unzip", "Extract a zip archive on the SD card into dest_dir (path traversal entries are rejected). Overwritten files are backed up under switch/PluginManager/backup/mcp/.",
              "{\"type\":\"object\",\"properties\":{\"zip_path\":{\"type\":\"string\"},\"dest_dir\":{\"type\":\"string\"}},\"required\":[\"zip_path\",\"dest_dir\"]}", false, false);
    if (allowReboot) {
        t += ",";
        t += tool("reboot_to_hekate", "Reboot the console to hekate after preparing reboot_payload.bin (same protected flow as the Boot tab). Only exposed when config.ini has mcp_allow_reboot=1; disabled in read-only mode.",
                  "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false}", false, true);
    }
    t += "]";
    return t;
}

// ====================================================================== JSON-RPC / MCP
static std::string rpcErr(const std::string& idRaw, int code, const std::string& msg)
{
    char b[64];
    snprintf(b, sizeof(b), "%d", code);
    return "{\"jsonrpc\":\"2.0\",\"id\":" + idRaw + ",\"error\":{\"code\":" + b + ",\"message\":" + jq(msg) + "}}";
}
static std::string rpcResult(const std::string& idRaw, const std::string& resultJson)
{
    return "{\"jsonrpc\":\"2.0\",\"id\":" + idRaw + ",\"result\":" + resultJson + "}";
}

static std::string handleOneRpc(const MJ& req, bool& isNotification, const std::string& clientIp)
{
    isNotification = false;
    std::string err;
    if (req.t != MJ::OBJ) return rpcErr("null", -32600, "Invalid Request: expected JSON object");
    const MJ* mv = req.get("method");
    if (!mv || mv->t != MJ::STR) return rpcErr("null", -32600, "Invalid Request: missing method");
    const std::string& method = mv->s;
    const MJ* idv = req.get("id");
    bool hasId = idv != nullptr;
    std::string idRaw = "null";
    if (hasId) {
        if (idv->t == MJ::STR) idRaw = jq(idv->s);
        else if (idv->t == MJ::NUM) idRaw = idv->s;
        else idRaw = "null";
    }
    const MJ* params = req.get("params");

    // 通知（无 id）
    if (!hasId) {
        isNotification = true;
        return "";
    }

    if (method == "initialize") {
        std::string pv = "2025-03-26";
        if (params) {
            const MJ* v = params->get("protocolVersion");
            if (v && v->t == MJ::STR && !v->s.empty()) {
                pv = v->s;
                // 只接受声明支持的版本族，否则回落到 2025-03-26
                if (!(pv == "2024-11-05" || pv == "2025-03-26" || pv == "2025-06-18" || pv == "2025-11-25")) pv = "2025-03-26";
            }
        }
        std::string r = "{\"protocolVersion\":" + jq(pv) +
            ",\"capabilities\":{\"tools\":{\"listChanged\":false}}"
            ",\"serverInfo\":{\"name\":\"switch-plugin-manager\",\"title\":\"Switch Plugin Manager MCP (SD tools)\",\"version\":\"" MCP_VERSION "\"}"
            ",\"instructions\":\"Lightweight MCP server inside Switch Plugin Manager v" MCP_VERSION " that exposes the Switch SD card (sdmc:) as tools; paths are relative to the SD root without the sdmc: prefix, e.g. 'switch' or 'atmosphere/contents'. Call mcp_capabilities for the full structured list. CAN: switch_info, diag_summary, export_fix_txt; sd_list_dir, sd_stat, sd_search, sd_read_file (text UTF-8 or base64, max 256 KB, binary max 64 KB); sd_write_file (UTF-8 text max 512 KB, auto-backup, atomic), sd_mkdir, sd_move/sd_rename, sd_unzip, sd_delete (moves to trash), sd_restore; reboot_to_hekate only when mcp_allow_reboot=1 and not read-only. CANNOT: access outside the SD card (no NAND, no internet, no PC files); read *.keys or /emuMMC/**; write, move or delete /Nintendo/**, /emuMMC/** or *.keys; physically delete (sd_delete only moves to switch/PluginManager/trash/); write in read-only mode; upload binary content; install plugins, download releases, change settings or launch titles; run tools in parallel; work when the console is asleep or MCP is stopped. Start with switch_info and diag_summary; overwrites are backed up under switch/PluginManager/backup/mcp/.\"}";
        return rpcResult(idRaw, r);
    }
    if (method == "ping") return rpcResult(idRaw, "{}");
    if (method == "tools/list") {
        return rpcResult(idRaw, "{\"tools\":" + toolsListJson(getAllowReboot()) + "}");
    }
    if (method == "tools/call") {
        if (!params || params->t != MJ::OBJ) return rpcErr(idRaw, -32602, "Invalid params: expected object");
        const MJ* nv = params->get("name");
        if (!nv || nv->t != MJ::STR) return rpcErr(idRaw, -32602, "Invalid params: missing tool name");
        const std::string& name = nv->s;
        const MJ* args = params->get("arguments");
        auto t0 = std::chrono::steady_clock::now();
        ToolResult tr;
        if (name == "mcp_capabilities" || name == "switch_info" || name == "sd_list_dir" || name == "sd_stat" || name == "sd_read_file" || name == "sd_search" ||
            name == "diag_summary" || name == "export_fix_txt" || name == "sd_write_file" || name == "sd_mkdir" ||
            name == "sd_move" || name == "sd_rename" || name == "sd_delete" || name == "sd_restore" || name == "sd_unzip" ||
            (name == "reboot_to_hekate" && getAllowReboot())) {
            tr = dispatchTool(name, args);
        } else {
            tr = errText("未知工具 / unknown tool: " + name);
        }
        int ms = (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        std::string summary = tr.text;
        size_t nl = summary.find('\n');
        if (nl != std::string::npos) summary = summary.substr(0, nl);
        addLog(name, !tr.error, ms, summary);
        {
            std::lock_guard<std::mutex> lk(g_mx);
            (void)clientIp;
        }
        std::string r = "{\"content\":[{\"type\":\"text\",\"text\":" + jq(tr.text) + "}],\"isError\":" + std::string(tr.error ? "true" : "false") + "}";
        return rpcResult(idRaw, r);
    }
    if (method == "notifications/initialized" || method == "notifications/cancelled") {
        isNotification = true;
        return "";
    }
    return rpcErr(idRaw, -32601, "Method not found: " + method);
}

std::string mcpHandleRpcBody(const std::string& body, const std::string& clientIp)
{
    MJ root;
    if (!mjParse(body, root)) return rpcErr("null", -32700, "Parse error: invalid JSON");
    if (root.t == MJ::ARR) {
        if (root.a.empty()) return rpcErr("null", -32600, "Invalid Request: empty batch");
        std::string out = "[";
        bool any = false;
        for (size_t i = 0; i < root.a.size(); i++) {
            bool note = false;
            std::string r = handleOneRpc(root.a[i], note, clientIp);
            if (note) continue;
            if (any) out += ",";
            out += r; any = true;
        }
        out += "]";
        return any ? out : "";
    }
    bool note = false;
    std::string r = handleOneRpc(root, note, clientIp);
    return note ? "" : r;
}

// ====================================================================== HTTP
static std::string headerVal(const std::string& headers, const std::string& name)
{
    std::string l = lowerStr(headers);
    std::string nm = lowerStr(name);
    std::string key = "\n" + nm + ":";
    size_t p = l.find(key);
    size_t st = 0;
    if (p == std::string::npos) {
        if (!startsWith(l, nm + ":")) return "";
        st = nm.size() + 1;
    } else {
        st = p + key.size();
    }
    size_t en = l.find('\n', st);
    // 取值用原始 headers：lowerStr 只改了大小写但长度不变，索引可复用，
    // 这样 Authorization 里的 token 不会被转成小写
    std::string v = (en == std::string::npos) ? headers.substr(st) : headers.substr(st, en - st);
    return trimStr(v);
}
static int statusText(int st, const char** out)
{
    switch (st) {
    case 200: *out = "OK"; break;
    case 202: *out = "Accepted"; break;
    case 204: *out = "No Content"; break;
    case 400: *out = "Bad Request"; break;
    case 401: *out = "Unauthorized"; break;
    case 403: *out = "Forbidden"; break;
    case 404: *out = "Not Found"; break;
    case 405: *out = "Method Not Allowed"; break;
    case 413: *out = "Payload Too Large"; break;
    default: *out = "OK"; break;
    }
    return st;
}

static std::string statusPageHtml()
{
    std::string root, fw;
    {
        std::lock_guard<std::mutex> lk(g_mx);
        root = g_root; fw = g_fw;
    }
    (void)root;
    std::string o = "<!doctype html><html><head><meta charset=\"utf-8\"><title>Switch Plugin Manager MCP</title>"
        "<style>body{font-family:sans-serif;background:#0A0D1E;color:#F4F6FA;padding:28px}code{background:#141a36;padding:2px 6px;border-radius:6px}a{color:#4176E9}</style></head><body>";
    o += "<h1>Switch Plugin Manager MCP <small>v" MCP_VERSION "</small></h1>";
    o += "<p>Firmware: <code>" + jq(fw).substr(1, jq(fw).size() - 2) + "</code> · Endpoint: <code>POST /mcp</code> (Streamable HTTP, JSON-RPC 2.0)</p>";
    o += "<p>Read-only mode: <code>" + std::string(getRO() ? "ON" : "OFF") + "</code> · Reboot tool: <code>" + std::string(getAllowReboot() ? "enabled" : "disabled") + "</code></p>";
    o += "<h2>Tools</h2><ul>";
    const char* names[] = {"switch_info","sd_list_dir","sd_stat","sd_read_file","sd_search","diag_summary","export_fix_txt",
                           "sd_write_file","sd_mkdir","sd_move","sd_rename","sd_delete","sd_restore","sd_unzip"};
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) o += std::string("<li><code>") + names[i] + "</code></li>";
    if (getAllowReboot()) o += "<li><code>reboot_to_hekate</code></li>";
    o += "</ul><p>Add this server in Claude / Codex / WorkBuddy as Streamable HTTP: <code>http://&lt;switch-ip&gt;:";
    {
        std::lock_guard<std::mutex> lk(g_mx);
        o += std::to_string(g_port);
    }
    o += "/mcp</code></p></body></html>";
    return o;
}

static std::string urlDecode(const std::string& s);

// Origin 必须与 host 精确相等（拒绝 localhost.evil.com / <ip>.evil.com 这类前缀绕过）
static bool originAllowed(const std::string& origin, const std::string& io)
{
    std::string lo = lowerStr(origin);
    size_t p = lo.find("://");
    if (p == std::string::npos) return false;
    std::string scheme = lo.substr(0, p);
    if (scheme != "http" && scheme != "https") return false;
    std::string rest = lo.substr(p + 3);
    size_t slash = rest.find('/');
    if (slash != std::string::npos) rest = rest.substr(0, slash);
    if (rest.empty() || rest.find('@') != std::string::npos) return false;   // 拒绝 user@host 混淆
    std::string host = rest;
    size_t colon = host.find(':');
    if (colon != std::string::npos) host = host.substr(0, colon);
    while (!host.empty() && host[host.size() - 1] == '.') host.erase(host.size() - 1);
    std::string ip = lowerStr(io);
    return host == "localhost" || host == "127.0.0.1" || (!ip.empty() && host == ip);
}
std::string mcpHttpHandle(const std::string& method, const std::string& target, const std::string& headers,
                          const std::string& body, int* status, std::string* contentType, std::string* extraHeaders)
{
    if (status) *status = 200;
    if (contentType) *contentType = "application/json; charset=utf-8";
    if (extraHeaders) *extraHeaders = "";

    std::string path = target;
    std::string query;
    size_t qm = target.find('?');
    if (qm != std::string::npos) { path = target.substr(0, qm); query = target.substr(qm + 1); }
    std::string m = lowerStr(method);

    // Origin 校验（MCP 规范：非法 Origin 回 403）
    std::string origin = headerVal(headers, "origin");
    if (!origin.empty()) {
        std::string io = detectIp();
        if (!originAllowed(origin, io)) {
            if (status) *status = 403;
            return "{\"error\":\"forbidden origin\"}";
        }
    }

    if (m == "options") {
        if (status) *status = 204;
        if (contentType) *contentType = "text/plain";
        if (extraHeaders) *extraHeaders = "Allow: GET, POST, OPTIONS\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Headers: Content-Type, Authorization, Mcp-Session-Id, MCP-Protocol-Version\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
        return "";
    }

    if (path == "/" && (m == "get" || m == "head")) {
        if (contentType) *contentType = "text/html; charset=utf-8";
        return m == "head" ? std::string() : statusPageHtml();
    }
    if (path == "/mcp" && m == "get") {
        if (status) *status = 405;
        if (extraHeaders) *extraHeaders = "Allow: POST, OPTIONS\r\n";
        return "{\"error\":\"GET SSE stream is not provided; use POST /mcp (Streamable HTTP)\"}";
    }
    if (path == "/mcp" && m == "post") {
        // 鉴权：配置了 token 则要求 Authorization: Bearer <token> 或 ?key=<token>
        std::string token = getTokenCfg();
        if (!token.empty()) {
            std::string auth = headerVal(headers, "authorization");
            std::string got;
            if (startsWith(lowerStr(auth), "bearer ")) got = trimStr(auth.substr(7));
            if (got.empty()) {
                size_t p = 0;
                while (p <= query.size()) {
                    size_t amp = query.find('&', p);
                    std::string kv = (amp == std::string::npos) ? query.substr(p) : query.substr(p, amp - p);
                    if (startsWith(kv, "key=")) { got = urlDecode(kv.substr(4)); break; }
                    if (amp == std::string::npos) break;
                    p = amp + 1;
                }
            }
            if (got != token) {
                if (status) *status = 401;
                if (extraHeaders) *extraHeaders = "WWW-Authenticate: Bearer realm=\"switch-plugin-manager\"\r\n";
                return "{\"error\":\"unauthorized: provide Authorization: Bearer <token> or ?key=<token>\"}";
            }
        }
        {
            std::lock_guard<std::mutex> lk(g_mx);
            g_requests++;
        }
        std::string ip = headerVal(headers, "x-forwarded-for");
        if (ip.empty()) ip = "lan";
        std::string resp = mcpHandleRpcBody(body, ip);
        std::string sess = "Mcp-Session-Id: " + g_sessionId + "\r\n";
        if (resp.empty()) {
            // 通知：202 Accepted，无正文
            if (status) *status = 202;
            if (contentType) *contentType = "application/json; charset=utf-8";
            if (extraHeaders) *extraHeaders = sess;
            return "";
        }
        std::string accept = lowerStr(headerVal(headers, "accept"));
        bool wantsJson = accept.find("application/json") != std::string::npos || accept.find("*/*") != std::string::npos || accept.empty();
        bool wantsSse = accept.find("text/event-stream") != std::string::npos;
        if (wantsSse && !wantsJson) {
            // 兼容只认 SSE 的客户端：返回单条 SSE 事件
            if (contentType) *contentType = "text/event-stream";
            if (extraHeaders) *extraHeaders = sess + "Cache-Control: no-cache\r\n";
            return "event: message\ndata: " + resp + "\n\n";
        }
        if (extraHeaders) *extraHeaders = sess;
        return resp;
    }
    if (status) *status = 404;
    return "{\"error\":\"not found; try GET / or POST /mcp\"}";
}

// ====================================================================== socket 服务器
static int hexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static std::string urlDecode(const std::string& s)
{
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) {
            int a = hexVal(s[i + 1]), b = hexVal(s[i + 2]);
            if (a >= 0 && b >= 0) { o += (char)((a << 4) | b); i += 2; continue; }
        }
        o += s[i];
    }
    return o;
}

static bool sendAll(int fd, const std::string& data)
{
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = send(fd, data.data() + off, data.size() - off, 0);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        off += (size_t)n;
    }
    return true;
}

// 带超时的 recv：用 select 分片等待（libnx 对 SO_RCVTIMEO 支持不一致），并在服务停止时尽快返回 0
static ssize_t recvTimeout(int fd, void* buf, size_t len, int timeoutMs)
{
    int waited = 0;
    while (waited < timeoutMs) {
        if (!g_running.load()) return 0;
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0; tv.tv_usec = 200000;
        int r = select(fd + 1, &rfds, nullptr, nullptr, &tv);
        if (r < 0) return 0;
        if (r == 0) { waited += 200; continue; }
        ssize_t n = recv(fd, buf, len, 0);
        if (n < 0 && errno == EINTR) continue;
        return n;
    }
    return 0;
}

static void handleClient(int cfd)
{
    // BSD/macOS 上 accept() 会继承监听套接字的 O_NONBLOCK；必须清掉，否则新连接首包未到就 EAGAIN 直接放弃
    int cfl = fcntl(cfd, F_GETFL, 0);
    if (cfl >= 0) fcntl(cfd, F_SETFL, cfl & ~O_NONBLOCK);

    const size_t MAX_HDR = 32768, MAX_BODY = 512 * 1024;
    std::string buf;
    char tmp[4096];
    size_t hdrEnd = std::string::npos;
    while ((hdrEnd = buf.find("\r\n\r\n")) == std::string::npos) {
        if (buf.size() > MAX_HDR) {
            const char* st = "OK"; statusText(413, &st);
            const std::string eb = "{\"error\":\"headers too large\"}";
            sendAll(cfd, "HTTP/1.1 413 Payload Too Large\r\nContent-Type: application/json\r\nContent-Length: " +
                    std::to_string(eb.size()) + "\r\nConnection: close\r\n\r\n" + eb);
            return;
        }
        ssize_t n = recvTimeout(cfd, tmp, sizeof(tmp), 4000);
        if (n <= 0) return;
        buf.append(tmp, (size_t)n);
    }
    std::string hdr = buf.substr(0, hdrEnd);
    std::string body = buf.substr(hdrEnd + 4);

    size_t nl = hdr.find("\r\n");
    std::string reqLine = (nl == std::string::npos) ? hdr : hdr.substr(0, nl);
    std::string headers = (nl == std::string::npos) ? std::string() : hdr.substr(nl + 2);
    size_t sp1 = reqLine.find(' ');
    size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : reqLine.find(' ', sp1 + 1);
    std::string method = (sp1 == std::string::npos) ? "GET" : reqLine.substr(0, sp1);
    std::string target = (sp1 == std::string::npos) ? "/" : (sp2 == std::string::npos ? reqLine.substr(sp1 + 1) : reqLine.substr(sp1 + 1, sp2 - sp1 - 1));
    // 处理绝对 URI 形式（代理客户端）
    if (startsWith(target, "http://")) {
        size_t sl = target.find('/', 7);
        target = (sl == std::string::npos) ? "/" : target.substr(sl);
    }

    if (startsWith(lowerStr(hdr), "content-length:")) { /* noop */ }
    std::string cl = headerVal("\n" + headers, "content-length");
    long long contentLen = cl.empty() ? 0 : strtoll(cl.c_str(), nullptr, 10);
    if (contentLen < 0) contentLen = 0;
    if ((size_t)contentLen > MAX_BODY) {
        const std::string eb = "{\"error\":\"request body exceeds 512 KB\"}";
        sendAll(cfd, "HTTP/1.1 413 Payload Too Large\r\nContent-Type: application/json\r\nContent-Length: " +
                std::to_string(eb.size()) + "\r\nConnection: close\r\n\r\n" + eb);
        return;
    }
    while (body.size() < (size_t)contentLen) {
        ssize_t n = recvTimeout(cfd, tmp, std::min(sizeof(tmp), (size_t)contentLen - body.size()), 4000);
        if (n <= 0) break;
        body.append(tmp, (size_t)n);
    }
    if (body.size() > (size_t)contentLen) body.resize((size_t)contentLen);

    int status = 200;
    std::string ctype, extra;
    std::string resp = mcpHttpHandle(method, target, headers, body, &status, &ctype, &extra);
    const char* rt = "OK";
    statusText(status, &rt);
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + rt + "\r\n";
    out += "Server: SwitchPluginManager/" MCP_VERSION " MCP\r\n";
    out += "Content-Type: " + (ctype.empty() ? std::string("application/json") : ctype) + "\r\n";
    out += "Content-Length: " + std::to_string(resp.size()) + "\r\n";
    out += "Connection: close\r\n";
    out += extra;
    out += "\r\n";
    out += resp;
    sendAll(cfd, out);
}

static void serverLoop()
{
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        std::lock_guard<std::mutex> lk(g_mx);
        g_lastError = "socket() failed";
        g_running.store(false);
        return;
    }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    int port;
    { std::lock_guard<std::mutex> lk(g_mx); port = g_port; }
    addr.sin_port = htons((unsigned short)port);
    if (bind(lfd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        {
            std::lock_guard<std::mutex> lk(g_mx);
            g_lastError = std::string("bind failed on port ") + std::to_string(port) + " (port in use?)";
        }
        close(lfd);
        g_running.store(false);
        return;
    }
    if (listen(lfd, 4) < 0) {
        { std::lock_guard<std::mutex> lk(g_mx); g_lastError = "listen() failed"; }
        close(lfd);
        g_running.store(false);
        return;
    }
    int fl = fcntl(lfd, F_GETFL, 0);
    if (fl >= 0) fcntl(lfd, F_SETFL, fl | O_NONBLOCK);

    while (g_running.load()) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(lfd, &rfds);
        struct timeval tv;
        tv.tv_sec = 0; tv.tv_usec = 200000;
        int r = select(lfd + 1, &rfds, nullptr, nullptr, &tv);
        if (r <= 0) continue;
        if (!FD_ISSET(lfd, &rfds)) continue;
        int cfd = accept(lfd, nullptr, nullptr);
        if (cfd < 0) continue;
        handleClient(cfd);
        close(cfd);
    }
    close(lfd);
}

void mcpStart()
{
    if (g_running.load()) return;
    mcpReloadConfigImpl(false);
    {
        std::lock_guard<std::mutex> lk(g_mx);
        g_lastError.clear();
    }
    g_running.store(true);
#ifdef __SWITCH__
    if (g_srvThreadCreated) {
        threadWaitForExit(&g_srvThread);
        threadClose(&g_srvThread);
        g_srvThreadCreated = false;
    }
    // 网络栈由 net.cpp 统一初始化并保持到应用退出（netExit），这里只确保它已就绪；
    // 不在这里 socketExit()，否则会把共享的 socket 栈拆掉，导致之后下载/检查更新失败。
    if (!netInit()) {
        g_running.store(false);
        { std::lock_guard<std::mutex> lk(g_mx); g_lastError = "network init failed"; }
        return;
    }
    Result rc = threadCreate(&g_srvThread, [](void*) { serverLoop(); }, nullptr, nullptr, 0x40000, 0x30, -2);
    if (R_FAILED(rc)) {
        g_running.store(false);
        char msg[64];
        snprintf(msg, sizeof(msg), "threadCreate failed (rc=0x%08x)", (unsigned)rc);
        { std::lock_guard<std::mutex> lk(g_mx); g_lastError = msg; }
        return;
    }
    rc = threadStart(&g_srvThread);
    if (R_FAILED(rc)) {
        threadClose(&g_srvThread);
        g_running.store(false);
        char msg[64];
        snprintf(msg, sizeof(msg), "threadStart failed (rc=0x%08x)", (unsigned)rc);
        { std::lock_guard<std::mutex> lk(g_mx); g_lastError = msg; }
        return;
    }
    g_srvThreadCreated = true;
#else
    if (g_srvThreadCreated) { if (g_srvThread.joinable()) g_srvThread.join(); g_srvThreadCreated = false; }
    g_srvThread = std::thread(serverLoop);
    g_srvThreadCreated = true;
#endif
}

void mcpStop()
{
    if (!g_running.load() && !g_srvThreadCreated) return;
    g_running.store(false);
    if (g_srvThreadCreated) {
#ifdef __SWITCH__
        threadWaitForExit(&g_srvThread);
        threadClose(&g_srvThread);
#else
        if (g_srvThread.joinable()) g_srvThread.join();
#endif
        g_srvThreadCreated = false;
    }
}
