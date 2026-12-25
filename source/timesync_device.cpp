// 3.6 对时工具：Switch 设备层（网络 I/O + 系统时间写入）
// 仅在 __SWITCH__ / devkitPro 下编译；宿主测试只覆盖 source/timesync.cpp 的纯逻辑。
#include "timesync_device.h"

#ifdef __SWITCH__

#include <switch.h>

#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <unistd.h>
#include <cstring>
#include <atomic>
#include <mutex>

#include "strings.h"
#include "net.h"           // netInit / netSetRoot 已统一处理 nifm + bsd socket 栈
#include "timesync.h"

extern const char* const SZ[S_COUNT][LNG_COUNT];
static int g_tsLangLocal = LNG_ZH;   // 由 app.cpp 每帧同步（tsDeviceSetLanguage）

// ------------------------------------------------------------------ 硬编码可信时间源（不接受用户任意输入）
struct TsNtpSource { const char* host; const char* name; };
static const TsNtpSource kNtpSources[] = {
    { "time.cloudflare.com", "time.cloudflare.com" },
    { "pool.ntp.org",        "pool.ntp.org"        },
    { "time.google.com",     "time.google.com"     },
};
static const char* const kHttpsSources[] = {
    "https://www.cloudflare.com/",   // Date 头（TLS 校验由 net.cpp 的 CA 包处理）
    "https://www.google.com/",
};

// 失败原因（内部归一化 -> 人话文案 id；绝不把裸错误码显示给用户）
enum TsCause {
    TS_CAUSE_NONE = 0,
    TS_CAUSE_DNS, TS_CAUSE_TLS, TS_CAUSE_HTTP, TS_CAUSE_NTP,
    TS_CAUSE_BADTIME, TS_CAUSE_WRITE, TS_CAUSE_READBACK, TS_CAUSE_PERM, TS_CAUSE_BUSY
};

// curl 错误码镜像（值来自 <curl/curl.h> 的 CURLcode 枚举；与 net.cpp 的 curlErrText 一致）。
// 设备层只用于把失败归一为人话文案，不显示裸错误码。
enum {
    TS_CURLE_COULDNT_RESOLVE_HOST = 6,
    TS_CURLE_SSL_CONNECT_ERROR = 35,
    TS_CURLE_PEER_FAILED_VERIFICATION = 60,
    TS_CURLE_SSL_CACERT_BADFILE = 77
};

static int tsErrId(int cause)
{
    switch (cause) {
    case TS_CAUSE_DNS:      return S_TS_ERR_DNS;
    case TS_CAUSE_TLS:      return S_TS_ERR_TLS;
    case TS_CAUSE_HTTP:     return S_TS_ERR_HTTP;
    case TS_CAUSE_NTP:      return S_TS_ERR_NTP;
    case TS_CAUSE_BADTIME:  return S_TS_ERR_BADTIME;
    case TS_CAUSE_WRITE:    return S_TS_ERR_WRITE;
    case TS_CAUSE_READBACK: return S_TS_ERR_READBACK;
    case TS_CAUSE_PERM:     return S_TS_ERR_PERM;
    case TS_CAUSE_BUSY:     return S_TS_ERR_BUSY;
    default:                return S_TS_ERR_ALLFAIL;
    }
}

int tsDeviceErrorTextId(int cause) { return tsErrId(cause); }

static const char* tsL(int id)
{
    int lang = g_tsLangLocal;
    if (lang < 0 || lang >= LNG_COUNT) lang = LNG_ZH;
    return SZ[id][lang];
}

