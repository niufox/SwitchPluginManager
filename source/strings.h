#pragma once
#include <stdint.h>

#define PM_VERSION "3.4.0"

enum { LNG_ZH = 0, LNG_EN = 1, LNG_RU = 2, LNG_COUNT = 3 };

// 插件类型
enum { KIND_SYS = 0, KIND_OVL = 1, KIND_TOOL = 2 };

// 0xAABBGGRR（与 framebuffer 一致）
#define RGB24(r, g, b) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | 0xFF000000u)

struct DbEntry {
    const char* key;                 // contents 目录里的 TID，或文件名
    const char* name;                // 显示名
    const char* repo;                // GitHub owner/repo，空串=无仓库
    const char* latest;              // 离线时的兜底最新版本
    const char* date;                // 该版本发布日期
    const char* url;                 // 下载页
    const char* desc[LNG_COUNT];     // 简介（zh/en/ru）
    int kind;
    int essential;                   // 1 = 推荐必装
    const char* icon;                // 2~3 字符图标字
    uint32_t    color;               // 图标底色（NEXUS 同色系低饱和明度阶）
    const char* asset_hint;          // 从 release 资产里挑文件时优先匹配的关键词（小写）
};

extern DbEntry kDb[];   // 可被在线版本信息就地刷新 latest/date/url
extern const int kDbCount;
extern const char* const DB_DATE;

// 界面文案
enum {
    S_APP = 0, S_SUB,
    S_T_INST, S_T_REC, S_T_BOOT, S_T_DIAG, S_T_ABOUT,
    S_KIND_SYS, S_KIND_OVL, S_KIND_TOOL,
    S_ON, S_OFF, S_STATUS, S_ON_OFF,
    S_LOCAL, S_LATEST, S_RELEASE,
    S_UPTODATE, S_UPDATE, S_UNKNOWN,
    S_INSTALLED, S_NOTINST, S_INSTALL,
    S_EMPTY, S_HINT_MAIN, S_HELP_KEYS,

    S_CHECKING, S_DONE, S_NETFAIL, S_NOENTRY,
    S_ESSENTIAL,
    S_DOWNLOADING, S_INSTALLING, S_INSTALL_OK, S_INSTALL_FAIL, S_NOASSET, S_INSTALL_DESC,

    S_TOGGLED_ON, S_TOGGLED_OFF, S_REBOOT_NEEDED,

    S_EXPORTED, S_EXPORT_FAIL,
    S_CRASH_EMPTY, S_CRASH_TID, S_ADVICE,
    S_ADV_ABORT, S_ADV_DATAABORT, S_ADV_TID, S_ADV_GENERIC,

    S_RB_TITLE, S_RB_HINT, S_RB_OK, S_RB_MISS, S_RB_NONE, S_RB_ACTION, S_RB_SRC, S_RB_PREP, S_RB_UMS,

    S_ABOUT, S_HELP,
    S_FW, S_PLUGINS, S_DBDATE, S_TOUCH, S_BACK, S_VERDICT, S_LOCAL_VER, S_LATEST_VER,

    S_DIAG_SCANNING, S_DIAG_RESCAN, S_LEVEL_OK, S_LEVEL_WARN, S_LEVEL_BAD,
    S_D_PKG, S_D_FUSEE, S_D_HBL, S_D_PATCH, S_D_MODS, S_D_NCA, S_D_FREE, S_D_DNS, S_D_CRASH, S_D_ERR,
    S_A_FUSEE, S_A_HBL, S_A_PATCH, S_A_NCA, S_A_FREE, S_A_ERRTABLE,
    S_ERRTABLE_TXT,

    // 3.1 新增
    S_RB_BADPAYLOAD, S_RB_PREPARED, S_RB_PREP_FAIL, S_RB_REBOOTING, S_RB_FAIL,
    S_RB_CONFIRM_TITLE, S_RB_CONFIRM_BODY, S_RB_CONFIRM_YES, S_RB_CONFIRM_NO, S_RB_TARGET,
    S_CRASH_VIEW, S_CRASH_MORE, S_FAIL, S_BAK_NOTE, S_EMPTY_HINT, S_RB_MODEL,
    S_LEVEL_INFO, S_HINT_BOOT, S_HINT_DIAG, S_HINT_ABOUT,

