#pragma once
// 3.6 对时工具：Switch 设备层（网络 I/O / 系统时间读写），NRO 侧走 __SWITCH__ 实现，宿主侧为空桩。
// 纯逻辑（解析/判定/文案分类）在 timesync.h/.cpp，宿主测试直接覆盖。
#include "timesync.h"

#include <string>
#include <stdint.h>

struct TsSnapshot {
    int status = TS_IDLE;            // TsStatus
    int errorId = 0;                 // strings.h 的 S_TS_ERR_* 文案 id（0 = 无错误）
    long long localUnix = 0;         // 最近一次采样的本机时间
    long long networkUnix = 0;       // 采到的可信网络时间
    double networkFrac = 0.0;        // 网络时间小数部分（NTP 时有效）
    long long offsetSec = 0;         // 网络 - 本机
    int sourceKind = 0;              // 0 = 无, 1 = NTP, 2 = HTTPS Date
    std::string sourceName;          // 命中的硬编码源名（仅用于 UI 显示）
    std::string message;             // 人话结果说明（已本地化）
    long long checkedAt = 0;         // 采样完成时刻（本机秒）
    bool autoCalibrate = false;      // 本次是否允许超阈值自动写入
};

// 主线程调用：启动/查询/校准；均为异步（线程 + 快照），不阻塞渲染循环。
// 文案本地化：由 app.cpp 每帧同步当前 g_lang（宿主桩为空实现）
void tsDeviceSetLanguage(int lang);

void tsDeviceInit();
void tsDeviceExit();
void tsDevicePoll();                 // 每帧合并后台结果
bool tsDeviceBusy();
void tsDeviceGet(TsSnapshot* out);
void tsDeviceStartQuery(bool forceCalibrate);   // A = 查询（可自动校准）/ X = 手动强制校准

// 仅设备层测试/诊断用：把失败原因归一化到 S_TS_ERR_* 文案 id（人话，不含错误码）
int tsDeviceErrorTextId(int cause);
