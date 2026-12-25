#include "core.h"
#include <cstdio>

int coreVerCmp(const std::string& a, const std::string& b)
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

bool coreSafeAssetName(const std::string& name)
{
    if (name.empty() || name.size() > 255) return false;
    if (name == "." || name == "..") return false;
    if (name.find("..") != std::string::npos) return false;
    for (size_t i = 0; i < name.size(); i++) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20 || c == 0x7f) return false;
        if (c == '/' || c == '\\' || c == ':') return false;
    }
    return true;
}
