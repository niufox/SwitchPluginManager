// GitHub API 查询 + 文件下载（libcurl，mbedTLS）
// 3.2: 直连 + 多镜像探测排序/自动回退/坏镜像会话降权/Range 续传/可取消/config.ini
#include <switch.h>
#include <curl/curl.h>

#include <sys/stat.h>
#include <cstring>
#include <cstdio>
#include <ctime>
#include <stdint.h>
#include <string>
#include <vector>
#include <algorithm>
#include "net.h"
#include "ghjson.h"
#include "core.h"
#include "ca_bundle.h"

static bool g_inited = false;
static bool g_ok     = false;

static const char* kUA = "PluginManager-Switch/3.7.2";

// 2026-12-20 本机 curl 实测可用的公开镜像（详见 README「国内网络说明」）：
//   gh-proxy.com / gh-proxy.org / gh.ddlc.top / ghproxy.net
// ghfast.top、github.moeyy.xyz、gh.llkk.cc、hub.gitmirror.com 实测不可用，不写入默认列表；
// 用户可在 config.ini 的 custom_mirrors 自行追加。
struct MirrorDef {
    std::string prefix;
    std::string name;
    bool apiCap = false;       // 是否实测支持前缀代理 api.github.com
    int badDl = 0;             // 会话内下载失败次数（降权）
    int badApi = 0;            // 会话内 API 失败次数（降权）
    long latencyDl = -1;       // 探测延迟 ms（-1 未探测）
    long latencyApi = -1;
};

static const struct { const char* prefix; const char* name; bool apiCap; } kDefaultMirrors[] = {
    { "https://gh-proxy.com/",  "gh-proxy.com",  true  },
    { "https://gh-proxy.org/",  "gh-proxy.org",  true  },
    { "https://gh.ddlc.top/",   "gh.ddlc.top",   false },
    { "https://ghproxy.net/",   "ghproxy.net",   false },
};

static std::vector<MirrorDef> g_mirrors;
static bool g_cfgLoaded = false;
static bool g_mirrorsEnabled = true;
static bool g_directFirst = true;
static std::string g_root = "sdmc:";
static std::string g_ghToken;        // 3.5：可选 GitHub token（只随直连请求发送）
static bool g_rateLimited = false;   // 3.5：本次会话撞到 API 限流后熔断
static std::string g_caPath;         // 3.6：内置根证书落盘路径（CURLOPT_CAINFO）

// 会话内记忆：直连失败过则降权
static bool g_directBadDl = false;
static bool g_directBadApi = false;
static bool g_apiProbed = false;

static std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

static std::string lowerStr(std::string s)
{
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] - 'A' + 'a');
    return s;
}

static std::string hostOf(const std::string& url)
{
    size_t p = url.find("://");
    size_t a = (p == std::string::npos) ? 0 : p + 3;
    size_t b = url.find('/', a);
    std::string h = (b == std::string::npos) ? url.substr(a) : url.substr(a, b - a);
    return h;
}

static std::string hostOfPrefix(const std::string& prefix)
{
    std::string h = hostOf(prefix);
    std::string out;
    for (size_t i = 0; i < h.size(); i++) {
        char c = h[i];
        if (c == ':' || c == '/') break;
        out += c;
    }
    return out;
}

static bool endsWith(const std::string& s, const std::string& suf)
{
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

static void mkdirP(const std::string& p)
{
    mkdir(p.c_str(), 0777);
}

static const char* kConfigTemplate =
    "# PluginManager 3.5 network config\n"
    "# 手改本文件后重启应用生效；已有配置不会被覆盖。\n"
    "# mirrors: 1=开启镜像回退（默认） 0=仅直连\n"
    "mirrors=1\n"
    "# direct_first: 1=直连优先（默认） 0=镜像优先（直连慢时改 0）\n"
    "direct_first=1\n"
    "# 自定义前缀镜像，逗号分隔；前缀后拼接原始 URL，例如：\n"
    "# custom_mirrors=https://gh-proxy.com/,https://gh-proxy.org/\n"
    "custom_mirrors=\n"
    "# github_token: 可选 GitHub PAT。填写后 API 额度 60→5000 次/小时；只随 api.github.com 直连发送，不发给镜像\n"
    "github_token=\n"
    "# backup_cap_mb: 回收站(trash) + 备份(backup) 总容量上限，单位 MB；超出后自动清理最旧条目（默认 1024）\n"
    "backup_cap_mb=1024\n"
    "# ---- 内置 MCP 服务器（MCP 页按 A 启动；退出应用即停止）----\n"
    "# mcp_port: 监听端口（默认 8765）\n"
    "mcp_port=8765\n"
    "# mcp_token: 访问令牌。首次运行自动生成并写回本文件；留空=免鉴权（仅限可信内网）\n"
    "mcp_token=\n"
    "# mcp_ro: 1=只读（只允许 L0 读取工具） 0=读写（默认）\n"
    "mcp_ro=0\n"
    "# mcp_allow_reboot: 1=额外暴露 reboot_to_hekate 工具（默认 0 不暴露）\n"
    "mcp_allow_reboot=0\n";

// 3.5：生成 24 位十六进制随机 token（xorshift64，足够作为局域网访问令牌）
static std::string genToken()
{
    uint64_t x = (uint64_t)time(nullptr) ^ ((uint64_t)(uintptr_t)&g_ghToken << 13) ^ 0x9E3779B97F4A7C15ULL;
    if (x == 0) x = 0xD1B54A32D192ED03ULL;
    std::string out;
    static const char* hex = "0123456789abcdef";
    for (int i = 0; i < 24; i++) {
        x ^= x >> 12; x ^= x << 25; x ^= x >> 27;
        out += hex[(x >> 33) & 0xF];
    }
    return out;
}

// 3.5：把某 key=value 写回配置文件（不存在则追加，存在则替换该行）；不改动其它行
static bool setConfigValue(const std::string& path, const std::string& key, const std::string& val)
{
    std::string content;
    FILE* f = fopen(path.c_str(), "rb");
    if (f) {
        char buf[2048];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            if (content.size() + n > 65536) break;
            content.append(buf, n);
        }
        fclose(f);
    }
    std::string out;
    bool done = false;
    size_t pos = 0;
    while (pos <= content.size()) {
        size_t nl = content.find('\n', pos);
        std::string line = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? content.size() + 1 : nl + 1;
        std::string t = trim(line);
        size_t eq = t.find('=');
        if (!done && !t.empty() && t[0] != '#' && eq != std::string::npos &&
            lowerStr(trim(t.substr(0, eq))) == key) {
            out += key + "=" + val + "\n";
            done = true;
        } else if (nl != std::string::npos) {
            out += line + "\n";
        } else if (!line.empty()) {
            out += line + "\n";
        }
    }
    if (!done) out += key + "=" + val + "\n";
    std::string tmp = path + ".pmtmp";
    FILE* o = fopen(tmp.c_str(), "wb");
    if (!o) return false;
    size_t wr = fwrite(out.data(), 1, out.size(), o);
    bool ok = (wr == out.size()) && fflush(o) == 0 && fclose(o) == 0;
    if (!ok) { remove(tmp.c_str()); return false; }
    // POSIX rename 会原子覆盖目标：先删原文件再 rename 一旦失败会丢配置，这里直接覆盖
    if (rename(tmp.c_str(), path.c_str()) == 0) return true;
    remove(tmp.c_str());
    return false;
}

