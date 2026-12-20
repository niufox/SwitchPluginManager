// GitHub API 查询 + 文件下载（libcurl，mbedTLS）
// 3.1: 重写 JSON 解析（ghjson.cpp）、增加重试/超时/镜像回退/真实进度与可读错误
#include <switch.h>
#include <curl/curl.h>

#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include "net.h"
#include "ghjson.h"

static bool g_inited = false;
static bool g_ok     = false;

static const char* kUA = "PluginManager-Switch/3.1";
static const char* kMirrors[] = {
    "",                        // 直连优先
    "https://gh-proxy.com/",
    "https://ghfast.top/",
};

static const char* curlErrText(CURLcode rc)
{
    switch (rc) {
    case CURLE_COULDNT_RESOLVE_HOST: return "DNS failed";
    case CURLE_COULDNT_CONNECT:      return "connect failed";
    case CURLE_OPERATION_TIMEDOUT:   return "timeout";
    case CURLE_SSL_CONNECT_ERROR:    return "TLS handshake failed";
    case CURLE_PEER_FAILED_VERIFICATION: return "TLS verify failed";
    case CURLE_PARTIAL_FILE:         return "transfer incomplete";
    case CURLE_WRITE_ERROR:          return "write failed";
    case CURLE_GOT_NOTHING:          return "empty reply";
    case CURLE_TOO_MANY_REDIRECTS:   return "too many redirects";
    default:                         return curl_easy_strerror(rc);
    }
}

static std::string hostOf(const std::string& url)
{
    size_t p = url.find("://");
    size_t a = (p == std::string::npos) ? 0 : p + 3;
    size_t b = url.find('/', a);
    std::string h = (b == std::string::npos) ? url.substr(a) : url.substr(a, b - a);
    return h;
}

static size_t writeCb(char* p, size_t sz, size_t n, void* ud)
{
    std::string* s = (std::string*)ud;
    size_t len = sz * n;
    if (s->size() + len > 4u * 1024u * 1024u) return 0;   // 防御异常大响应
    s->append(p, len);
    return len;
}

bool netInit()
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

void netExit()
{
    if (!g_inited) return;
    curl_global_cleanup();
    socketExit();
    nifmExit();
    g_inited = false;
    g_ok = false;
}

static bool httpGetOnce(const std::string& url, std::string* body,
                        long* statusOut, std::string* err)
{
    body->clear();
    *statusOut = 0;
    CURL* h = curl_easy_init();
    if (!h) { if (err) *err = "curl init failed"; return false; }

    struct curl_slist* hdrs = nullptr;
    hdrs = curl_slist_append(hdrs, (std::string("User-Agent: ") + kUA).c_str());
    hdrs = curl_slist_append(hdrs, "Accept: application/vnd.github+json");

    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, body);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 6L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);

    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);
    *statusOut = code;

    if (rc != CURLE_OK) {
        if (err) {
            char b[128];
            snprintf(b, sizeof(b), "%s (curl %d)", curlErrText(rc), (int)rc);
            *err = b;
        }
        return false;
    }
    if (code != 200) {
        if (err) {
            char b[96];
            snprintf(b, sizeof(b), "HTTP %ld%s", code, code == 403 ? " rate limit" : "");
            *err = b;
        }
        return false;
    }
    return true;
}

bool netFetchLatest(const char* repo, ReleaseInfo* out)
{
    if (!out) return false;
    out->ok = false;
    out->assets.clear();
    out->err.clear();
    if (!repo || !*repo) { out->err = "empty repo"; return false; }
    if (!netInit()) { out->err = "network init failed"; return false; }

    std::string direct = std::string("https://api.github.com/repos/") + repo + "/releases/latest";
    std::string lastErr;
    std::string body;

    for (size_t m = 0; m < sizeof(kMirrors) / sizeof(kMirrors[0]); m++) {
        std::string base = direct;
        if (kMirrors[m][0]) base = std::string(kMirrors[m]) + direct;
        int tries = (m == 0) ? 2 : 1;

        for (int t = 0; t < tries; t++) {
            std::string err;
            long code = 0;
            if (!httpGetOnce(base, &body, &code, &err)) {
                lastErr = err + " @" + hostOf(base);
                continue;
            }
            ReleaseInfo tmp;
            if (ghParseRelease(body, &tmp)) {
                tmp.err.clear();
                *out = tmp;
                return true;
            }
            lastErr = tmp.err.empty() ? "parse failed" : tmp.err;
            break;   // 200 但解析失败：镜像内容相同，换下一候选意义不大，但仍尝试其他镜像
        }
    }

    out->err = lastErr.empty() ? "network failed" : lastErr;
    return false;
}

