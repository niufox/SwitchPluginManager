#pragma once
#include <string>
#include <vector>

// 内置轻量 MCP 服务器（Streamable HTTP，POST /mcp）+ SD 卡读写工具（3.2.0）
struct McpLogEntry {
    std::string time;
    std::string tool;
    bool ok = true;
    int ms = 0;
    std::string summary;
};

struct McpStatus {
    bool running = false;
    int port = 8765;
    std::string ip;          // 本机局域网 IP（检测失败为 127.0.0.1）
    std::string url;         // http://<ip>:<port>/mcp
    std::string urlWithKey;  // 配置了 token 时附带 ?key=<token>
    std::string token;       // 空 = 免鉴权（仅内网）
    std::string lastError;
    bool readOnly = false;
    bool allowReboot = false;
    unsigned long long requests = 0;
    std::vector<McpLogEntry> log;   // 最近 8 条
};

void mcpSetRoot(const std::string& root);
void mcpSetSystem(const std::string& fw, const std::string& model);
void mcpReloadConfig();                       // 读取 config.ini 的 mcp_port / mcp_token / mcp_ro / mcp_allow_reboot
void mcpStart();
void mcpStop();
bool mcpIsRunning();
void mcpGetStatus(McpStatus* out);
void mcpSetReadOnly(bool ro);
void mcpToggleReadOnly();
bool mcpTakeRebootRequest();                  // 主线程轮询：MCP 请求重启到 hekate
// 主线程周期调用：更新给 MCP 工具使用的诊断快照
void mcpUpdateSnapshot(const std::string& diagText, const std::string& fixText);
// 3.6 P0-3：主程序设置重启门禁；返回 false 表示当前禁止重启（后台任务进行中）
void mcpSetRebootGate(bool (*fn)(std::string* reason));

// 纯逻辑入口（宿主单测 / socket 线程共用）
std::string mcpHttpHandle(const std::string& method, const std::string& target, const std::string& headers,
                          const std::string& body, int* status, std::string* contentType, std::string* extraHeaders);
std::string mcpHandleRpcBody(const std::string& body, const std::string& clientIp);
void mcpSetConfigForTest(int port, const std::string& token, bool ro, bool allowReboot);
void mcpSetIpForTest(const std::string& ip);
void mcpSetRunningForTest(bool r);
void mcpSetRequestsForTest(unsigned long long n);
