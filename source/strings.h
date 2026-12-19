#pragma once

enum { LNG_ZH = 0, LNG_EN = 1, LNG_RU = 2, LNG_COUNT = 3 };

// 插件类型
enum { KIND_SYS = 0, KIND_OVL = 1, KIND_TOOL = 2 };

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
};

extern const DbEntry kDb[];
extern const int kDbCount;
extern const char* const DB_DATE;

// 界面文案
enum {
    S_APP = 0, S_SUB,
    S_T_INST, S_T_REC, S_T_CRASH, S_T_ABOUT,
    S_KIND_SYS, S_KIND_OVL, S_KIND_TOOL,
    S_ON, S_OFF,
    S_LOCAL, S_LATEST, S_RELEASE,
    S_UPTODATE, S_UPDATE, S_UNKNOWN, S_NOTINST,
    S_CHECKING, S_DONE, S_NETFAIL, S_NOENTRY,
    S_ESSENTIAL,
    S_HINT_MAIN, S_HINT_DETAIL,
    S_EMPTY,
    S_LINK_SAVED,
    S_EXPORTED, S_EXPORT_FAIL,
    S_CRASH_EMPTY, S_CRASH_TID, S_ADVICE,
    S_ABOUT, S_HELP,
    S_FW, S_PLUGINS, S_DBDATE,
    S_BACK, S_OPEN, S_CHECK,
    S_DETAIL, S_PATH, S_STATUS, S_VERDICT,
    S_ADV_ABORT, S_ADV_DATAABORT, S_ADV_TID, S_ADV_GENERIC,
    S_TOUCH, S_SCANNING,
    S_T_TRANS, S_FTP_TITLE, S_FTP_ON, S_FTP_OFF, S_FTP_HINT,
    S_MTP_TITLE, S_MTP_HINT, S_MTP_NOFILE,
    S_UMS_TITLE, S_UMS_HINT,
    S_LAUNCH, S_STOP, S_IPLINE,
    S_RB_TITLE, S_RB_HINT, S_RB_OK, S_RB_MISS, S_RB_SRC, S_RB_PREP,
    S_COUNT
};

extern const char* const SZ[S_COUNT][LNG_COUNT];
