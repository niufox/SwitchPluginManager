// 3.6 对时工具纯逻辑实现（无 libnx / 无网络 I/O / 无异常与 RTTI）
#include "timesync.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

// ------------------------------------------------------------------ 状态分类
int tsStatusClass(int status)
{
    switch (status) {
    case TS_IDLE:
    case TS_QUERYING:
    case TS_BUSY:        return 0;   // 中性
    case TS_SYNCED:
    case TS_CALIBRATED:  return 1;   // 成功
    case TS_NETWORK_FAIL:
    case TS_BAD_TIME:
    case TS_WRITE_FAIL:  return 2;   // 失败
    default:             return 2;
    }
}

const char* tsStatusKey(int status)
{
    switch (status) {
    case TS_IDLE:          return "idle";
    case TS_QUERYING:      return "querying";
    case TS_SYNCED:        return "synced";
    case TS_CALIBRATED:    return "calibrated";
    case TS_NETWORK_FAIL:  return "network_fail";
    case TS_BAD_TIME:      return "bad_time";
    case TS_WRITE_FAIL:    return "write_fail";
    case TS_BUSY:          return "busy";
    default:               return "unknown";
    }
}

bool tsStatusIsError(int status)
{
    return tsStatusClass(status) == 2;
}

// ------------------------------------------------------------------ 时间合理性 / 判定
bool tsTimeSane(long long unixSec)
{
    return unixSec >= TS_MIN_UNIX && unixSec < TS_MAX_UNIX;
}

long long tsOffsetSeconds(long long networkUnix, long long localUnix)
{
    // 防溢出：先限幅到合理区间外的小范围，绝不做无保护减法
    const long long kCap = 100000000000LL;   // ~3170 年，远超合理时间
    if (networkUnix > kCap) networkUnix = kCap;
    if (networkUnix < -kCap) networkUnix = -kCap;
    if (localUnix > kCap) localUnix = kCap;
    if (localUnix < -kCap) localUnix = -kCap;
    return networkUnix - localUnix;
}

bool tsNeedsCalibration(long long networkUnix, long long localUnix, bool force)
{
    if (!tsTimeSane(networkUnix)) return false;
    long long d = tsOffsetSeconds(networkUnix, localUnix);
    if (d < 0) d = -d;
    if (force) return d > 0;   // 用户主动触发：时间合理且确实有偏差就写
    return d > TS_CALIBRATE_THRESHOLD;
}

bool tsVerifyReadback(long long targetUnix, long long readbackUnix)
{
    if (!tsTimeSane(targetUnix) || !tsTimeSane(readbackUnix)) return false;
    long long d = tsOffsetSeconds(targetUnix, readbackUnix);
    if (d < 0) d = -d;
    return d <= TS_VERIFY_TOLERANCE;
}

std::string tsFormatOffset(long long offsetSec, double fracSec)
{
    // 只对 |offset| < 60s 显示小数，且 frac 不改变符号语义
    long long a = offsetSec < 0 ? -offsetSec : offsetSec;
    char b[64];
    if (a < 60) {
        double v = (double)offsetSec + (offsetSec < 0 ? -fracSec : fracSec);
        if (v < 0 && v > -0.005) v = 0;   // 避免 "-0.00 s"
        snprintf(b, sizeof(b), "%+.2f s", v);
    } else if (a < 3600) {
        snprintf(b, sizeof(b), "%+lld min", offsetSec / 60);
    } else if (a < 86400) {
        snprintf(b, sizeof(b), "%+lld h", offsetSec / 3600);
    } else {
        snprintf(b, sizeof(b), "%+lld d", offsetSec / 86400);
    }
    return std::string(b);
}

// ------------------------------------------------------------------ UTC 日历（Howard Hinnant 的 civil_from_days，纯整数）
static void civilFromDays(long long z, int* y, unsigned* m, unsigned* d)
{
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);            // [0, 146096]
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long yy = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    yy += (*m <= 2);
    *y = (int)yy;
}