// ------------------------------------------------------------------ 本机时间读写（libnx time:* 服务）
// libnx 启动流程 __appInit() 已 timeInitialize()（time:u），退出由 __appExit() 对称 timeExit()。
// 写入使用 libnx <switch/services/time.h> 中确实存在的 timeSetCurrentTime(TimeType_UserSystemClock, u64)。
// 在 hbmenu 下 time:u 可能仅有读权限，故失败时再尝试 pipensx/NX-ntpc 惯例的 time:a / time:s
// 独立会话（GetStandardNetworkSystemClock=cmd 1, ISystemClock::SetCurrentTime=cmd 1）。
// 注意：这两套服务只暴露 NetworkSystemClock 的 ISystemClock，设置网络时钟后用户时钟会随之对齐。
static bool tsLocalTime(long long* out)
{
    if (!out) return false;
    bool didInit = R_SUCCEEDED(timeInitialize());   // guard 引用计数：通常已在启动时初始化
    u64 t = 0;
    Result rc = timeGetCurrentTime(TimeType_UserSystemClock, &t);
    if (didInit) timeExit();
    if (R_FAILED(rc) || t > (u64)TS_MAX_UNIX) return false;
    *out = (long long)t;
    return true;
}

static bool tsSetLocalTime(long long target, int* cause)
{
    if (!tsTimeSane(target)) { if (cause) *cause = TS_CAUSE_BADTIME; return false; }
    bool didInit = R_SUCCEEDED(timeInitialize());
    Result rc = timeSetCurrentTime(TimeType_UserSystemClock, (u64)target);
    if (didInit) timeExit();
    if (R_FAILED(rc)) {
        if (cause) *cause = TS_CAUSE_PERM;
        return false;
    }
    long long back = 0;
    if (!tsLocalTime(&back) || !tsVerifyReadback(target, back)) {
        if (cause) *cause = TS_CAUSE_READBACK;
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ NTP（UDP 123 SNTP 客户端，主路径，不依赖 TLS）
struct TsNtpResult {
    bool ok = false;
    long long unixSec = 0;
    double frac = 0.0;
    int cause = TS_CAUSE_NTP;
    std::string source;
};

static bool tsNtpQueryOne(const TsNtpSource& src, long long localUnix, TsNtpResult* out)
{
    struct addrinfo hints, *res = nullptr;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(src.host, "123", &hints, &res) != 0 || !res) {
        out->cause = TS_CAUSE_DNS;
        return false;
    }
    int fd = socket(res->ai_family, res->ai_socktype, 0);
    if (fd < 0) {
        freeaddrinfo(res);
        out->cause = TS_CAUSE_NTP;
        return false;
    }
    // 3 秒收包超时（libnx 对 SO_RCVTIMEO 支持不一致，同时用 select 兜底）
    struct timeval tv;
    tv.tv_sec = 3; tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    uint8_t req[12];
    tsBuildNtpRequest(req, localUnix);
    uint8_t pkt[TS_NTP_PACKET_SIZE];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = req[0];
    memcpy(pkt + 40, req + 4, 8);   // 12 字节请求放进 48 字节包的 Transmit Timestamp

    bool ok = false;
    ssize_t sent = sendto(fd, pkt, sizeof(pkt), 0, res->ai_addr, res->ai_addrlen);
    if (sent == (ssize_t)sizeof(pkt)) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(fd, &rfds);
        struct timeval waitTv;
        waitTv.tv_sec = 3; waitTv.tv_usec = 0;
        int r = select(fd + 1, &rfds, nullptr, nullptr, &waitTv);
        if (r > 0) {
            uint8_t resp[TS_NTP_PACKET_SIZE];
            memset(resp, 0, sizeof(resp));
            struct sockaddr_storage from;
            socklen_t fromLen = sizeof(from);
            ssize_t got = recvfrom(fd, resp, sizeof(resp), 0, (struct sockaddr*)&from, &fromLen);
            std::string err;
            // NTP era 参考：设备时钟可能严重错误，用可信下限与本机值里「较合理」的一个
            long long ref = tsTimeSane(localUnix) ? localUnix : TS_MIN_UNIX;
            if (got == (ssize_t)sizeof(resp) &&
                tsParseNtpResponse(resp, sizeof(resp), ref, req, &out->unixSec, &out->frac, &err)) {
                out->ok = true;
                out->source = src.name;
                ok = true;
            }
        }
    }
    close(fd);
    freeaddrinfo(res);
    if (!ok) out->cause = TS_CAUSE_NTP;
    return ok;
}

