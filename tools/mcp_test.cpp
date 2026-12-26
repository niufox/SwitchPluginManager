// Host unit + real-socket smoke tests for the built-in MCP server (source/mcp.cpp).
// Build: g++ -std=gnu++17 -Wall -Wextra -Isource tools/mcp_test.cpp source/mcp.cpp source/unzip.cpp -lz -lpthread -o /tmp/mcp_test
#include "mcp.h"
#ifdef MCP_TEST_NO_ZLIB
#include "unzip.h"
// CI 宿主镜像未带 zlib 头文件：只验证 MCP 其余功能时用桩代替 unzip.cpp
bool zipExtract(const std::string&, const std::string&, UnzipResult* u, const std::string&, const std::vector<std::string>*)
{ if (u) u->err = "zlib not available in host test build"; return false; }
#endif

#include <arpa/inet.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const std::string& what)
{
    if (ok) { g_pass++; printf("  ok   %s\n", what.c_str()); }
    else { g_fail++; printf("  FAIL %s\n", what.c_str()); }
}
static bool has(const std::string& s, const char* n)
{
    if (s.find(n) != std::string::npos) return true;
    // tools/call 的文本位于 JSON 字符串中（引号被转义）：对反转义后的副本再查一次
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '"') { u += '"'; i++; }
        else u += s[i];
    }
    return u.find(n) != std::string::npos;
}
static void writeFile(const std::string& p, const std::string& c)
{
    FILE* f = fopen(p.c_str(), "wb");
    if (f) { fwrite(c.data(), 1, c.size(), f); fclose(f); }
}
static std::string readFile(const std::string& p)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return "";
    std::string s; char b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    fclose(f); return s;
}

static std::string unescapeQuotes(const std::string& s)
{
    std::string u;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '"') { u += '"'; i++; }
        else u += s[i];
    }
    return u;
}
static std::string strField(const std::string& resp, const char* key)
{
    std::string u = unescapeQuotes(resp);
    std::string pat = std::string("\"") + key + "\":\"";
    size_t p = u.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    size_t e = u.find('"', p);
    if (e == std::string::npos) return "";
    return u.substr(p, e - p);
}

static std::string callTool(const std::string& name, const std::string& args)
{
    return mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{\"name\":\"" + name + "\",\"arguments\":" + args + "}}", "test");
}

static bool rebootGateBusy(std::string* why)
{
    if (why) *why = "background job is still running";
    return false;
}
static bool rebootGateIdle(std::string*) { return true; }