static void addMirror(std::vector<MirrorDef>& list, const std::string& prefixIn, bool apiCap, const std::string& nameIn)
{
    std::string prefix = trim(prefixIn);
    if (prefix.empty()) return;
    if (prefix.find("://") == std::string::npos) prefix = "https://" + prefix;
    if (!endsWith(prefix, "/")) prefix += "/";
    // 3.6：镜像前缀也必须是合法 http/https URL
    std::string urlerr;
    if (!coreUrlAllowed(prefix, &urlerr)) return;
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].prefix == prefix) return;
    MirrorDef m;
    m.prefix = prefix;
    m.name = nameIn.empty() ? hostOfPrefix(prefix) : nameIn;
    if (m.name.empty()) m.name = hostOfPrefix(prefix);
    m.apiCap = apiCap;
    list.push_back(m);
}

static void loadConfigOnce()
{
    if (g_cfgLoaded) return;
    g_cfgLoaded = true;
    g_mirrorsEnabled = true;
    g_directFirst = true;
    g_ghToken.clear();
    g_mirrors.clear();

    std::string dir = g_root + "/switch/PluginManager";
    std::string path = dir + "/config.ini";
    std::string mcpToken;
    bool mcpTokenSeen = false;
    bool hasTokenKey = false; // config.ini 里已有 github_token 行（= 新版配置）
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        // 首次运行：生成带注释的默认配置（不覆盖已有文件）
        mkdirP(g_root + "/switch");
        mkdirP(dir);
        FILE* o = fopen(path.c_str(), "wb");
        if (o) {
            fwrite(kConfigTemplate, 1, strlen(kConfigTemplate), o);
            fflush(o);
            fclose(o);
        }
    } else {
        std::string content;
        char buf[2048];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
            if (content.size() + n > 65536) break;
            content.append(buf, n);
        }
        fclose(f);

        std::vector<std::string> custom;
        size_t pos = 0;
        while (pos <= content.size()) {
            size_t nl = content.find('\n', pos);
            std::string line = (nl == std::string::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
            pos = (nl == std::string::npos) ? content.size() + 1 : nl + 1;
            line = trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';') continue;
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string key = lowerStr(trim(line.substr(0, eq)));
            std::string val = trim(line.substr(eq + 1));
            if (key == "mirrors") g_mirrorsEnabled = !(val == "0" || lowerStr(val) == "false" || lowerStr(val) == "off");
            else if (key == "direct_first") g_directFirst = !(val == "0" || lowerStr(val) == "false" || lowerStr(val) == "off");
            else if (key == "github_token") { g_ghToken = val; hasTokenKey = true; }
            else if (key == "mcp_token") { mcpToken = val; mcpTokenSeen = true; }
            else if (key == "custom_mirrors" || key == "mirror") {
                size_t p = 0;
                while (p <= val.size()) {
                    size_t c = val.find_first_of(",;", p);
                    std::string one = (c == std::string::npos) ? val.substr(p) : val.substr(p, c - p);
                    one = trim(one);
                    if (!one.empty()) custom.push_back(one);
                    if (c == std::string::npos) break;
                    p = c + 1;
                }
            }
        }
        for (size_t i = 0; i < custom.size(); i++)
            addMirror(g_mirrors, custom[i], true, std::string());
    }

    // 3.5：MCP 默认安全——
    //   * 没有 mcp_token 行（首次运行 / 从 3.4 及更早升级）→ 生成并写回
    //   * 有 mcp_token 行但为空、且还是旧版配置（无 github_token 行）→ 同样生成（旧模板里的空值不是用户选择）
    //   * 新版配置里用户主动清空 → 尊重用户，不重复生成
    if (!mcpTokenSeen || (mcpToken.empty() && !hasTokenKey)) {
        std::string tok = genToken();
        if (setConfigValue(path, "mcp_token", tok)) {
            // 写回成功：mcp.cpp 启动时读到的就是新令牌
        }
    }

    for (size_t i = 0; i < sizeof(kDefaultMirrors) / sizeof(kDefaultMirrors[0]); i++)
        addMirror(g_mirrors, kDefaultMirrors[i].prefix, kDefaultMirrors[i].apiCap, kDefaultMirrors[i].name);
}

void netSetRoot(const char* root)
{
    std::string r = root ? root : "sdmc:";
    if (r.empty()) r = "sdmc:";
    if (g_root != r) {
        g_root = r;
        g_caPath.clear();
        g_cfgLoaded = false;
        g_apiProbed = false;
        g_directBadDl = g_directBadApi = false;
    }
}

void netReloadConfig()
{
    g_cfgLoaded = false;
    g_apiProbed = false;
    g_directBadDl = g_directBadApi = false;
    loadConfigOnce();
}

void netGetStatus(NetStatus* out)
{
    if (!out) return;
    loadConfigOnce();
    out->mirrorsEnabled = g_mirrorsEnabled;
    out->directFirst = g_directFirst;
    out->hasToken = !g_ghToken.empty();
    out->rateLimited = g_rateLimited;
    out->configPath = g_root + "/switch/PluginManager/config.ini";
    out->mirrorList.clear();
    for (size_t i = 0; i < g_mirrors.size(); i++) {
        if (i) out->mirrorList += ", ";
        out->mirrorList += g_mirrors[i].name;
    }
}

