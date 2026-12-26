#pragma once
// 3.7.2：空文件夹清理（SD 卡根目录一级 + switch/ 下，深度受限 + 白名单保护）
// 纯逻辑与文件系统访问分离，宿主端 tools/emptydir_test.cpp 直接编译验证。
#include <string>
#include <vector>
#include <stddef.h>

struct EdHit {
    std::string path;   // 绝对路径（真机形如 sdmc:/switch/xxx，宿主测试为临时目录）
    int depth = 0;      // 相对所属根的层级：根一级 = 1；switch 下 = 1..maxDepth
    bool underSwitch = false;
};

struct EdScanResult {
    std::vector<EdHit> dirs;     // 可安全删除的空目录（自底向上顺序）
    int scanned = 0;             // 访问过的目录数
    int guarded = 0;             // 空但被白名单/隐藏规则跳过
    bool truncated = false;      // 命中上限后停止收集
};

// 目录名是否允许作为删除候选：排除空名、"."/".."、dot 开头（.overlays/.packages 等）与结构白名单
bool edNameDeletable(const std::string& name);

// 层级是否在允许删除的范围内（根一级永远是 1；switch 下 1..maxDepth）
bool edDepthDeletable(int depth, int maxDepth);

// 扫描：rootDir 一级空目录 + rootDir/switch 下递归 maxDepth 层。结果已按「先子后父」排好。
EdScanResult edScan(const std::string& rootDir, int maxDepth, size_t maxHits = 200);

// 执行删除：只调用 rmdir（非空必失败），自底向上多轮，直到无新增成功。
// removed/failed 可为空。返回成功删除的目录数。
int edRemove(const std::vector<std::string>& paths,
             std::vector<std::string>* removed = nullptr,
             std::vector<std::string>* failed = nullptr);