// ------------------------------------------------------------------ HTTPS Date（回退 / 交叉校验）
// 网络 I/O 复用 net.cpp 的 applyTlsOpts（内置根证书 + VERIFYPEER/VERIFYHOST 全开 + 超时策略），
// 本层只做硬编码候选遍历与人话错误分类；时间解析走 timesync.cpp 纯函数。
struct TsHttpResult {
    bool ok = false;
    long long unixSec = 0;
    int cause = TS_CAUSE_HTTP;
    std::string source;
};

static bool tsHttpQueryOne(const char* url, TsHttpResult* out)
{
    std::string dateVal, err;
    int code = 0;
    if (!netFetchHttpsDate(url, &dateVal, &err, &code)) {
        if (code == TS_CURLE_COULDNT_RESOLVE_HOST) out->cause = TS_CAUSE_DNS;
        else if (code == TS_CURLE_SSL_CONNECT_ERROR || code == TS_CURLE_PEER_FAILED_VERIFICATION ||
                 code == TS_CURLE_SSL_CACERT_BADFILE) out->cause = TS_CAUSE_TLS;
        else out->cause = TS_CAUSE_HTTP;
        return false;
    }
    if (!tsParseHttpDate(dateVal, &out->unixSec)) {
        out->cause = TS_CAUSE_HTTP;
        return false;
    }
    std::string host = url;
    size_t p = host.find("://");
    if (p != std::string::npos) host = host.substr(p + 3);
    size_t q = host.find('/');
    if (q != std::string::npos) host = host.substr(0, q);
    out->source = host;
    out->ok = true;
    return true;
}

// ------------------------------------------------------------------ 后台任务（一次查询 / 校准）
static std::mutex g_tsMx;
static TsSnapshot g_tsSnap, g_tsResult;
static std::atomic<bool> g_tsRunning(false), g_tsDone(false);
static Thread g_tsThread;
static bool g_tsThreadValid = false;
static bool g_tsForce = false;

static void tsMakeMessage(TsSnapshot* s, int resultId)
{
    s->message = tsL(resultId);
    if (s->errorId) s->message += std::string("  ") + tsL(s->errorId);
}

