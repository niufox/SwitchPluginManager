#include "core.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>

// 日期型版本号（JKSV 的 "12/02/2025"、库内兜底的 "2026-12-19"）按数字段比会得出完全错误的结论：
// 12/02/2025 会被读成 12，2026-12-19 会读成 2026，于是"明天"比"明年"大。这里先归一化成 YYYYMMDD。
static bool coreDateKey(const std::string& s, long long* key)
{
    int seg[3] = { 0, 0, 0 };
    int n = 0;
    size_t i = 0;
    bool anyDigit = false;
    while (i < s.size()) {
        if (s[i] >= '0' && s[i] <= '9') {
            int v = 0;
            size_t st = i;
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
            if (n >= 3) return false;                 // 超过三段不是日期
            if (i - st > 4) return false;             // 单段过长，不是日期
            seg[n++] = v;
            anyDigit = true;
            continue;
        }
        if (s[i] == '/' || s[i] == '-' || s[i] == '.') { i++; continue; }
        return false;                                 // 混入字母（如 1.5.5-sys-quick）不算日期
    }
    if (!anyDigit || n != 3) return false;
    int y = 0, m = 0, d = 0;
    if (seg[0] > 31) { y = seg[0]; m = seg[1]; d = seg[2]; }          // Y-M-D
    else if (seg[2] > 31) { m = seg[0]; d = seg[1]; y = seg[2]; }     // M/D/Y
    else return false;                                               // 1.0.5 这类照旧走数字段比较
    if (y < 1990 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) return false;
    if (key) *key = (long long)y * 10000 + m * 100 + d;
    return true;
}