// ------------------------------------------------------------------ curl 基础
static const char* curlErrText(CURLcode rc)
{
    switch (rc) {
    case CURLE_COULDNT_RESOLVE_HOST: return "DNS failed";
    case CURLE_COULDNT_CONNECT:      return "connect failed";
    case CURLE_OPERATION_TIMEDOUT:   return "timeout";
    case CURLE_SSL_CONNECT_ERROR:    return "TLS handshake failed";
    case CURLE_PEER_FAILED_VERIFICATION: return "TLS verify failed (check console clock/CA)";
    case CURLE_SSL_CACERT_BADFILE:   return "TLS CA bundle unusable";
    case CURLE_PARTIAL_FILE:         return "transfer incomplete";
    case CURLE_WRITE_ERROR:          return "write failed";
    case CURLE_GOT_NOTHING:          return "empty reply";
    case CURLE_TOO_MANY_REDIRECTS:   return "too many redirects";
    case CURLE_ABORTED_BY_CALLBACK:  return "aborted";
    case CURLE_RANGE_ERROR:          return "range unsupported";
    default:                         return curl_easy_strerror(rc);
    }
}

static bool isCancelled(const NetCallbacks* cb)
{
    return cb && cb->cancelled && cb->cancelled(cb->user);
}

static bool netInitImpl()
{
    if (g_inited) return g_ok;
    g_inited = true;
    nifmInitialize(NifmServiceType_User);
    socketInitializeDefault();
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        g_ok = false;
        return false;
    }
    g_ok = true;
    return true;
}

bool netInit()
{
    loadConfigOnce();
    return netInitImpl();
}

void netExit()
{
    if (!g_inited) return;
    curl_global_cleanup();
    socketExit();
    nifmExit();
    g_inited = false;
    g_ok = false;
}

// ------------------------------------------------------------------ 探测
struct ProbeCtx {
    size_t got = 0;
    bool cap = false;
};

static size_t probeWriteCb(char* p, size_t sz, size_t n, void* ud)
{
    (void)p;
    ProbeCtx* c = (ProbeCtx*)ud;
    c->got += sz * n;
    if (c->got > 16384) { c->cap = true; return 0; }   // 防止不支持 Range 的服务器把整个文件推完
    return sz * n;
}

struct CancelCtx {
    const NetCallbacks* cb = nullptr;
};

static int cancelXferCb(void* ud, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    CancelCtx* c = (CancelCtx*)ud;
    if (isCancelled(c->cb)) return 1;
    return 0;
}

struct LocCtx {
    std::string location;
};
static size_t locHdrCb(char* buf, size_t sz, size_t n, void* ud);
static bool applyTlsOpts(CURL* h, std::string* err);
static bool isRedirectCode(long code);

// 轻量探测：Range 0-1023，3.5 秒超时，成功（200/206 且有数据）返回 true 与耗时 ms
static bool probeUrl(const std::string& url, bool api, const NetCallbacks* cb, long* msOut, std::string* why)
{
    if (isCancelled(cb)) { if (why) *why = "cancelled"; return false; }
    std::string curUrl = url;
    std::string uerr;
    if (!coreUrlAllowed(curUrl, &uerr)) { if (why) *why = "blocked url: " + uerr; return false; }
    for (int redirect = 0; ; redirect++) {
        if (isCancelled(cb)) { if (why) *why = "cancelled"; return false; }
        CURL* h = curl_easy_init();
        if (!h) { if (why) *why = "curl init failed"; return false; }

        struct curl_slist* hdrs = nullptr;
        hdrs = curl_slist_append(hdrs, (std::string("User-Agent: ") + kUA).c_str());
        if (api) hdrs = curl_slist_append(hdrs, "Accept: application/vnd.github+json");

        ProbeCtx pc;
        CancelCtx cc; cc.cb = cb;
        LocCtx lc;

        curl_easy_setopt(h, CURLOPT_URL, curUrl.c_str());
        curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
        curl_easy_setopt(h, CURLOPT_RANGE, "0-1023");
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, probeWriteCb);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &pc);
        curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, locHdrCb);
        curl_easy_setopt(h, CURLOPT_HEADERDATA, &lc);
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, cancelXferCb);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &cc);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, api ? 4000L : 3500L);
        curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT_MS, 2500L);
        if (!applyTlsOpts(h, &uerr)) {
            curl_slist_free_all(hdrs);
            curl_easy_cleanup(h);
            if (why) *why = uerr;
            return false;
        }

        CURLcode rc = curl_easy_perform(h);
        long code = 0;
        double total = 0;
        curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
        curl_easy_getinfo(h, CURLINFO_TOTAL_TIME, &total);
        curl_slist_free_all(hdrs);
        curl_easy_cleanup(h);

        if (isCancelled(cb) || rc == CURLE_ABORTED_BY_CALLBACK) {
            if (why) *why = "cancelled";
            return false;
        }
        if (rc == CURLE_OK && isRedirectCode(code)) {
            CoreRedirectPolicy pol = coreRedirectPolicy(curUrl, lc.location, redirect, 4);
            if (!pol.allowed) {
                if (why) *why = "redirect blocked: " + pol.reason;
                return false;
            }
            curUrl = pol.nextUrl;
            continue;
        }
        // 服务器无视 Range 且数据超过 16KB 时会被我们主动截断（CURLE_WRITE_ERROR），仍视为可用
        bool codeOk = (code == 200 || code == 206);
        bool rcOk = (rc == CURLE_OK) || (pc.cap && rc == CURLE_WRITE_ERROR);
        if (rcOk && codeOk && pc.got > 0) {
            if (msOut) *msOut = (long)(total * 1000.0 + 0.5);
            return true;
        }
        if (why) {
            if (code != 0 && !codeOk) {
                char b[64];
                snprintf(b, sizeof(b), "HTTP %ld", code);
                *why = b;
            } else if (rc != CURLE_OK) {
                char b[128];
                snprintf(b, sizeof(b), "%s (curl %d)", curlErrText(rc), (int)rc);
                *why = b;
            } else {
                *why = "empty reply";
            }
        }
        return false;
    }
}

