// 3.7.2：空文件夹清理实现
// 安全规则（任何一条不满足都不删）：
//   1) 只用 rmdir，绝不 unlink / 递归删除 —— 目录里一旦有东西，rmdir 必然失败；
//   2) 只处理 SD 卡根目录的一级目录，以及 switch/ 下最深层级不超过 maxDepth(默认 3) 的目录；
//      根目录下的 atmosphere / bootloader / Nintendo 等结构目录一律不进入；
//   3) dot 开头的目录（.overlays / .packages / .git 等）与结构白名单一律跳过；
//   4) 由子到父排序，父目录只有在子目录删干净后才会变空，rmdir 才会成功；
//   5) 命中数量上限（默认 200）防止异常情况下一口气删掉大量条目。
#include "emptydir.h"

#include <dirent.h>
#include <sys/stat.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <algorithm>
#include <vector>

// 结构白名单：这些名字即便为空也不删（AWS/AMS/hekate/hbmenu 及常见系统数据目录）
static const char* const kGuardedNames[] = {
    "nintendo", "atmosphere", "bootloader", "emummc", "warmboot", "sept",
    "switch", "contents", "titles", "exefs_patches", "kip_patches", "payloads",
    "config", "sys", "boot", "themes", "saves", "album", "screenshots",
    "pluginmanager", "hbappstore",
};

static bool ieq(const char* a, const char* b)
{
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

bool edNameDeletable(const std::string& name)
{
    if (name.empty()) return false;
    if (name[0] == '.') return false;            // "." / ".." / 隐藏目录
    if (name == "/") return false;
    for (size_t i = 0; i < sizeof(kGuardedNames) / sizeof(kGuardedNames[0]); i++)
        if (ieq(name.c_str(), kGuardedNames[i])) return false;
    return true;
}

bool edDepthDeletable(int depth, int maxDepth)
{
    if (depth < 1) return false;                 // 根本身、switch 本身永不删
    if (maxDepth < 1) maxDepth = 1;
    return depth <= maxDepth;
}

// 目录是否为空（忽略 . 与 ..；非目录/打不开一律视为“不空”，宁可不删）
static bool dirIsEmpty(const std::string& p)
{
    DIR* d = opendir(p.c_str());
    if (!d) return false;
    bool empty = true;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        empty = false;
        break;
    }
    closedir(d);
    return empty;
}

// 子项是否是可以进入并参与判断的真实目录（不跟随符号链接）
static bool isRealDir(const std::string& p)
{
    struct stat st;
    if (lstat(p.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

namespace {

struct Ctx {
    EdScanResult* out;
    size_t maxHits;
};

// 递归扫描；返回该目录在「子目录都删掉之后」是否为空（即它自己也会被列为候选）
static bool scanDir(const std::string& path, int depth, int maxDepth, bool underSwitch, Ctx& c)
{
    c.out->scanned++;

    std::vector<std::string> subdirs;
    bool hasFile = false;
    DIR* d = opendir(path.c_str());
    if (!d) return false;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        std::string child = path + "/" + e->d_name;
        if (isRealDir(child)) {
            if (edNameDeletable(e->d_name)) subdirs.push_back(child);
            else { hasFile = true; c.out->guarded++; }   // 白名单/隐藏目录：视为占位
        } else {
            hasFile = true;
        }
    }
    closedir(d);

    // 先处理子目录（能进则进，超出深度就当作占位）
    bool allChildrenGone = true;
    for (size_t i = 0; i < subdirs.size(); i++) {
        bool childGone = false;
        if (edDepthDeletable(depth + 1, maxDepth))
            childGone = scanDir(subdirs[i], depth + 1, maxDepth, underSwitch, c);
        else
            c.out->scanned++;
        if (!childGone) allChildrenGone = false;
    }

    if (hasFile || !allChildrenGone) return false;
    if (!edDepthDeletable(depth, maxDepth)) return false;
    if (c.out->dirs.size() >= c.maxHits) { c.out->truncated = true; return false; }

    EdHit h;
    h.path = path;
    h.depth = depth;
    h.underSwitch = underSwitch;
    c.out->dirs.push_back(h);
    return true;
}

} // namespace

EdScanResult edScan(const std::string& rootDir, int maxDepth, size_t maxHits)
{
    EdScanResult res;
    if (maxDepth < 1) maxDepth = 1;
    if (maxHits == 0) maxHits = 200;
    Ctx c{ &res, maxHits };

    std::string root = rootDir;
    while (root.size() > 1 && root[root.size() - 1] == '/') root.pop_back();

    // 1) SD 卡根目录：只看一级，不进入任何子目录
    DIR* d = opendir(root.c_str());
    if (d) {
        std::vector<std::string> first;
        struct dirent* e;
        while ((e = readdir(d)) != nullptr) {
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
            std::string child = root + "/" + e->d_name;
            if (!isRealDir(child)) continue;
            if (!edNameDeletable(e->d_name)) continue;
            first.push_back(child);
        }
        closedir(d);
        for (size_t i = 0; i < first.size(); i++) {
            res.scanned++;
            if (res.dirs.size() >= maxHits) { res.truncated = true; break; }
            if (dirIsEmpty(first[i])) {
                EdHit h;
                h.path = first[i];
                h.depth = 1;
                h.underSwitch = false;
                res.dirs.push_back(h);
            }
        }
    }

    // 2) switch/ 下：递归到 maxDepth 层（switch 本身不算候选）
    std::string sw = root + "/switch";
    if (isRealDir(sw)) {
        std::vector<std::string> subs;
        DIR* sd = opendir(sw.c_str());
        if (sd) {
            struct dirent* e;
            while ((e = readdir(sd)) != nullptr) {
                if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
                std::string child = sw + "/" + e->d_name;
                if (!isRealDir(child)) continue;
                if (!edNameDeletable(e->d_name)) { res.guarded++; continue; }
                subs.push_back(child);
            }
            closedir(sd);
            std::sort(subs.begin(), subs.end());
            for (size_t i = 0; i < subs.size(); i++) scanDir(subs[i], 1, maxDepth, true, c);
        }
    }

    // 结果已是「子在前、父在后」，删除时必须按这个顺序（edRemove 会再确认一次）
    std::stable_sort(res.dirs.begin(), res.dirs.end(), [](const EdHit& a, const EdHit& b) {
        size_t da = std::count(a.path.begin(), a.path.end(), '/');
        size_t db = std::count(b.path.begin(), b.path.end(), '/');
        if (da != db) return da > db;
        return a.path.size() > b.path.size();
    });
    return res;
}

int edRemove(const std::vector<std::string>& paths,
             std::vector<std::string>* removed,
             std::vector<std::string>* failed)
{
    int n = 0;
    // 多轮：父目录在子目录删掉之后才可能变空
    for (int round = 0; round < 4; round++) {
        int okThisRound = 0;
        for (size_t i = 0; i < paths.size(); i++) {
            const std::string& p = paths[i];
            if (p.empty()) continue;
            if (rmdir(p.c_str()) == 0) {
                okThisRound++;
                n++;
                if (removed) removed->push_back(p);
            } else if (failed && round == 0) {
                failed->push_back(p);
            }
        }
        if (okThisRound == 0) break;
    }
    return n;
}
