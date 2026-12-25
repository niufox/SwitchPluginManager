#pragma once
// 3.5：无 libnx 依赖的纯逻辑核心（宿主机 CI 单测 tools/core_test.cpp 直接编译）
#include <string>
#include <stddef.h>
#include <stdint.h>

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

// ------------------------------------------------------------------ 3.6 P0-1：网络 URL / 重定向策略
struct CoreUrlParts {
    std::string scheme;   // 小写 http/https
    std::string host;     // 小写主机名
    int port = 0;         // 显式端口或默认 80/443
    std::string path;     // 从第一个 / 或 ? 开始
    bool valid = false;
};

// 严格解析 http/https URL；拒绝空主机、空白/控制字符、userinfo、非法端口
bool coreParseUrl(const std::string& url, CoreUrlParts* out);
bool coreUrlAllowed(const std::string& url, std::string* reason = nullptr);
bool coreSameOrigin(const CoreUrlParts& a, const CoreUrlParts& b);
// 按 RFC 3986 常见形式解析 Location（绝对 / //host / /path / 相对路径 / ?query）
std::string coreResolveUrl(const std::string& baseUrl, const std::string& location);

struct CoreRedirectPolicy {
    bool allowed = false;
    bool stripSensitive = true;   // 跨源重定向必须剥离 Authorization/Cookie
    std::string nextUrl;
    std::string reason;
};
// 限制次数；只允许 http/https；禁止 https -> http 降级；跨源返回 stripSensitive=true
CoreRedirectPolicy coreRedirectPolicy(const std::string& fromUrl, const std::string& location,
                                      int redirectCount, int maxRedirects);

// 资产文件名白名单：只接受纯文件名（禁止路径分隔符/穿越/盘符/控制字符）
bool coreSafeAssetName(const std::string& name);

// ------------------------------------------------------------------ 3.6 P0-1：SHA-256 与摘要解析
struct CoreSha256 {
    uint32_t h[8];
    uint64_t bitlen;
    uint8_t buf[64];
    size_t buflen;
};
void coreSha256Init(CoreSha256* ctx);
void coreSha256Update(CoreSha256* ctx, const void* data, size_t len);
void coreSha256Final(CoreSha256* ctx, uint8_t out[32]);
std::string coreHexEncode(const uint8_t* data, size_t len);
std::string coreSha256Hex(const std::string& data);
bool coreSha256File(const std::string& path, std::string* hexOut);
bool coreIsSha256Hex(const std::string& s);
// 接受 "sha256:<hex>" / "SHA256:<hex>" / 纯 hex，返回小写 64 位；非法返回空串
std::string coreNormalizeSha256(const std::string& s);
// 从 .sha256 文本里提取第一个完整的 64 位 hex 摘要
bool coreExtractSha256Hex(const std::string& text, std::string* out);

// ------------------------------------------------------------------ 3.6 P0-2：安装结果判定
// skipped>0 不再视为成功；调用方与 UI 必须按失败处理
bool coreInstallAccepted(bool extractOk, int skipped);

// ------------------------------------------------------------------ 3.6 P0-3：payload 校验与重启前置条件
struct CorePayloadCheck {
    bool ok = false;
    bool allZero = false;
    bool tooSmall = false;
    bool tooLarge = false;
    bool magicOk = false;
    bool hashOk = false;
    std::string kind;   // "hekate" / "fusee" / "unknown"
    std::string err;
};
bool corePayloadSizeOk(long long size, long long maxSize);
CorePayloadCheck coreValidatePayload(const unsigned char* data, size_t len, size_t maxSize);
bool corePayloadHashAllowlisted(const std::string& sha256Hex);

struct CoreRebootCheck {
    bool ok = false;
    std::string reason;
};
CoreRebootCheck coreRebootPrecondition(bool jobActive, bool jobThreadRunning);