    // 3.2 新增：后台下载 / 完成弹框 / 缓存 / 镜像配置
    S_BG_STARTED, S_BG_BUSY, S_BG_FETCH, S_BG_DOWNLOAD, S_BG_INSTALL, S_BG_FAILED,
    S_BG_SOURCE, S_BG_DIRECT,
    S_DL_DONE_TITLE, S_DL_LATER_HINT, S_DL_INSTALL_NOW, S_DL_LATER, S_DL_HINT_JOBDLG,
    S_DL_CACHED, S_DL_INSTALL_CACHE, S_DL_CLEAN_CACHE, S_DL_CACHE_CLEANED, S_DL_CACHE_SAVED,
    S_NO_CACHE,
    S_NET_CONFIG, S_NET_MIRRORS, S_NET_ON, S_NET_OFF, S_NET_DIRECT_FIRST, S_NET_MIRROR_FIRST,
    S_NET_MIRROR_LIST, S_NET_CONFIG_PATH,

    // 3.2 追加：诊断修复 / fix.txt / 自身更新
    S_D_BOOT, S_A_PKG, S_A_BOOT,
    S_FIX_HBL, S_FIX_FUSEE, S_FIX_PATCH, S_FIX_CLEAN, S_FIX_BOOT, S_FIX_CRASH,
    S_FIX_HINT, S_FIX_RUN, S_FIX_DONE, S_FIX_FAIL, S_FIX_CLEANED,
    S_FIXTXT_EXPORT, S_FIXTXT_DONE_TITLE, S_FIXTXT_BODY, S_FIXTXT_UMS, S_FIXTXT_CLOSE,
    S_FIXTXT_HINT, S_FIXTXT_FAIL,
    S_UPDATE_SRC, S_APP_UPDATE,
    S_COMPAT_OK, S_COMPAT_NOTE, S_COMPAT_BAD, S_COMPAT_UNKNOWN,
    S_COMPAT_LINE, S_COMPAT_SRC, S_COMPAT_RANGE, S_COMPAT_CURRENT, S_COMPAT_STILL_DL,
    S_COMPAT_YES, S_COMPAT_NO, S_COMPAT_D_MISSING, S_COMPAT_SUM,
    S_COMPAT_CONFIRM_TITLE, S_D_COMPAT, S_A_COMPAT,
    S_T_MCP, S_MCP_RUNNING, S_MCP_STOPPED, S_MCP_URL, S_MCP_TOKEN, S_MCP_TOKEN_NONE,
    S_MCP_MODE, S_MCP_RO, S_MCP_RW, S_MCP_REQUESTS, S_MCP_LOG, S_MCP_LOG_EMPTY,
    S_MCP_USAGE, S_MCP_START, S_MCP_STOP, S_MCP_RO_TOGGLE, S_MCP_HINT, S_ABOUT_MCP,
    S_MCP_STARTED, S_MCP_STOPPED_TOAST, S_MCP_FAILED, S_MCP_RO_ON, S_MCP_RO_OFF,

    // 3.3 新增：后台下载等待池
    S_WAIT_TITLE, S_WAIT_ADDED, S_WAIT_DUP, S_WAIT_EMPTY, S_WAIT_EMPTY_HINT,
    S_WAIT_CURRENT, S_WAIT_NONE, S_WAIT_QUEUED, S_WAIT_REMOVED, S_WAIT_REMOVE,

    // 3.3 新增：在线实时版本检测 + 自更新
    S_UPD_AUTO, S_SELFUPD_AVAIL, S_SELFUPD_ACT, S_SELFUPD_DONE, S_SELFUPD_FAIL, S_APP_UP_TO_DATE,
    S_COUNT
};

extern const char* const SZ[S_COUNT][LNG_COUNT];