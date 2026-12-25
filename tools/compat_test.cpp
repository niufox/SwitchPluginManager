// 宿主端单测：插件 × 固件适配表 compat.cpp 与 kDb 的一致性、区间判定、文案。
// g++ -std=c++17 -Wall -Wextra -Isource tools/compat_test.cpp source/compat.cpp source/strings.cpp -o /tmp/compat_test && /tmp/compat_test
#include <cstdio>
#include <cstring>
#include <string>
#include "compat.h"
#include "strings.h"

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); } \
} while (0)

static int dbIdx(const char* key)
{
    for (int i = 0; i < kDbCount; i++)
        if (strcmp(kDb[i].key, key) == 0) return i;
    return -1;
}

int main()
{
    // 表规模与 kDb 一一对应，key 无重复/无缺失
    CHECK(kCompatCount == kDbCount, "compat count == db count");
    CHECK(COMPAT_CHECKED && COMPAT_CHECKED[0], "checked date non-empty");
    for (int i = 0; i < kDbCount; i++) {
        const CompatEntry* e = compatFind(kDb[i].key);
        CHECK(e != nullptr, kDb[i].key ? kDb[i].key : "db key has compat entry");
        if (e) CHECK(e->key && strcmp(e->key, kDb[i].key) == 0, "compat key matches db key");
    }
    for (int i = 0; i < kCompatCount; i++) {
        CHECK(kCompat[i].key && kCompat[i].key[0], "compat key non-empty");
        CHECK(dbIdx(kCompat[i].key) >= 0, "compat entry exists in db");
        CHECK(kCompat[i].note[LNG_ZH] && kCompat[i].note[LNG_EN] && kCompat[i].note[LNG_RU],
              "compat notes present for all languages");
    }

    // 区间判定：min / max / caveat / 未声明 / 固件未知
    const CompatEntry* loader = compatFind("420000000007E51A");   // min 16.0.0
    CHECK(loader != nullptr, "nx-ovlloader entry exists");
    CHECK(compatEval(loader, "15.9.0") == COMPAT_BAD, "min bound rejects older fw");
    CHECK(compatEval(loader, "16.0.0") == COMPAT_OK, "min bound inclusive");
    CHECK(compatEval(loader, "23.6.0") == COMPAT_OK, "above min ok");
    CHECK(compatEval(loader, "") == COMPAT_UNKNOWN, "empty fw unknown");
    CHECK(compatEval(loader, "?") == COMPAT_UNKNOWN, "unknown fw marker");

    const CompatEntry* mc = compatFind("010000000000bd00");        // max 23.6.0 caveat
    CHECK(mc != nullptr, "MissionControl entry exists");
    CHECK(compatEval(mc, "23.6.0") == COMPAT_NOTE, "caveat -> NOTE within range");
    CHECK(compatEval(mc, "24.0.0") == COMPAT_BAD, "max bound rejects newer fw");
    CHECK(compatEval(mc, "22.0.0") == COMPAT_NOTE, "caveat applies below max");

    const CompatEntry* patch = compatFind("6900000000000420");     // undeclared
    CHECK(patch != nullptr, "fs-patch entry exists");
    CHECK(compatEval(patch, "23.6.0") == COMPAT_UNKNOWN, "undeclared -> UNKNOWN");
    CHECK(compatEval(nullptr, "23.6.0") == COMPAT_UNKNOWN, "null entry -> UNKNOWN");

    const CompatEntry* ftpd = compatFind("420000000000000E");      // max 19.0.0
    CHECK(compatEval(ftpd, "19.0.0") == COMPAT_OK, "ftpd max inclusive");
    CHECK(compatEval(ftpd, "19.0.1") == COMPAT_BAD, "ftpd above max bad");

    // 版本比较与范围文案
    CHECK(compatVerCmp("23.6.0", "23.6.0") == 0, "verCmp equal");
    CHECK(compatVerCmp("23.10.0", "23.9.0") > 0, "verCmp numeric");
    CHECK(compatVerCmp("v16.0.0", "16.0.0") == 0, "verCmp v prefix");
    CHECK(compatRangeText(loader) == "≥ 16.0.0", "range min text");
    CHECK(compatRangeText(mc) == "≤ 23.6.0", "range max text");
    CHECK(compatRangeText(patch).empty(), "undeclared range text empty");
    {
        CompatEntry both;
        memset(&both, 0, sizeof(both));
        both.declared = true;
        both.minFw = "16.0.0";
        both.maxFw = "23.6.0";
        both.note[0] = both.note[1] = both.note[2] = "";
        CHECK(compatEval(&both, "20.0.0") == COMPAT_OK, "synthetic both bounds ok");
        CHECK(compatRangeText(&both) == "16.0.0 – 23.6.0", "range both text");
    }

    printf("compat_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