int coreVerCmp(const std::string& a, const std::string& b)
{
    long long ka = 0, kb = 0;
    if (coreDateKey(a, &ka) && coreDateKey(b, &kb)) {
        if (ka == kb) return 0;
        return ka < kb ? -1 : 1;
    }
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

bool coreMatchFilter(bool installed, bool updatable, bool compatOk, int filter)
{
    switch (filter) {
    case REC_FILTER_OK:      return compatOk;
    case REC_FILTER_INST:    return installed;
    case REC_FILTER_UPD:     return installed && updatable;
    case REC_FILTER_NOTINST: return !installed;
    default:                 return true;
    }
}

std::string coreLower(const std::string& s)
{
    std::string out = s;
    for (size_t i = 0; i < out.size(); i++)
        if (out[i] >= 'A' && out[i] <= 'Z') out[i] = (char)(out[i] - 'A' + 'a');
    return out;
}

bool coreMatchQuery(const std::string& haystack, const std::string& q)
{
    if (q.empty()) return true;
    std::string h = coreLower(haystack);
    std::string n = coreLower(q);
    return h.find(n) != std::string::npos;
}

bool coreMatchItem(const std::string& name, const std::string& desc,
                   const std::string& key, const std::string& repo, const std::string& q)
{
    if (q.empty()) return true;
    return coreMatchQuery(name, q) || coreMatchQuery(desc, q) ||
           coreMatchQuery(key, q) || coreMatchQuery(repo, q);
}

long long coreRefreshInterval(bool rateLimited)
{
    return rateLimited ? 3600 : 21600;
}

long long coreRefreshBackoff(bool rateLimited)
{
    return rateLimited ? 900 : 300;
}

bool coreShouldAutoRefresh(long long now, long long lastUpdAt, long long lastAttemptAt,
                           bool rateLimited, bool idleOk)
{
    if (!idleOk) return false;
    if (lastUpdAt != 0 && now - lastUpdAt <= coreRefreshInterval(rateLimited)) return false;
    if (lastAttemptAt != 0 && now - lastAttemptAt <= coreRefreshBackoff(rateLimited)) return false;
    return true;
}

std::string coreFmtSize(unsigned long long b)
{
    char t[64];
    if (b < 1024ULL * 1024ULL) snprintf(t, sizeof(t), "%llu KB", b / 1024ULL);
    else snprintf(t, sizeof(t), "%.1f MB", (double)b / 1048576.0);
    return std::string(t);
}

// ------------------------------------------------------------------ URL / 重定向策略
static bool isSpaceOrCtrl(char c)
{
    unsigned char u = (unsigned char)c;
    return u <= 0x20 || u == 0x7F;
}

static bool isHexChar(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool coreParseUrl(const std::string& url, CoreUrlParts* out)
{
    if (!out) return false;
    *out = CoreUrlParts();
    if (url.empty() || url.size() > 4096) return false;
    for (size_t i = 0; i < url.size(); i++)
        if (isSpaceOrCtrl(url[i])) return false;

    size_t sp = url.find("://");
    if (sp == std::string::npos || sp == 0) return false;
    std::string scheme = coreLower(url.substr(0, sp));
    if (scheme != "http" && scheme != "https") return false;

    std::string rest = url.substr(sp + 3);
    if (rest.empty()) return false;
    size_t ae = rest.find_first_of("/?#");
    std::string auth = (ae == std::string::npos) ? rest : rest.substr(0, ae);
    if (auth.empty()) return false;
    if (auth.find('@') != std::string::npos) return false;   // 拒绝 userinfo，避免 host 混淆

    std::string host;
    int port = 0;
    if (auth[0] == '[') {
        size_t rb = auth.find(']');
        if (rb == std::string::npos || rb <= 1) return false;
        host = auth.substr(1, rb - 1);
        if (rb + 1 < auth.size()) {
            if (auth[rb + 1] != ':') return false;
            std::string ps = auth.substr(rb + 2);
            if (ps.empty() || ps.size() > 5) return false;
            for (size_t i = 0; i < ps.size(); i++)
                if (ps[i] < '0' || ps[i] > '9') return false;
            port = atoi(ps.c_str());
        }
    } else {
        size_t cp = auth.rfind(':');
        if (cp != std::string::npos) {
            if (auth.find(':') != cp) return false;   // 非 IPv6 的多个冒号非法
            host = auth.substr(0, cp);
            std::string ps = auth.substr(cp + 1);
            if (ps.empty() || ps.size() > 5) return false;
            for (size_t i = 0; i < ps.size(); i++)
                if (ps[i] < '0' || ps[i] > '9') return false;
            port = atoi(ps.c_str());
        } else {
            host = auth;
        }
    }
    if (host.empty()) return false;
    for (size_t i = 0; i < host.size(); i++) {
        char c = host[i];
        if (isSpaceOrCtrl(c)) return false;
        if (c == '/' || c == '\\' || c == '?' || c == '#') return false;
    }
    if (port != 0 && (port < 1 || port > 65535)) return false;
    if (port == 0) port = (scheme == "https") ? 443 : 80;

    out->scheme = scheme;
    out->host = coreLower(host);
    out->port = port;
    out->path = (ae == std::string::npos) ? std::string("/") : rest.substr(ae);
    out->valid = true;
    return true;
}

bool coreUrlAllowed(const std::string& url, std::string* reason)
{
    CoreUrlParts p;
    if (coreParseUrl(url, &p)) return true;
    if (reason) {
        if (url.find("://") == std::string::npos) *reason = "missing scheme";
        else {
            std::string s = coreLower(url.substr(0, url.find("://")));
            if (s != "http" && s != "https") *reason = "only http/https allowed";
            else *reason = "invalid url";
        }
    }
    return false;
}

bool coreSameOrigin(const CoreUrlParts& a, const CoreUrlParts& b)
{
    return a.valid && b.valid && a.scheme == b.scheme && a.host == b.host && a.port == b.port;
}

static std::string originOf(const CoreUrlParts& p)
{
    std::string o = p.scheme + "://" + p.host;
    if (!((p.scheme == "http" && p.port == 80) || (p.scheme == "https" && p.port == 443)))
        o += ":" + std::to_string(p.port);
    return o;
}

static std::string normalizePath(const std::string& in)
{
    // 处理 . / .. 段，不允许逃出根
    std::string path = in;
    std::string q;
    size_t qp = path.find('?');
    if (qp != std::string::npos) { q = path.substr(qp); path = path.substr(0, qp); }
    std::string frag;
    size_t fp = q.find('#');
    if (fp != std::string::npos) { frag = q.substr(fp); q = q.substr(0, fp); }
    (void)frag;
    bool trailingSlash = !path.empty() && path[path.size() - 1] == '/';
    std::string out;
    size_t start = 0;
    while (start <= path.size()) {
        size_t sl = path.find('/', start);
        std::string seg = (sl == std::string::npos) ? path.substr(start) : path.substr(start, sl - start);
        if (seg == "..") {
            size_t p = out.find_last_of('/');
            if (p == std::string::npos) out.clear();
            else out = out.substr(0, p);
        } else if (!seg.empty() && seg != ".") {
            out += "/" + seg;
        }
        if (sl == std::string::npos) break;
        start = sl + 1;
    }
    if (out.empty()) out = "/";
    if (trailingSlash && out[out.size() - 1] != '/') out += "/";
    return out + q;
}

std::string coreResolveUrl(const std::string& baseUrl, const std::string& locationIn)
{
    std::string loc = locationIn;
    size_t a = 0, b = loc.size();
    while (a < b && (loc[a] == ' ' || loc[a] == '\t' || loc[a] == '\r' || loc[a] == '\n')) a++;
    while (b > a && (loc[b - 1] == ' ' || loc[b - 1] == '\t' || loc[b - 1] == '\r' || loc[b - 1] == '\n')) b--;
    loc = loc.substr(a, b - a);
    if (loc.empty()) return std::string();
    for (size_t i = 0; i < loc.size(); i++)
        if (isSpaceOrCtrl(loc[i])) return std::string();

    CoreUrlParts base;
    if (!coreParseUrl(baseUrl, &base)) return std::string();

    // 任何带其它 scheme 的绝对 URI（file:、ftp:、javascript: 等）直接拒绝
    {
        size_t colon = loc.find(':');
        if (colon != std::string::npos && colon > 0) {
            size_t stop = loc.find_first_of("/?#");
            if (stop == std::string::npos || colon < stop) {
                bool schemeLike = true;
                for (size_t i = 0; i < colon; i++) {
                    char c = loc[i];
                    bool okc = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                               (i > 0 && ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'));
                    if (!okc) { schemeLike = false; break; }
                }
                if (schemeLike) {
                    std::string s = coreLower(loc.substr(0, colon));
                    if (s != "http" && s != "https") return std::string();
                }
            }
        }
    }

    std::string out;
    if (loc.compare(0, 7, "http://") == 0 || loc.compare(0, 8, "https://") == 0) {
        out = loc;
    } else if (loc.compare(0, 2, "//") == 0) {
        out = base.scheme + ":" + loc;
    } else {
        std::string origin = originOf(base);
        if (loc[0] == '/') {
            out = origin + normalizePath(loc);
        } else {
            std::string p = base.path;
            size_t qp = p.find_first_of("?#");
            if (qp != std::string::npos) p = p.substr(0, qp);
            if (loc[0] == '?') {
                out = origin + p + loc;
            } else {
                size_t sl = p.find_last_of('/');
                std::string dir = (sl == std::string::npos) ? std::string("/") : p.substr(0, sl + 1);
                if (dir.empty()) dir = "/";
                out = origin + normalizePath(dir + loc);
            }
        }
    }
    // 去掉 fragment
    size_t fp = out.find('#');
    if (fp != std::string::npos) out = out.substr(0, fp);
    CoreUrlParts chk;
    if (!coreParseUrl(out, &chk)) return std::string();
    return out;
}

CoreRedirectPolicy coreRedirectPolicy(const std::string& fromUrl, const std::string& location,
                                      int redirectCount, int maxRedirects)
{
    CoreRedirectPolicy p;
    p.stripSensitive = true;
    if (redirectCount < 0 || maxRedirects < 0 || redirectCount >= maxRedirects) {
        p.reason = "too many redirects";
        return p;
    }
    if (location.empty()) {
        p.reason = "redirect without location";
        return p;
    }
    std::string next = coreResolveUrl(fromUrl, location);
    if (next.empty()) {
        p.reason = "invalid redirect url (only http/https)";
        return p;
    }
    CoreUrlParts from, to;
    if (!coreParseUrl(fromUrl, &from) || !coreParseUrl(next, &to)) {
        p.reason = "invalid redirect url (only http/https)";
        return p;
    }
    if (from.scheme == "https" && to.scheme == "http") {
        p.reason = "https -> http downgrade blocked";
        return p;
    }
    p.allowed = true;
    p.stripSensitive = !coreSameOrigin(from, to);
    p.nextUrl = next;
    return p;
}

bool coreSafeAssetName(const std::string& name)
{
    if (name.empty() || name.size() > 255) return false;
    if (name == "." || name == "..") return false;
    if (name[0] == ' ') return false;
    for (size_t i = 0; i < name.size(); i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7F) return false;
        if (c == '/' || c == '\\' || c == ':') return false;
    }
    if (name.find("..") != std::string::npos) return false;
    return true;
}

// ------------------------------------------------------------------ SHA-256
static const uint32_t kShaK[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static void sha256Transform(CoreSha256* c, const uint8_t* block)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3];
    uint32_t e = c->h[4], f = c->h[5], g = c->h[6], hh = c->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + kShaK[i] + w[i];
        uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & cc) ^ (b & cc);
        uint32_t t2 = S0 + maj;
        hh = g; g = f; f = e; e = d + t1;
        d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d;
    c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += hh;
}

