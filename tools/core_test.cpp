// 3.5 宿主端单元测试：纯逻辑核心 core.cpp + preset.cpp（无 libnx 依赖）
// g++ -std=c++17 -Wall -Wextra -Isource tools/core_test.cpp source/core.cpp source/preset.cpp source/strings.cpp -o /tmp/core_test && /tmp/core_test
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "core.h"
#include "preset.h"
#include "strings.h"

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); } \
} while (0)

static int idxOf(const char* key)
{
    for (int i = 0; i < kDbCount; i++)
        if (strcmp(kDb[i].key, key) == 0) return i;
    return -1;
}

static int posOf(const std::vector<int>& v, int x)
{
    for (size_t i = 0; i < v.size(); i++) if (v[i] == x) return (int)i;
    return -1;
}

int main()
{
    // ---- coreVerCmp
    CHECK(coreVerCmp("1.2.3", "1.2.3") == 0, "ver equal");
    CHECK(coreVerCmp("v2.6.5", "2.6.5") == 0, "ver v-prefix");
    CHECK(coreVerCmp("V2.6.5", "2.6.5") == 0, "ver V-prefix");
    CHECK(coreVerCmp("1.10.0", "1.9.9") > 0, "ver numeric not lexical");
    CHECK(coreVerCmp("1.2", "1.2.0") == 0, "ver missing segment = 0");
    CHECK(coreVerCmp("2.0.4", "2.0.5") < 0, "ver less");
    CHECK(coreVerCmp("3.4.0", "3.4.1-beta") < 0, "ver suffix ignored after digits");
    CHECK(coreVerCmp("", "0") == 0, "ver empty vs 0");

    // ---- coreMatchFilter：5 种模式 × 8 组合
    // 参数顺序 installed, updatable, compatOk
    CHECK(coreMatchFilter(false, false, false, REC_FILTER_ALL), "all/000");
    CHECK(coreMatchFilter(true, true, true, REC_FILTER_ALL), "all/111");
    CHECK(coreMatchFilter(false, false, true, REC_FILTER_OK), "ok/001");
    CHECK(coreMatchFilter(true, false, true, REC_FILTER_OK), "ok/101");
    CHECK(!coreMatchFilter(true, false, false, REC_FILTER_OK), "ok bad compat");
    CHECK(coreMatchFilter(true, false, false, REC_FILTER_INST), "inst/100");
    CHECK(!coreMatchFilter(false, true, false, REC_FILTER_INST), "inst false");
    CHECK(coreMatchFilter(true, true, false, REC_FILTER_UPD), "upd/110");
    CHECK(!coreMatchFilter(true, false, true, REC_FILTER_UPD), "upd not updatable");
    CHECK(!coreMatchFilter(false, true, true, REC_FILTER_UPD), "upd not installed");
    CHECK(coreMatchFilter(false, false, false, REC_FILTER_NOTINST), "notinst/000");
    CHECK(!coreMatchFilter(true, false, false, REC_FILTER_NOTINST), "notinst false");

    // ---- coreLower / coreMatchQuery / coreMatchItem
    CHECK(coreLower("AbC-123") == "abc-123", "lower ascii");
    CHECK(coreMatchQuery("Ultrahand Overlay", ""), "query empty matches");
    CHECK(coreMatchQuery("Ultrahand Overlay", "HAND"), "query case-insensitive");
    CHECK(!coreMatchQuery("Ultrahand Overlay", "zzz"), "query miss");
    CHECK(coreMatchItem("Ultrahand Overlay", "覆盖菜单", "ovlmenu.ovl",
                        "ppkantorski/Ultrahand-Overlay", "KANTOR"), "item repo match");
    CHECK(coreMatchItem("Ultrahand Overlay", "覆盖菜单", "ovlmenu.ovl",
                        "ppkantorski/Ultrahand-Overlay", "覆盖"), "item desc match");
    CHECK(coreMatchItem("Ultrahand Overlay", "覆盖菜单", "ovlmenu.ovl",
                        "ppkantorski/Ultrahand-Overlay", "ovlmenu"), "item key match");
    CHECK(coreMatchItem("SysDVR", "", "", "", "sysdvr"), "item name match");
    CHECK(!coreMatchItem("SysDVR", "stream", "00FF", "x/SysDVR", "moonlight"), "item miss");

    // ---- 限流策略
    CHECK(coreRefreshInterval(false) == 21600, "interval normal 6h");
    CHECK(coreRefreshInterval(true) == 3600, "interval limited 1h");
    CHECK(coreRefreshBackoff(false) == 300, "backoff normal 5m");
    CHECK(coreRefreshBackoff(true) == 900, "backoff limited 15m");
    CHECK(!coreShouldAutoRefresh(100000, 90000, 0, false, true), "no refresh within 6h");
    CHECK(!coreShouldAutoRefresh(100000, 90000, 0, false, false), "no refresh when busy");
    CHECK(coreShouldAutoRefresh(100000 + 21601, 100000, 0, false, true), "refresh after 6h");
    CHECK(!coreShouldAutoRefresh(100000 + 21601, 100000, 100000 + 21600, false, true), "backoff blocks");
    CHECK(!coreShouldAutoRefresh(100000 + 3599, 100000, 0, true, true), "limited waits 1h");
    CHECK(coreShouldAutoRefresh(100000 + 3601, 100000, 0, true, true), "limited allowed after 1h");
    CHECK(!coreShouldAutoRefresh(100000 + 21601, 100000, 100000 + 21601 - 800, true, true), "limited backoff 15m");
    CHECK(coreShouldAutoRefresh(100000 + 21601, 100000, 100000 + 21601 - 901, true, true), "limited backoff passed");

    // ---- coreFmtSize
    CHECK(coreFmtSize(512) == "0 KB", "fmt <1KB");
    CHECK(coreFmtSize(2048) == "2 KB", "fmt KB");
    CHECK(coreFmtSize(1536ULL * 1024ULL) == "1.5 MB", "fmt MB");

    // ---- coreSafeAssetName：只接受纯文件名，挡住路径穿越/盘符/控制字符
    CHECK(coreSafeAssetName("Ultrahand-Overlay.zip"), "asset normal name");
    CHECK(coreSafeAssetName("sys-con_v0.6.5.nro"), "asset dots/underscore");
    CHECK(coreSafeAssetName("中文 包.zip"), "asset utf8/space");
    CHECK(!coreSafeAssetName(""), "asset empty rejected");
    CHECK(!coreSafeAssetName("."), "asset dot rejected");
    CHECK(!coreSafeAssetName(".."), "asset dotdot rejected");
    CHECK(!coreSafeAssetName("../evil.zip"), "asset parent traversal rejected");
    CHECK(!coreSafeAssetName("a/../../evil.zip"), "asset nested traversal rejected");
    CHECK(!coreSafeAssetName("dir/file.zip"), "asset slash rejected");
    CHECK(!coreSafeAssetName("dir\\file.zip"), "asset backslash rejected");
    CHECK(!coreSafeAssetName("C:evil.zip"), "asset drive colon rejected");
    CHECK(!coreSafeAssetName("bad\x01.zip"), "asset control char rejected");
    CHECK(!coreSafeAssetName(std::string(256, 'a') + ".zip"), "asset too long rejected");

    // ---- presetResolveKeys
    {
        const char* const keys[] = { "420000000000000B", "nope", "ovlmenu.ovl", nullptr };
        std::vector<int> r = presetResolveKeys(keys);
        CHECK(r.size() == 2, "resolve skips unknown");
        if (r.size() == 2) {
            CHECK(r[0] == idxOf("420000000000000B"), "resolve order 0");
            CHECK(r[1] == idxOf("ovlmenu.ovl"), "resolve order 1");
        }
    }

    // ---- presetPlan：starter 全未装 → 3 项，nx-ovlloader 在 ovlmenu.ovl 之前
    int iSysPatch = idxOf("420000000000000B");
    int iLoader = idxOf("420000000007E51A");
    int iMenu = idxOf("ovlmenu.ovl");
    int iSalty = idxOf("0000000000534C56");
    int iRev = idxOf("ReverseNX-RT.ovl");
    CHECK(iSysPatch >= 0 && iLoader >= 0 && iMenu >= 0 && iSalty >= 0 && iRev >= 0, "keys exist in kDb");
    {
        std::vector<bool> none((size_t)kDbCount, false);
        std::vector<int> p = presetPlan(0, none);
        CHECK(p.size() == 3, "starter plan has 3");
        CHECK(posOf(p, iSysPatch) >= 0 && posOf(p, iLoader) >= 0 && posOf(p, iMenu) >= 0, "starter members");
        CHECK(posOf(p, iLoader) < posOf(p, iMenu), "loader before menu");
        // 已装 loader 后跳过
        std::vector<bool> some = none;
        some[iLoader] = true;
        std::vector<int> p2 = presetPlan(0, some);
        CHECK(p2.size() == 2 && posOf(p2, iLoader) < 0, "installed skipped");
        // 全部已装 → 空
        std::vector<bool> all((size_t)kDbCount, true);
        CHECK(presetPlan(0, all).empty(), "all installed -> empty");
        CHECK(presetPlan(-1, none).empty() && presetPlan(99, none).empty(), "bad preset idx");
    }

    // ---- presetDepPlan：ReverseNX-RT 依赖带出 nx-ovlloader + SaltyNX，且不含自己
    {
        std::vector<bool> none((size_t)kDbCount, false);
        std::vector<int> d = presetDepPlan(iRev, none);
        CHECK(d.size() == 2, "rev deps count 2");
        CHECK(posOf(d, iLoader) >= 0 && posOf(d, iSalty) >= 0, "rev deps members");
        CHECK(posOf(d, iRev) < 0, "rev deps excludes self");
        CHECK(posOf(d, iLoader) < (int)d.size(), "deps before nothing");
        std::vector<bool> some = none;
        some[iLoader] = true;
        std::vector<int> d2 = presetDepPlan(iRev, some);
        CHECK(d2.size() == 1 && d2[0] == iSalty, "installed dep skipped");
        CHECK(presetDepPlan(iMenu, none).size() == 1, "menu needs loader");
        CHECK(presetDepPlan(iSysPatch, none).empty(), "no deps");
    }

    // ---- 预设结构自检
    CHECK(kPresetCount == 4, "4 presets");
    for (int i = 0; i < kPresetCount; i++) {
        CHECK(kPresets[i].id && kPresets[i].id[0], "preset id non-empty");
        for (int l = 0; l < LNG_COUNT; l++) {
            CHECK(kPresets[i].name[l] && kPresets[i].name[l][0], "preset name non-empty");
            CHECK(kPresets[i].desc[l] && kPresets[i].desc[l][0], "preset desc non-empty");
        }
        std::vector<int> r = presetResolveKeys(kPresets[i].keys);
        CHECK(!r.empty(), "preset resolves non-empty");
    }

    printf("core_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
