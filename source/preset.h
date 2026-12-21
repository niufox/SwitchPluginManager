#pragma once
// 3.5：一键预设套餐 + 插件依赖（纯逻辑，无 libnx 依赖，可被宿主机单测）
#include <vector>
#include <string>

struct Preset {
    const char* id;
    const char* name[3];      // zh / en / ru
    const char* desc[3];
    const char* const* keys;  // kDb key 列表（允许继续用 NULL 结尾）
};

extern const Preset kPresets[];
extern const int kPresetCount;

// 某 kDb key 的前置依赖（kDb key 列表，NULL 结尾；无依赖返回空表）
const char* const* presetDepsOf(const std::string& key);

// 把 key 列表解析为 kDb 下标（跳过未知 key；保持顺序）
std::vector<int> presetResolveKeys(const char* const* keys);

// 生成安装顺序：依赖在前、已安装的不列入。installed 按 kDb 下标给出。
// 支持递归依赖并去重（同一项只出现一次）。
std::vector<int> presetPlan(int presetIdx, const std::vector<bool>& installed);
std::vector<int> presetDepPlan(int dbIndex, const std::vector<bool>& installed);