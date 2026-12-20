#pragma once
#include <string>
#include <vector>
#include <stddef.h>

struct AssetInfo {
    std::string name;
    std::string url;
};

struct ReleaseInfo {
    bool ok = false;
    std::string tag;    // 例如 2.6.5
    std::string date;   // YYYY-MM-DD
    std::string url;
    std::string body;
    std::vector<AssetInfo> assets;
    std::string err;    // 失败原因（可读）
};

bool netInit();
void netExit();

// 拉取 GitHub 最新 release（含资产列表）；失败时 out->err 给出原因
bool netFetchLatest(const char* repo, ReleaseInfo* out);

// 去掉 tag 前缀 v / V
std::string netCleanTag(const std::string& tag);

// 进度回调：now/total 字节（total 可能为 0）
typedef void (*NetProgressFn)(size_t now, size_t total);

// 下载 URL 到 dest（覆盖），失败时 err 里带原因；支持镜像回退与 .part 原子落盘
bool netDownload(const std::string& url, const std::string& dest,
                 NetProgressFn cb, std::string* err);