#include "verhash.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static std::string vhLower(std::string s)
{
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] - 'A' + 'a');
    }
    return s;
}

static std::string vhTrim(std::string s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) e--;
    return s.substr(b, e - b);
}

std::string vhNormSha(const std::string& s)
{
    std::string t = vhLower(vhTrim(s));
    if (t.compare(0, 7, "sha256:") == 0) t = t.substr(7);
    if (t.size() != 64) return std::string();
    for (size_t i = 0; i < t.size(); i++) {
        char c = t[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return std::string();
    }
    return t;
}

bool vhShaValid(const std::string& s) { return !vhNormSha(s).empty(); }

bool vhShaEqual(const std::string& a, const std::string& b)
{
    std::string x = vhNormSha(a), y = vhNormSha(b);
    return !x.empty() && x == y;
}

// 按制表符切分，少于 want 段或末段为空则丢弃整行（宁可少一条也不要错一条）
static bool vhSplitTab(const std::string& line, std::vector<std::string>* out, size_t want)
{
    out->clear();
    size_t st = 0;
    for (size_t i = 0; i <= line.size(); i++) {
        if (i == line.size() || line[i] == '\t') {
            out->push_back(line.substr(st, i - st));
            st = i + 1;
        }
    }
    if (out->size() < want) return false;
    return true;
}

void vhParseHashCache(const std::string& text, std::vector<VhHashEntry>* out)
{
    if (!out) return;
    out->clear();
    size_t pos = 0;
    std::vector<std::string> fs;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1 : nl + 1;
        line = vhTrim(line);
        if (line.empty() || line[0] == '#') continue;
        if (!vhSplitTab(line, &fs, 4)) continue;
        std::string sha = vhNormSha(fs[3]);
        if (sha.empty()) continue;
        if (fs[0].empty()) continue;
        VhHashEntry e;
        e.path = fs[0];
        e.size = atoll(fs[1].c_str());
        e.mtime = (long)atol(fs[2].c_str());
        e.sha = sha;
        out->push_back(e);
    }
}

std::string vhFormatHashLine(const std::string& path, long long size, long mtime, const std::string& sha)
{
    std::string s = vhNormSha(sha);
    if (path.empty() || s.empty()) return std::string();
    char buf[64];
    std::string out = path;
    out += '\t';
    snprintf(buf, sizeof(buf), "%lld", size);
    out += buf;
    out += '\t';
    snprintf(buf, sizeof(buf), "%ld", mtime);
    out += buf;
    out += '\t';
    out += s;
    out += '\n';
    return out;
}

bool vhHashCacheLookup(const std::vector<VhHashEntry>& cache, const std::string& path,
                       long long size, long mtime, std::string* sha)
{
    for (size_t i = 0; i < cache.size(); i++) {
        if (cache[i].path != path) continue;
        if (cache[i].size != size) continue;
        if (cache[i].mtime != mtime) continue;
        if (sha) *sha = cache[i].sha;
        return true;
    }
    return false;
}

void vhParseLedger(const std::string& text, std::vector<VhLedgerEntry>* out)
{
    if (!out) return;
    out->clear();
    size_t pos = 0;
    std::vector<std::string> fs;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1 : nl + 1;
        line = vhTrim(line);
        if (line.empty() || line[0] == '#') continue;
        if (!vhSplitTab(line, &fs, 4)) continue;
        std::string sha = vhNormSha(fs[3]);
        if (sha.empty()) continue;
        if (fs[0].empty() || fs[1].empty()) continue;
        VhLedgerEntry e;
        e.repo = fs[0];
        e.tag = fs[1];
        e.size = atoll(fs[2].c_str());
        e.sha = sha;
        out->push_back(e);
    }
}

std::string vhFormatLedgerLine(const std::string& repo, const std::string& tag, long long size, const std::string& sha)
{
    std::string s = vhNormSha(sha);
    if (repo.empty() || tag.empty() || s.empty()) return std::string();
    char buf[64];
    std::string out = repo;
    out += '\t';
    out += tag;
    out += '\t';
    snprintf(buf, sizeof(buf), "%lld", size);
    out += buf;
    out += '\t';
    out += s;
    out += '\n';
    return out;
}

bool vhLedgerNeedsAppend(const std::vector<VhLedgerEntry>& ledger, const std::string& repo,
                         const std::string& tag, long long size, const std::string& sha)
{
    std::string s = vhNormSha(sha);
    if (s.empty()) return false;
    for (size_t i = 0; i < ledger.size(); i++) {
        if (ledger[i].repo != repo) continue;
        if (ledger[i].tag != tag) continue;
        if (ledger[i].size != size) continue;
        if (ledger[i].sha != s) continue;
        return false;
    }
    return true;
}

bool vhLookupTag(const std::vector<VhLedgerEntry>& ledger, const std::string& repo,
                 long long size, const std::string& sha, std::string* tag)
{
    std::string s = vhNormSha(sha);
    if (s.empty()) return false;
    std::string hit;
    for (size_t i = 0; i < ledger.size(); i++) {
        const VhLedgerEntry& e = ledger[i];
        if (!repo.empty() && e.repo != repo) continue;
        if (size > 0 && e.size > 0 && e.size != size) continue;
        if (e.sha != s) continue;
        hit = e.tag;   // 后写入的覆盖前者：台账是追加式，最新版本更靠后
    }
    if (hit.empty()) return false;
    if (tag) *tag = hit;
    return true;
}