void coreSha256Init(CoreSha256* c)
{
    if (!c) return;
    c->h[0] = 0x6a09e667u; c->h[1] = 0xbb67ae85u; c->h[2] = 0x3c6ef372u; c->h[3] = 0xa54ff53au;
    c->h[4] = 0x510e527fu; c->h[5] = 0x9b05688cu; c->h[6] = 0x1f83d9abu; c->h[7] = 0x5be0cd19u;
    c->bitlen = 0;
    c->buflen = 0;
}

void coreSha256Update(CoreSha256* c, const void* data, size_t len)
{
    if (!c) return;
    const uint8_t* p = (const uint8_t*)data;
    c->bitlen += (uint64_t)len * 8ULL;
    while (len > 0) {
        size_t space = 64 - c->buflen;
        size_t take = len < space ? len : space;
        if (take > 0) memcpy(c->buf + c->buflen, p, take);
        c->buflen += take;
        p += take;
        len -= take;
        if (c->buflen == 64) {
            sha256Transform(c, c->buf);
            c->buflen = 0;
        }
    }
}

void coreSha256Final(CoreSha256* c, uint8_t out[32])
{
    if (!c || !out) return;
    uint64_t bits = c->bitlen;
    c->buf[c->buflen++] = 0x80;
    if (c->buflen > 56) {
        while (c->buflen < 64) c->buf[c->buflen++] = 0;
        sha256Transform(c, c->buf);
        c->buflen = 0;
    }
    while (c->buflen < 56) c->buf[c->buflen++] = 0;
    for (int i = 7; i >= 0; i--) c->buf[c->buflen++] = (uint8_t)((bits >> (i * 8)) & 0xFF);
    sha256Transform(c, c->buf);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = (uint8_t)((c->h[i] >> 24) & 0xFF);
        out[i * 4 + 1] = (uint8_t)((c->h[i] >> 16) & 0xFF);
        out[i * 4 + 2] = (uint8_t)((c->h[i] >> 8) & 0xFF);
        out[i * 4 + 3] = (uint8_t)(c->h[i] & 0xFF);
    }
}