std::string tsFormatUtc(long long unixSec)
{
    if (!tsTimeSane(unixSec)) return "--";
    long long days = unixSec / 86400;
    long long sod = unixSec % 86400;
    if (sod < 0) { sod += 86400; days--; }
    int y; unsigned m, d;
    civilFromDays(days, &y, &m, &d);
    char b[64];
    snprintf(b, sizeof(b), "%04d-%02u-%02u %02lld:%02lld:%02lld UTC",
             y, m, d, sod / 3600, (sod / 60) % 60, sod % 60);
    return std::string(b);
}

static long long daysFromCivil(int y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

// ------------------------------------------------------------------ HTTP Date
static std::string tsTrim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

static std::string tsLower(std::string s)
{
    for (size_t i = 0; i < s.size(); i++)
        if (s[i] >= 'A' && s[i] <= 'Z') s[i] = (char)(s[i] - 'A' + 'a');
    return s;
}

static bool tsIsDigits(const std::string& s, size_t a, size_t n)
{
    if (a + n > s.size()) return false;
    for (size_t i = a; i < a + n; i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

static int tsNum(const std::string& s, size_t a, size_t n)
{
    int v = 0;
    for (size_t i = a; i < a + n; i++) v = v * 10 + (s[i] - '0');
    return v;
}

static int tsMonthNum(const std::string& s, size_t a)
{
    if (a + 3 > s.size()) return 0;
    std::string m = tsLower(s.substr(a, 3));
    static const char* kMonths[12] = { "jan", "feb", "mar", "apr", "may", "jun",
                                       "jul", "aug", "sep", "oct", "nov", "dec" };
    for (int i = 0; i < 12; i++) if (m == kMonths[i]) return i + 1;
    return 0;
}

static bool tsIsLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

static bool tsValidCalendar(int y, int mo, int d, int h, int mi, int se, int* yearOut)
{
    if (mo < 1 || mo > 12 || d < 1 || h < 0 || h > 23 || mi < 0 || mi > 59 || se < 0 || se > 60) return false;
    static const int mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    int mx = mdays[mo - 1] + ((mo == 2 && tsIsLeap(y)) ? 1 : 0);
    if (d > mx) return false;
    if (se == 60) se = 59;   // 闰秒：按 59 处理，不引入时间倒退
    if (yearOut) *yearOut = y;
    return true;
}

static long long tsCalendarToUnix(int y, int mo, int d, int h, int mi, int se)
{
    return daysFromCivil(y, (unsigned)mo, (unsigned)d) * 86400LL + h * 3600LL + mi * 60LL + se;
}

// RFC 7231 IMF-fixdate: "Sun, 06 Nov 1994 08:49:37 GMT"
static bool tsParseImf(const std::string& v, long long* out)
{
    // 允许省略星期与逗号（部分代理会这么做）；至少要有 "DD Mon YYYY HH:MM:SS GMT"
    size_t p = 0;
    if (v.size() >= 5 && v[3] == ',' && v[4] == ' ') p = 5;   // "Sun, "
    if (p + 24 > v.size()) return false;
    if (!tsIsDigits(v, p, 2) || v[p + 2] != ' ') return false;
    if (!tsIsDigits(v, p + 7, 4) || v[p + 6] != ' ' || v[p + 11] != ' ') return false;
    if (!tsIsDigits(v, p + 12, 2) || v[p + 14] != ':' ||
        !tsIsDigits(v, p + 15, 2) || v[p + 17] != ':' || !tsIsDigits(v, p + 18, 2)) return false;
    std::string tz = tsLower(tsTrim(v.substr(p + 20)));
    if (tz != "gmt" && tz != "utc") return false;
    int mo = tsMonthNum(v, p + 3);
    int y = 0;
    int day = tsNum(v, p, 2), yr = tsNum(v, p + 7, 4);
    int hh = tsNum(v, p + 12, 2), mm = tsNum(v, p + 15, 2), ss = tsNum(v, p + 18, 2);
    if (!mo || !tsValidCalendar(yr, mo, day, hh, mm, ss, &y)) return false;
    *out = tsCalendarToUnix(y, mo, day, hh, mm, ss > 59 ? 59 : ss);
    return true;
}

// RFC 850: "Sunday, 06-Nov-94 08:49:37 GMT"（两位年份按 RFC 7231 规则：+50 年视为未来则减 100）
static bool tsParseRfc850(const std::string& v, long long* out)
{
    size_t comma = v.find(',');
    if (comma == std::string::npos) return false;
    std::string s = tsTrim(v.substr(comma + 1));
    if (s.size() < 22) return false;
    if (!tsIsDigits(s, 0, 2) || s[2] != '-' || s[6] != '-') return false;
    if (!tsIsDigits(s, 7, 2) || s[9] != ' ') return false;
    if (!tsIsDigits(s, 10, 2) || s[12] != ':' ||
        !tsIsDigits(s, 13, 2) || s[15] != ':' || !tsIsDigits(s, 16, 2)) return false;
    std::string tz = tsLower(tsTrim(s.substr(18)));
    if (tz != "gmt" && tz != "utc") return false;
    int mo = tsMonthNum(s, 3);
    int two = tsNum(s, 7, 2);
    // 参考点固定为构建/交付期的合理年份 2026；2036 之后的 NTP era 边界由 NTP 侧单独处理
    int yr = (two >= 70) ? 1900 + two : 2000 + two;
    if (yr > 2026 + 50) yr -= 100;
    int y = 0, day = tsNum(s, 0, 2);
    int hh = tsNum(s, 10, 2), mm = tsNum(s, 13, 2), ss = tsNum(s, 16, 2);
    if (!mo || !tsValidCalendar(yr, mo, day, hh, mm, ss, &y)) return false;
    *out = tsCalendarToUnix(y, mo, day, hh, mm, ss > 59 ? 59 : ss);
    return true;
}

// asctime: "Sun Nov  6 08:49:37 1994"
static bool tsParseAsctime(const std::string& v, long long* out)
{
    if (v.size() < 24) return false;
    std::string s = v;
    // 规范 "Sun Nov  6"（双空格补零）；也接受 "Sun Nov 6"
    std::string moStr = tsLower(s.substr(4, 3));
    int mo = tsMonthNum(moStr, 0);
    if (!mo) return false;
    size_t q = 8;
    if (s[q] == ' ') q++;
    // 日可能是一位（无前导空格时用 8 位固定布局），用时间前的空格反推
    size_t t = s.find(' ', q);
    if (t == std::string::npos) return false;
    size_t nd = t - q;
    if (nd != 1 && nd != 2) return false;
    if (!tsIsDigits(s, q, nd)) return false;
    int day = 0;
    for (size_t i = q; i < t; i++) day = day * 10 + (s[i] - '0');
    t += 1;
    if (t + 13 > s.size()) return false;
    if (!tsIsDigits(s, t, 2) || s[t + 2] != ':' ||
        !tsIsDigits(s, t + 3, 2) || s[t + 5] != ':' || !tsIsDigits(s, t + 6, 2) || s[t + 8] != ' ') return false;
    if (!tsIsDigits(s, t + 9, 4)) return false;
    int y = 0, yr = tsNum(s, t + 9, 4);
    int hh = tsNum(s, t, 2), mm = tsNum(s, t + 3, 2), ss = tsNum(s, t + 6, 2);
    if (!tsValidCalendar(yr, mo, day, hh, mm, ss, &y)) return false;
    *out = tsCalendarToUnix(y, mo, day, hh, mm, ss > 59 ? 59 : ss);
    return true;
}

bool tsParseHttpDate(const std::string& value, long long* out)
{
    if (!out) return false;
    std::string v = tsTrim(value);
    std::string low = tsLower(v);
    if (low.compare(0, 5, "date:") == 0) v = tsTrim(v.substr(5));
    if (v.empty() || v.size() > 128) return false;
    long long t = 0;
    if (tsParseImf(v, &t) || tsParseRfc850(v, &t) || tsParseAsctime(v, &t)) {
        if (!tsTimeSane(t)) return false;
        *out = t;
        return true;
    }
    return false;
}

bool tsExtractDateHeader(const std::string& headers, std::string* valueOut)
{
    if (!valueOut) return false;
    size_t p = 0;
    while (p < headers.size()) {
        size_t e = headers.find('\n', p);
        if (e == std::string::npos) e = headers.size();
        std::string line = tsTrim(headers.substr(p, e - p));
        p = e + 1;
        if (line.size() < 6) continue;
        if (tsLower(line.substr(0, 5)) != "date:") continue;
        *valueOut = tsTrim(line.substr(5));
        return !valueOut->empty();
    }
    return false;
}

// ------------------------------------------------------------------ NTP / SNTP
size_t tsBuildNtpRequest(uint8_t out[12], long long clientUnix)
{
    if (!out) return 0;
    memset(out, 0, 12);
    out[0] = 0x1B;   // LI=00 (no warning), VN=100 (v4), Mode=011 (client)
    if (!tsTimeSane(clientUnix)) clientUnix = TS_MIN_UNIX;   // 设备时钟错误时仍发合法 NTP 时间戳
    uint32_t ntpSec = (uint32_t)(uint64_t)(clientUnix + TS_NTP_UNIX_OFFSET);
    out[8]  = (uint8_t)(ntpSec >> 24);
    out[9]  = (uint8_t)(ntpSec >> 16);
    out[10] = (uint8_t)(ntpSec >> 8);
    out[11] = (uint8_t)ntpSec;
    return 12;
}

bool tsNtpTimestampToUnix(uint32_t ntpSec, long long referenceUnix, long long* out)
{
    if (!out) return false;
    // NTP 32 位秒数每 2^32 秒（约 136 年）回绕一次（era 0 起于 1900）。
    // 以 referenceUnix（已知合理的参考时刻，例如上一次可信采样 / 编译期日期）为中心取最近 era。
    long long ref = referenceUnix;
    if (!tsTimeSane(ref)) ref = TS_MIN_UNIX;
    long long refNtp = ref + TS_NTP_UNIX_OFFSET;   // 约 3.8e9，64 位安全
    long long baseEra = refNtp >> 32;
    long long best = 0, bestDiff = 0;
    bool have = false;
    for (long long era = baseEra - 1; era <= baseEra + 1; era++) {
        if (era < 0) continue;
        long long cand = (era << 32) | (long long)ntpSec;
        long long diff = cand > refNtp ? cand - refNtp : refNtp - cand;
        if (!have || diff < bestDiff) { have = true; best = cand; bestDiff = diff; }
    }
    if (!have) return false;
    long long unixSec = best - TS_NTP_UNIX_OFFSET;
    if (!tsTimeSane(unixSec)) return false;
    *out = unixSec;
    return true;
}

static uint32_t be32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

bool tsParseNtpResponse(const uint8_t* packet, size_t len, long long referenceUnix,
                        const uint8_t origin[12], long long* out, double* fracOut,
                        std::string* err)
{
    if (err) err->clear();
    if (!out) { if (err) *err = "no output"; return false; }
    if (!packet || len != TS_NTP_PACKET_SIZE) { if (err) *err = "bad packet length"; return false; }
    uint8_t li = (uint8_t)(packet[0] >> 6);
    uint8_t vn = (uint8_t)((packet[0] >> 3) & 7);
    uint8_t mode = (uint8_t)(packet[0] & 7);
    if (li == 3) { if (err) *err = "server clock unsynchronized"; return false; }
    if (vn < 3 || vn > 4) { if (err) *err = "unsupported NTP version"; return false; }
    if (mode != 4) { if (err) *err = "not a server reply"; return false; }
    uint8_t stratum = packet[1];
    if (stratum == 0 || stratum > 15) { if (err) *err = "bad stratum / kiss-o'-death"; return false; }
    // Originate Timestamp（32..39）必须回显我们请求的后 8 字节，防串包/伪造应答
    if (origin && memcmp(packet + 24 + 4, origin, 8) != 0) {
        if (err) *err = "originate timestamp mismatch";
        return false;
    }
    uint32_t txSec = be32(packet + 40), txFrac = be32(packet + 44);
    if (txSec == 0 && txFrac == 0) { if (err) *err = "empty transmit timestamp"; return false; }
    long long unixSec = 0;
    if (!tsNtpTimestampToUnix(txSec, referenceUnix, &unixSec)) {
        if (err) *err = "timestamp out of sane range";
        return false;
    }
    *out = unixSec;
    if (fracOut) *fracOut = (double)txFrac / 4294967296.0;
    return true;
}