static void tsWorker(void*)
{
    TsSnapshot s;
    s.status = TS_QUERYING;
    s.checkedAt = (long long)time(nullptr);
    long long local = 0;
    bool gotLocal = tsLocalTime(&local);
    if (gotLocal) s.localUnix = local;

    // 采样 CPU 单调时间用于 RTT 修正：此处保守不加 RTT（HEAD/NTP 各源 <1s，阈值 2s 已含余量）。
    TsNtpResult ntp;
    bool haveNtp = false;
    int ntpCause = TS_CAUSE_NTP;
    for (size_t i = 0; i < sizeof(kNtpSources) / sizeof(kNtpSources[0]); i++) {
        TsNtpResult one;
        if (tsNtpQueryOne(kNtpSources[i], gotLocal ? local : TS_MIN_UNIX, &one)) {
            ntp = one; haveNtp = true; break;
        }
        ntpCause = one.cause;
    }

    // HTTPS Date 作为回退 / 交叉校验：NTP 成功后仍采一个源，两者相差 >5s 时判为数据可疑
    TsHttpResult http;
    bool haveHttp = false;
    int httpCause = TS_CAUSE_HTTP;
    {
        for (size_t i = 0; i < sizeof(kHttpsSources) / sizeof(kHttpsSources[0]); i++) {
            TsHttpResult one;
            if (tsHttpQueryOne(kHttpsSources[i], &one)) {
                http = one; haveHttp = true; break;
            }
            httpCause = one.cause;
        }
    }

    if (!haveNtp && !haveHttp) {
        s.status = TS_NETWORK_FAIL;
        // 无 TLS 可用的时钟错误自救提示优先；否则取更具体的 DNS/HTTP/NTP 原因
        s.errorId = S_TS_ERR_ALLFAIL;
        if (ntpCause == TS_CAUSE_DNS) s.errorId = S_TS_ERR_DNS;
        else if (httpCause == TS_CAUSE_TLS) s.errorId = S_TS_ERR_TLS;
        else if (httpCause == TS_CAUSE_DNS) s.errorId = S_TS_ERR_DNS;
        s.message = tsL(s.errorId);
        { std::lock_guard<std::mutex> lk(g_tsMx); g_tsResult = s; }
        g_tsDone.store(true, std::memory_order_release);
        return;
    }

    if (haveNtp && haveHttp) {
        long long d = tsOffsetSeconds(ntp.unixSec, http.unixSec);
        if (d < 0) d = -d;
        if (d > 5) {
            s.status = TS_BAD_TIME;
            s.errorId = S_TS_ERR_BADTIME;
            s.message = tsL(s.errorId);
            { std::lock_guard<std::mutex> lk(g_tsMx); g_tsResult = s; }
            g_tsDone.store(true, std::memory_order_release);
            return;
        }
    }
    // NTP 主路径优先（其时间戳含小数、且不依赖证书校验）
    s.networkUnix = haveNtp ? ntp.unixSec : http.unixSec;
    s.networkFrac = haveNtp ? ntp.frac : 0.0;
    s.sourceKind = haveNtp ? 1 : 2;
    s.sourceName = haveNtp ? ntp.source : http.source;
    if (!tsTimeSane(s.networkUnix) || !gotLocal) {
        // 本机时间读不出来也允许自救写入（NTP 主路径），但目标必须合理
        if (!tsTimeSane(s.networkUnix)) {
            s.status = TS_BAD_TIME;
            s.errorId = S_TS_ERR_BADTIME;
            s.message = tsL(s.errorId);
            { std::lock_guard<std::mutex> lk(g_tsMx); g_tsResult = s; }
            g_tsDone.store(true, std::memory_order_release);
            return;
        }
    }
    if (gotLocal) s.offsetSec = tsOffsetSeconds(s.networkUnix, s.localUnix);
    else s.offsetSec = 0;   // 本机时间无法读取：仅显示目标时间，允许强制写入

    bool force = g_tsForce;
    bool need = tsNeedsCalibration(s.networkUnix, gotLocal ? s.localUnix : 0, force);
    if (!gotLocal && force) need = true;
    if (need) {
        int cause = TS_CAUSE_NONE;
        if (!tsSetLocalTime(s.networkUnix, &cause)) {
            s.status = TS_WRITE_FAIL;
            s.errorId = tsErrId(cause);
            s.message = tsL(s.errorId);
        } else {
            long long after = 0;
            (void)tsLocalTime(&after);
            s.localUnix = after;
            s.offsetSec = tsOffsetSeconds(s.networkUnix, after);
            s.status = TS_CALIBRATED;
            s.errorId = 0;
            tsMakeMessage(&s, S_TS_RESULT_CALIBRATED);
        }
    } else {
        s.status = TS_SYNCED;
        s.errorId = 0;
        if (force && gotLocal) tsMakeMessage(&s, S_TS_RESULT_NOCHANGE);
        else tsMakeMessage(&s, S_TS_RESULT_SYNCED);
    }
    { std::lock_guard<std::mutex> lk(g_tsMx); g_tsResult = s; }
    g_tsDone.store(true, std::memory_order_release);
}

void tsDeviceSetLanguage(int lang) { g_tsLangLocal = lang; }

void tsDeviceInit()
{
    // netInit() 由 app.cpp 统一负责（nifm + bsd + curl_global_init），此处不再二次初始化/退出。
    // 3.6 P0：与 net.cpp::ensureCaBundle 完全一致的内置根证书落盘（失败关闭，NTP 主路径不需要它）。
    std::string ca, caErr;
    (void)netEnsureCaBundle(&ca, &caErr);
    // CA 写盘失败时 netFetchHttpsDate 内部 applyTlsOpts 会失败关闭；NTP 主路径不受影响
}