std::string coreHexEncode(const uint8_t* data, size_t len)
{
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; i++) {
        out += hex[(data[i] >> 4) & 0xF];
        out += hex[data[i] & 0xF];
    }
    return out;
}

std::string coreSha256Hex(const std::string& data)
{
    CoreSha256 c;
    coreSha256Init(&c);
    coreSha256Update(&c, data.data(), data.size());
    uint8_t d[32];
    coreSha256Final(&c, d);
    return coreHexEncode(d, 32);
}

bool coreSha256File(const std::string& path, std::string* hexOut)
{
    if (hexOut) hexOut->clear();
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    CoreSha256 c;
    coreSha256Init(&c);
    unsigned char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) coreSha256Update(&c, buf, n);
    if (ferror(f)) ok = false;
    fclose(f);
    if (!ok) return false;
    uint8_t d[32];
    coreSha256Final(&c, d);
    if (hexOut) *hexOut = coreHexEncode(d, 32);
    return true;
}

bool coreIsSha256Hex(const std::string& s)
{
    if (s.size() != 64) return false;
    for (size_t i = 0; i < 64; i++) if (!isHexChar(s[i])) return false;
    return true;
}

std::string coreNormalizeSha256(const std::string& sIn)
{
    std::string s = sIn;
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    s = s.substr(a, b - a);
    if (s.size() > 7 && coreLower(s.substr(0, 7)) == "sha256:") s = s.substr(7);
    if (!coreIsSha256Hex(s)) return std::string();
    return coreLower(s);
}

