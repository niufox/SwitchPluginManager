#pragma once
#include <string>
#include "net.h"

// 极简 JSON DOM：容忍任意空白、转义、\uXXXX（含代理对），用于解析 GitHub Release。
// 纯 C++，不依赖 libnx/libcurl，可在电脑上跑单元测试。
bool ghParseRelease(const std::string& js, ReleaseInfo* out);

// 去掉 tag 前缀 v/V 并截取到 x.y.z
std::string netCleanTag(const std::string& tag);