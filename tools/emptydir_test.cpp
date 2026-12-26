// 3.7.2：空文件夹清理的宿主端测试（临时目录树 + 纯逻辑）
#include "../source/emptydir.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <algorithm>

static int g_pass = 0, g_fail = 0;

static void ck(bool cond, const char* what)
{
    if (cond) { g_pass++; printf("  ok   %s\n", what); }
    else { g_fail++; printf("  FAIL %s\n", what); }
}

static void ckEq(int a, int b, const char* what)
{
    if (a == b) { g_pass++; printf("  ok   %s (%d)\n", what, a); }
    else { g_fail++; printf("  FAIL %s: got %d want %d\n", what, a, b); }
}

static void mk(const std::string& p) { mkdir(p.c_str(), 0755); }
static void mkdirs(const std::string& p)  // 建 p 与全部父级（p 相对 root 的 "/" 分段）
{
    for (size_t i = 1; i <= p.size(); i++) {
        if (i == p.size() || p[i] == '/') {
            std::string s = p.substr(0, i);
            mk(s);
        }
    }
}

static bool has(const EdScanResult& r, const std::string& p)
{
    for (size_t i = 0; i < r.dirs.size(); i++) if (r.dirs[i].path == p) return true;
    return false;
}

static bool exists(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

int main()
{
    printf("== 纯逻辑：名字白名单 ==\n");
    ck(!edNameDeletable(""), "empty name rejected");
    ck(!edNameDeletable("."), "dot rejected");
    ck(!edNameDeletable(".."), "dotdot rejected");
    ck(!edNameDeletable(".overlays"), "hidden dir rejected");
    ck(!edNameDeletable(".packages"), "hidden .packages rejected");
    ck(!edNameDeletable("atmosphere"), "atmosphere guarded");
    ck(!edNameDeletable("Atmosphere"), "guarded name case-insensitive");
    ck(!edNameDeletable("Nintendo"), "Nintendo guarded");
    ck(!edNameDeletable("switch"), "switch guarded");
    ck(!edNameDeletable("contents"), "contents guarded");
    ck(!edNameDeletable("config"), "config guarded");
    ck(edNameDeletable("ounce2nx"), "app dir allowed");
    ck(edNameDeletable("New Folder"), "user dir allowed");

    printf("== 纯逻辑：层级 ==\n");
    ck(!edDepthDeletable(0, 3), "depth 0 never deletable");
    ck(edDepthDeletable(1, 3), "depth 1 deletable");
    ck(edDepthDeletable(3, 3), "depth 3 deletable at max");
    ck(!edDepthDeletable(4, 3), "depth 4 blocked");
    ck(edDepthDeletable(1, 0), "maxDepth<1 clamps to 1");

    printf("== 扫描与删除：临时目录树 ==\n");
    char tmpl[] = "/tmp/ed_test_XXXXXX";
    char* base = mkdtemp(tmpl);
    ck(base != nullptr, "mkdtemp");
    if (!base) { printf("\n%d passed, %d failed\n", g_pass, g_fail); return g_fail ? 1 : 0; }
    std::string root = std::string(base) + "/sd";
    mkdirs(root);

    // 根一级
    mkdirs(root + "/NewFolder");                  // 空 → 删
    mkdirs(root + "/atmosphere");                 // 白名单 → 留
    mkdirs(root + "/Nintendo/album");             // 白名单父 → 不进
    // switch 下
    mkdirs(root + "/switch/emptyapp");            // depth1 空 → 删
    mkdirs(root + "/switch/.overlays");           // 隐藏 → 留
    mkdirs(root + "/switch/app/cache/deep");      // 三层全空 → 全删
    mkdirs(root + "/switch/app2/a/b/c/d");        // 四层：c 因 d 超限不删
    mkdirs(root + "/switch/sphaira/cache/includes"); // 三层全空 → 全删
    mkdirs(root + "/switch/full/inner");          // 非空（放文件）→ 都不删
    FILE* f = fopen((root + "/switch/full/inner/keep.txt").c_str(), "wb");
    if (f) { fputs("x", f); fclose(f); }

    EdScanResult r = edScan(root, 3);
    ck(has(r, root + "/NewFolder"), "root empty dir found");
    ck(!has(r, root + "/atmosphere"), "guarded root dir skipped");
    ck(!has(r, root + "/Nintendo"), "guarded Nintendo skipped");
    ck(has(r, root + "/switch/emptyapp"), "switch depth1 empty found");
    ck(!has(r, root + "/switch/.overlays"), "hidden switch dir skipped");
    ck(has(r, root + "/switch/app/cache/deep"), "depth3 leaf found");
    ck(has(r, root + "/switch/app/cache"), "depth2 parent found (children gone)");
    ck(has(r, root + "/switch/app"), "depth1 app found (subtree empty)");
    ck(has(r, root + "/switch/sphaira/cache/includes"), "sphaira includes found");
    ck(has(r, root + "/switch/sphaira/cache"), "sphaira cache found");
    ck(has(r, root + "/switch/sphaira"), "sphaira found");
    ck(!has(r, root + "/switch/app2/a/b/c"), "depth3 c kept (has depth4 child)");
    ck(!has(r, root + "/switch/full"), "non-empty dir kept");
    // 父目录必须排在子目录之后
    int ip = -1, ic = -1;
    for (size_t i = 0; i < r.dirs.size(); i++) {
        if (r.dirs[i].path == root + "/switch/app") ip = (int)i;
        if (r.dirs[i].path == root + "/switch/app/cache/deep") ic = (int)i;
    }
    ck(ip > ic && ic >= 0, "child ordered before parent");

    std::vector<std::string> paths;
    for (size_t i = 0; i < r.dirs.size(); i++) paths.push_back(r.dirs[i].path);
    int n = edRemove(paths);
    ckEq(n, (int)paths.size(), "all candidates removed");
    ck(exists(root + "/atmosphere"), "atmosphere survives");
    ck(exists(root + "/Nintendo/album"), "Nintendo/album survives");
    ck(exists(root + "/switch/.overlays"), "hidden dir survives");
    ck(exists(root + "/switch/full/inner/keep.txt") == false, "file path check is a dir, skip");
    ck(exists(root + "/switch/full"), "non-empty dir survives");
    ck(!exists(root + "/NewFolder"), "root empty dir gone");
    ck(!exists(root + "/switch/app"), "whole empty subtree gone");
    ck(exists(root + "/switch"), "switch itself survives");
    ck(exists(root), "sd root survives");

    printf("== 空跑与幂等 ==\n");
    EdScanResult r2 = edScan(root, 3);
    ck(r2.dirs.empty(), "second scan finds nothing");
    ckEq(edRemove(std::vector<std::string>()), 0, "remove of empty list is 0");
    std::vector<std::string> junk;
    junk.push_back(root + "/switch/full");      // 非空：必须失败
    junk.push_back(root + "/does/not/exist");   // 不存在：必须失败
    std::vector<std::string> failed;
    ckEq(edRemove(junk, nullptr, &failed), 0, "rmdir never deletes non-empty");
    ck(failed.size() == 2, "both failures reported");
    ck(exists(root + "/switch/full"), "non-empty still there after attempt");

    printf("== 命中上限 ==\n");
    for (int i = 0; i < 12; i++) {
        char b[32]; snprintf(b, sizeof(b), "/switch/e%02d", i);
        mkdirs(root + b);
    }
    EdScanResult r3 = edScan(root, 3, 5);
    ckEq((int)r3.dirs.size(), 5, "maxHits respected");
    ck(r3.truncated, "truncated flag set");

    std::string cleanup = std::string("rm -rf ") + base;
    if (system(cleanup.c_str()) != 0) printf("  note: cleanup manual\n");

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
