#pragma once
#include <string>

// 插件 × 固件适配表（3.2）
// 数据来源：各项目 README / GitHub Release 说明，核对日期 2026-12-20。
// 原则：只记录项目自己声明的支持范围；没有声明的诚实标为「未声明（未验证）」，不猜测。

enum CompatStatus {
    COMPAT_OK = 0,     // 声明范围覆盖当前固件
    COMPAT_NOTE = 1,   // 在范围内，但有注意事项
    COMPAT_BAD = 2,    // 明确超出声明范围（max < 当前）
    COMPAT_UNKNOWN = 3 // 未声明固件范围（未验证）
};

struct CompatEntry {
    const char* key;         // kDb key（与 DB 条目对应）
    bool        declared;    // 项目是否明确声明了固件支持范围
    const char* minFw;       // 含；空串 = 未声明下限
    const char* maxFw;       // 含；空串 = 未声明上限
    bool        caveat;      // 在范围内但需注意 -> COMPAT_NOTE
    const char* note[3];     // zh / en / ru 注意事项短句（可空串）
    const char* source;      // README / release 依据 URL
    const char* checked;     // 核对日期 YYYY-MM-DD
};

extern const CompatEntry kCompat[];
extern const int kCompatCount;
extern const char* const COMPAT_CHECKED;

const CompatEntry* compatFind(const std::string& key);
int  compatVerCmp(const std::string& a, const std::string& b);
CompatStatus compatEval(const CompatEntry* e, const std::string& fw);
// 例如 "16.0.0 – 23.6.0" / "≥ 16.0.0" / "≤ 21.0.0" / "23.6.0"；未声明返回空串
std::string compatRangeText(const CompatEntry* e);