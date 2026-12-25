// 3.6 对时工具纯逻辑宿主单测（无 libnx / 无网络 I/O）
// g++ -std=c++17 -Wall -Wextra -Isource tools/timesync_test.cpp source/timesync.cpp -o /tmp/timesync_test && /tmp/timesync_test
#include <cstdio>
#include <cstring>
#include <string>
#include "timesync.h"

static int g_fail = 0;
static int g_pass = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); } \
} while (0)

static uint32_t be32ForTest(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// 1994-11-06 08:49:37 UTC 的 Unix 秒（RFC 7231 示例），用于日历算法交叉验证
static const long long kRfcExample = 784111777LL;
// 2026-01-01T00:00:00Z
static const long long kY2026 = 1767225600LL;

int main()
{
    // ---------------------------------------------------------------- 状态分类
    CHECK(tsStatusClass(TS_IDLE) == 0 && tsStatusClass(TS_QUERYING) == 0, "class neutral");
    CHECK(tsStatusClass(TS_SYNCED) == 1 && tsStatusClass(TS_CALIBRATED) == 1, "class success");
    CHECK(tsStatusClass(TS_NETWORK_FAIL) == 2 && tsStatusClass(TS_BAD_TIME) == 2 &&
          tsStatusClass(TS_WRITE_FAIL) == 2, "class error");
    CHECK(std::string(tsStatusKey(TS_CALIBRATED)) == "calibrated", "status key calibrated");
    CHECK(std::string(tsStatusKey(TS_NETWORK_FAIL)) == "network_fail", "status key network_fail");
    CHECK(!tsStatusIsError(TS_SYNCED) && tsStatusIsError(TS_WRITE_FAIL), "status is error");

    // ---------------------------------------------------------------- 合理性与偏差
    CHECK(tsTimeSane(TS_MIN_UNIX), "min sane inclusive");
    CHECK(!tsTimeSane(TS_MIN_UNIX - 1), "before 2020 rejected");
    CHECK(tsTimeSane(TS_MAX_UNIX - 1), "before 2100 sane");
    CHECK(!tsTimeSane(TS_MAX_UNIX), "2100+ rejected");
    CHECK(!tsTimeSane(0) && !tsTimeSane(-1), "epoch/zero rejected");
    CHECK(tsOffsetSeconds(kY2026 + 7, kY2026) == 7, "offset positive");
    CHECK(tsOffsetSeconds(kY2026 - 9, kY2026) == -9, "offset negative");
    CHECK(tsOffsetSeconds(-9000000000000LL, 9000000000000LL) == -200000000000LL, "offset overflow capped");

    CHECK(!tsNeedsCalibration(kY2026 + 1, kY2026, false), "1s not auto calibrated");
    CHECK(!tsNeedsCalibration(kY2026 + TS_CALIBRATE_THRESHOLD, kY2026, false), "exactly threshold not calibrated");
    CHECK(tsNeedsCalibration(kY2026 + 3, kY2026, false), "3s auto calibrated");
    CHECK(tsNeedsCalibration(kY2026 - 100, kY2026, false), "clock behind auto calibrated");
    CHECK(tsNeedsCalibration(kY2026 + 1, kY2026, true), "forced 1s calibrated");
    CHECK(!tsNeedsCalibration(kY2026, kY2026, true), "forced equal no write");
    CHECK(!tsNeedsCalibration(0, kY2026, true), "insane target never written");
    CHECK(tsVerifyReadback(kY2026, kY2026 + TS_VERIFY_TOLERANCE), "readback within tolerance");
    CHECK(!tsVerifyReadback(kY2026, kY2026 + 4), "readback outside tolerance");
    CHECK(!tsVerifyReadback(TS_MAX_UNIX + 10, TS_MAX_UNIX + 10), "readback insane target");
    CHECK(tsFormatOffset(0, 0) == "+0.00 s", "offset zero text");
    CHECK(tsFormatOffset(-1, 0.25) == "-1.25 s", "offset negative frac");
    CHECK(tsFormatOffset(1, 0.5) == "+1.50 s", "offset positive frac");
    CHECK(tsFormatOffset(-1, 0.999) != "-0.00 s", "no negative zero");
    CHECK(tsFormatOffset(90, 0) == "+1 min", "offset minutes");
    CHECK(tsFormatOffset(-7200, 0) == "-2 h", "offset hours");
    CHECK(tsFormatOffset(172800, 0) == "+2 d", "offset days");
    CHECK(tsFormatUtc(kY2026) == "2026-01-01 00:00:00 UTC", "utc 2026");
    CHECK(tsFormatUtc(kRfcExample) == "--", "utc before 2020 = placeholder");
    CHECK(tsFormatUtc(0) == "--", "utc insane = placeholder");

    // ---------------------------------------------------------------- HTTP Date
    long long t = 0;
    CHECK(tsParseHttpDate("Sun, 06 Nov 1994 08:49:37 GMT", &t) == false, "RFC 7231 example year 1994 out of sane range");
    CHECK(tsParseHttpDate("Fri, 01 Jan 2027 00:00:00 GMT", &t) && t == 1798761600LL, "IMF 2027");
    CHECK(tsParseHttpDate("Date: Tue, 15 Jul 2025 12:34:56 GMT", &t) && t == 1752582896LL, "Date prefix + trim");
    CHECK(tsParseHttpDate("  Tue, 15 Jul 2025 12:34:56 UTC  ", &t) && t == 1752582896LL, "UTC tz + whitespace");
    CHECK(tsParseHttpDate("15 Jul 2025 12:34:56 GMT", &t) && t == 1752582896LL, "no weekday IMF");
    CHECK(tsParseHttpDate("Sunday, 06-Nov-94 08:49:37 GMT", &t) == false, "RFC850 1994 out of sane range");
    CHECK(tsParseHttpDate("Wednesday, 15-Jul-25 12:34:56 GMT", &t) && t == 1752582896LL, "RFC850 2-digit year");
    CHECK(tsParseHttpDate("Tuesday, 01-Jan-30 00:00:00 GMT", &t) && t == 1893456000LL, "RFC850 2030 pivot");
    CHECK(tsParseHttpDate("Tue Jul 15 12:34:56 2025", &t) && t == 1752582896LL, "asctime single-space day");
    CHECK(tsParseHttpDate("Tue Jul  5 02:04:06 2025", &t) && t == 1751681046LL, "asctime double-space day");
    CHECK(!tsParseHttpDate("", &t), "empty date");
    CHECK(!tsParseHttpDate("garbage", &t), "garbage date");
    CHECK(!tsParseHttpDate("Fri, 31 Feb 2027 00:00:00 GMT", &t), "invalid calendar day");
    CHECK(!tsParseHttpDate("Fri, 01 Jan 2027 25:00:00 GMT", &t), "invalid hour");
    CHECK(!tsParseHttpDate("Fri, 01 Jan 2027 00:00:00 EST", &t), "non-GMT rejected");
    CHECK(!tsParseHttpDate("", &t), "empty date");

    std::string hdr = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\ndate: Tue, 15 Jul 2025 12:34:56 GMT\r\n\r\n";
    std::string dv;
    CHECK(tsExtractDateHeader(hdr, &dv), "extract date header");
    CHECK(dv == "Tue, 15 Jul 2025 12:34:56 GMT", "date header value");
    CHECK(tsParseHttpDate(dv, &t) && t == 1752582896LL, "extracted date parses");
    CHECK(!tsExtractDateHeader("HTTP/1.1 200 OK\r\nServer: x\r\n\r\n", &dv), "missing date header");
    CHECK(!tsExtractDateHeader("Date:\r\n", &dv), "empty date header");

    // ---------------------------------------------------------------- NTP 请求构造
    uint8_t req[12];
    CHECK(tsBuildNtpRequest(req, kY2026) == 12, "build 12-byte request");
    CHECK(req[0] == 0x1B, "LI/VN/Mode header");
    uint32_t want = (uint32_t)(uint64_t)(kY2026 + TS_NTP_UNIX_OFFSET);
    CHECK(be32ForTest(req + 8) == want, "transmit timestamp");
    for (int i = 1; i < 8; i++) CHECK(req[i] == 0, "request zeroed fields");
    uint8_t req2[12];
    tsBuildNtpRequest(req2, 0);   // 设备时钟严重错误
    CHECK(req2[0] == 0x1B && be32ForTest(req2 + 8) != 0, "insane clock still sends valid header");

    // ---------------------------------------------------------------- NTP era / 时间戳
    long long u = 0;
    uint32_t ntp2026 = (uint32_t)(uint64_t)(kY2026 + TS_NTP_UNIX_OFFSET);
    CHECK(tsNtpTimestampToUnix(ntp2026, kY2026, &u) && u == kY2026, "NTP 2026 roundtrip");
    // era/2036 回绕：实现以「已知合理参考时刻」选最近 era；参考超出可信窗口时
    // 夹到 TS_MIN_UNIX，因此 2086 这类值不会被选出来（明确范围，不写坏设备时间）。
    long long y2086 = kY2026 + (1LL << 32);
    CHECK(y2086 > TS_MAX_UNIX, "2086 is outside trusted range");
    CHECK(tsNtpTimestampToUnix(ntp2026, y2086 - 3600, &u) && u == kY2026, "insane reference clamped to sane era");
    CHECK(tsNtpTimestampToUnix(ntp2026, kY2026, &u) && u == kY2026, "NTP era before 2036 wrap");
    // ntpSec=0 对应 2036-02-07（era 1 起点），在可信范围内，属合法时间值
    CHECK(tsNtpTimestampToUnix(0, kY2026, &u) && u == 2085978496LL, "NTP 2036 era boundary in range");
    CHECK(!tsNtpTimestampToUnix(ntp2026, TS_MIN_UNIX, nullptr), "null output rejected");

    // ---------------------------------------------------------------- NTP 应答解析
    uint8_t pkt[TS_NTP_PACKET_SIZE];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x24;          // LI=0 VN=4 Mode=4 (server)
    pkt[1] = 2;             // stratum
    memcpy(pkt + 24 + 4, req, 8);   // Originate 回显请求的后 8 字节
    uint32_t tx = (uint32_t)(uint64_t)(kY2026 + 5 + TS_NTP_UNIX_OFFSET);
    pkt[40] = (uint8_t)(tx >> 24); pkt[41] = (uint8_t)(tx >> 16);
    pkt[42] = (uint8_t)(tx >> 8);  pkt[43] = (uint8_t)tx;
    uint32_t frac = 0x80000000u;    // 0.5 s
    pkt[44] = (uint8_t)(frac >> 24); pkt[45] = (uint8_t)(frac >> 16);
    pkt[46] = (uint8_t)(frac >> 8);  pkt[47] = (uint8_t)frac;
    double f = 0;
    std::string err;
    CHECK(tsParseNtpResponse(pkt, sizeof(pkt), kY2026, req, &u, &f, &err) && u == kY2026 + 5, "valid NTP reply");
    CHECK(f > 0.499 && f < 0.501, "NTP fraction 0.5");
    CHECK(err.empty(), "no error on success");
    CHECK(!tsParseNtpResponse(pkt, 47, kY2026, req, &u, nullptr, &err) && err == "bad packet length", "short packet");
    CHECK(!tsParseNtpResponse(nullptr, 48, kY2026, req, &u), "null packet");
    uint8_t bad[TS_NTP_PACKET_SIZE];
    memcpy(bad, pkt, sizeof(bad)); bad[0] = 0xE4;   // LI=3 unsynchronized
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u, nullptr, &err) && !err.empty(), "LI=3 rejected");
    memcpy(bad, pkt, sizeof(bad)); bad[0] = 0x1C;   // VN=3, Mode=4
    CHECK(tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "NTPv3 reply accepted");
    memcpy(bad, pkt, sizeof(bad)); bad[0] = 0x0C;   // VN=1
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "NTPv1 rejected");
    memcpy(bad, pkt, sizeof(bad)); bad[0] = 0x23;   // mode=3 client
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "client mode rejected");
    memcpy(bad, pkt, sizeof(bad)); bad[1] = 0;      // stratum 0 (kiss-o'-death)
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "stratum 0 rejected");
    memcpy(bad, pkt, sizeof(bad)); bad[1] = 16;
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "stratum >15 rejected");
    memcpy(bad, pkt, sizeof(bad)); bad[28] ^= 1;    // originate mismatch
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u, nullptr, &err) &&
          err == "originate timestamp mismatch", "originate echo check");
    memcpy(bad, pkt, sizeof(bad)); memset(bad + 40, 0, 8);
    CHECK(!tsParseNtpResponse(bad, sizeof(bad), kY2026, req, &u), "empty transmit rejected");
    // 参考远超可信窗口时夹到 TS_MIN_UNIX，仍解析为 2026 的合法值，绝不会被 era 回绕带偏
    long long u2 = 0;
    CHECK(tsParseNtpResponse(pkt, sizeof(pkt), y2086 - 7200, req, &u2) && u2 == kY2026 + 5,
          "far reference clamped, no bogus era");

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