// 3.6：把内置根证书写到 SD 上的固定路径，供 libcurl/mbedTLS 做 CA 校验。
// 写盘失败时返回 false（调用方必须失败关闭，绝不降级为关闭校验）。
static bool ensureCaBundle(std::string* pathOut, std::string* err)
{
    if (!kRootCaPem || !kRootCaPem[0]) {
        if (err) *err = "embedded CA bundle missing";
        return false;
    }
    if (!g_caPath.empty()) {
        if (pathOut) *pathOut = g_caPath;
        return true;
    }
    std::string dir = g_root + "/switch/PluginManager";
    mkdirP(g_root + "/switch");
    mkdirP(dir);
    std::string path = dir + "/ca_bundle.pem";
    // 已有内容一致则复用，避免每次启动重写
    size_t pemLen = strlen(kRootCaPem);
    bool same = false;
    FILE* rf = fopen(path.c_str(), "rb");
    if (rf) {
        fseek(rf, 0, SEEK_END);
        long sz = ftell(rf);
        if (sz == (long)pemLen) {
            fseek(rf, 0, SEEK_SET);
            std::string cur;
            cur.resize(pemLen);
            if (fread(&cur[0], 1, pemLen, rf) == pemLen && cur == std::string(kRootCaPem, pemLen)) same = true;
        }
        fclose(rf);
    }
    if (!same) {
        std::string tmp = path + ".pmtmp";
        FILE* o = fopen(tmp.c_str(), "wb");
        if (!o) {
            if (err) *err = "CA bundle write failed (storage read-only/full?)";
            return false;
        }
        size_t wr = fwrite(kRootCaPem, 1, pemLen, o);
        bool ok = (wr == pemLen) && fflush(o) == 0 && fclose(o) == 0;
        if (!ok) {
            remove(tmp.c_str());
            if (err) *err = "CA bundle write failed";
            return false;
        }
        if (rename(tmp.c_str(), path.c_str()) != 0) {
            // FAT 覆盖语义：目标存在时先删再 rename（tmp 完整写入后再替换）
            remove(path.c_str());
            if (rename(tmp.c_str(), path.c_str()) != 0) {
                remove(tmp.c_str());
                if (err) *err = "CA bundle install failed";
                return false;
            }
        }
    }
    g_caPath = path;
    if (pathOut) *pathOut = g_caPath;
    return true;
}

// 统一 HTTPS 校验与手动重定向设置：启用 CA 校验、禁止 libcurl 自动跟随重定向
static bool applyTlsOpts(CURL* h, std::string* err)
{
    std::string ca;
    if (!ensureCaBundle(&ca, err)) return false;
    curl_easy_setopt(h, CURLOPT_CAINFO, ca.c_str());
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    return true;
}

static bool isRedirectCode(long code)
{
    return code == 301 || code == 302 || code == 303 || code == 307 || code == 308;
}

static size_t locHdrCb(char* buf, size_t sz, size_t n, void* ud)
{
    LocCtx* lc = (LocCtx*)ud;
    size_t len = sz * n;
    std::string line(buf, len);
    std::string low = lowerStr(line);
    if (low.compare(0, 9, "location:") == 0) {
        std::string v = trim(line.substr(9));
        if (!v.empty()) lc->location = v;
    }
    return len;
}

// ------------------------------------------------------------------ 候选与排序
struct Cand {
    int mirrorIdx = -1;     // -1 = 直连
    std::string name;       // "direct" 或镜像主机名
    std::string url;
    long latencyMs = -1;
    bool probeOk = false;
};

static std::vector<Cand> buildCandidates(const std::string& orig, bool api)
{
    std::vector<Cand> out;
    Cand d;
    d.mirrorIdx = -1;
    d.name = "direct";
    d.url = orig;
    if (coreUrlAllowed(orig)) out.push_back(d);

    if (!g_mirrorsEnabled) return out;
    bool githubTarget = (orig.find("github.com/") != std::string::npos) ||
                        (orig.find("githubusercontent.com/") != std::string::npos);
    if (!api && !githubTarget) return out;

    for (size_t i = 0; i < g_mirrors.size(); i++) {
        if (api && !g_mirrors[i].apiCap) continue;
        Cand c;
        c.mirrorIdx = (int)i;
        c.name = g_mirrors[i].name;
        c.url = g_mirrors[i].prefix + orig;
        if (coreUrlAllowed(c.url)) out.push_back(c);
    }
    return out;
}

// 探测所有候选并按可用/延迟排序；直连优先配置决定直连位置
static void rankCandidates(std::vector<Cand>& cands, bool api, const NetCallbacks* cb, bool doProbe)
{
    Cand direct;
    bool hasDirect = false;
    std::vector<Cand> mirrors;

    for (size_t i = 0; i < cands.size(); i++) {
        Cand c = cands[i];
        if (c.mirrorIdx < 0) {
            direct = c;
            hasDirect = true;
            direct.probeOk = !(api ? g_directBadApi : g_directBadDl);
            if (doProbe && direct.probeOk) {
                long ms = -1;
                std::string why;
                if (probeUrl(c.url, api, cb, &ms, &why)) {
                    direct.probeOk = true;
                    direct.latencyMs = ms;
                } else {
                    direct.probeOk = false;
                    direct.latencyMs = -1;
                    if (api) g_directBadApi = true; else g_directBadDl = true;
                    if (why == "cancelled") { cb = nullptr; }
                }
            }
            continue;
        }
        MirrorDef& md = g_mirrors[c.mirrorIdx];
        int bad = api ? md.badApi : md.badDl;
        long lat = api ? md.latencyApi : md.latencyDl;
        c.probeOk = (bad == 0) && (lat >= 0 || !doProbe);
        c.latencyMs = lat;
        if (doProbe && bad == 0) {
            long ms = -1;
            std::string why;
            if (probeUrl(c.url, api, cb, &ms, &why)) {
                c.probeOk = true;
                c.latencyMs = ms;
                if (api) md.latencyApi = ms; else md.latencyDl = ms;
            } else {
                c.probeOk = false;
                c.latencyMs = -1;
                if (api) md.badApi++; else md.badDl++;
            }
        }
        mirrors.push_back(c);
    }

    std::sort(mirrors.begin(), mirrors.end(), [](const Cand& a, const Cand& b) {
        if (a.probeOk != b.probeOk) return a.probeOk > b.probeOk;
        long la = a.latencyMs < 0 ? 999999 : a.latencyMs;
        long lb = b.latencyMs < 0 ? 999999 : b.latencyMs;
        if (la != lb) return la < lb;
        return a.name < b.name;
    });

    std::vector<Cand> out;
    bool directFirst = g_directFirst;
    if (hasDirect && direct.probeOk) {
        if (directFirst) { out.push_back(direct); for (auto& m : mirrors) out.push_back(m); }
        else { for (auto& m : mirrors) out.push_back(m); out.push_back(direct); }
    } else {
        // 直连探测失败：放到最后作为兜底
        for (auto& m : mirrors) out.push_back(m);
        if (hasDirect) out.push_back(direct);
    }
    cands = out;
}

