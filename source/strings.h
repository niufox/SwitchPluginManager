#pragma once

enum { LNG_ZH = 0, LNG_EN = 1, LNG_RU = 2, LNG_COUNT = 3 };

// 插件类型
enum { KIND_SYSMOD = 0, KIND_OVERLAY = 1, KIND_TOOL = 2 };

struct DbEntry {
    const char* tid;                    // Title ID（工具类可为空串）
    const char* name;                   // 显示名
    const char* latest;                 // 最新版本
    const char* date;                   // 发布/更新日期 YYYY-MM-DD
    const char* url;                    // 官方地址
    const char* desc[LNG_COUNT];        // 简介（三种语言）
    int kind;
    int essential;                      // 1 = 推荐必装
};

extern const DbEntry kDb[];
extern const int kDbCount;

// 界面文案索引
enum {
    S_TITLE = 0,
    S_TAB_INSTALLED, S_TAB_RECOMMEND, S_TAB_CRASH, S_TAB_ABOUT,
    S_ENABLED, S_DISABLED, S_UNKNOWN,
    S_LATEST, S_INSTALLED_ON, S_OUTDATED, S_MATCH_DB, S_NOT_IN_DB,
    S_INSTALLED_TAG, S_NOT_INSTALLED_TAG,
    S_HINT_KEYS, S_NO_DATA, S_DETAIL, S_BACK,
    S_FW, S_DB_DATE, S_COUNT_MODS, S_COUNT_OVL, S_COUNT_NRO,
    S_CRASH_FOUND, S_CRASH_NONE, S_CRASH_ADVICE, S_CRASH_SAVED, S_CRASH_SAVE_FAIL,
    S_CRASH_SEARCH, S_CRASH_RAWTEXT,
    S_ADV_SYSMOD, S_ADV_ABORT, S_ADV_DATAABORT, S_ADV_SAFE,
    S_ABOUT_TEXT,
    S_COUNT
};

extern const char* const SZ[S_COUNT][LNG_COUNT];
