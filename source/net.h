#pragma once
#include <string>

struct ReleaseInfo {
    bool ok = false;
    std::string tag;    // 例如 2.6.5
    std::string date;   // YYYY-MM-DD
    std::string url;    // html_url
    std::string body;   // 更新说明（截断）
};

// 初始化网络（socket + nifm + curl），返回 false 表示完全不可用
bool netInit();
void netExit();

// 拉取 GitHub 最新 release：repo 形如 "ppkantorski/Ultrahand-Overlay"
bool netFetchLatest(const char* repo, ReleaseInfo* out);

// 去掉 tag 前缀 v / V
std::string netCleanTag(const std::string& tag);
