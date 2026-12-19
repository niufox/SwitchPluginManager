#pragma once
#include <string>
#include <vector>

struct UnzipResult {
    bool ok = false;
    int files = 0;
    int dirs = 0;
    int skipped = 0;
    std::vector<std::string> written;   // 最多记 40 条
    std::string err;
};

// 把 zip 解到 destRoot（例如 "sdmc:"），保留目录结构，跳过 __MACOSX / ._* / 路径穿越
bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out);