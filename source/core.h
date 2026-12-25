#pragma once
// 3.5：无 libnx 依赖的纯逻辑核心（宿主机 CI 单测 tools/core_test.cpp 直接编译）
#include <string>

// 版本号比较：按段提取数字比较（1.2.3 vs v1.2.3 → 0；用于插件本地版本 vs 线上最新）
int coreVerCmp(const std::string& a, const std::string& b);

// 推荐页筛选模式
enum {
    REC_FILTER_ALL = 0,
    REC_FILTER_OK = 1,        // 适配 / 注意
    REC_FILTER_INST = 2,      // 已安装
    REC_FILTER_UPD = 3,       // 已安装且有更新
    REC_FILTER_NOTINST = 4,   // 未安装
    REC_FILTER_COUNT = 5
};

// 纯函数：一次筛选判定（installed=已安装；updatable=有更新；compatOk=适配或注意）
bool coreMatchFilter(bool installed, bool updatable, bool compatOk, int filter);

// 大小写不敏感子串匹配（ASCII）。q 为空返回 true。
bool coreMatchQuery(const std::string& haystack, const std::string& q);
// 在名称 / 简介 / key / repo 里查找关键词
bool coreMatchItem(const std::string& name, const std::string& desc,
                   const std::string& key, const std::string& repo, const std::string& q);
std::string coreLower(const std::string& s);

// 限流策略：自动刷新间隔（默认 6 小时；撞限流后 1 小时）与失败退避（5 分钟 / 撞限流 15 分钟）
long long coreRefreshInterval(bool rateLimited);
long long coreRefreshBackoff(bool rateLimited);
bool coreShouldAutoRefresh(long long now, long long lastUpdAt, long long lastAttemptAt,
                           bool rateLimited, bool idleOk);

// 字节数格式化（纯逻辑，便于单测）
std::string coreFmtSize(unsigned long long b);

// 资产文件名安全检查：只接受纯文件名，拒绝路径分隔符、盘符、..、控制字符。
// 用于把 GitHub release / 镜像返回的 asset.name 挡在落盘路径之外。
bool coreSafeAssetName(const std::string& name);