// ------------------------------------------------------------------ 下载
struct DlCtx {
    FILE* f = nullptr;
    NetProgressFn cb = nullptr;
    size_t total = 0;
    size_t lastCb = 0;
    size_t bytes = 0;
    bool writeErr = false;
};

static size_t dlWriteCb(char* p, size_t sz, size_t n, void* ud)
{
    DlCtx* c = (DlCtx*)ud;
    size_t len = sz * n;
    if (c->f) {
        if (fwrite(p, 1, len, c->f) != len) {
            c->writeErr = true;
            return 0;
        }
    }
    c->bytes += len;
    return len;
}

static int dlXferCb(void* ud, curl_off_t dltotal, curl_off_t dlnow,
                    curl_off_t, curl_off_t)
{
    DlCtx* c = (DlCtx*)ud;
    if (dltotal > 0) c->total = (size_t)dltotal;
    if (c->cb) {
        size_t now = (size_t)(dlnow > 0 ? dlnow : 0);
        if (now >= c->lastCb + 65536 || (c->total > 0 && now >= c->total)) {
            c->lastCb = now;
            c->cb(now, c->total);
        }
    }
    return 0;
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

static bool downloadOnce(const std::string& url, const std::string& part,
                         NetProgressFn cb, std::string* err)
{
    FILE* f = fopen(part.c_str(), "wb");
    if (!f) { if (err) *err = "open dest failed"; return false; }

    CURL* h = curl_easy_init();
    if (!h) { fclose(f); if (err) *err = "curl init failed"; return false; }

    DlCtx ctx;
    ctx.f = f;
    ctx.cb = cb;

    struct curl_slist* hdrs = nullptr;
    hdrs = curl_slist_append(hdrs, (std::string("User-Agent: ") + kUA).c_str());

    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, dlWriteCb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, dlXferCb);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, &ctx);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 600L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_LIMIT, 1024L);
    curl_easy_setopt(h, CURLOPT_LOW_SPEED_TIME, 25L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_MAXREDIRS, 6L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);

    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_off_t clen = -1;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_getinfo(h, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &clen);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);
    if (fflush(f) != 0) ctx.writeErr = true;
    fclose(f);

    std::string why;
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
    } else if (ctx.bytes == 0) {
        why = "empty file";
    } else if (clen > 0 && (curl_off_t)ctx.bytes != clen) {
        char b[96];
        snprintf(b, sizeof(b), "size mismatch %zu/%lld", ctx.bytes, (long long)clen);
        why = b;
    } else if (ctx.total > 0 && ctx.bytes < ctx.total) {
        why = "transfer incomplete";
    }

    if (!why.empty()) {
        remove(part.c_str());
        if (err) *err = why;
        return false;
    }
    if (cb) cb(ctx.bytes, ctx.total ? ctx.total : ctx.bytes);
    return true;
}

bool netDownload(const std::string& url, const std::string& dest,
                 NetProgressFn cb, std::string* err)
{
    if (err) err->clear();
    if (!netInit()) { if (err) *err = "network init failed"; return false; }
    if (url.empty() || dest.empty()) { if (err) *err = "bad request"; return false; }

    std::string part = dest + ".part";
    std::string lastErr;

    for (size_t m = 0; m < sizeof(kMirrors) / sizeof(kMirrors[0]); m++) {
        std::string u = url;
        if (kMirrors[m][0]) u = std::string(kMirrors[m]) + url;
        std::string e;
        if (downloadOnce(u, part, cb, &e)) {
            if (!moveFile(part, dest)) {
                remove(part.c_str());
                if (err) *err = "save failed";
                return false;
            }
            return true;
        }
        lastErr = e + " @" + hostOf(u);
        if (u == url && m == 0) {
            // 直连失败，继续尝试镜像
        }
    }

    if (err) *err = lastErr.empty() ? "download failed" : lastErr;
    return false;
}