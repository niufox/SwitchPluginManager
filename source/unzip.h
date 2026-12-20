#pragma once
#include <string>
#include <vector>

struct UnzipResult {
    bool ok = false;
    int files = 0;
    int dirs = 0;
    int skipped = 0;
    int backedUp = 0;
    std::vector<std::string> written;   // 最多记 40 条
    std::string err;
};

// 把 zip 解到 destRoot（例如 "sdmc:"），保留目录结构，跳过 __MACOSX / ._* / 路径穿越。
// backupRoot 非空时，被覆盖的旧文件会先备份到 backupRoot/<zip 内路径>。
// 单个文件先写 .pmtmp 再 rename，失败不会破坏旧文件。
// onlyFiles 非空时，只解出文件名（剥离顶层目录后的相对路径）完全匹配其中一项的条目（3.2 选择性解压）。
bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out,
                const std::string& backupRoot = std::string(),
                const std::vector<std::string>* onlyFiles = nullptr);