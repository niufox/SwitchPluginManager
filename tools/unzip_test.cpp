// 宿主端单测：unzip.cpp（zipExtract）的路径穿越、边界校验、原子落盘、备份与单根目录剥离。
// g++ -std=c++17 -Wall -Wextra -Isource tools/unzip_test.cpp source/unzip.cpp -lz -o /tmp/unzip_test && /tmp/unzip_test
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include "unzip.h"

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const std::string& what)
{
    if (ok) g_pass++;
    else { g_fail++; printf("FAIL: %s\n", what.c_str()); }
}

static void put16(std::string& s, uint16_t v)
{
    s += (char)(v & 0xFF);
    s += (char)((v >> 8) & 0xFF);
}
static void put32(std::string& s, uint32_t v)
{
    s += (char)(v & 0xFF);
    s += (char)((v >> 8) & 0xFF);
    s += (char)((v >> 16) & 0xFF);
    s += (char)((v >> 24) & 0xFF);
}

struct ZipEnt {
    std::string name;
    std::string payload;
    uint16_t method = 0;          // 0 stored / 8 deflate
    bool overrideCsize = false;
    bool overrideUsize = false;
    bool overrideLho = false;
    uint32_t csize = 0;
    uint32_t usize = 0;
    uint32_t lho = 0;
};

static std::string rawDeflate(const std::string& in)
{
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return std::string();
    std::string out;
    char buf[4096];
    zs.next_in = (Bytef*)in.data();
    zs.avail_in = (uInt)in.size();
    int rc;
    do {
        zs.next_out = (Bytef*)buf;
        zs.avail_out = sizeof(buf);
        rc = deflate(&zs, Z_FINISH);
        if (rc != Z_OK && rc != Z_STREAM_END) { deflateEnd(&zs); return std::string(); }
        out.append(buf, sizeof(buf) - zs.avail_out);
    } while (rc != Z_STREAM_END);
    deflateEnd(&zs);
    return out;
}

static std::string buildZip(const std::vector<ZipEnt>& ents)
{
    std::string out, cd;
    for (size_t i = 0; i < ents.size(); i++) {
        const ZipEnt& e = ents[i];
        std::string data = e.payload;
        if (e.method == 8) data = rawDeflate(e.payload);
        uint32_t csize = e.overrideCsize ? e.csize : (uint32_t)data.size();
        uint32_t usize = e.overrideUsize ? e.usize : (uint32_t)e.payload.size();
        uint32_t lho = (uint32_t)out.size();
        uint32_t crc = (uint32_t)crc32(0L, (const Bytef*)e.payload.data(), (uInt)e.payload.size());
        size_t at = out.size();
        put32(out, 0x04034b50u);
        put16(out, 20); put16(out, 0); put16(out, e.method);
        put16(out, 0); put16(out, 0); put32(out, crc);
        put32(out, (uint32_t)data.size()); put32(out, (uint32_t)e.payload.size());
        put16(out, (uint16_t)e.name.size()); put16(out, 0);
        out += e.name;
        out += data;

        uint32_t cdLho = e.overrideLho ? e.lho : lho;
        put32(cd, 0x02014b50u);
        put16(cd, 20); put16(cd, 20); put16(cd, 0); put16(cd, e.method);
        put16(cd, 0); put16(cd, 0); put32(cd, crc);
        put32(cd, csize); put32(cd, usize);
        put16(cd, (uint16_t)e.name.size()); put16(cd, 0); put16(cd, 0);
        put16(cd, 0); put16(cd, 0); put32(cd, 0);
        put32(cd, cdLho);
        cd += e.name;
        (void)at;
    }
    uint32_t cdOff = (uint32_t)out.size();
    out += cd;
    put32(out, 0x06054b50u);
    put16(out, 0); put16(out, 0);
    put16(out, (uint16_t)ents.size()); put16(out, (uint16_t)ents.size());
    put32(out, (uint32_t)cd.size()); put32(out, cdOff);
    put16(out, 0);
    return out;
}