bool coreExtractSha256Hex(const std::string& text, std::string* out)
{
    if (out) out->clear();
    for (size_t i = 0; i + 64 <= text.size(); i++) {
        if ((i > 0 && isHexChar(text[i - 1]))) continue;
        bool all = true;
        for (size_t k = 0; k < 64; k++) {
            if (!isHexChar(text[i + k])) { all = false; break; }
        }
        if (!all) continue;
        if (i + 64 < text.size() && isHexChar(text[i + 64])) continue;
        std::string h = coreLower(text.substr(i, 64));
        if (out) *out = h;
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ 安装结果
bool coreInstallAccepted(bool extractOk, int skipped)
{
    return extractOk && skipped == 0;
}

// ------------------------------------------------------------------ payload / reboot
static const size_t kMinPayloadBytes = 1024;

bool corePayloadSizeOk(long long size, long long maxSize)
{
    if (size < (long long)kMinPayloadBytes) return false;
    if (maxSize > 0 && size > maxSize) return false;
    return true;
}

bool corePayloadHashAllowlisted(const std::string& sha256Hex)
{
    std::string h = coreNormalizeSha256(sha256Hex);
    if (h.empty()) return false;
    static const char* const kKnown[] = {
        // 官方 CTCaer/hekate v6.5.6（含 ram8GB 变体）与 Atmosphère 1.12.3 fusee.bin
        "5d45240b30c4f47863225c09cd1ff234e28f5276ba6e9ce32d60ffd7b10bf0a5",
        "ccae5a3bd9a0baf8309e53a8fdeace694419cd77f1b75adeb2770552423e043d",
        "db98505aa13e53f84db5e32f1c5be6fe14172ac2604f2a88102da685cf565f7a",
    };
    for (size_t i = 0; i < sizeof(kKnown) / sizeof(kKnown[0]); i++)
        if (h == kKnown[i]) return true;
    return false;
}

static bool containsBytes(const unsigned char* data, size_t len, const char* needle, size_t limit)
{
    size_t nlen = strlen(needle);
    if (nlen == 0 || len < nlen) return false;
    size_t end = len;
    if (limit > 0 && end > limit) end = limit;
    if (end > len) end = len;
    for (size_t i = 0; i + nlen <= end; i++) {
        if (memcmp(data + i, needle, nlen) == 0) return true;
    }
    return false;
}

CorePayloadCheck coreValidatePayload(const unsigned char* data, size_t len, size_t maxSize)
{
    CorePayloadCheck r;
    if (!data || len == 0) {
        r.tooSmall = true;
        r.err = "payload empty";
        return r;
    }
    if (len < kMinPayloadBytes) {
        r.tooSmall = true;
        r.err = "payload too small (<1024 bytes)";
        return r;
    }
    if (maxSize > 0 && len > maxSize) {
        r.tooLarge = true;
        r.err = "payload too large";
        return r;
    }
    bool any = false;
    for (size_t i = 0; i < len; i++) {
        if (data[i] != 0) { any = true; break; }
    }
    if (!any) {
        r.allZero = true;
        r.err = "payload is all zero";
        return r;
    }

    CoreSha256 c;
    coreSha256Init(&c);
    coreSha256Update(&c, data, len);
    uint8_t d[32];
    coreSha256Final(&c, d);
    std::string sha = coreHexEncode(d, 32);
    r.hashOk = corePayloadHashAllowlisted(sha);

    bool hekate = containsBytes(data, len, "ICTC", 4096);
    bool fusee = containsBytes(data, len, "Atmosphere", 0) ||
                 containsBytes(data, len, "Atmosph", 0) ||
                 containsBytes(data, len, "fusee", 0);
    if (hekate) r.kind = "hekate";
    else if (fusee) r.kind = "fusee";
    else r.kind = "unknown";
    r.magicOk = hekate || fusee;

    if (r.hashOk) {
        r.ok = true;
        return r;
    }
    if (r.magicOk) {
        r.ok = true;
        return r;
    }
    r.err = "payload is not hekate/fusee (bad magic, no known hash)";
    return r;
}

CoreRebootCheck coreRebootPrecondition(bool jobActive, bool jobThreadRunning)
{
    CoreRebootCheck r;
    if (jobActive || jobThreadRunning) {
        r.ok = false;
        r.reason = "background job is still running";
        return r;
    }
    r.ok = true;
    return r;
}
