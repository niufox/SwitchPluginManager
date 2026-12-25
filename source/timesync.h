#pragma once
// 3.6 对时工具：与 libnx / 网络 I/O 完全隔离的纯逻辑（宿主 CI 单测直接编译）。
// 网络 I/O、NTP/HTTPS 源表与系统时间读写在 app.cpp 的 __SWITCH__ 层实现。
#include <string>
#include <stddef.h>
#include <stdint.h>

// ------------------------------------------------------------------ 常量与边界
// NTP 纪元 1900-01-01 到 Unix 纪元 1970-01-01 的秒数
static const long long TS_NTP_UNIX_OFFSET = 2208988800LL;
// 可信时间范围：拒绝 <2020-01-01 / >=2100-01-01，避免把设备时间写坏
static const long long TS_MIN_UNIX = 1577836800LL;   // 2020-01-01T00:00:00Z
static const long long TS_MAX_UNIX = 4102444800LL;   // 2100-01-01T00:00:00Z（不含）
// 偏差超过该阈值才写入（或用户主动按「校准」）
static const long long TS_CALIBRATE_THRESHOLD = 2LL;
// 写后回读的容忍偏差（秒）
static const long long TS_VERIFY_TOLERANCE = 3LL;
static const size_t TS_NTP_PACKET_SIZE = 48;

// ------------------------------------------------------------------ 状态分类
// 设备层把失败原因归一化成这些类别，UI 只显示人话文案，不露裸错误码。
enum TsStatus {
    TS_IDLE = 0,          // 未测过
    TS_QUERYING = 1,      // 正在查询时间源
    TS_SYNCED = 2,        // 偏差在阈值内，无需写入
    TS_CALIBRATED = 3,    // 写入成功且回读通过
    TS_NETWORK_FAIL = 4,  // 所有时间源失败
    TS_BAD_TIME = 5,      // 时间源值不合理 / 各源相互矛盾
    TS_WRITE_FAIL = 6,    // 系统调用写入或回读校验失败
    TS_BUSY = 7           // 已有查询/校准在进行
};
// 状态 -> 文案分类（例如「成功」类共享一种颜色/措辞）；供宿主单测与 UI 共用
int tsStatusClass(int status);
const char* tsStatusKey(int status);   // 稳定的 ASCII 键（"synced" 等）
bool tsStatusIsError(int status);

// ------------------------------------------------------------------ 时间合理性 / 判定
bool tsTimeSane(long long unixSec);
// 偏差 = 网络目标时间 - 本机时间（秒）
long long tsOffsetSeconds(long long networkUnix, long long localUnix);
// 自动写入条件：时间合理 + 偏差绝对值 > 阈值；force=true 表示用户主动触发（仍需时间合理）
bool tsNeedsCalibration(long long networkUnix, long long localUnix, bool force);
// 写入后回读：目标与读回值都在合理范围且差值在容忍范围内
bool tsVerifyReadback(long long targetUnix, long long readbackUnix);
// 偏差的人类可读文本（无 i18n 依赖；"0 s" / "+1.23 s" / "-2.00 s" / ">1 h" 之类）
std::string tsFormatOffset(long long offsetSec, double fracSec = 0.0);
// UTC 日历文本 YYYY-MM-DD HH:MM:SS（纯整数算法，不依赖 gmtime/localtime）
std::string tsFormatUtc(long long unixSec);

// ------------------------------------------------------------------ HTTP Date 解析（RFC 7231 / 850 / asctime）
// 输入为完整的 Date 头值（可带 "Date:" 前缀 / 首尾空白）；成功返回 Unix 秒。
bool tsParseHttpDate(const std::string& value, long long* out);
// 从完整响应头块里抓 Date: 行（大小写不敏感，忽略续行）
bool tsExtractDateHeader(const std::string& headers, std::string* valueOut);

// ------------------------------------------------------------------ NTP / SNTP
// 构造 12 字节最小 SNTP 客户端请求（LI=0,VN=4,Mode=3，Transmit Timestamp = 客户端 Unix 时间）
// out 至少 12 字节；返回写入长度 12
size_t tsBuildNtpRequest(uint8_t out[12], long long clientUnix);
// 解析 48 字节 NTPv4 应答；校验 LI/VN/Mode/Stratum/Transmit 非零/originate 回显，
// 返回 Unix 秒到 out，可选输出四舍五入的小数部分到 fracOut。
// referenceUnix 用于 era/2036 回绕选择：NTP 32 位秒数相对该参考时间取最近 era
// （本设备时间可能严重错误，因此调用方传「已知合理」的参考，如编译期/固件日期或另一次采样）。
bool tsParseNtpResponse(const uint8_t* packet, size_t len, long long referenceUnix,
                        const uint8_t origin[12], long long* out, double* fracOut = nullptr,
                        std::string* err = nullptr);
// NTP 64 位时间戳（秒 + 1/2^32 小数）转 Unix 秒；era 选择规则同上
bool tsNtpTimestampToUnix(uint32_t ntpSec, long long referenceUnix, long long* out);