// ------------------------------------------------------------------ API 拉取
static size_t writeBodyCb(char* p, size_t sz, size_t n, void* ud)
{
    std::string* s = (std::string*)ud;
    size_t len = sz * n;
    if (s->size() + len > 4u * 1024u * 1024u) return 0;   // 防御异常大响应
    s->append(p, len);
    return len;
}

struct ApiHdrCtx {
    std::string etag;
    std::string location;
};

static size_t apiHdrCb(char* buf, size_t sz, size_t n, void* ud)
{
    ApiHdrCtx* hc = (ApiHdrCtx*)ud;
    size_t len = sz * n;
    std::string line(buf, len);
    std::string low = lowerStr(line);
    if (low.compare(0, 5, "etag:") == 0) {
        std::string v = trim(line.substr(5));
        // 去掉引号与 W/ 前缀，保留原样用于 If-None-Match
        if (!v.empty()) hc->etag = v;
    } else if (low.compare(0, 9, "location:") == 0) {
        std::string v = trim(line.substr(9));
        if (!v.empty()) hc->location = v;
    }
    return len;
}

static bool httpGetOnce(const std::string& url, std::string* body,
                        long* statusOut, std::string* err, const NetCallbacks* cb,
                        bool direct, const char* etagIn = nullptr, std::string* etagOut = nullptr)
{
    body->clear();
    *statusOut = 0;
    if (etagOut) etagOut->clear();
    if (isCancelled(cb)) { if (err) *err = "cancelled"; return false; }
    std::string curUrl = url;
    bool sendAuth = direct && !g_ghToken.empty();
    std::string uerr;
    if (!coreUrlAllowed(curUrl, &uerr)) { if (err) *err = "blocked url: " + uerr; return false; }
    for (int redirect = 0; ; redirect++) {
        if (isCancelled(cb)) { if (err) *err = "cancelled"; return false; }
        CURL* h = curl_easy_init();
        if (!h) { if (err) *err = "curl init failed"; return false; }

        struct curl_slist* hdrs = nullptr;
        std::string uaHdr = std::string("User-Agent: ") + kUA;
        hdrs = curl_slist_append(hdrs, uaHdr.c_str());
        hdrs = curl_slist_append(hdrs, "Accept: application/vnd.github+json");
        // 3.5：token 只随直连请求发送，绝不发给第三方镜像；3.6：跨源重定向剥离 Authorization
        std::string authHdr;
        if (sendAuth) {
            authHdr = std::string("Authorization: Bearer ") + g_ghToken;
            hdrs = curl_slist_append(hdrs, authHdr.c_str());
        }
        std::string inmHdr;
        if (etagIn && etagIn[0]) {
            inmHdr = std::string("If-None-Match: ") + etagIn;
            hdrs = curl_slist_append(hdrs, inmHdr.c_str());
        }
        CancelCtx cc; cc.cb = cb;
        ApiHdrCtx hc;
        body->clear();

        curl_easy_setopt(h, CURLOPT_URL, curUrl.c_str());
        curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeBodyCb);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, body);
        curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, apiHdrCb);
        curl_easy_setopt(h, CURLOPT_HEADERDATA, &hc);
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, cancelXferCb);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &cc);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 12L);
        curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 6L);
        if (!applyTlsOpts(h, &uerr)) {
            curl_slist_free_all(hdrs);
            curl_easy_cleanup(h);
            if (err) *err = uerr;
            return false;
        }

        CURLcode rc = curl_easy_perform(h);
        long code = 0;
        curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
        curl_slist_free_all(hdrs);
        curl_easy_cleanup(h);
        *statusOut = code;

        if (isCancelled(cb)) { if (err) *err = "cancelled"; return false; }
        if (rc != CURLE_OK) {
            if (err) {
                char b[128];
                snprintf(b, sizeof(b), "%s (curl %d)", curlErrText(rc), (int)rc);
                *err = b;
            }
            return false;
        }
        if (isRedirectCode(code)) {
            CoreRedirectPolicy pol = coreRedirectPolicy(curUrl, hc.location, redirect, 5);
            if (!pol.allowed) {
                if (err) *err = "redirect blocked: " + pol.reason;
                return false;
            }
            if (pol.stripSensitive) {
                sendAuth = false;   // 跨源重定向：剥离 Authorization（Cookie 也不发送）
                etagIn = nullptr;   // 条件请求头不带去其它源
            }
            curUrl = pol.nextUrl;
            continue;
        }
        if (etagOut && !hc.etag.empty()) *etagOut = hc.etag;
        if (code == 304) return true;   // Not Modified：内容未变，不消耗配额
        if (code != 200) {
            if (code == 403 || code == 429) g_rateLimited = true;   // 3.5：撞限流即熔断本次刷新
            if (err) {
                char b[96];
                snprintf(b, sizeof(b), "HTTP %ld%s", code, code == 403 ? " rate limit" : "");
                *err = b;
            }
            return false;
        }
        return true;
    }
}

bool netRateLimited() { return g_rateLimited; }
void netResetRateLimit() { g_rateLimited = false; }
bool netHasGithubToken() { return !g_ghToken.empty(); }

