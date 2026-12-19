// 极简 FTP 服务：匿名、PASV、LIST/RETR/STOR/DELE/MKD/RMD/SIZE/MDTM
// 目的是让电脑资源管理器直接 ftp://<ip>:5000 拖文件，替代拔卡。
#include <switch.h>

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <sys/select.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>

#include "ftp.h"

static const int  FTP_PORT = 5000;
static const char* FTP_ROOT = "sdmc:";

static int   g_listen = -1;
static Thread g_thread;
static volatile bool g_run = false;
static volatile bool g_started = false;
static char  g_log[128] = "idle";
static char  g_ip[32]  = "0.0.0.0";

// ------------------------------------------------------------------ 工具
static void setLog(const char* s)
{
    snprintf(g_log, sizeof(g_log), "%s", s);
}

static void sockTimeout(int fd, int sec)
{
    struct timeval tv;
    tv.tv_sec = sec;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

static void sendStr(int fd, const char* s)
{
    if (fd < 0 || !s) return;
    size_t len = strlen(s);
    while (len > 0) {
        ssize_t n = send(fd, s, len, 0);
        if (n <= 0) return;
        s += n;
        len -= (size_t)n;
    }
}

static void sendLine(int fd, const char* s)
{
    std::string l = s ? s : "";
    l += "\r\n";
    sendStr(fd, l.c_str());
}

// 把客户端给的路径规范化成 "/a/b"（不会逃出根）
static std::string normPath(const std::string& cwd, const std::string& arg)
{
    std::string p = arg;
    if (p.empty()) return cwd;

    std::vector<std::string> parts;
    if (p[0] != '/') {
        // 相对路径：先继承 CWD
        std::string base = cwd;
        size_t s = 0;
        while (s < base.size()) {
            size_t e = base.find('/', s + 1);
            if (e == std::string::npos) e = base.size();
            std::string seg = base.substr(s + 1, e - s - 1);
            if (!seg.empty()) parts.push_back(seg);
            s = e;
        }
    }

    size_t i = 0;
    while (i < p.size()) {
        size_t j = p.find('/', i);
        if (j == std::string::npos) j = p.size();
        std::string seg = p.substr(i, j - i);
        i = j + 1;
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); continue; }
        parts.push_back(seg);
    }

    std::string out;
    for (size_t k = 0; k < parts.size(); k++) out += "/" + parts[k];
    if (out.empty()) out = "/";
    return out;
}

static std::string toSys(const std::string& vpath)
{
    if (vpath == "/") return std::string(FTP_ROOT) + "/";
    return std::string(FTP_ROOT) + vpath;
}

static std::string baseName(const std::string& p)
{
    size_t s = p.find_last_of('/');
    return (s == std::string::npos) ? p : p.substr(s + 1);
}

static void listLine(std::string& out, const std::string& dir, const char* name)
{
    std::string full = dir + "/" + name;
    struct stat st;
    if (stat(full.c_str(), &st) != 0) return;

    char line[512];
    const char* perms = S_ISDIR(st.st_mode) ? "drwxr-xr-x" : "-rw-r--r--";
    struct tm tmv;
    time_t tt = st.st_mtime;
    localtime_r(&tt, &tmv);
    char datebuf[32];
    strftime(datebuf, sizeof(datebuf), "%b %e %H:%M", &tmv);
    snprintf(line, sizeof(line), "%s 1 ftp ftp %12lld %s %s\r\n",
             perms, (long long)st.st_size, datebuf, name);
    out += line;
}

// ------------------------------------------------------------------ 数据连接
static int openPassive(int ctrl, int* outPort, char* reply, size_t rlen)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = 0;
    if (bind(fd, (struct sockaddr*)&a, sizeof(a)) != 0) { close(fd); return -1; }
    if (listen(fd, 1) != 0) { close(fd); return -1; }

    struct sockaddr_in got;
    socklen_t gl = sizeof(got);
    if (getsockname(fd, (struct sockaddr*)&got, &gl) != 0) { close(fd); return -1; }
    int port = ntohs(got.sin_port);

    unsigned int ip = (unsigned int)gethostid();
    unsigned char* b = (unsigned char*)&ip;
    snprintf(reply, rlen, "227 Entering Passive Mode (%u,%u,%u,%u,%d,%d)",
             (unsigned)b[0], (unsigned)b[1], (unsigned)b[2], (unsigned)b[3],
             port / 256, port % 256);
    *outPort = port;
    return fd;
}

static int acceptData(int lfd)
{
    sockTimeout(lfd, 8);
    struct sockaddr_in c;
    socklen_t cl = sizeof(c);
    int fd = accept(lfd, (struct sockaddr*)&c, &cl);
    return fd;
}

