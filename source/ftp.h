#pragma once
#include <string>

// 内置 FTP 服务（匿名，端口 5000，根目录 sdmc:）
bool ftpStart();
void ftpStop();
bool ftpRunning();
std::string ftpLocalIp();
std::string ftpLastEvent();