bool netFetchLatest(const char* repo, ReleaseInfo* out, const NetCallbacks* cb,
                    const char* etagIn, std::string* etagOut, bool* notModified)
{
    if (!out) return false;
    out->ok = false;
    out->assets.clear();
    out->err.clear();
    out->source.clear();
    if (notModified) *notModified = false;
    if (etagOut) etagOut->clear();
    if (!repo || !*repo) { out->err = "empty repo"; return false; }
    loadConfigOnce();
    if (g_rateLimited) { out->err = "rate limited (skipped until next refresh)"; return false; }
    if (!netInitImpl()) { out->err = "network init failed"; return false; }

    std::string direct = std::string("https://api.github.com/repos/") + repo + "/releases/latest";
    std::vector<Cand> cands = buildCandidates(direct, true);
    rankCandidates(cands, true, cb, !g_apiProbed);
    g_apiProbed = true;

    std::string log;
    std::string body;
    for (size_t i = 0; i < cands.size(); i++) {
        const Cand& c = cands[i];
        if (cb && cb->route) cb->route(c.name.c_str(), cb->user);
        int tries = (c.mirrorIdx < 0) ? 2 : 1;
        std::string lastWhy;
        for (int t = 0; t < tries; t++) {
            if (isCancelled(cb)) { out->err = "cancelled"; return false; }
            std::string err;
            long code = 0;
            std::string etagGot;
            if (!httpGetOnce(c.url, &body, &code, &err, cb, c.mirrorIdx < 0, etagIn, &etagGot)) {
                lastWhy = err;
                if (err == "cancelled") { out->err = "cancelled"; return false; }
                if (g_rateLimited) break;
                continue;
            }
            if (code == 304) {
                // 内容未变：沿用旧数据，不消耗配额
                out->ok = true;
                out->source = c.name;
                if (etagOut) *etagOut = etagGot.empty() ? std::string(etagIn ? etagIn : "") : etagGot;
                if (notModified) *notModified = true;
                if (c.mirrorIdx >= 0) g_mirrors[c.mirrorIdx].badApi = 0;
                else g_directBadApi = false;
                return true;
            }
            ReleaseInfo tmp;
            if (ghParseRelease(body, &tmp)) {
                *out = tmp;
                out->ok = true;
                out->source = c.name;
                if (etagOut) *etagOut = etagGot;
                if (c.mirrorIdx >= 0) g_mirrors[c.mirrorIdx].badApi = 0;
                else g_directBadApi = false;
                return true;
            }
            lastWhy = tmp.err.empty() ? "parse failed" : tmp.err;
            break;
        }
        if (g_rateLimited) {
            out->err = "HTTP 403/429 rate limit";
            return false;
        }
        if (c.mirrorIdx >= 0) g_mirrors[c.mirrorIdx].badApi++;
        else g_directBadApi = true;
        if (!log.empty()) log += "; ";
        log += c.name + ": " + (lastWhy.empty() ? "failed" : lastWhy);
    }

    out->err = log.empty() ? "network failed" : ("all sources failed: " + log);
    return false;
}

// ------------------------------------------------------------------ 下载
struct DlCtx;
struct HdrCtx {
    size_t total = 0;
    long httpCode = 0;
    DlCtx* ctx = nullptr;
    std::string location;
};

struct DlCtx {
    FILE* f = nullptr;
    bool writeErr = false;
    bool cancelled = false;
    bool gotAll = false;
    size_t startOffset = 0;
    size_t bytes = 0;
    size_t total = 0;
    size_t lastCb = 0;
    long httpCode = 0;
    const NetCallbacks* cb = nullptr;
    HdrCtx* hdr = nullptr;
};

static size_t hdrCb(char* buf, size_t sz, size_t n, void* ud)
{
    HdrCtx* hc = (HdrCtx*)ud;
    size_t len = sz * n;
    std::string line(buf, len);
    std::string low = lowerStr(line);
    if (low.compare(0, 5, "http/") == 0) {
        size_t sp = line.find(' ');
        if (sp != std::string::npos) {
            long code = 0;
            size_t k = sp + 1;
            while (k < line.size() && line[k] >= '0' && line[k] <= '9') { code = code * 10 + (line[k] - '0'); k++; }
            hc->httpCode = code;
            if (hc->ctx) hc->ctx->httpCode = code;
        }
    }
    size_t p = low.find("content-range:");
    if (p != std::string::npos) {
        size_t slash = line.find('/', p);
        if (slash != std::string::npos) {
            size_t end = slash + 1;
            while (end < line.size() && (line[end] == ' ' || line[end] == '\t')) end++;
            size_t e = end;
            while (e < line.size() && line[e] >= '0' && line[e] <= '9') e++;
            if (e > end) {
                unsigned long long v = 0;
                for (size_t k = end; k < e && v < 0xFFFFFFFFULL; k++) v = v * 10 + (unsigned long long)(line[k] - '0');
                if (v > 0) hc->total = (size_t)v;
            }
        }
    }
    if (low.compare(0, 9, "location:") == 0) {
        std::string v = trim(line.substr(9));
        if (!v.empty()) hc->location = v;
    }
    return len;
}

static size_t dlWriteCb(char* p, size_t sz, size_t n, void* ud)
{
    DlCtx* c = (DlCtx*)ud;
    size_t len = sz * n;
    if (c->httpCode >= 300) return len;   // 丢弃重定向/错误页正文，避免污染 .part
    if (c->f) {
        if (fwrite(p, 1, len, c->f) != len) {
            c->writeErr = true;
            return 0;
        }
    }
    c->bytes += len;
    return len;
}

static int dlXferCb(void* ud, curl_off_t dltotal, curl_off_t dlnow, curl_off_t, curl_off_t)
{
    DlCtx* c = (DlCtx*)ud;
    if (c->cb && c->cb->cancelled && c->cb->cancelled(c->cb->user)) {
        c->cancelled = true;
        return 1;
    }
    if (c->total == 0) {
        if (dltotal > 0) c->total = c->startOffset + (size_t)dltotal;
        else if (c->startOffset > 0) c->total = 0;
    }
    size_t now = c->startOffset + (size_t)(dlnow > 0 ? dlnow : 0);
    size_t tot = c->total;
    if (tot > 0 && now > tot) now = tot;
    if (c->cb && c->cb->progress) {
        if (now >= c->lastCb + 65536 || (tot > 0 && now >= tot && c->lastCb != now)) {
            c->lastCb = now;
            if (!c->cb->progress(now, tot, c->cb->user)) {
                c->cancelled = true;
                return 1;
            }
        }
    }
    return 0;
}