static void mkdirs(const std::string& p)
{
    for (size_t i = 1; i < p.size(); i++) {
        if (p[i] == '/') mkdir(p.substr(0, i).c_str(), 0777);
    }
    mkdir(p.c_str(), 0777);
}
static bool exists(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}
static bool isDir(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static void writeFile(const std::string& p, const std::string& s)
{
    size_t sl = p.find_last_of('/');
    if (sl != std::string::npos) mkdirs(p.substr(0, sl));
    FILE* f = fopen(p.c_str(), "wb");
    if (f) { fwrite(s.data(), 1, s.size(), f); fclose(f); }
}
static std::string readFile(const std::string& p)
{
    FILE* f = fopen(p.c_str(), "rb");
    if (!f) return "";
    std::string s; char b[4096]; size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) s.append(b, n);
    fclose(f);
    return s;
}

int main()
{
    const std::string base = "/tmp/spm_unzip_test";
    system(("rm -rf " + base + " && mkdir -p " + base).c_str());
    int zipN = 0;
    auto writeZip = [&](const std::vector<ZipEnt>& ents) {
        std::string p = base + "/t" + std::to_string(++zipN) + ".zip";
        writeFile(p, buildZip(ents));
        return p;
    };

    // 1) 正常解压 + 创建目录
    {
        std::string dest = base + "/d1";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "AAA"; es.push_back(a);
        ZipEnt b; b.name = "switch/b.txt"; b.payload = "BBB"; es.push_back(b);
        ZipEnt d; d.name = "switch/newdir/"; d.payload = ""; es.push_back(d);
        ZipEnt c; c.name = "switch/.overlays/x.ovl"; c.payload = "OVL"; es.push_back(c);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && ur.ok && ur.files == 3 && ur.skipped == 0, "normal extract counts");
        check(readFile(dest + "/atmosphere/a.txt") == "AAA", "normal extract content 1");
        check(readFile(dest + "/switch/.overlays/x.ovl") == "OVL", "normal extract overlay");
        check(isDir(dest + "/switch/newdir"), "normal extract dir entry");
    }

    // 2) 路径穿越 / 绝对路径 / 盘符 / 反斜杠 / macOS 垃圾全部拒绝
    {
        std::string dest = base + "/d2";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        const char* bad[] = {
            "../evil.txt", "a/../../evil2.txt", "/abs.txt", "C:/drive.txt",
            "back\\slash.txt", "__MACOSX/foo", "dir/._hidden", ".DS_Store",
            "sub/.DS_Store", "bad/..", ".__macosx/x"
        };
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            ZipEnt e; e.name = bad[i]; e.payload = "BAD"; es.push_back(e);
        }
        ZipEnt safe1; safe1.name = "root.txt"; safe1.payload = "ROOT"; es.push_back(safe1);
        ZipEnt safe2; safe2.name = "safe/ok.txt"; safe2.payload = "OK"; es.push_back(safe2);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && ur.files == 2, "traversal zip still extracts safe files");
        check(ur.skipped >= 11, "traversal entries counted as skipped");
        check(readFile(dest + "/root.txt") == "ROOT" && readFile(dest + "/safe/ok.txt") == "OK", "safe entries present");
        check(!exists(base + "/evil.txt") && !exists(base + "/evil2.txt") && !exists(base + "/abs.txt"),
              "no traversal writes outside dest");
        check(!exists(dest + "/../evil.txt"), "no parent traversal write");
    }

    // 3) 覆盖前备份旧文件
    {
        std::string dest = base + "/d3", bak = base + "/b3";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "NEW"; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, bak);
        check(ok && ur.backedUp == 1 && ur.files == 1, "backup counts");
        check(readFile(dest + "/atmosphere/a.txt") == "NEW", "overwrite new content");
        check(readFile(bak + "/atmosphere/a.txt") == "OLD", "backup keeps old content");
    }

    // 4) 同一 zip 重复条目：只备份一次最初的旧文件
    {
        std::string dest = base + "/d4", bak = base + "/b4";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "FIRST"; es.push_back(a);
        ZipEnt b; b.name = "atmosphere/a.txt"; b.payload = "SECOND"; es.push_back(b);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, bak);
        check(ok && ur.files == 2 && ur.backedUp == 1, "duplicate entry backup once");
        check(readFile(dest + "/atmosphere/a.txt") == "SECOND", "duplicate entry last wins");
        check(readFile(bak + "/atmosphere/a.txt") == "OLD", "duplicate entry backup keeps original old file");
    }

    // 5) stored 模式 csize != usize：拒绝且旧文件不动
    {
        std::string dest = base + "/d5";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "NEW";
        a.overrideCsize = true; a.csize = 3;
        a.overrideUsize = true; a.usize = 99;
        es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, base + "/b5");
        check(!ok && ur.files == 0, "forged stored sizes rejected");
        check(readFile(dest + "/atmosphere/a.txt") == "OLD", "old file untouched on forged entry");
        check(!exists(dest + "/atmosphere/a.txt.pmtmp"), "no tmp left after rejection");
    }

    // 6) 本地头偏移越界：拒绝
    {
        std::string dest = base + "/d6";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/off.txt"; a.payload = "X";
        a.overrideLho = true; a.lho = 0x7FFFFFF0u; es.push_back(a);
        ZipEnt b; b.name = "ok.txt"; b.payload = "Y"; es.push_back(b);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && ur.files == 1 && ur.skipped == 1, "out-of-range local header skipped");
        check(!exists(dest + "/atmosphere/off.txt"), "bad offset entry not written");
    }

    // 7) 单根目录剥离（含根目录目录项时不留下多余空目录）
    {
        std::string dest = base + "/d7";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt r; r.name = "rootdir/"; r.payload = ""; es.push_back(r);
        ZipEnt a; a.name = "rootdir/atmosphere/c.txt"; a.payload = "C"; es.push_back(a);
        ZipEnt b; b.name = "rootdir/switch/d.txt"; b.payload = "D"; es.push_back(b);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && ur.files == 2, "single root extraction count");
        check(readFile(dest + "/atmosphere/c.txt") == "C", "single root stripped 1");
        check(readFile(dest + "/switch/d.txt") == "D", "single root stripped 2");
        check(!exists(dest + "/rootdir"), "single root dir entry does not leave extra dir");
    }

    // 8) onlyFiles 选择性解压（HBL 修复只取 hbl.nsp / hbmenu.nro）
    {
        std::string dest = base + "/d8";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/hbl.nsp"; a.payload = "HBL"; es.push_back(a);
        ZipEnt b; b.name = "hbmenu.nro"; b.payload = "HB"; es.push_back(b);
        ZipEnt c; c.name = "atmosphere/other.nsp"; c.payload = "NO"; es.push_back(c);
        std::vector<std::string> only;
        only.push_back("atmosphere/hbl.nsp");
        only.push_back("hbmenu.nro");
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "", &only);
        check(ok && ur.files == 2, "onlyFiles extracts selected entries");
        check(exists(dest + "/atmosphere/hbl.nsp") && exists(dest + "/hbmenu.nro"), "onlyFiles selected present");
        check(!exists(dest + "/atmosphere/other.nsp"), "onlyFiles unselected absent");
    }

    // 9) deflate 正常、usize 伪造过小拒绝
    {
        std::string dest = base + "/d9";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "big.bin"; a.method = 8; a.payload = std::string(16384, 'A'); es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && readFile(dest + "/big.bin") == std::string(16384, 'A'), "deflate normal extract");

        std::string dest2 = base + "/d9b";
        mkdirs(dest2);
        ZipEnt b; b.name = "big.bin"; b.method = 8; b.payload = std::string(16384, 'B');
        b.overrideUsize = true; b.usize = 100; es.clear(); es.push_back(b);
        UnzipResult ur2;
        bool ok2 = zipExtract(writeZip(es), dest2, &ur2, "");
        check(!ok2 && !exists(dest2 + "/big.bin"), "deflate usize mismatch rejected");
        check(!exists(dest2 + "/big.bin.pmtmp"), "deflate failure cleans tmp");
    }

    // 10) 备份失败时不覆盖旧文件
    {
        std::string dest = base + "/d10", bakFile = base + "/b10block";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        writeFile(bakFile, "not a dir");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "NEW"; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, bakFile);
        check(!ok && ur.files == 0 && ur.skipped == 1, "backup failure skips overwrite");
        check(readFile(dest + "/atmosphere/a.txt") == "OLD", "backup failure keeps old file");
    }

    system(("rm -rf " + base).c_str());
    printf("unzip_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
