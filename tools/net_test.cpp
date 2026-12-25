// 宿主端单元测试：g++ -std=c++17 -Isource tools/net_test.cpp source/ghjson.cpp -o /tmp/net_test && /tmp/net_test
#include <cstdio>
#include <cstring>
#include <string>
#include "ghjson.h"

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); } \
} while (0)

int main()
{
    // 1) GitHub 实际格式：冒号后有空格
    {
        const char* js =
            "{\n"
            "  \"tag_name\": \"v2.6.5\",\n"
            "  \"published_at\": \"2026-12-06T10:20:30Z\",\n"
            "  \"html_url\": \"https://github.com/ppkantorski/Ultrahand-Overlay/releases/tag/v2.6.5\",\n"
            "  \"body\": \"line1\\nline2 \\\"quoted\\\" \\u4e2d\\u6587\",\n"
            "  \"assets\": [\n"
            "    { \"name\": \"Ultrahand-Overlay.zip\", \"browser_download_url\": \"https://github.com/p/r/releases/download/v2.6.5/Ultrahand-Overlay.zip\" },\n"
            "    { \"browser_download_url\": \"https://github.com/p/r/releases/download/v2.6.5/ovlmenu.ovl\" }\n"
            "  ]\n"
            "}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "spaced json parses");
        CHECK(r.ok, "ok true");
        CHECK(r.tag == "2.6.5", "tag cleaned");
        CHECK(r.date == "2026-12-06", "date trimmed");
        CHECK(r.url == "https://github.com/ppkantorski/Ultrahand-Overlay/releases/tag/v2.6.5", "html_url");
        CHECK(r.body == "line1\nline2 \"quoted\" \xe4\xb8\xad\xe6\x96\x87", "body escapes + unicode");
        CHECK(r.assets.size() == 2, "assets count");
        if (r.assets.size() == 2) {
            CHECK(r.assets[0].name == "Ultrahand-Overlay.zip", "asset name field");
            CHECK(r.assets[0].url.find("Ultrahand-Overlay.zip") != std::string::npos, "asset url");
            CHECK(r.assets[1].name == "ovlmenu.ovl", "asset name fallback from url");
        }
    }

    // 2) 紧凑 JSON（无空格）
    {
        const char* js = "{\"tag_name\":\"v1.6.3.0\",\"published_at\":\"2026-10-19T00:00:00Z\","
                         "\"assets\":[{\"browser_download_url\":\"https://x/y/sys-patch.zip\"}]}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "compact json parses");
        CHECK(r.tag == "1.6.3.0", "compact tag");
        CHECK(r.assets.size() == 1 && r.assets[0].name == "sys-patch.zip", "compact asset");
    }

    // 3) 冒号前后混合空白 / 换行
    {
        const char* js = "{\"tag_name\" :\n\t\"3.1.0\" , \"assets\" : [ ] }";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "weird whitespace parses");
        CHECK(r.tag == "3.1.0", "weird whitespace tag");
        CHECK(r.assets.empty(), "empty assets");
    }

    // 4) 代理对 \uD83D\uDE00 -> UTF-8
    {
        const char* js = "{\"tag_name\":\"v1.0\",\"body\":\"\\uD83D\\uDE00\"}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "surrogate parses");
        CHECK(r.body == "\xf0\x9f\x98\x80", "surrogate -> utf8");
    }

    // 5) 错误 JSON / API 错误
    {
        ReleaseInfo r;
        CHECK(!ghParseRelease("{not json", &r), "bad json rejected");
        CHECK(!r.ok && !r.err.empty(), "bad json err set");
        CHECK(!ghParseRelease("{\"message\":\"Not Found\"}", &r), "api message rejected");
        CHECK(r.err.find("Not Found") != std::string::npos, "api message in err");
        CHECK(!ghParseRelease("", &r), "empty rejected");
    }

    // 6) netCleanTag
    CHECK(netCleanTag("v2.6.5") == "2.6.5", "clean v");
    CHECK(netCleanTag("V3.1.0-beta") == "3.1.0", "clean V + suffix");
    CHECK(netCleanTag("release-1.2") == "1.2", "clean prefix");

    // 7) 全部 JSON 转义 + 代理/非法 Unicode + 原始控制字符拒绝
    {
        const char* js = "{\"tag_name\":\"v1.0\",\"body\":\"a\\/b\\\\c\\\"d\\be\\ff\\ng\\rh\\ti\"}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "all escapes parse");
        CHECK(r.body == std::string("a/b\\c\"d\be\ff\ng\rh\ti"), "all escapes decoded");
    }
    {
        const char* js = "{\"tag_name\":\"v1.0\",\"body\":\"\\uD800\"}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "lone high surrogate parses");
        CHECK(r.body == "\xef\xbf\xbd", "lone surrogate -> U+FFFD");
    }
    {
        const char* js = "{\"tag_name\":\"v1.0\",\"body\":\"a\x01" "b\"}";
        ReleaseInfo r;
        CHECK(!ghParseRelease(js, &r), "raw control char in string rejected");
    }

    // 8) 严格性：尾随垃圾拒绝、尾随空白接受、缺失 tag_name、过深嵌套
    {
        ReleaseInfo r;
        CHECK(!ghParseRelease("{\"tag_name\":\"v1.0\"} garbage", &r), "trailing garbage rejected");
        CHECK(!ghParseRelease("{\"tag_name\":\"v1.0\"}{\"x\":1}", &r), "second json value rejected");
        CHECK(ghParseRelease("{\"tag_name\":\"v1.0\"}  \n\t", &r), "trailing whitespace accepted");
        CHECK(!ghParseRelease("{\"assets\":[]}", &r), "missing tag_name rejected");
        CHECK(!r.ok && !r.err.empty(), "missing tag_name sets error");
    }
    {
        std::string js = "{\"tag_name\":\"v1.0\",\"x\":";
        for (int i = 0; i < 70; i++) js += "[";
        for (int i = 0; i < 70; i++) js += "]";
        js += "}";
        ReleaseInfo r;
        CHECK(!ghParseRelease(js, &r), "nesting > 64 rejected");
    }

    // 9) body 按 UTF-8 字符边界截断到 400 字节内
    {
        std::string js = "{\"tag_name\":\"v1.0\",\"body\":\"";
        for (int i = 0; i < 150; i++) js += "\\u4e2d";
        js += "\"}";
        ReleaseInfo r;
        CHECK(ghParseRelease(js, &r), "long unicode body parses");
        CHECK(r.body.size() <= 400 && r.body.size() % 3 == 0, "body truncated at UTF-8 boundary");
    }

    printf("net_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