static long long pathSize(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return -1;
    return (long long)st.st_size;
}

static bool moveFile(const std::string& from, const std::string& to)
{
    if (rename(from.c_str(), to.c_str()) == 0) return true;
    // FAT 上目标存在时 rename 可能失败：删掉目标再试一次，最后退回流式拷贝
    remove(to.c_str());
    if (rename(from.c_str(), to.c_str()) == 0) return true;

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
    fclose(fi);
    fclose(fo);
    if (ok) remove(from.c_str());
    return ok;
}

// 单线路下载一次；keepPart 告知调用方是否保留 .part 以便换源续传
static bool downloadOnce(const std::string& url, const std::string& part, size_t startOffset,
                         unsigned long long expectedSize, const NetCallbacks* cb,
                         std::string* err, long* codeOut, bool* cancelledOut, bool* keepPart)
{
    if (cancelledOut) *cancelledOut = false;
    if (keepPart) *keepPart = false;
    if (isCancelled(cb)) {
        if (cancelledOut) *cancelledOut = true;
        if (err) *err = "cancelled";
        return false;
    }

    std::string curUrl = url;
    std::string uerr;
    if (!coreUrlAllowed(curUrl, &uerr)) { if (err) *err = "blocked url: " + uerr; return false; }

    for (int redirect = 0; ; redirect++) {
        if (isCancelled(cb)) {
            if (cancelledOut) *cancelledOut = true;
            if (err) *err = "cancelled";
            return false;
        }
        FILE* f = fopen(part.c_str(), startOffset > 0 ? "ab" : "wb");
        if (!f) { if (err) *err = "open dest failed"; return false; }

        CURL* h = curl_easy_init();
        if (!h) { fclose(f); remove(part.c_str()); if (err) *err = "curl init failed"; return false; }

        DlCtx ctx;
        ctx.f = f;
        ctx.cb = cb;
        ctx.startOffset = startOffset;
        ctx.bytes = startOffset;
        ctx.total = expectedSize > 0 ? (size_t)expectedSize : 0;
        ctx.lastCb = startOffset;
        HdrCtx hc; hc.total = ctx.total; hc.ctx = &ctx;
        ctx.hdr = &hc;

        struct curl_slist* hdrs = nullptr;
        hdrs = curl_slist_append(hdrs, (std::string("User-Agent: ") + kUA).c_str());

        curl_easy_setopt(h, CURLOPT_URL, curUrl.c_str());
        curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, dlWriteCb);
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);
        curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, hdrCb);
        curl_easy_setopt(h, CURLOPT_HEADERDATA, &hc);
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, dlXferCb);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &ctx);
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        if (startOffset > 0) curl_easy_setopt(h, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)startOffset);
        curl_easy_setopt(h, CURLOPT_TIMEOUT, 600L);
        curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 1024L);
        curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 25L);
        if (!applyTlsOpts(h, &uerr)) {
            curl_slist_free_all(hdrs);
            curl_easy_cleanup(h);
            fclose(f);
            if (startOffset == 0) remove(part.c_str());
            if (err) *err = uerr;
            return false;
        }

        CURLcode rc = curl_easy_perform(h);
        long code = 0;
        curl_off_t clen = -1;
        curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
        curl_easy_getinfo(h, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &clen);
        curl_slist_free_all(hdrs);
        curl_easy_cleanup(h);
        if (fflush(f) != 0) ctx.writeErr = true;
        fclose(f);
        if (codeOut) *codeOut = code;

        if (ctx.total == 0 && hc.total > 0) ctx.total = hc.total;
        if (ctx.total == 0 && expectedSize > 0) ctx.total = (size_t)expectedSize;

        if (ctx.cancelled || isCancelled(cb)) {
            if (cancelledOut) *cancelledOut = true;
            remove(part.c_str());
            if (err) *err = "cancelled";
            return false;
        }

        if (rc == CURLE_OK && isRedirectCode(code)) {
            CoreRedirectPolicy pol = coreRedirectPolicy(curUrl, hc.location, redirect, 6);
            if (!pol.allowed) {
                remove(part.c_str());
                if (err) *err = "redirect blocked: " + pol.reason;
                return false;
            }
            curUrl = pol.nextUrl;
            continue;
        }

        std::string why;
        bool badData = false;
        if (rc == CURLE_RANGE_ERROR && startOffset > 0) {
            remove(part.c_str());
            if (err) *err = "range unsupported";
            return false;
        }
        if (rc != CURLE_OK) {
            char b[128];
            snprintf(b, sizeof(b), "%s (curl %d)", curlErrText(rc), (int)rc);
            why = b;
        } else if (code < 200 || code >= 300) {
            char b[64];
            snprintf(b, sizeof(b), "HTTP %ld", code);
            why = b;
        } else if (ctx.writeErr) {
            why = "write failed (SD full?)";
            badData = true;
        } else if (ctx.bytes == 0) {
            why = "empty file";
            badData = true;
        } else if (expectedSize > 0 && (unsigned long long)ctx.bytes != expectedSize) {
            char b[96];
            snprintf(b, sizeof(b), "size mismatch %zu/%llu", ctx.bytes, expectedSize);
            why = b;
            badData = (ctx.bytes > expectedSize);
        } else if (expectedSize == 0 && startOffset == 0 && clen > 0 && (curl_off_t)ctx.bytes != clen) {
            char b[96];
            snprintf(b, sizeof(b), "size mismatch %zu/%lld", ctx.bytes, (long long)clen);
            why = b;
            badData = true;
        }

        if (!why.empty()) {
            // 保留已有 .part 以便下一个镜像 Range 续传：
            // 1) 本轮网络中断但已写入新字节；2) 之前已有部分数据且本轮 HTTP 错误（未写入）
            bool keep = false;
            if (!badData && !ctx.writeErr) {
                if (rc != CURLE_OK && ctx.bytes > (size_t)startOffset) keep = true;
                else if (startOffset > 0 && rc == CURLE_OK) keep = true;
            }
            if (keep) {
                if (keepPart) *keepPart = true;
            } else {
                remove(part.c_str());
            }
            if (err) *err = why;
            return false;
        }

        if (cb && cb->progress) cb->progress(ctx.bytes, ctx.total ? ctx.total : ctx.bytes, cb->user);
        return true;
    }
}

