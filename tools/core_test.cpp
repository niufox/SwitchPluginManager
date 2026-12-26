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

static void test_date_versions()
{
    // 日期型版本号（JKSV 的 12/02/2025、旧库内兜底的 2026-12-19）按数字段比会得出相反结论
    CHECK(coreVerCmp("12/02/2025", "11/16/2025") > 0, "date M/D/Y newer");
    CHECK(coreVerCmp("12/02/2025", "2025-11-16") > 0, "date mixed format");
    CHECK(coreVerCmp("2026-12-19", "12/02/2025") > 0, "date Y-M-D newer");
    CHECK(coreVerCmp("12/02/2025", "12/02/2025") == 0, "date equal");
    CHECK(coreVerCmp("09/13/2025", "12/02/2025") < 0, "date older");
    CHECK(coreVerCmp("1.0.5", "1.0.4") > 0, "semver still works");
    CHECK(coreVerCmp("1.5.5-sys-quick", "1.5.4-deko3d") > 0, "suffix tag not date");
    CHECK(coreVerCmp("912ru", "800") > 0, "dbi style");
    CHECK(coreVerCmp("4.01", "3.99") > 0, "nxshell style");
    CHECK(coreVerCmp("12/02/2025", "3") > 0, "date vs single number");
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

    // ---- 3.6 P0-1：URL / 重定向策略
    {
        CoreUrlParts p;
        CHECK(coreParseUrl("https://api.github.com/repos/a/b/releases/latest", &p), "url parse https");
        CHECK(p.scheme == "https" && p.host == "api.github.com" && p.port == 443, "url parts default port");
        CHECK(p.path == "/repos/a/b/releases/latest", "url path");
        CHECK(coreParseUrl("http://Example.COM:8080/x", &p) && p.host == "example.com" && p.port == 8080, "url lower host + explicit port");
        CHECK(coreUrlAllowed("https://github.com/a.zip"), "url allowed https");
        CHECK(coreUrlAllowed("http://mirror.local/a.zip"), "url allowed http");
        std::string uerr;
        CHECK(!coreUrlAllowed("ftp://example.com/a", &uerr) && !uerr.empty(), "url rejects ftp");
        CHECK(!coreUrlAllowed("file:///etc/passwd"), "url rejects file");
        CHECK(!coreUrlAllowed("github.com/a"), "url rejects missing scheme");
        CHECK(!coreUrlAllowed("https://"), "url rejects empty host");
        CHECK(!coreUrlAllowed("https://user@example.com/a"), "url rejects userinfo");
        CHECK(!coreUrlAllowed("https://example.com:99999/a"), "url rejects bad port");
        CHECK(!coreUrlAllowed("https://example.com/a b"), "url rejects space");
    }
    {
        CHECK(coreResolveUrl("https://github.com/o/r/releases/download/v1/a.zip", "/new/path") ==
              "https://github.com/new/path", "resolve root-relative");
        CHECK(coreResolveUrl("https://github.com/o/r/releases/download/v1/a.zip", "b.zip") ==
              "https://github.com/o/r/releases/download/v1/b.zip", "resolve relative");
        CHECK(coreResolveUrl("https://github.com/o/r/releases/download/v1/a.zip", "//cdn.example.com/x") ==
              "https://cdn.example.com/x", "resolve protocol-relative");
        CHECK(coreResolveUrl("https://github.com/o/r/releases/download/v1/a.zip", "https://other.example/y") ==
              "https://other.example/y", "resolve absolute");
        CHECK(coreResolveUrl("https://github.com/o/r/a/b", "../x") == "https://github.com/o/r/x", "resolve parent");
        CHECK(coreResolveUrl("https://github.com/a", "file:///etc/passwd").empty(), "resolve rejects bad scheme");
    }
    {
        CoreRedirectPolicy pol = coreRedirectPolicy("https://api.github.com/repos/a/b",
                                                    "https://api.github.com/repos/a/b2", 0, 5);
        CHECK(pol.allowed && !pol.stripSensitive && pol.nextUrl == "https://api.github.com/repos/a/b2",
              "redirect same-origin keeps authorization");
        pol = coreRedirectPolicy("https://github.com/a/b",
                                 "https://objects.githubusercontent.com/x", 0, 5);
        CHECK(pol.allowed && pol.stripSensitive, "redirect cross-origin strips sensitive headers");
        pol = coreRedirectPolicy("https://github.com/a", "http://github.com/a", 0, 5);
        CHECK(!pol.allowed && pol.reason.find("downgrade") != std::string::npos, "redirect blocks https downgrade");
        pol = coreRedirectPolicy("https://github.com/a", "file:///etc/passwd", 0, 5);
        CHECK(!pol.allowed, "redirect blocks non-http scheme");
        pol = coreRedirectPolicy("https://github.com/a", "https://github.com/b", 5, 5);
        CHECK(!pol.allowed && pol.reason.find("redirects") != std::string::npos, "redirect blocks too many");
        pol = coreRedirectPolicy("https://github.com/a", "", 0, 5);
        CHECK(!pol.allowed, "redirect blocks missing location");
        pol = coreRedirectPolicy("https://api.github.com/a", "https://api.github.com:443/b", 0, 5);
        CHECK(pol.allowed && !pol.stripSensitive, "redirect default port same-origin");
    }
    {
        CHECK(coreSafeAssetName("Ultrahand-Overlay.zip"), "asset normal name");
        CHECK(coreSafeAssetName("sys-con_v0.6.5.nro"), "asset dots/underscore");
        CHECK(coreSafeAssetName("中文 包.zip"), "asset utf8/space");
        CHECK(!coreSafeAssetName(""), "asset empty rejected");
        CHECK(!coreSafeAssetName("."), "asset dot rejected");
        CHECK(!coreSafeAssetName(".."), "asset dotdot rejected");
        CHECK(!coreSafeAssetName("../evil.zip"), "asset parent traversal rejected");
        CHECK(!coreSafeAssetName("dir/file.zip"), "asset slash rejected");
        CHECK(!coreSafeAssetName("dir\\file.zip"), "asset backslash rejected");
        CHECK(!coreSafeAssetName("C:evil.zip"), "asset drive colon rejected");
        CHECK(!coreSafeAssetName("bad\x01.zip"), "asset control char rejected");
    }

    // ---- 3.6 P0-1：SHA-256 与 .sha256 解析
    CHECK(coreSha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "sha256 empty");
    CHECK(coreSha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
    {
        const char* p = "/tmp/spm_core_test_sha.bin";
        FILE* f = fopen(p, "wb");
        if (f) { fwrite("abc", 1, 3, f); fclose(f); }
        std::string h;
        CHECK(coreSha256File(p, &h) && h == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 file");
        remove(p);
    }
    CHECK(coreNormalizeSha256("sha256:ABCDEF0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789") ==
          "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789", "sha256 digest normalize");
    CHECK(coreNormalizeSha256("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef").size() == 64, "sha256 raw normalize");
    CHECK(coreNormalizeSha256("sha256:xyz").empty(), "sha256 bad normalize empty");
    CHECK(coreNormalizeSha256(std::string(63, 'a')).empty(), "sha256 short empty");
    {
        std::string h;
        CHECK(coreExtractSha256Hex("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  plugin.zip\n", &h) &&
              h == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef", "extract sha from sidecar");
        const std::string up = "A1B2C3D4E5F60718293A4B5C6D7E8F90A1B2C3D4E5F60718293A4B5C6D7E8F90";
        CHECK(coreExtractSha256Hex("sha256:" + up, &h) && h == coreLower(up), "extract sha lowercase");
        CHECK(!coreExtractSha256Hex("no hash here", &h), "extract sha missing");
        CHECK(!coreExtractSha256Hex(std::string(65, 'a'), &h), "extract sha rejects 65 hex");
    }
    CHECK(coreInstallAccepted(true, 0), "install accepted ok/skip0");
    CHECK(!coreInstallAccepted(true, 1), "install rejected skipped>0");
    CHECK(!coreInstallAccepted(false, 0), "install rejected extract fail");

    // ---- 3.6 P0-3：payload 校验 + 重启前置条件
    {
        CHECK(corePayloadSizeOk(1024, 147456), "payload size min ok");
        CHECK(!corePayloadSizeOk(1023, 147456), "payload size below min");
        CHECK(!corePayloadSizeOk(147457, 147456), "payload size above max");
        CHECK(!corePayloadSizeOk(0, 147456), "payload size zero");
        CorePayloadCheck c = coreValidatePayload(nullptr, 0, 147456);
        CHECK(!c.ok && c.tooSmall, "payload null rejected");
        std::vector<unsigned char> small(16, 0xAA);
        c = coreValidatePayload(small.data(), small.size(), 147456);
        CHECK(!c.ok && c.tooSmall, "payload too small rejected");
        std::vector<unsigned char> zero(4096, 0);
        c = coreValidatePayload(zero.data(), zero.size(), 147456);
        CHECK(!c.ok && c.allZero, "payload all zero rejected");
        std::vector<unsigned char> junk(4096, 0x5A);
        c = coreValidatePayload(junk.data(), junk.size(), 147456);
        CHECK(!c.ok && !c.magicOk && !c.err.empty(), "payload unknown magic rejected");
        std::vector<unsigned char> hek(4096, 0x11);
        const char* hk = "ICTC6560";
        for (size_t i = 0; i < 8; i++) hek[280 + i] = (unsigned char)hk[i];
        c = coreValidatePayload(hek.data(), hek.size(), 147456);
        CHECK(c.ok && c.magicOk && c.kind == "hekate", "payload hekate magic accepted");
        std::vector<unsigned char> fus(4096, 0x22);
        const char* fs = "Atmosphere";
        for (size_t i = 0; i < 10; i++) fus[100 + i] = (unsigned char)fs[i];
        c = coreValidatePayload(fus.data(), fus.size(), 147456);
        CHECK(c.ok && c.magicOk && c.kind == "fusee", "payload fusee magic accepted");
        std::vector<unsigned char> big(147457, 0x33);
        c = coreValidatePayload(big.data(), big.size(), 147456);
        CHECK(!c.ok && c.tooLarge, "payload too large rejected");
        CHECK(corePayloadHashAllowlisted("5d45240b30c4f47863225c09cd1ff234e28f5276ba6e9ce32d60ffd7b10bf0a5"), "known hekate hash allowlisted");
        CHECK(!corePayloadHashAllowlisted("0000000000000000000000000000000000000000000000000000000000000000"), "unknown hash not allowlisted");
    }
    {
        CoreRebootCheck r = coreRebootPrecondition(false, false);
        CHECK(r.ok, "reboot allowed when idle");
        r = coreRebootPrecondition(true, false);
        CHECK(!r.ok && !r.reason.empty(), "reboot blocked when job active");
        r = coreRebootPrecondition(false, true);
        CHECK(!r.ok, "reboot blocked when job thread running");
        r = coreRebootPrecondition(true, true);
        CHECK(!r.ok, "reboot blocked when active + thread");
    }

    test_date_versions();

    printf("core_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
