// GitHub Release JSON 解析（无依赖，可宿主单测）
#include "ghjson.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace {

struct JVal {
    enum Type { NUL, BOO, NUM, STR, ARR, OBJ } type = NUL;
    std::string str;
    unsigned long long num = 0;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;

    const JVal* find(const char* k) const
    {
        for (size_t i = 0; i < obj.size(); i++)
            if (obj[i].first == k) return &obj[i].second;
        return nullptr;
    }
};

struct Parser {
    const std::string& s;
    size_t p = 0;
    int depth = 0;
    bool err = false;

    explicit Parser(const std::string& src) : s(src) {}

    void ws()
    {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++;
    }

    static int hex4(const std::string& t, size_t at, uint32_t* out)
    {
        if (at + 4 > t.size()) return 0;
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            char c = t[at + i];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
            else return 0;
        }
        *out = v;
        return 1;
    }

    static void utf8(std::string& o, uint32_t cp)
    {
        if (cp < 0x80) o += (char)cp;
        else if (cp < 0x800) {
            o += (char)(0xC0 | (cp >> 6));
            o += (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            o += (char)(0xE0 | (cp >> 12));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        } else {
            o += (char)(0xF0 | (cp >> 18));
            o += (char)(0x80 | ((cp >> 12) & 0x3F));
            o += (char)(0x80 | ((cp >> 6) & 0x3F));
            o += (char)(0x80 | (cp & 0x3F));
        }
    }

    bool parseString(std::string& out)
    {
        if (p >= s.size() || s[p] != '"') { err = true; return false; }
        p++;
        out.clear();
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
                if (!hex4(s, p, &cp)) { err = true; return false; }
                p += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (p + 6 <= s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                        uint32_t lo = 0;
                        if (hex4(s, p + 2, &lo) && lo >= 0xDC00 && lo <= 0xDFFF) {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                            p += 6;
                        }
                    }
                }
                if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
                utf8(out, cp);
                break;
            }
            default: err = true; return false;
            }
        }
        err = true;
        return false;
    }

    bool parseNumber(JVal& v)
    {
        size_t q = p;
        if (p < s.size() && (s[p] == '-' || s[p] == '+')) p++;
        while (p < s.size() && ((s[p] >= '0' && s[p] <= '9') || s[p] == '.' || s[p] == 'e' || s[p] == 'E' ||
                                s[p] == '+' || s[p] == '-')) p++;
        if (p == q) { err = true; return false; }
        // 整数部分（资产 size 是整数；足够用）
        unsigned long long n = 0;
        size_t k = q;
        if (k < p && (s[k] == '-' || s[k] == '+')) k++;
        for (; k < p && s[k] >= '0' && s[k] <= '9'; k++) {
            if (n < 0xFFFFFFFFFFFFFFFFULL / 10ULL) n = n * 10ULL + (unsigned long long)(s[k] - '0');
        }
        v.num = n;
        return true;
    }

    bool parse(JVal& v)
    {
        if (err) return false;
        if (++depth > 64) { err = true; return false; }
        ws();
        if (p >= s.size()) { err = true; return false; }
        char c = s[p];
        bool ok = false;
        if (c == '"') {
            v.type = JVal::STR;
            ok = parseString(v.str);
        } else if (c == '{') {
            v.type = JVal::OBJ;
            p++;
            ws();
            if (p < s.size() && s[p] == '}') { p++; ok = true; }
            else {
                ok = true;
                while (ok) {
                    ws();
                    std::string key;
                    if (!parseString(key)) { ok = false; break; }
                    ws();
                    if (p >= s.size() || s[p] != ':') { err = true; ok = false; break; }
                    p++;
                    JVal child;
                    if (!parse(child)) { ok = false; break; }
                    v.obj.push_back(std::make_pair(key, std::move(child)));
                    ws();
                    if (p < s.size() && s[p] == ',') { p++; continue; }
                    if (p < s.size() && s[p] == '}') { p++; break; }
                    err = true; ok = false;
                }
            }
        } else if (c == '[') {
            v.type = JVal::ARR;
            p++;
            ws();
            if (p < s.size() && s[p] == ']') { p++; ok = true; }
            else {
                ok = true;
                while (ok) {
                    JVal child;
                    if (!parse(child)) { ok = false; break; }
                    v.arr.push_back(std::move(child));
                    ws();
                    if (p < s.size() && s[p] == ',') { p++; continue; }
                    if (p < s.size() && s[p] == ']') { p++; break; }
                    err = true; ok = false;
                }
            }
        } else if (c == 't' && s.compare(p, 4, "true") == 0) {
            v.type = JVal::BOO; p += 4; ok = true;
        } else if (c == 'f' && s.compare(p, 5, "false") == 0) {
            v.type = JVal::BOO; p += 5; ok = true;
        } else if (c == 'n' && s.compare(p, 4, "null") == 0) {
            v.type = JVal::NUL; p += 4; ok = true;
        } else {
            v.type = JVal::NUM;
            ok = parseNumber(v);
        }
        depth--;
        if (!ok) err = true;
        return ok;
    }
};