// ------------------------------------------------------------------ 客户端
static void handleList(int ctrl, int data, const std::string& vpath)
{
    std::string dir = toSys(vpath);
    DIR* d = opendir(dir.c_str());
    if (!d) {
        sendLine(ctrl, "550 Failed to list");
        return;
    }
    std::string out;
    std::vector<std::string> names;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (e->d_name[0] == '.') continue;
        names.push_back(std::string(e->d_name));
    }
    closedir(d);
    std::sort(names.begin(), names.end());
    for (size_t i = 0; i < names.size(); i++) {
        std::string base = dir;
        if (!base.empty() && base[base.size() - 1] == '/') base.erase(base.size() - 1);
        listLine(out, base, names[i].c_str());
    }
    sendLine(ctrl, "150 Opening data connection");
    if (data >= 0) {
        if (!out.empty()) sendStr(data, out.c_str());
        close(data);
    }
    sendLine(ctrl, "226 Transfer complete");
}

static void handleRetr(int ctrl, int data, const std::string& vpath)
{
    std::string path = toSys(vpath);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { sendLine(ctrl, "550 File not found"); if (data >= 0) close(data); return; }

    sendLine(ctrl, "150 Opening binary mode data connection");
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        if (data < 0) break;
        size_t off = 0;
        while (off < n) {
            ssize_t w = send(data, buf + off, n - off, 0);
            if (w <= 0) break;
            off += (size_t)w;
        }
    }
    fclose(f);
    if (data >= 0) close(data);
    sendLine(ctrl, "226 Transfer complete");
    setLog("download ok");
}

static void handleStor(int ctrl, int data, const std::string& vpath)
{
    std::string path = toSys(vpath);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { sendLine(ctrl, "550 Cannot create file"); if (data >= 0) close(data); return; }

    sendLine(ctrl, "150 Ok to send data");
    char buf[8192];
    while (data >= 0) {
        ssize_t n = recv(data, buf, sizeof(buf), 0);
        if (n <= 0) break;
        fwrite(buf, 1, (size_t)n, f);
    }
    fclose(f);
    if (data >= 0) close(data);
    sendLine(ctrl, "226 Transfer complete");
    setLog("upload ok");
}

