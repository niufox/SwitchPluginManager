// GitHub API 查询（libcurl + mbedTLS，离线时自动降级）
#include <switch.h>
#include <curl/curl.h>

#include <cstring>
#include <cstdio>
#include "net.h"

static bool g_inited = false;
static bool g_ok     = false;

static size_t writeCb(char* p, size_t sz, size_t n, void* ud)
{
    std::string* s = (std::string*)ud;
    s->append(p, sz * n);
    return sz * n;
}

// 从 JSON 里取 "key":"value"（GitHub 返回结构简单，够用）
static std::string jsonStr(const std::string& js, const char* key)
{
    std::string pat = std::string("\"") + key + "\":\"";
    size_t p = js.find(pat);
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
    // 只保留前 3 段数字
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
    if (!repo || !*repo) return false;
    if (!netInit()) return false;

    CURL* h = curl_easy_init();
    if (!h) return false;

    std::string url = std::string("https://api.github.com/repos/") + repo + "/releases/latest";
    std::string buf;

    struct curl_slist* hdrs = nullptr;
    hdrs = curl_slist_append(hdrs, "User-Agent: PluginManager-Switch/2.0");
    hdrs = curl_slist_append(hdrs, "Accept: application/vnd.github+json");

    curl_easy_setopt(h, CURLOPT_URL, url.c_str());
    curl_easy_setopt(h, CURLOPT_HTTPHEADER, hdrs);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, writeCb);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &buf);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 12L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);

    CURLcode rc = curl_easy_perform(h);
    long code = 0;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &code);

    if (rc == CURLE_OK && code == 200 && !buf.empty()) {
        out->tag  = netCleanTag(jsonStr(buf, "tag_name"));
        out->date = jsonStr(buf, "published_at");
        if (out->date.size() >= 10) out->date = out->date.substr(0, 10);
        out->url  = jsonStr(buf, "html_url");
        out->body = jsonStr(buf, "body");
        if (out->body.size() > 400) out->body = out->body.substr(0, 400);
        out->ok   = !out->tag.empty();
    }

    curl_slist_free_all(hdrs);
    curl_easy_cleanup(h);
    return out->ok;
}