std::string getStr(const JVal* v)
{
    return (v && v->type == JVal::STR) ? v->str : std::string();
}

std::string truncUtf8(const std::string& s, size_t maxBytes)
{
    if (s.size() <= maxBytes) return s;
    size_t n = maxBytes;
    while (n > 0 && (((unsigned char)s[n]) & 0xC0) == 0x80) n--;
    return s.substr(0, n);
}

} // namespace

std::string netCleanTag(const std::string& tag)
{
    // 跳过 v/V 或 release- 等前缀，从第一个数字开始取 x.y.z(.w)
    size_t i = 0;
    while (i < tag.size() && !(tag[i] >= '0' && tag[i] <= '9')) i++;
    std::string out;
    int dots = 0;
    for (size_t k = i; k < tag.size(); k++) {
        char c = tag[k];
        if (c >= '0' && c <= '9') out += c;
        else if (c == '.' && dots < 3) { out += '.'; dots++; }
        else break;
    }
    while (!out.empty() && out[out.size() - 1] == '.') out.erase(out.size() - 1);
    return out;
}

bool ghParseRelease(const std::string& js, ReleaseInfo* out)
{
    if (!out) return false;
    out->ok = false;
    out->assets.clear();
    out->err.clear();
    if (js.empty()) { out->err = "empty response"; return false; }

    JVal root;
    Parser ps(js);
    if (!ps.parse(root) || ps.err || root.type != JVal::OBJ) {
        out->err = "invalid json";
        return false;
    }
    ps.ws();
    if (ps.p != js.size()) {   // 拒绝 JSON 后的尾随垃圾（镜像/代理注入）
        out->err = "invalid json";
        return false;
    }

    std::string message = getStr(root.find("message"));
    if (!message.empty() && !root.find("tag_name")) {
        out->err = "api: " + message;
        return false;
    }

    out->tag = netCleanTag(getStr(root.find("tag_name")));
    out->date = getStr(root.find("published_at"));
    if (out->date.size() >= 10) out->date = out->date.substr(0, 10);
    out->url = getStr(root.find("html_url"));
    out->body = truncUtf8(getStr(root.find("body")), 400);
    if (out->tag.empty()) {
        out->err = "no tag_name in release";
        return false;
    }

    const JVal* assets = root.find("assets");
    if (assets && assets->type == JVal::ARR) {
        for (size_t i = 0; i < assets->arr.size(); i++) {
            const JVal& a = assets->arr[i];
            if (a.type != JVal::OBJ) continue;
            std::string u = getStr(a.find("browser_download_url"));
            if (u.empty()) continue;
            AssetInfo ai;
            ai.url = u;
            const JVal* szv = a.find("size");
            if (szv && szv->type == JVal::NUM) ai.size = szv->num;
            // 3.6：GitHub release API 若提供 digest（sha256:<hex>）则保留为期望摘要
            std::string digest = getStr(a.find("digest"));
            if (digest.empty()) digest = getStr(a.find("sha256"));
            if (digest.size() > 7) {
                // 不依赖 core，直接在此校验 sha256: 前缀与 64 位 hex
                std::string low;
                for (size_t k = 0; k < digest.size(); k++) {
                    char c = digest[k];
                    low += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
                }
                if (low.compare(0, 7, "sha256:") == 0) {
                    std::string h = low.substr(7);
                    if (h.size() == 64) {
                        bool okHex = true;
                        for (size_t k = 0; k < h.size(); k++) {
                            char c = h[k];
                            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) { okHex = false; break; }
                        }
                        if (okHex) ai.sha256 = h;
                    }
                }
            }
            ai.name = getStr(a.find("name"));
            if (ai.name.empty()) {
                size_t sl = u.find_last_of('/');
                ai.name = (sl == std::string::npos || sl + 1 >= u.size()) ? u : u.substr(sl + 1);
            }
            out->assets.push_back(ai);
        }
    }

    out->ok = true;
    return true;
}