static void handleClient(int cs)
{
    sockTimeout(cs, 20);
    sendLine(cs, "220 PluginManager FTP ready");

    std::string cwd = "/";
    int pasv = -1;
    char line[1024];

    for (;;) {
        memset(line, 0, sizeof(line));
        // 逐字符读到 \n
        int li = 0;
        bool got = false;
        while (li < (int)sizeof(line) - 1) {
            char c;
            ssize_t n = recv(cs, &c, 1, 0);
            if (n <= 0) break;
            if (c == '\n') { got = true; break; }
            if (c == '\r') continue;
            line[li++] = c;
        }
        if (!got) break;
        line[li] = 0;

        // 拆参数
        std::string cmd = line;
        std::string arg;
        size_t sp = cmd.find(' ');
        if (sp != std::string::npos) {
            arg = cmd.substr(sp + 1);
            cmd = cmd.substr(0, sp);
        }
        for (size_t i = 0; i < cmd.size(); i++) cmd[i] = (char)toupper((unsigned char)cmd[i]);

        if (cmd == "USER") { sendLine(cs, "331 Anonymous ok, send any password"); continue; }
        if (cmd == "PASS") { sendLine(cs, "230 Logged in"); setLog("client connected"); continue; }
        if (cmd == "SYST") { sendLine(cs, "215 UNIX Type: L8"); continue; }
        if (cmd == "FEAT") {
            sendLine(cs, "211-Features:");
            sendStr(cs, " UTF8\r\n SIZE\r\n MDTM\r\n PASV\r\n");
            sendLine(cs, "211 End");
            continue;
        }
        if (cmd == "OPTS") { sendLine(cs, "200 OK"); continue; }
        if (cmd == "TYPE") { sendLine(cs, "200 Type set"); continue; }
        if (cmd == "MODE") { sendLine(cs, "200 Mode set"); continue; }
        if (cmd == "PWD" || cmd == "XPWD") {
            char b[512];
            snprintf(b, sizeof(b), "257 \"%s\" is current directory", cwd.c_str());
            sendLine(cs, b);
            continue;
        }
        if (cmd == "CWD" || cmd == "XCWD") {
            std::string np = normPath(cwd, arg);
            struct stat st;
            if (stat(toSys(np).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                cwd = np;
                sendLine(cs, "250 Directory changed");
            } else {
                sendLine(cs, "550 No such directory");
            }
            continue;
        }
        if (cmd == "CDUP" || cmd == "XCUP") { cwd = normPath(cwd, ".."); sendLine(cs, "250 OK"); continue; }
        if (cmd == "PASV" || cmd == "EPSV") {
            if (pasv >= 0) { close(pasv); pasv = -1; }
            int port = 0;
            char reply[128];
            pasv = openPassive(cs, &port, reply, sizeof(reply));
            if (pasv < 0) { sendLine(cs, "425 Cannot open passive port"); continue; }
            sendLine(cs, reply);
            continue;
        }
        if (cmd == "LIST" || cmd == "NLST") {
            int d = (pasv >= 0) ? acceptData(pasv) : -1;
            if (pasv >= 0) { close(pasv); pasv = -1; }
            handleList(cs, d, arg.empty() ? cwd : normPath(cwd, arg));
            continue;
        }
        if (cmd == "RETR") {
            int d = (pasv >= 0) ? acceptData(pasv) : -1;
            if (pasv >= 0) { close(pasv); pasv = -1; }
            handleRetr(cs, d, normPath(cwd, arg));
            continue;
        }
        if (cmd == "STOR" || cmd == "APPE") {
            int d = (pasv >= 0) ? acceptData(pasv) : -1;
            if (pasv >= 0) { close(pasv); pasv = -1; }
            handleStor(cs, d, normPath(cwd, arg));
            continue;
        }
        if (cmd == "SIZE") {
            struct stat st;
            if (stat(toSys(normPath(cwd, arg)).c_str(), &st) == 0) {
                char b[64];
                snprintf(b, sizeof(b), "213 %lld", (long long)st.st_size);
                sendLine(cs, b);
            } else sendLine(cs, "550 No such file");
            continue;
        }
        if (cmd == "MDTM") {
            struct stat st;
            if (stat(toSys(normPath(cwd, arg)).c_str(), &st) == 0) {
                struct tm tmv;
                time_t tt = st.st_mtime;
                localtime_r(&tt, &tmv);
                char b[64];
                strftime(b, sizeof(b), "213 %Y%m%d%H%M%S", &tmv);
                sendLine(cs, b);
            } else sendLine(cs, "550 No such file");
            continue;
        }
        if (cmd == "MKD" || cmd == "XMKD") {
            std::string p = toSys(normPath(cwd, arg));
            if (mkdir(p.c_str(), 0777) == 0) sendLine(cs, "257 Directory created");
            else sendLine(cs, "550 Cannot create directory");
            continue;
        }
        if (cmd == "RMD" || cmd == "XRMD") {
            std::string p = toSys(normPath(cwd, arg));
            if (rmdir(p.c_str()) == 0) sendLine(cs, "250 Directory removed");
            else sendLine(cs, "550 Cannot remove directory");
            continue;
        }
        if (cmd == "DELE") {
            std::string p = toSys(normPath(cwd, arg));
            if (remove(p.c_str()) == 0) sendLine(cs, "250 File deleted");
            else sendLine(cs, "550 Cannot delete file");
            continue;
        }
        if (cmd == "NOOP") { sendLine(cs, "200 OK"); continue; }
        if (cmd == "QUIT") { sendLine(cs, "221 Bye"); break; }

        sendLine(cs, "502 Not implemented");
    }

    if (pasv >= 0) close(pasv);
    setLog("client disconnected");
}

// ------------------------------------------------------------------ 线程
static void ftpThread(void*)
{
    while (g_run) {
        if (g_listen < 0) break;
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(g_listen, &rf);
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000;

        int r = select(g_listen + 1, &rf, nullptr, nullptr, &tv);
        if (r <= 0) continue;
        if (!FD_ISSET(g_listen, &rf)) continue;

        struct sockaddr_in c;
        socklen_t cl = sizeof(c);
        int cs = accept(g_listen, (struct sockaddr*)&c, &cl);
        if (cs < 0) continue;
        setLog("client connected");
        handleClient(cs);
        close(cs);
    }
    g_started = false;
}

bool ftpStart()
{
    if (g_run) return true;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { setLog("socket failed"); return false; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(FTP_PORT);
    if (bind(fd, (struct sockaddr*)&a, sizeof(a)) != 0) {
        close(fd);
        setLog("bind 5000 failed");
        return false;
    }
    if (listen(fd, 4) != 0) {
        close(fd);
        setLog("listen failed");
        return false;
    }

    g_listen = fd;
    g_run = true;
    g_started = true;

    Result rc = threadCreate(&g_thread, ftpThread, nullptr, nullptr, 0x10000, 0x2C, -2);
    if (R_FAILED(rc)) {
        g_run = false;
        close(g_listen);
        g_listen = -1;
        setLog("thread failed");
        return false;
    }
    threadStart(&g_thread);
    setLog("ready");
    return true;
}

void ftpStop()
{
    if (!g_run) return;
    g_run = false;
    if (g_listen >= 0) {
        close(g_listen);
        g_listen = -1;
    }
    if (g_started) threadWaitForExit(&g_thread);
    threadClose(&g_thread);
    g_started = false;
    setLog("stopped");
}

bool ftpRunning() { return g_run; }

std::string ftpLastEvent() { return std::string(g_log); }

std::string ftpLocalIp()
{
    unsigned int ip = (unsigned int)gethostid();
    unsigned char* b = (unsigned char*)&ip;
    snprintf(g_ip, sizeof(g_ip), "%u.%u.%u.%u", (unsigned)b[0], (unsigned)b[1], (unsigned)b[2], (unsigned)b[3]);
    return std::string(g_ip);
}
