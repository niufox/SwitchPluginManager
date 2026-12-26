// 3.6.1 版本指纹（verhash）宿主测试：文本缓存解析、归一化、台账反查与去重
#include "../source/verhash.h"

#include <cstdio>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;

static void ok(bool cond, const char* what)
{
    if (cond) { g_pass++; return; }
    g_fail++;
    printf("FAIL: %s\n", what);
}

static const char* H1 = "d82527a91d5ba219e08a0df3815f98b8dc557d8cd5fef950994de20bc5bb2306";
static const char* H2 = "0000000000000000000000000000000000000000000000000000000000000001";

int main()
{
    // ---- 归一化
    ok(vhNormSha(std::string("sha256:") + H1) == H1, "norm strip sha256:");
    ok(vhNormSha(std::string("SHA256:") + H1) == H1, "norm strip SHA256:");
    std::string upper = H1;
    for (size_t i = 0; i < upper.size(); i++) if (upper[i] >= 'a' && upper[i] <= 'f') upper[i] = (char)(upper[i] - 32);
    ok(vhNormSha(upper) == H1, "norm lowercase upper hex");
    ok(vhNormSha("  " + std::string(H1) + "  ") == H1, "norm trims spaces");
    ok(vhNormSha("") .empty(), "norm empty -> empty");
    ok(vhNormSha("abc").empty(), "norm short -> empty");
    ok(vhNormSha(std::string(H1).substr(0, 63)).empty(), "norm 63 hex -> empty");
    std::string bad = H1; bad[5] = 'z';
    ok(vhNormSha(bad).empty(), "norm non-hex -> empty");
    ok(vhShaValid(std::string("sha256:") + H1), "valid with prefix");
    ok(vhShaEqual(std::string("sha256:") + H1, upper), "equal across prefix+case");
    ok(!vhShaEqual(H1, H2), "not equal different hash");
    ok(!vhShaEqual("", ""), "empty never equal");

    // ---- hashes.tsv 解析
    {
        std::string text =
            "# path\tsize\tmtime\tsha\n"
            "sdmc:/switch/a.nro\t1234\t1700000000\t" + std::string(H1) + "\n"
            "sdmc:/switch/.overlays/b.ovl\t99\t1700000001\tsha256:" + std::string(H2) + "\r\n"
            "\n"
            "sdmc:/switch/bad.nro\t1\t2\tdeadbeef\n"          // 坏 hash：丢弃
            "sdmc:/switch/short.nro\t1\t2\n"                    // 段数不足：丢弃
            "\t5\t6\t" + std::string(H1) + "\n";                // 空 path：丢弃
        std::vector<VhHashEntry> v;
        vhParseHashCache(text, &v);
        ok(v.size() == 2, "hash cache keeps only valid rows");
        ok(v[0].path == "sdmc:/switch/a.nro" && v[0].size == 1234 && v[0].mtime == 1700000000L && v[0].sha == H1,
           "hash cache row 0 fields");
        ok(v[1].sha == H2, "hash cache row 1 normalized");

        std::string sha;
        ok(vhHashCacheLookup(v, "sdmc:/switch/a.nro", 1234, 1700000000L, &sha) && sha == H1, "cache lookup hit");
        ok(!vhHashCacheLookup(v, "sdmc:/switch/a.nro", 1235, 1700000000L, nullptr), "cache lookup size mismatch");
        ok(!vhHashCacheLookup(v, "sdmc:/switch/a.nro", 1234, 1700000001L, nullptr), "cache lookup mtime mismatch");
        ok(!vhHashCacheLookup(v, "sdmc:/switch/zzz.nro", 1234, 1700000000L, nullptr), "cache lookup path miss");
    }

    // ---- 格式化往返
    {
        std::string line = vhFormatHashLine("sdmc:/switch/x.nro", 42, 1700000002L, H1);
        std::vector<VhHashEntry> v;
        vhParseHashCache(line, &v);
        ok(v.size() == 1 && v[0].size == 42 && v[0].mtime == 1700000002L && v[0].sha == H1, "hash line round trip");
        ok(vhFormatHashLine("", 1, 1, H1).empty(), "hash line empty path refused");
        ok(vhFormatHashLine("p", 1, 1, "bad").empty(), "hash line bad sha refused");
    }

    // ---- digests.tsv 解析与反查
    {
        std::string text =
            "Owner/PluginA\t3.6.0\t1688018\t" + std::string(H1) + "\n"
            "Owner/PluginA\t3.5.2\t1532370\t" + std::string(H2) + "\n"
            "Owner/PluginB\t1.0.0\t500\t" + std::string(H1) + "\n";
        std::vector<VhLedgerEntry> v;
        vhParseLedger(text, &v);
        ok(v.size() == 3, "ledger parses 3 rows");

        std::string tag;
        ok(vhLookupTag(v, "Owner/PluginA", 1688018, H1, &tag) && tag == "3.6.0", "lookup by repo+size+sha");
        ok(vhLookupTag(v, "Owner/PluginA", 1532370, H2, &tag) && tag == "3.5.2", "lookup older tag");
        ok(!vhLookupTag(v, "Owner/PluginA", 1688018, H2, nullptr), "size+sha must both match");
        ok(!vhLookupTag(v, "Owner/PluginC", 1688018, H1, nullptr), "repo filter excludes others");
        ok(vhLookupTag(v, "", 500, H1, &tag) && tag == "1.0.0", "repo empty matches any");
        // size 0 = 未知，只按 sha
        ok(vhLookupTag(v, "", 0, H2, &tag) && tag == "3.5.2", "size 0 wildcard");
    }

    // ---- 同 sha 多条时取最后一条（追加式台账，新版本在末尾）
    {
        std::vector<VhLedgerEntry> v;
        vhParseLedger("R/P\t1.0\t10\t" + std::string(H1) + "\nR/P\t2.0\t10\t" + std::string(H1) + "\n", &v);
        std::string tag;
        ok(vhLookupTag(v, "R/P", 10, H1, &tag) && tag == "2.0", "last entry wins");
    }

    // ---- 追加去重
    {
        std::vector<VhLedgerEntry> v;
        vhParseLedger("R/P\t1.0\t10\t" + std::string(H1) + "\n", &v);
        ok(!vhLedgerNeedsAppend(v, "R/P", "1.0", 10, H1), "append dedupe same");
        ok(!vhLedgerNeedsAppend(v, "R/P", "1.0", 10, std::string("sha256:") + H1), "append dedupe with prefix");
        ok(vhLedgerNeedsAppend(v, "R/P", "1.1", 10, H1), "append new tag");
        ok(vhLedgerNeedsAppend(v, "R/P", "1.0", 11, H1), "append new size");
        ok(!vhLedgerNeedsAppend(v, "R/P", "1.0", 10, "bogus"), "append rejects bad sha");
    }

    // ---- 空文本 / 只有换行
    {
        std::vector<VhHashEntry> h;
        std::vector<VhLedgerEntry> l;
        vhParseHashCache("", &h);
        vhParseLedger("\n\n\n", &l);
        ok(h.empty() && l.empty(), "empty input yields empty vectors");
        vhParseHashCache("x", nullptr);
        vhParseLedger("x", nullptr);
        ok(true, "null out tolerated");
    }

    // ---- CRLF 台账
    {
        std::vector<VhLedgerEntry> v;
        vhParseLedger("R/P\t9.9\t7\t" + std::string(H2) + "\r\n", &v);
        ok(v.size() == 1 && v[0].tag == "9.9" && v[0].sha == H2, "crlf ledger row");
    }

    printf("verhash_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
