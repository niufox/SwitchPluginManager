#include "preset.h"
#include "strings.h"
#include <cstring>

// ------------------------------------------------------------------ 依赖表
// 依据：各项目 README。只有明确的硬依赖才写在这里：
//   - Ultrahand Overlay（ovlmenu.ovl）由 nx-ovlloader 加载，没有它组合键唤不出覆盖菜单
//   - 覆盖菜单类 .ovl 依赖 nx-ovlloader；ReverseNX-RT 另需 SaltyNX
struct DepDef { const char* key; const char* deps[4]; };
static const DepDef kDeps[] = {
    { "ovlmenu.ovl",                { "420000000007E51A", nullptr } },
    { "Status-Monitor-Overlay.ovl", { "420000000007E51A", nullptr } },
    { "ReverseNX-RT.ovl",           { "420000000007E51A", "0000000000534C56", nullptr } },
    { "ovlSysmodules.ovl",          { "420000000007E51A", nullptr } },
    { "fastCFWswitch.ovl",          { "420000000007E51A", nullptr } },
};

const char* const* presetDepsOf(const std::string& key)
{
    static const char* const kEmpty[1] = { nullptr };
    for (size_t i = 0; i < sizeof(kDeps) / sizeof(kDeps[0]); i++)
        if (key == kDeps[i].key) return kDeps[i].deps;
    return kEmpty;
}

// ------------------------------------------------------------------ 预设套餐
static const char* const kStarterKeys[] = {
    "420000000000000B",   // sys-patch
    "420000000007E51A",   // nx-ovlloader
    "ovlmenu.ovl",        // Ultrahand Overlay
    nullptr
};
static const char* const kPowerKeys[] = {
    "420000000000000B", "420000000007E51A", "ovlmenu.ovl",
    "00FF0000636C6BFF",   // sys-clk
    "010000000000bd00",   // MissionControl
    "Status-Monitor-Overlay.ovl",
    "0000000000534C56",   // SaltyNX
    "ReverseNX-RT.ovl",
    "690000000000000D",   // sys-con
    "0100000000000352",   // emuiibo
    "ovlSysmodules.ovl",
    "fastCFWswitch.ovl",
    nullptr
};
static const char* const kToolsKeys[] = {
    "ftpd.nro",
    "420000000000000E",   // sys-ftpd
    "DBI.nro",
    "Goldleaf.nro",
    "JKSV.nro",
    "Checkpoint.nro",
    "appstore.nro",       // hb-appstore
    "sphaira.nro",
    nullptr
};
static const char* const kStreamKeys[] = {
    "00FF0000A53BB665",   // SysDVR
    "Moonlight-Switch.nro",
    "4200000000000010",   // ldn_mitm
    "4200000000005453",   // tailscale-nx
    nullptr
};

const Preset kPresets[] = {
    { "starter",
      { "新手基础包", "Starter kit", "Базовый набор" },
      { "破解机起步三件套：运行时补丁 + 覆盖菜单加载器 + 覆盖菜单本体。",
        "The three essentials to get started: runtime patches, overlay loader and the overlay menu.",
        "Три основы для старта: патчи подписи, загрузчик оверлеев и само меню оверлея." },
      kStarterKeys },
    { "power",
      { "折腾全家桶", "Power-user bundle", "Полный набор" },
      { "基础包 + 超频、手柄、状态监控、SaltyNX、串流外设与模块管理。",
        "Starter kit plus overclocking, controllers, status monitor, SaltyNX, sys-con, emuiibo and more.",
        "Базовый набор плюс разгон, геймпады, монитор состояния, SaltyNX, sys-con, emuiibo и др." },
      kPowerKeys },
    { "tools",
      { "文件与工具", "Files & tools", "Файлы и утилиты" },
      { "FTP 传文件、安装器、存档备份与自制商店/应用商店。",
        "FTP transfer, installers, save backup and homebrew stores.",
        "FTP-передача, установщики, бэкап сохранений и магазины homebrew." },
      kToolsKeys },
    { "stream",
      { "串流与联机", "Streaming & LAN", "Стриминг и сеть" },
      { "画面串流到 PC、Moonlight 游戏串流、局域网联机与远程组网。",
        "Stream screen to PC, Moonlight game streaming, LAN play and remote networking.",
        "Стриминг экрана на ПК, Moonlight, LAN-игра и удалённая сеть." },
      kStreamKeys },
};
const int kPresetCount = (int)(sizeof(kPresets) / sizeof(kPresets[0]));

static int dbIndexByKey(const char* key)
{
    for (int i = 0; i < kDbCount; i++)
        if (strcmp(kDb[i].key, key) == 0) return i;
    return -1;
}

std::vector<int> presetResolveKeys(const char* const* keys)
{
    std::vector<int> out;
    if (!keys) return out;
    for (int i = 0; keys[i]; i++) {
        int di = dbIndexByKey(keys[i]);
        if (di >= 0) out.push_back(di);
    }
    return out;
}

// 递归展开依赖：dep 在前，item 在后；已安装或已入列的跳过
static void addWithDeps(int di, const std::vector<bool>& installed, std::vector<int>& out, std::vector<bool>& queued, int depth)
{
    if (di < 0 || di >= kDbCount || depth > 8) return;
    if (di < (int)installed.size() && installed[di]) return;
    if (queued[di]) return;
    const char* const* deps = presetDepsOf(kDb[di].key ? kDb[di].key : "");
    for (int i = 0; deps[i]; i++) {
        int dd = dbIndexByKey(deps[i]);
        if (dd >= 0) addWithDeps(dd, installed, out, queued, depth + 1);
    }
    if (queued[di]) return;
    queued[di] = true;
    out.push_back(di);
}

std::vector<int> presetPlan(int presetIdx, const std::vector<bool>& installed)
{
    std::vector<int> out;
    if (presetIdx < 0 || presetIdx >= kPresetCount) return out;
    std::vector<bool> queued((size_t)kDbCount, false);
    std::vector<int> keys = presetResolveKeys(kPresets[presetIdx].keys);
    for (size_t i = 0; i < keys.size(); i++)
        addWithDeps(keys[i], installed, out, queued, 0);
    return out;
}

std::vector<int> presetDepPlan(int dbIndex, const std::vector<bool>& installed)
{
    std::vector<int> out;
    if (dbIndex < 0 || dbIndex >= kDbCount) return out;
    std::vector<bool> queued((size_t)kDbCount, false);
    queued[dbIndex] = true;   // 不把自己列进依赖清单
    const char* const* deps = presetDepsOf(kDb[dbIndex].key ? kDb[dbIndex].key : "");
    for (int i = 0; deps[i]; i++) {
        int dd = dbIndexByKey(deps[i]);
        if (dd >= 0) addWithDeps(dd, installed, out, queued, 0);
    }
    return out;
}