bool netDownload(const std::string& url, const std::string& dest,
                 unsigned long long expectedSize,
                 const NetCallbacks* cb, std::string* sourceOut, std::string* err,
                 std::string* sha256Out)
{
    if (err) err->clear();
    if (sourceOut) sourceOut->clear();
    if (sha256Out) sha256Out->clear();
    loadConfigOnce();
    if (!netInitImpl()) { if (err) *err = "network init failed"; return false; }
    if (url.empty() || dest.empty()) { if (err) *err = "bad request"; return false; }
    {
        std::string uerr;
        if (!coreUrlAllowed(url, &uerr)) {
            if (err) *err = "blocked url: " + uerr;
            return false;
        }
    }

    std::string part = dest + ".part";

    std::vector<Cand> cands = buildCandidates(url, false);
    rankCandidates(cands, false, cb, true);

    std::string log;
    for (size_t i = 0; i < cands.size(); i++) {
        const Cand& c = cands[i];
        if (isCancelled(cb)) {
            remove(part.c_str());
            if (err) *err = "cancelled";
            return false;
        }
        if (cb && cb->route) cb->route(c.name.c_str(), cb->user);
        bool mirrorFailed = false;
        for (int attempt = 0; attempt < 2; attempt++) {
            long long existing = pathSize(part.c_str());
            size_t offset = (existing > 0) ? (size_t)existing : 0;
            if (expectedSize > 0 && (unsigned long long)offset > expectedSize) {
                remove(part.c_str());
                offset = 0;
            }
            if (expectedSize > 0 && offset == (size_t)expectedSize && offset > 0) {
                if (moveFile(part, dest)) {
                    if (sourceOut) *sourceOut = c.name;
                    if (sha256Out && !coreSha256File(dest, sha256Out)) {
                        remove(dest.c_str());
                        if (err) *err = "sha256 compute failed";
                        return false;
                    }
                    return true;
                }
                remove(part.c_str());
                offset = 0;
            }

            std::string e;
            long code = 0;
            bool cancelled = false;
            bool keepPart = false;
            if (downloadOnce(c.url, part, offset, expectedSize, cb, &e, &code, &cancelled, &keepPart)) {
                if (!moveFile(part, dest)) {
                    remove(part.c_str());
                    if (err) *err = "save failed";
                    return false;
                }
                if (sourceOut) *sourceOut = c.name;
                if (c.mirrorIdx >= 0) g_mirrors[c.mirrorIdx].badDl = 0;
                else g_directBadDl = false;
                if (sha256Out && !coreSha256File(dest, sha256Out)) {
                    remove(dest.c_str());
                    if (err) *err = "sha256 compute failed";
                    return false;
                }
                return true;
            }
            if (cancelled) {
                remove(part.c_str());
                if (err) *err = "cancelled";
                return false;
            }
            if (e == "range unsupported" && attempt == 0) {
                remove(part.c_str());
                continue;   // 同线路从 0 重下一次
            }
            // 记录线路错误
            if (!log.empty()) log += "; ";
            log += c.name + ": " + e;
            if (c.mirrorIdx >= 0) g_mirrors[c.mirrorIdx].badDl++;
            else g_directBadDl = true;
            mirrorFailed = true;
            break;
        }
        (void)mirrorFailed;
    }

    if (err) *err = log.empty() ? "download failed" : ("all sources failed: " + log);
    return false;
}

// ------------------------------------------------------------------ 3.6 对时工具：CA 包复用 + HTTPS Date 回退
bool netEnsureCaBundle(std::string* pathOut, std::string* err)
{
    return ensureCaBundle(pathOut, err);
}

static size_t tsDateHdrCb(char* buf, size_t sz, size_t n, void* ud)
{
    size_t len = sz * n;
    std::string* s = (std::string*)ud;
    if (s->size() < 16384) s->append(buf, len);
    return len;
}

static size_t tsDateBodyCb(char* buf, size_t sz, size_t n, void* ud)
{
    (void)buf; (void)ud;
    return sz * n;   // HEAD 无 body，仍提供回调以丢弃任何意外数据
}

bool netFetchHttpsDate(const char* url, std::string* dateHeader, std::string* err, int* curlCode)
{
    if (dateHeader) dateHeader->clear();
    if (err) err->clear();
    if (curlCode) *curlCode = 0;
    std::string uerr;
    if (!url || !coreUrlAllowed(url, &uerr) || lowerStr(url).compare(0, 8, "https://") != 0) {
        if (err) *err = "blocked url (https only)";
        return false;
    }
    CURL* h = curl_easy_init();
    if (!h) { if (err) *err = "curl init failed"; return false; }
    std::string headers;
    curl_easy_setopt(h, CURLOPT_URL, url);
    curl_easy_setopt(h, CURLOPT_NOBODY, 1L);          // HEAD：只取响应头
    curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, tsDateHdrCb);
    curl_easy_setopt(h, CURLOPT_HEADERDATA, &headers);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, tsDateBodyCb);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 8L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(h, CURLOPT_USERAGENT, kUA);
    if (!applyTlsOpts(h, &uerr)) {                   // 3.6 P0：CA/VERIFYPEER/VERIFYHOST 失败关闭
        curl_easy_cleanup(h);
        if (err) *err = uerr;
        return false;
    }
    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(h);
    if (curlCode) *curlCode = (int)rc;
    if (rc != CURLE_OK) {
        if (err) *err = curlErrText(rc);
        return false;
    }
    if (code < 200 || code >= 400) {
        if (err) *err = "bad HTTP status";
        return false;
    }
    // 大小写不敏感抓 Date: 行；解析（IMF-fixdate / RFC 850 / asctime）留给 timesync.cpp 纯函数
    size_t p = 0;
    while (p < headers.size()) {
        size_t e = headers.find('\n', p);
        if (e == std::string::npos) e = headers.size();
        std::string line = trim(headers.substr(p, e - p));
        p = e + 1;
        if (line.size() >= 6 && lowerStr(line.substr(0, 5)) == "date:") {
            std::string v = trim(line.substr(5));
            if (!v.empty()) {
                if (dateHeader) *dateHeader = v;
                return true;
            }
        }
    }
    if (err) *err = "no Date header";
    return false;
}
