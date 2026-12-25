#pragma once
#include <string>
#include <vector>
#include <stddef.h>

struct AssetInfo {
    std::string name;
    std::string url;
    unsigned long long size = 0;
    std::string sha256;   // 3.6：GitHub release asset digest（sha256:<hex>）小写 64 位；空=上游未提供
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
// 3.5 限流防护：
//   etagIn / etagOut  —— 条件请求（If-None-Match）；命中 304 时返回 true 且 *notModified=true（不消耗未认证配额）
//   notModified        —— 可为空；304 时置 true
bool netFetchLatest(const char* repo, ReleaseInfo* out, const NetCallbacks* cb = nullptr,
                    const char* etagIn = nullptr, std::string* etagOut = nullptr, bool* notModified = nullptr);

// 3.5：本次会话是否已撞到 GitHub API 限流（403/429）。撞到后本次刷新剩余请求直接跳过，避免整点报复性重试。
bool netRateLimited();
void netResetRateLimit();
// 3.5：是否配置了 github_token（配置后 API 走 Authorization: Bearer，仅直连发送，不发给镜像）
bool netHasGithubToken();

// 去掉 tag 前缀 v / V
std::string netCleanTag(const std::string& tag);

// 下载 URL 到 dest（覆盖）：直连 + 镜像探测排序 + 失败换源 + .part 断点续传 + 原子落盘
// sourceOut 返回命中线路名（"direct" 或镜像主机名）；err 返回完整尝试记录
bool netDownload(const std::string& url, const std::string& dest,
                 unsigned long long expectedSize,
                 const NetCallbacks* cb, std::string* sourceOut, std::string* err,
                 std::string* sha256Out = nullptr);

struct NetStatus {
    bool mirrorsEnabled = true;
    bool directFirst = true;
    bool hasToken = false;    // 3.5：config.ini 配了 github_token
    bool rateLimited = false; // 3.5：本次会话已撞到 API 限流
    std::string configPath;
    std::string mirrorList;   // 逗号分隔的已启用镜像主机名
};
// 3.6：把内置根证书包原子落盘到 <root>/switch/PluginManager/ca_bundle.pem。
// 供对时工具的 HTTPS Date 回退复用（与 API/下载使用同一份 CA，失败关闭）。
bool netEnsureCaBundle(std::string* pathOut, std::string* err);

// 3.6：对时工具用 HTTPS HEAD 请求取 Date 头（复用 applyTlsOpts 的 CA / VERIFYPEER / VERIFYHOST）。
// 只允许 https；rc 失败时返回 false，err 给出 curl 错误类型；不对外暴露裸错误码。
bool netFetchHttpsDate(const char* url, std::string* dateHeader, std::string* err,
                       int* curlCode = nullptr);

void netGetStatus(NetStatus* out);
