// GitHub API 查询 + 文件下载（libcurl，mbedTLS）
#include <switch.h>
#include <curl/curl.h>

#include <cstring>
#include <cstdio>
#include <string>
#include "net.h"

static bool g_inited = false;
static bool g_ok     = false;

static size_t writeCb(char* p, size_t sz, size_t n, void* ud)
{
    std::string* s = (std::string*)ud;
    s->append(p, sz * n);
    return sz * n;
}

// 从 JSON 里取 "key":"value"
static std::string jsonStr(const std::string& js, const char* key, size_t from = 0)
{
    std::string pat = std::string("\"") + key + "\":\"";
    size_t p = js.find(pat, from);
    if (p == std::string::npos) return std::string();
    p += pat.size();
    std::string out;
    while (p < js.size() && js[p] != '"') {
        if (js[p] == '\\' && p + 1 < js.size()) {
            char c = js[p + 1];
            if (c == 'n') out += '\n';
            else if (c == 't') out += '\t';
            else out += c;
            p += 2;
            continue;
        }
        out += js[p++];
    }
    return out;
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

std::string netCleanTag(const std::string& tag)
{
    size_t i = 0;
    while (i < tag.size() && (tag[i] == 'v' || tag[i] == 'V')) i++;
    std::string s = tag.substr(i);
    std::string out;
    int dots = 0;
    for (size_t k = 0; k < s.size(); k++) {
        char c = s[k];
        if (c >= '0' && c <= '9') out += c;
        else if (c == '.' && dots < 2) { out += '.'; dots++; }
        else break;
    }
    while (!out.empty() && out[out.size() - 1] == '.') out.erase(out.size() - 1);
    return out;
}

bool netFetchLatest(const char* repo, ReleaseInfo* out)
{
    if (!out) return false;
    out->ok = false;
    out->assets.clear();
    if (!repo || !*repo) return false;
    if (!netInit()) return false;

    CURL* h = curl_easy_init();
    if (!h) return false;

    std::string url = std::string("https://api.github.com/repos/") + repo + "/releases/latest";
    std::string buf;

    struct curl_slist* hdrs = nullptr;
    hdrs = curl_slist_append(hdrs, "User-Agent: PluginManager-Switch/3.0");
    hdrs = curl_slist_append(hdrs, "Accept: application/vnd.github+json");

    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);

    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);

    if (rc != CURLE_OK || code != 200 || buf.empty()) return false;

    out->tag  = netCleanTag(jsonStr(buf, "tag_name"));
    out->date = jsonStr(buf, "published_at");
    if (out->date.size() >= 10) out->date = out->date.substr(0, 10);
    out->url  = jsonStr(buf, "html_url");
    out->body = jsonStr(buf, "body");
    if (out->body.size() > 400) out->body = out->body.substr(0, 400);

    // 资产列表：只取 browser_download_url，文件名从 URL 末尾截
    size_t p = 0;
    for (int guard = 0; guard < 40; guard++) {
        std::string u = jsonStr(buf, "browser_download_url", p);
        if (u.empty()) break;
        size_t q = buf.find("\"browser_download_url\":\"" + u + "\"", p);
        p = (q == std::string::npos) ? buf.size() : q + 1;
        AssetInfo a;
        a.url = u;
        size_t sl = u.find_last_of('/');
        a.name = (sl == std::string::npos) ? u : u.substr(sl + 1);
        out->assets.push_back(a);
    }

    out->ok = !out->tag.empty();
    return out->ok;
}

// ------------------------------------------------------------------ 下载
struct DlCtx {
    FILE* f;
    NetProgressFn cb;
    size_t now;
    size_t lastCb;
};

static size_t dlWriteCb(char* p, size_t sz, size_t n, void* ud)
{
    DlCtx* c = (DlCtx*)ud;
    size_t len = sz * n;
    if (c->f) fwrite(p, 1, len, c->f);
    c->now += len;
    if (c->cb && (c->now - c->lastCb) >= 131072) {
        c->lastCb = c->now;
        c->cb(c->now, 0);
    }
    return len;
}

bool netDownload(const std::string& url, const std::string& dest,
                 NetProgressFn cb, std::string* err)
{
    if (!netInit()) { if (err) *err = "netInit"; return false; }

    FILE* f = fopen(dest.c_str(), "wb");
    if (!f) { if (err) *err = "open"; return false; }

    CURL* h = curl_easy_init();
    if (!h) { fclose(f); if (err) *err = "curl"; return false; }

    DlCtx ctx;
    ctx.f = f;
    ctx.cb = cb;
    ctx.now = 0;
    ctx.lastCb = 0;

    struct curl_slist* hdrs = nullptr;
    hdrs = curl_slist_append(hdrs, "User-Agent: PluginManager-Switch/3.0");

    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, dlWriteCb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &ctx);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 180L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);

    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);

    fclose(f);
    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);

    if (rc != CURLE_OK || code >= 400 || ctx.now == 0) {
        remove(dest.c_str());
        if (err) {
            char b[64];
            snprintf(b, sizeof(b), "curl %d http %ld", (int)rc, code);
            *err = b;
        }
        return false;
    }
    if (cb) cb(ctx.now, ctx.now);
    return true;
}