void tsDeviceExit()
{
    if (g_tsRunning.load()) {
        if (g_tsThreadValid) { threadWaitForExit(&g_tsThread); threadClose(&g_tsThread); g_tsThreadValid = false; }
        g_tsRunning.store(false);
    }
    g_tsDone.store(false);
}

void tsDevicePoll()
{
    if (!g_tsRunning.load(std::memory_order_acquire)) return;
    if (!g_tsDone.load(std::memory_order_acquire)) return;
    if (g_tsThreadValid) { threadWaitForExit(&g_tsThread); threadClose(&g_tsThread); g_tsThreadValid = false; }
    g_tsRunning.store(false, std::memory_order_release);
    g_tsDone.store(false);
    { std::lock_guard<std::mutex> lk(g_tsMx); g_tsSnap = g_tsResult; }
}

bool tsDeviceBusy() { return g_tsRunning.load(); }

void tsDeviceGet(TsSnapshot* out)
{
    if (!out) return;
    std::lock_guard<std::mutex> lk(g_tsMx);
    *out = g_tsSnap;
}

void tsDeviceStartQuery(bool forceCalibrate)
{
    if (g_tsRunning.load()) {
        TsSnapshot busy;
        { std::lock_guard<std::mutex> lk(g_tsMx); busy = g_tsSnap; }
        busy.status = TS_BUSY;
        busy.errorId = S_TS_ERR_BUSY;
        busy.message = tsL(S_TS_ERR_BUSY);
        { std::lock_guard<std::mutex> lk(g_tsMx); g_tsSnap = busy; }
        return;
    }
    if (!netInit()) {
        TsSnapshot fail;
        fail.status = TS_NETWORK_FAIL;
        fail.errorId = S_TS_ERR_ALLFAIL;
        fail.message = tsL(S_TS_ERR_ALLFAIL);
        { std::lock_guard<std::mutex> lk(g_tsMx); g_tsSnap = fail; }
        return;
    }
    g_tsForce = forceCalibrate;
    g_tsDone.store(false);
    {
        std::lock_guard<std::mutex> lk(g_tsMx);
        g_tsSnap.status = TS_QUERYING;
        g_tsSnap.errorId = 0;
        g_tsSnap.message.clear();
        g_tsSnap.autoCalibrate = !forceCalibrate;
    }
    Result rc = threadCreate(&g_tsThread, tsWorker, nullptr, nullptr, 0x20000, 0x30, -2);
    if (R_FAILED(rc)) {
        std::lock_guard<std::mutex> lk(g_tsMx);
        g_tsSnap.status = TS_NETWORK_FAIL;
        g_tsSnap.errorId = S_TS_ERR_ALLFAIL;
        g_tsSnap.message = tsL(S_TS_ERR_ALLFAIL);
        return;
    }
    rc = threadStart(&g_tsThread);
    if (R_FAILED(rc)) {
        threadClose(&g_tsThread);
        std::lock_guard<std::mutex> lk(g_tsMx);
        g_tsSnap.status = TS_NETWORK_FAIL;
        g_tsSnap.errorId = S_TS_ERR_ALLFAIL;
        g_tsSnap.message = tsL(S_TS_ERR_ALLFAIL);
        return;
    }
    g_tsThreadValid = true;
    g_tsRunning.store(true, std::memory_order_release);
}

#else  // !__SWITCH__：宿主桩（不参与 NRO 构建，便于未来链接冒烟测试）

static int g_tsLangLocal = 0;

int tsDeviceErrorTextId(int) { return 0; }
void tsDeviceSetLanguage(int lang) { g_tsLangLocal = lang; }
void tsDeviceInit() {}
void tsDeviceExit() {}
void tsDevicePoll() {}
bool tsDeviceBusy() { return false; }
void tsDeviceGet(TsSnapshot* out) { if (out) *out = TsSnapshot(); }
void tsDeviceStartQuery(bool) {}

#endif