int main()
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string rootA = "/tmp/pmmcp_t1";
    const std::string rootB = "/tmp/pmmcp_t2";
    system(("rm -rf " + rootA + " " + rootB + " && mkdir -p " + rootA + "/switch/PluginManager " + rootB + "/switch/PluginManager " + rootB + "/atmosphere").c_str());

    printf("== config.ini parsing ==\n");
    writeFile(rootB + "/switch/PluginManager/config.ini", "mirrors=1\nmcp_port=18801\nmcp_token=tok123\nmcp_ro=1\nmcp_allow_reboot=1\n");
    mcpSetRoot(rootB);
    mcpSetSystem("23.6.0", "Test Switch");
    mcpSetIpForTest("192.168.1.50");
    mcpReloadConfig();
    McpStatus st;
    mcpGetStatus(&st);
    check(st.port == 18801 && st.token == "tok123" && st.readOnly && st.allowReboot, "config.ini mcp_* keys loaded");
    check(st.url == "http://192.168.1.50:18801/mcp", "status URL uses detected IP and port");
    check(st.urlWithKey == "http://192.168.1.50:18801/mcp?key=tok123", "URL with ?key=");

    printf("== JSON-RPC handshake ==\n");
    std::string r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-03-26\",\"capabilities\":{},\"clientInfo\":{\"name\":\"t\",\"version\":\"1\"}}}", "test");
    check(has(r, "\"protocolVersion\":\"2025-03-26\"") && has(r, "\"capabilities\":{\"tools\"") && has(r, "\"serverInfo\"") && has(r, "\"name\":\"switch-plugin-manager\""), "initialize result fields");
    check(has(r, "Call mcp_capabilities") && has(r, "CAN:") && has(r, "CANNOT:"), "initialize instructions include CAN/CANNOT capability list");
    r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", "test");
    check(r.empty(), "notifications/initialized -> no response");
    {
        std::string cap = callTool("mcp_capabilities", "{}");
        check(has(cap, "\"isError\":false") && has(cap, "\"can\":[") && has(cap, "\"cannot\":[") && has(cap, "\"limits\":{") && has(cap, "\"access_mode\":\"read-only\""), "mcp_capabilities returns structured can/cannot list (read-only mode here)");
        int cb = 0, sb = 0; bool str = false;
        for (size_t i = 0; i < cap.size(); i++) {
            char c = cap[i];
            if (str) { if (c == '\\' && i + 1 < cap.size()) i++; else if (c == '"') str = false; continue; }
            if (c == '"') str = true;
            else if (c == '{') cb++;
            else if (c == '}') cb--;
            else if (c == '[') sb++;
            else if (c == ']') sb--;
        }
        check(cb == 0 && sb == 0 && !str, "mcp_capabilities JSON balanced");
    }
    r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}", "test");
    check(has(r, "\"result\":{}"), "ping -> {}");
    r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"nope\"}", "test");
    check(has(r, "-32601"), "unknown method -> -32601");
    r = mcpHandleRpcBody("{bad json", "test");
    check(has(r, "-32700"), "bad JSON -> -32700");
    r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/list\"}", "test");
    check(has(r, "switch_info") && has(r, "sd_read_file") && has(r, "sd_delete") && has(r, "sd_restore") && has(r, "sd_unzip"), "tools/list contains SD tools");
    check(has(r, "reboot_to_hekate"), "reboot_to_hekate exposed only when mcp_allow_reboot=1 (here 1)");
    {
        // tools/list 必须是严格合法的 JSON：大括号/方括号配平，且每个工具对象都闭合
        int cb = 0, sb = 0; bool str = false;
        for (size_t i = 0; i < r.size(); i++) {
            char c = r[i];
            if (str) { if (c == '\\' && i + 1 < r.size()) i++; else if (c == '"') str = false; continue; }
            if (c == '"') str = true;
            else if (c == '{') cb++;
            else if (c == '}') cb--;
            else if (c == '[') sb++;
            else if (c == ']') sb--;
        }
        check(cb == 0 && sb == 0 && !str, "tools/list JSON braces/brackets balanced");
        check(has(r, "\"annotations\":{\"title\":\"switch_info\",\"readOnlyHint\":true,\"destructiveHint\":false}}"),
              "tools/list closes each tool object after annotations");
        check(r.find("]}") != std::string::npos, "tools/list ends with tools array");
    }

    printf("== read-only mode (config mcp_ro=1) ==\n");
    r = callTool("sd_write_file", "{\"path\":\"switch/test.txt\",\"content\":\"hi\"}");
    check(has(r, "\"isError\":true") && has(r, "只读模式"), "write blocked in read-only mode");
    r = callTool("sd_mkdir", "{\"path\":\"switch/newdir\"}");
    check(has(r, "\"isError\":true"), "mkdir blocked in read-only mode");
    r = callTool("reboot_to_hekate", "{}");
    check(has(r, "\"isError\":true"), "reboot blocked in read-only mode");

    printf("== read/write tools ==\n");
    mcpSetConfigForTest(18802, "", false, false);
    mcpGetStatus(&st);
    check(!st.readOnly && st.token.empty(), "forced rw config");
    r = callTool("tools_dummy", "{}");
    check(has(r, "unknown tool"), "unknown tool -> isError text");
    r = mcpHandleRpcBody("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/list\"}", "test");
    check(!has(r, "reboot_to_hekate"), "reboot tool hidden by default");
    check(has(r, "mcp_capabilities"), "tools/list contains mcp_capabilities");
    {
        std::string cap = callTool("mcp_capabilities", "{}");
        check(has(cap, "\"access_mode\":\"read-write\"") && has(cap, "\"reboot_tool_enabled\":false"), "mcp_capabilities reflects current access mode and reboot flag");
    }

    r = callTool("sd_mkdir", "{\"path\":\"switch/PluginManager/data\"}");
    check(has(r, "\"ok\":true") && has(r, "\"created\":true"), "sd_mkdir creates directory");
    r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"content\":\"hello \",\"mode\":\"create\"}");
    check(has(r, "\"ok\":true") && has(r, "\"backup\":null"), "sd_write_file create (new file, no backup)");
    r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"content\":\"world\",\"mode\":\"append\"}");
    check(has(r, "\"ok\":true") && has(r, "backup/mcp/") && has(r, "backup2\":null"), "append backs up old file, lists backup path");
    check(readFile(rootB + "/switch/PluginManager/data/a.txt") == "hello world", "append result correct");
    r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"content\":\"over\",\"mode\":\"overwrite\"}");
    check(has(r, "\"ok\":true") && readFile(rootB + "/switch/PluginManager/data/a.txt") == "over", "overwrite replaces content");
    r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"content\":\"x\",\"mode\":\"create\"}");
    check(has(r, "\"isError\":true"), "create mode refuses existing file");
    r = callTool("sd_write_file", "{\"path\":\"atmosphere/config.txt\",\"content\":\"v1\"}");
    r = callTool("sd_write_file", "{\"path\":\"atmosphere/config.txt\",\"content\":\"v2\"}");
    check(has(r, "backup2\":\"switch/PluginManager/backup/mcp/"), "critical system file backed up twice");

    r = callTool("sd_read_file", "{\"path\":\"switch/PluginManager/data/a.txt\"}");
    check(has(r, "\"content\":\"over\"") && has(r, "\"encoding\":\"utf-8\"") && has(r, "\"truncated\":false"), "sd_read_file text");
    r = callTool("sd_read_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"offset\":0,\"max_bytes\":2}");
    check(has(r, "\"content\":\"ov\"") && has(r, "\"truncated\":true"), "sd_read_file max_bytes + truncation flag");
    r = callTool("sd_read_file", "{\"path\":\"switch/PluginManager/data/a.txt\",\"offset\":2,\"max_bytes\":2}");
    check(has(r, "\"content\":\"er\"") && has(r, "\"truncated\":false"), "sd_read_file offset to EOF not truncated");
    writeFile(rootB + "/switch/PluginManager/data/bin.bin", std::string("\x00\x01\x02\xff", 4));
    r = callTool("sd_read_file", "{\"path\":\"switch/PluginManager/data/bin.bin\"}");
    check(has(r, "\"encoding\":\"base64\"") && has(r, "AAEC/w=="), "binary file returned as base64");

    r = callTool("sd_stat", "{\"path\":\"switch/PluginManager/data/a.txt\"}");
    check(has(r, "\"exists\":true") && has(r, "\"size\":4"), "sd_stat file");
    r = callTool("sd_stat", "{\"path\":\"does/not/exist\"}");
    check(has(r, "\"exists\":false"), "sd_stat missing");
    r = callTool("sd_list_dir", "{\"path\":\"switch/PluginManager/data\"}");
    check(has(r, "\"name\":\"a.txt\"") && has(r, "\"type\":\"file\"") && has(r, "\"mtime\":\"") && has(r, "\"name\":\"bin.bin\""), "sd_list_dir entries (name/type/size/mtime)");
    r = callTool("sd_search", "{\"path\":\"\",\"pattern\":\"*.txt\"}");
    check(has(r, "\"switch/PluginManager/data/a.txt\"") && has(r, "atmosphere/config.txt"), "sd_search recursive glob across subdirs");
    r = callTool("switch_info", "{}");
    check(has(r, "\"firmware\":\"23.6.0\"") && has(r, "\"sd\":{\"total_bytes\"") && has(r, "\"atmosphere\":"), "switch_info (model/firmware/atmosphere/sd)");

    printf("== safety: traversal / forbidden paths / keys ==\n");
    r = callTool("sd_read_file", "{\"path\":\"../etc/passwd\"}");
    check(has(r, "\"isError\":true") && has(r, "traversal"), "read ../ traversal refused");
    r = callTool("sd_write_file", "{\"path\":\"switch/../../evil.txt\",\"content\":\"x\"}");
    check(has(r, "\"isError\":true"), "write ../ traversal refused");
    r = callTool("sd_read_file", "{\"path\":\"nand:/foo\"}");
    check(has(r, "\"isError\":true") && has(r, "sdmc"), "non-sdmc device path refused");
    r = callTool("sd_read_file", "{\"path\":\"switch/prod.keys\"}");
    check(has(r, "\"isError\":true") && has(r, "keys"), "prod.keys read refused");
    r = callTool("sd_write_file", "{\"path\":\"title.keys\",\"content\":\"x\"}");
    check(has(r, "\"isError\":true"), "keys write refused");
    r = callTool("sd_read_file", "{\"path\":\"emuMMC/RAW1/00\"}");
    check(has(r, "\"isError\":true") && has(r, "emuMMC"), "emuMMC read refused");
    r = callTool("sd_write_file", "{\"path\":\"Nintendo/Contents/foo\",\"content\":\"x\"}");
    check(has(r, "\"isError\":true") && has(r, "Nintendo"), "write under /Nintendo/** refused");
    r = callTool("sd_delete", "{\"path\":\"Nintendo/save\"}");
    check(has(r, "\"isError\":true") && has(r, "Nintendo"), "delete under /Nintendo/** refused");
    r = callTool("sd_move", "{\"src\":\"switch/PluginManager/data/a.txt\",\"dst\":\"Nintendo/a.txt\"}");
    check(has(r, "\"isError\":true"), "move into /Nintendo/** refused");

    printf("== delete-to-trash / restore / move / rename ==\n");
    r = callTool("sd_delete", "{\"path\":\"switch/PluginManager/data/a.txt\"}");
    check(has(r, "\"ok\":true") && has(r, "switch/PluginManager/trash/") && !has(r, "\"isError\":true"), "sd_delete moves to trash (not physical)");
    check(!has(readFile(rootB + "/switch/PluginManager/data/a.txt"), "over"), "original removed after delete-to-trash");
    // extract trash path
    std::string tp;
    {
        std::string u;
        for (size_t i = 0; i < r.size(); i++) {
            if (r[i] == '\\' && i + 1 < r.size() && r[i + 1] == '"') { u += '"'; i++; } else u += r[i];
        }
        size_t p = u.find("\"moved_to_trash\":\"");
        if (p != std::string::npos) { p += 18; size_t e = u.find('"', p); tp = u.substr(p, e - p); }
    }
    check(!tp.empty() && has(readFile(rootB + "/" + tp), "over"), "trash copy keeps content");
    r = callTool("sd_restore", "{\"trash_path\":\"" + tp + "\"}");
    if (!(has(r, "\"ok\":true") && readFile(rootB + "/switch/PluginManager/data/a.txt") == "over")) printf("    restore resp: %s\n", r.c_str());
    check(has(r, "\"ok\":true") && readFile(rootB + "/switch/PluginManager/data/a.txt") == "over", "sd_restore brings file back");
    r = callTool("sd_restore", "{\"trash_path\":\"switch/PluginManager/data/a.txt\"}");
    check(has(r, "\"isError\":true"), "sd_restore refuses non-trash path");
    r = callTool("sd_move", "{\"src\":\"switch/PluginManager/data/bin.bin\",\"dst\":\"switch/PluginManager/data/bin2.bin\"}");
    check(has(r, "\"ok\":true") && readFile(rootB + "/switch/PluginManager/data/bin2.bin").size() == 4, "sd_move moves file");
    r = callTool("sd_rename", "{\"src\":\"switch/PluginManager/data/bin2.bin\",\"dst\":\"switch/PluginManager/data/bin3.bin\"}");
    check(has(r, "\"ok\":true") && readFile(rootB + "/switch/PluginManager/data/bin3.bin").size() == 4, "sd_rename alias works");

    printf("== regressions: self move/restore, mkdir-on-file, backup uniqueness ==\n");
    {
        writeFile(rootB + "/switch/PluginManager/data/self.txt", "keepme");
        r = callTool("sd_move", "{\"src\":\"switch/PluginManager/data/self.txt\",\"dst\":\"switch/PluginManager/data/self.txt\"}");
        check(has(r, "\"isError\":true") && readFile(rootB + "/switch/PluginManager/data/self.txt") == "keepme",
              "sd_move src==dst refused and keeps file");
        r = callTool("sd_rename", "{\"src\":\"switch/PluginManager/data/self.txt\",\"dst\":\"./switch/PluginManager/data/self.txt\"}");
        check(has(r, "\"isError\":true") && readFile(rootB + "/switch/PluginManager/data/self.txt") == "keepme",
              "sd_rename normalized src==dst refused and keeps file");
        r = callTool("sd_delete", "{\"path\":\"switch/PluginManager/data/self.txt\"}");
        std::string sp = strField(r, "moved_to_trash");
        check(!sp.empty() && readFile(rootB + "/" + sp) == "keepme", "delete before self-restore test");
        r = callTool("sd_restore", "{\"trash_path\":\"" + sp + "\",\"dest\":\"" + sp + "\"}");
        check(has(r, "\"isError\":true") && readFile(rootB + "/" + sp) == "keepme",
              "sd_restore dest==trash item refused and keeps trash copy");

        writeFile(rootB + "/switch/PluginManager/data/mkfile", "notadir");
        r = callTool("sd_mkdir", "{\"path\":\"switch/PluginManager/data/mkfile\"}");
        check(has(r, "\"isError\":true"), "sd_mkdir on existing regular file fails");
        r = callTool("sd_mkdir", "{\"path\":\"switch/PluginManager/data/mkfile/sub\"}");
        check(has(r, "\"isError\":true"), "sd_mkdir under regular file fails");
        check(readFile(rootB + "/switch/PluginManager/data/mkfile") == "notadir", "mkdir failure leaves file intact");

        writeFile(rootB + "/switch/PluginManager/data/collide.txt", "v0");
        r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/collide.txt\",\"content\":\"v1\",\"mode\":\"overwrite\"}");
        std::string b1 = strField(r, "backup");
        r = callTool("sd_write_file", "{\"path\":\"switch/PluginManager/data/collide.txt\",\"content\":\"v2\",\"mode\":\"overwrite\"}");
        std::string b2 = strField(r, "backup");
        check(!b1.empty() && !b2.empty() && b1 != b2, "rapid overwrites use distinct backup paths");
        if (!b1.empty() && !b2.empty()) {
            check(readFile(rootB + "/" + b1) == "v0", "first backup keeps v0");
            check(readFile(rootB + "/" + b2) == "v1", "second backup keeps v1");
        }
    }

    printf("== diagnostics snapshot tools ==\n");
    mcpUpdateSnapshot("PluginManager diagnostics (1 items): [OK] test", "FIXTXT-BODY");
    r = callTool("diag_summary", "{}");
    check(has(r, "diagnostics (1 items)"), "diag_summary returns snapshot");
    r = callTool("export_fix_txt", "{\"save_to_sd\":true}");
    check(has(r, "\"saved_to\":\"sdmc:/fix.txt\"") && readFile(rootB + "/fix.txt") == "FIXTXT-BODY", "export_fix_txt save_to_sd writes fix.txt");

    printf("== HTTP layer: auth / SSE / status page ==\n");
    const std::string body = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}";
    int status = 0; std::string ct, extra;
    mcpSetConfigForTest(18803, "secret", false, false);
    std::string resp = mcpHttpHandle("POST", "/mcp", "", body, &status, &ct, &extra);
    check(status == 401, "token configured: no Authorization -> 401");
    resp = mcpHttpHandle("POST", "/mcp", "Authorization: Bearer wrong\r\n", body, &status, &ct, &extra);
    check(status == 401, "wrong bearer -> 401");
    resp = mcpHttpHandle("POST", "/mcp", "Authorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 200 && has(resp, "sd_read_file") && has(ct, "application/json") && has(extra, "Mcp-Session-Id:"), "Bearer token -> 200 JSON + Mcp-Session-Id");
    resp = mcpHttpHandle("POST", "/mcp?key=secret", "", body, &status, &ct, &extra);
    check(status == 200 && has(resp, "\"tools\""), "?key=token -> 200");
    resp = mcpHttpHandle("POST", "/mcp", "Accept: text/event-stream\r\nAuthorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 200 && has(ct, "text/event-stream") && has(resp, "event: message\ndata: {"), "SSE-only Accept -> single SSE event");
    resp = mcpHttpHandle("POST", "/mcp?key=secret", "Accept: text/event-stream, application/json\r\n", body, &status, &ct, &extra);
    check(has(ct, "application/json"), "Accept both JSON+SSE -> JSON");
    resp = mcpHttpHandle("POST", "/mcp", "Origin: http://evil.example\r\n", body, &status, &ct, &extra);
    check(status == 403, "foreign Origin -> 403");
    resp = mcpHttpHandle("POST", "/mcp", "Origin: http://192.168.1.50.evil.com\r\nAuthorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 403, "Origin prefix suffix bypass (ip.evil.com) -> 403");
    resp = mcpHttpHandle("POST", "/mcp", "Origin: http://localhost.evil.com\r\nAuthorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 403, "Origin prefix suffix bypass (localhost.evil.com) -> 403");
    resp = mcpHttpHandle("POST", "/mcp", "Origin: http://127.0.0.1.evil.example\r\nAuthorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 403, "Origin prefix suffix bypass (127.0.0.1.evil) -> 403");
    resp = mcpHttpHandle("POST", "/mcp", "Origin: http://192.168.1.50:18803\r\nAuthorization: Bearer secret\r\n", body, &status, &ct, &extra);
    check(status == 200, "Origin with port matching host -> allowed");
    resp = mcpHttpHandle("GET", "/mcp", "", "", &status, &ct, &extra);
    check(status == 405, "GET /mcp -> 405");
    resp = mcpHttpHandle("GET", "/", "", "", &status, &ct, &extra);
    check(status == 200 && has(resp, "Switch Plugin Manager MCP") && has(resp, "sd_write_file"), "GET / status page lists tools");
    resp = mcpHttpHandle("POST", "/mcp", "Authorization: Bearer secret\r\n", "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}", &status, &ct, &extra);
    check(status == 202 && resp.empty(), "notification -> 202 Accepted, empty body");

    printf("== reboot gate (P0-3) ==\n");
    mcpSetConfigForTest(18803, "secret", false, true);
    mcpSetRebootGate(rebootGateBusy);
    r = callTool("reboot_to_hekate", "{}");
    check(has(r, "\"isError\":true") && has(r, "reboot refused"), "reboot blocked while background job active");
    check(!mcpTakeRebootRequest(), "blocked reboot does not queue request");
    mcpSetRebootGate(rebootGateIdle);
    r = callTool("reboot_to_hekate", "{}");
    check(has(r, "\"ok\":true") && has(r, "\"queued\":true"), "reboot accepted when gate allows");
    check(mcpTakeRebootRequest(), "allowed reboot queues main-thread request");
    check(!mcpTakeRebootRequest(), "queued reboot consumed once");
    mcpSetRebootGate(nullptr);

    printf("== real socket smoke test ==\n");
    mcpSetRoot(rootA);
    system(("mkdir -p " + rootA + "/switch").c_str());
    mcpSetConfigForTest(18804, "", false, false);
    mcpStart();
    usleep(250000);
    check(mcpIsRunning(), "server thread running");
    auto httpPost = [](int port, const std::string& path, const std::string& body, std::string& out) -> bool {
        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) return false;
        struct sockaddr_in a; memset(&a, 0, sizeof(a));
        a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port);
        inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        if (connect(fd, (struct sockaddr*)&a, sizeof(a)) != 0) { close(fd); return false; }
        std::string req = "POST " + path + " HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nAccept: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
        send(fd, req.data(), req.size(), 0);
        out.clear(); char b[4096]; ssize_t n;
        while ((n = recv(fd, b, sizeof(b), 0)) > 0) out.append(b, (size_t)n);
        close(fd); return true;
    };
    std::string raw;
    bool ok = false;
    for (int tryN = 0; tryN < 20 && !ok; tryN++) { ok = httpPost(18804, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-03-26\"}}", raw); if (!ok) usleep(100000); }
    if (!(ok && has(raw, "HTTP/1.1 200") && has(raw, "Mcp-Session-Id:") && has(raw, "\"protocolVersion\":\"2025-03-26\""))) printf("    init raw: [%s]\n", raw.c_str());
    check(ok && has(raw, "HTTP/1.1 200") && has(raw, "Mcp-Session-Id:") && has(raw, "\"protocolVersion\":\"2025-03-26\""), "socket: POST /mcp initialize");
    ok = httpPost(18804, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}", raw);
    if (!(ok && has(raw, "sd_read_file") && has(raw, "sd_write_file"))) printf("    list raw: [%s]\n", raw.c_str());
    check(ok && has(raw, "sd_read_file") && has(raw, "sd_write_file"), "socket: POST /mcp tools/list");
    ok = httpPost(18804, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"sd_write_file\",\"arguments\":{\"path\":\"mcp_sock.txt\",\"content\":\"socket-ok\"}}}", raw);
    check(ok && has(raw, "\"isError\":false") && readFile(rootA + "/mcp_sock.txt") == "socket-ok", "socket: tools/call sd_write_file");
    ok = httpPost(18804, "/mcp", "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\",\"params\":{\"name\":\"sd_read_file\",\"arguments\":{\"path\":\"mcp_sock.txt\"}}}", raw);
    check(ok && has(raw, "socket-ok"), "socket: tools/call sd_read_file");
    mcpGetStatus(&st);
    check(st.requests >= 4 && !st.log.empty() && st.log.back().tool == "sd_read_file", "request counter + activity log updated");
    mcpStop();
    usleep(100000);
    check(!mcpIsRunning(), "mcpStop joins server thread");

    printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
