#pragma once
#include <string>
#include <vector>
#include <stddef.h>

struct AssetInfo {
    std::string name;
    std::string url;
    unsigned long long size = 0;
};

struct ReleaseInfo {
    bool ok = false;
    std::string tag;    // 例如 2.6.5
    std::string date;   // YYYY-MM-DD
    std::string url;
    std::string body;
    std::vector<AssetInfo> assets;
    std::string err;    // 失败原因（可读，含各线路尝试记录）
    std::string source; // 命中的线路名："" / "direct" = 直连，其余为镜像主机名
};

struct NetCallbacks {
    // 进度：now/total 字节（total 可能为 0）；返回 false 表示请求取消
    bool (*progress)(size_t now, size_t total, void* user) = nullptr;
    // 取消询问：返回 true 则中止当前网络操作
    bool (*cancelled)(void* user) = nullptr;
    // 当前正在尝试/命中的线路名（"direct" 或镜像主机名），供 UI 显示
    void (*route)(const char* name, void* user) = nullptr;
    void* user = nullptr;
};

bool netInit();
void netExit();

// 数据根目录（例如 "sdmc:"），决定 config.ini 位置：
// <root>/switch/PluginManager/config.ini
void netSetRoot(const char* root);
void netReloadConfig();

// 拉取 GitHub 最新 release（含资产列表）；失败时 out->err 给出原因与各线路记录
bool netFetchLatest(const char* repo, ReleaseInfo* out, const NetCallbacks* cb = nullptr);

// 去掉 tag 前缀 v / V
std::string netCleanTag(const std::string& tag);

// 下载 URL 到 dest（覆盖）：直连 + 镜像探测排序 + 失败换源 + .part 断点续传 + 原子落盘
// sourceOut 返回命中线路名（"direct" 或镜像主机名）；err 返回完整尝试记录
bool netDownload(const std::string& url, const std::string& dest,
                 unsigned long long expectedSize,
                 const NetCallbacks* cb, std::string* sourceOut, std::string* err);

struct NetStatus {
    bool mirrorsEnabled = true;
    bool directFirst = true;
    std::string configPath;
    std::string mirrorList;   // 逗号分隔的已启用镜像主机名
};
void netGetStatus(NetStatus* out);