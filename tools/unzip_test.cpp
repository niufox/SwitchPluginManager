// 宿主端单测：unzip.cpp 事务安装（预检 / staging / 唯一备份+manifest / 提交 / 回滚 / skipped 失败）
// g++ -std=c++17 -Wall -Wextra -Isource tools/unzip_test.cpp source/unzip.cpp -lz -o /tmp/unzip_test && /tmp/unzip_test
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <dirent.h>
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
    uint16_t method = 0;          // 0 stored / 8 deflate / 其它=不支持
    bool overrideCsize = false;
    bool overrideUsize = false;
    bool overrideLho = false;
    bool overrideCrc = false;
    uint32_t csize = 0;
    uint32_t usize = 0;
    uint32_t lho = 0;
    uint32_t crc = 0;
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
        if (e.overrideCrc) crc = e.crc;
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
    return lstat(p.c_str(), &st) == 0;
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
static int countEntries(const std::string& dir)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return 0;
    int n = 0;
    struct dirent* e;
    while ((e = readdir(d)) != nullptr) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        n++;
    }
    closedir(d);
    return n;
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
    zipSetTestFailCommitAt(0);

    // 1) 正常解压 + 目录 + staging 清理 + 唯一备份/manifest
    {
        std::string dest = base + "/d1", bak = base + "/b1", stage = base + "/s1";
        mkdirs(dest);
        writeFile(dest + "/atmosphere/a.txt", "OLD-A");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "AAA"; es.push_back(a);
        ZipEnt b; b.name = "switch/b.txt"; b.payload = "BBB"; es.push_back(b);
        ZipEnt d; d.name = "switch/newdir/"; d.payload = ""; es.push_back(d);
        ZipInstallOptions opt;
        opt.backupRoot = bak;
        opt.stagingRoot = stage;
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(ok && ur.ok && ur.files == 2 && ur.skipped == 0 && ur.backedUp == 1, "success commit counts");
        check(readFile(dest + "/atmosphere/a.txt") == "AAA" && readFile(dest + "/switch/b.txt") == "BBB", "success commit content");
        check(isDir(dest + "/switch/newdir"), "success commit dir entry");
        check(!ur.backupDir.empty() && ur.backupDir != bak && isDir(ur.backupDir), "unique backup dir created");
        check(readFile(ur.backupDir + "/atmosphere/a.txt") == "OLD-A", "backup keeps original file");
        check(readFile(ur.manifestPath).find("F\tatmosphere/a.txt\t1") != std::string::npos, "manifest lists backed up file");
        check(readFile(ur.manifestPath).find("F\tswitch/b.txt\t0") != std::string::npos, "manifest lists new file");
        check(countEntries(stage) == 0 && !exists(dest + "/.pmstage-marker"), "staging cleaned and empty root");
    }

    // 2) 唯一备份：两次安装不覆盖历史备份
    {
        std::string dest = base + "/d2", bak = base + "/b2", stage = base + "/s2";
        mkdirs(dest);
        writeFile(dest + "/atmosphere/u.txt", "V1");
        std::vector<ZipEnt> es1;
        ZipEnt a; a.name = "atmosphere/u.txt"; a.payload = "V2"; es1.push_back(a);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = stage;
        UnzipResult u1, u2;
        bool ok1 = zipInstallTransaction(writeZip(es1), dest, opt, &u1);
        std::vector<ZipEnt> es2;
        ZipEnt b; b.name = "atmosphere/u.txt"; b.payload = "V3"; es2.push_back(b);
        bool ok2 = zipInstallTransaction(writeZip(es2), dest, opt, &u2);
        check(ok1 && ok2 && u1.backupDir != u2.backupDir, "two installs produce distinct backup dirs");
        check(readFile(u1.backupDir + "/atmosphere/u.txt") == "V1", "first backup preserved");
        check(readFile(u2.backupDir + "/atmosphere/u.txt") == "V2", "second backup preserved");
        check(exists(u1.manifestPath) && exists(u2.manifestPath), "both manifests preserved");
        check(readFile(dest + "/atmosphere/u.txt") == "V3", "latest content wins");
    }

    // 3) 单文件失败回滚恢复原文件（提交第 2 个文件前强制失败）
    {
        std::string dest = base + "/d3", bak = base + "/b3", stage = base + "/s3";
        writeFile(dest + "/atmosphere/r.txt", "OLD-R");
        writeFile(dest + "/switch/r2.txt", "OLD-R2");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/r.txt"; a.payload = "NEW-R"; es.push_back(a);
        ZipEnt b; b.name = "switch/r2.txt"; b.payload = "NEW-R2"; es.push_back(b);
        zipSetTestFailCommitAt(2);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = stage;
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        zipSetTestFailCommitAt(0);
        check(!ok && !ur.ok && ur.rolledBack, "commit failure reports rollback");
        check(readFile(dest + "/atmosphere/r.txt") == "OLD-R", "rollback restores overwritten file");
        check(readFile(dest + "/switch/r2.txt") == "OLD-R2", "rollback keeps untouched file");
        check(countEntries(stage) == 0, "staging cleaned after rollback");
        check(!exists(dest + "/switch/r2.txt.pmtmp") && !exists(dest + "/atmosphere/r.txt.pmtmp"), "no pmtmp leftover after rollback");
        check(!ur.backupDir.empty() && exists(ur.backupDir + "/manifest.tsv"), "backup/manifest kept for rollback audit");
    }

    // 4) 回滚同时删除新写入文件（原来不存在）
    {
        std::string dest = base + "/d4", bak = base + "/b4";
        mkdirs(dest);
        writeFile(dest + "/switch/keep.txt", "KEEP");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "switch/new1.txt"; a.payload = "N1"; es.push_back(a);
        ZipEnt b; b.name = "switch/keep.txt"; b.payload = "NEWKEEP"; es.push_back(b);
        zipSetTestFailCommitAt(2);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = base + "/s4";
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        zipSetTestFailCommitAt(0);
        check(!ok && ur.rolledBack, "new-file rollback triggered");
        check(!exists(dest + "/switch/new1.txt"), "rollback removes newly created file");
        check(readFile(dest + "/switch/keep.txt") == "KEEP", "rollback restores old keep file");
    }

    // 5) skipped>0（不支持方法）导致失败且不写盘
    {
        std::string dest = base + "/d5", bak = base + "/b5";
        writeFile(dest + "/atmosphere/old.txt", "OLD");
        std::vector<ZipEnt> es;
        ZipEnt bad; bad.name = "atmosphere/old.txt"; bad.payload = "NEW"; bad.method = 12; es.push_back(bad);
        ZipEnt good; good.name = "atmosphere/good.txt"; good.payload = "GOOD"; es.push_back(good);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = base + "/s5";
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(!ok && ur.skipped > 0 && !ur.err.empty(), "unsupported method -> skipped failure");
        check(readFile(dest + "/atmosphere/old.txt") == "OLD", "skipped failure preserves old file");
        check(!exists(dest + "/atmosphere/good.txt"), "skipped failure writes no safe file");
        check(!exists(bak), "skipped failure creates no backup dir");
    }

    // 6) 路径穿越/非法条目预检拒绝，不写盘（连安全条目也不写）
    {
        std::string dest = base + "/d6", bak = base + "/b6", stage = base + "/s6";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        const char* badNames[] = { "../evil.txt", "a/../../evil2.txt", "/abs.txt", "C:/drive.txt", "back\\slash.txt" };
        for (size_t i = 0; i < sizeof(badNames) / sizeof(badNames[0]); i++) {
            ZipEnt e; e.name = badNames[i]; e.payload = "BAD"; es.push_back(e);
        }
        ZipEnt safe; safe.name = "root.txt"; safe.payload = "ROOT"; es.push_back(safe);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = stage;
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(!ok && ur.skipped >= 5 && ur.files == 0, "traversal preflight rejected whole transaction");
        check(!exists(base + "/evil.txt") && !exists(base + "/evil2.txt") && !exists(dest + "/../evil.txt"), "no traversal writes");
        check(!exists(dest + "/root.txt"), "preflight rejection writes no target file");
        check(!exists(bak) && !exists(stage), "preflight rejection creates no backup/staging");
    }

    // 7) macOS 元数据垃圾被忽略，不影响正常解压
    {
        std::string dest = base + "/d7";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt j1; j1.name = "__MACOSX/foo"; j1.payload = "X"; es.push_back(j1);
        ZipEnt j2; j2.name = "switch/._hidden"; j2.payload = "X"; es.push_back(j2);
        ZipEnt j3; j3.name = ".DS_Store"; j3.payload = "X"; es.push_back(j3);
        ZipEnt a; a.name = "switch/ok.txt"; a.payload = "OK"; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && ur.ok && ur.files == 1 && ur.ignored == 3 && ur.skipped == 0, "junk entries ignored");
        check(readFile(dest + "/switch/ok.txt") == "OK", "junk zip still extracts safe file");
    }

    // 8) stored 伪造大小 / 本地头越界 / CRC 错误 都在预检或提取被拒
    {
        std::string dest = base + "/d8";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "NEW";
        a.overrideCsize = true; a.csize = 3;
        a.overrideUsize = true; a.usize = 99;
        std::vector<ZipEnt> es; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, base + "/b8");
        check(!ok && ur.skipped == 1, "forged stored sizes rejected");
        check(readFile(dest + "/atmosphere/a.txt") == "OLD", "forged entry leaves old file");
        check(!exists(dest + "/atmosphere/a.txt.pmtmp"), "no tmp after forged entry");
    }
    {
        std::string dest = base + "/d8b";
        mkdirs(dest);
        ZipEnt a; a.name = "atmosphere/off.txt"; a.payload = "X";
        a.overrideLho = true; a.lho = 0x7FFFFFF0u;
        ZipEnt b; b.name = "ok.txt"; b.payload = "Y";
        std::vector<ZipEnt> es; es.push_back(a); es.push_back(b);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(!ok && ur.skipped == 1 && !exists(dest + "/ok.txt"), "out-of-range local header rejects transaction");
    }
    {
        std::string dest = base + "/d8c";
        mkdirs(dest);
        ZipEnt a; a.name = "atmosphere/crc.txt"; a.payload = "PAYLOAD";
        a.overrideCrc = true; a.crc = 0x12345678u;
        std::vector<ZipEnt> es; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(!ok && !exists(dest + "/atmosphere/crc.txt"), "crc mismatch rejected without writing target");
        check(!exists(dest + "/.pmstage-marker"), "crc failure staging cleaned");
    }

    // 9) 剩余空间 / 总大小预检（freeBytesOverride 仅在事务选项里，不写盘）
    {
        std::string dest = base + "/d9", bak = base + "/b9";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = std::string(2000, 'A');
        std::vector<ZipEnt> es; es.push_back(a);
        ZipInstallOptions opt; opt.backupRoot = bak; opt.stagingRoot = base + "/s9";
        opt.freeBytesOverride = 100;
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(!ok && ur.err.find("free space") != std::string::npos, "free space preflight rejects");
        check(readFile(dest + "/atmosphere/a.txt") == "OLD" && !exists(bak), "free space rejection writes nothing");
        opt.freeBytesOverride = 0;
        opt.maxTotalBytes = 100;
        ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(!ok && ur.skipped == 1 && ur.err.find("too large") != std::string::npos, "max total bytes preflight rejects");
    }

    // 10) onlyFiles 选择性解压 + 单根目录剥离
    {
        std::string dest = base + "/d10";
        mkdirs(dest);
        std::vector<ZipEnt> es;
        ZipEnt r; r.name = "rootdir/"; r.payload = ""; es.push_back(r);
        ZipEnt a; a.name = "rootdir/atmosphere/hbl.nsp"; a.payload = "HBL"; es.push_back(a);
        ZipEnt b; b.name = "rootdir/hbmenu.nro"; b.payload = "HB"; es.push_back(b);
        ZipEnt c; c.name = "rootdir/atmosphere/other.nsp"; c.payload = "NO"; es.push_back(c);
        std::vector<std::string> only;
        only.push_back("atmosphere/hbl.nsp");
        only.push_back("hbmenu.nro");
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, base + "/b10", &only);
        check(ok && ur.files == 2, "onlyFiles extracts selected entries");
        check(exists(dest + "/atmosphere/hbl.nsp") && exists(dest + "/hbmenu.nro"), "onlyFiles selected present");
        check(!exists(dest + "/atmosphere/other.nsp") && !exists(dest + "/rootdir"), "onlyFiles unselected/root stripped");
    }

    // 11) deflate 正常 / usize 伪造拒绝 / 重复条目只备份一次原文件
    {
        std::string dest = base + "/d11";
        mkdirs(dest);
        ZipEnt a; a.name = "big.bin"; a.method = 8; a.payload = std::string(16384, 'A');
        std::vector<ZipEnt> es; es.push_back(a);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, "");
        check(ok && readFile(dest + "/big.bin") == std::string(16384, 'A'), "deflate normal extract");

        std::string dest2 = base + "/d11b";
        writeFile(dest2 + "/old.bin", "OLD");
        ZipEnt bad; bad.name = "old.bin"; bad.method = 8; bad.payload = std::string(16384, 'B');
        bad.overrideUsize = true; bad.usize = 100;
        std::vector<ZipEnt> es2; es2.push_back(bad);
        UnzipResult ur2;
        bool ok2 = zipExtract(writeZip(es2), dest2, &ur2, "");
        check(!ok2 && readFile(dest2 + "/old.bin") == "OLD", "deflate usize mismatch rejected keeps old");
        check(!exists(dest2 + "/old.bin.pmtmp"), "deflate failure cleans tmp");
    }
    {
        std::string dest = base + "/d12", bak = base + "/b12";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        std::vector<ZipEnt> es;
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "FIRST"; es.push_back(a);
        ZipEnt b; b.name = "atmosphere/a.txt"; b.payload = "SECOND"; es.push_back(b);
        UnzipResult ur;
        bool ok = zipExtract(writeZip(es), dest, &ur, bak);
        check(ok && ur.files == 1 && ur.backedUp == 1, "duplicate entry deduped, backup once");
        check(readFile(dest + "/atmosphere/a.txt") == "SECOND", "duplicate entry last wins");
        check(readFile(ur.backupDir + "/atmosphere/a.txt") == "OLD", "duplicate entry backup keeps original old file");
    }

    // 12) 备份失败不覆盖旧文件
    {
        std::string dest = base + "/d13", bakFile = base + "/b13block";
        writeFile(dest + "/atmosphere/a.txt", "OLD");
        writeFile(bakFile, "not a dir");
        ZipEnt a; a.name = "atmosphere/a.txt"; a.payload = "NEW";
        std::vector<ZipEnt> es; es.push_back(a);
        ZipInstallOptions opt; opt.backupRoot = bakFile; opt.stagingRoot = base + "/s13";
        UnzipResult ur;
        bool ok = zipInstallTransaction(writeZip(es), dest, opt, &ur);
        check(!ok && readFile(dest + "/atmosphere/a.txt") == "OLD", "backup failure keeps old file");
    }

    // 13) 单文件事务安装成功/回滚
    {
        std::string dest = base + "/d14", bak = base + "/b14";
        mkdirs(dest);
        writeFile(dest + "/switch/.overlays/x.ovl", "OLD-OVL");
        std::string src = base + "/new.ovl";
        writeFile(src, "NEW-OVL");
        UnzipResult ur;
        bool ok = fileInstallTransaction(src, dest, "switch/.overlays/x.ovl", bak, &ur);
        check(ok && ur.files == 1 && ur.backedUp == 1, "file transaction success");
        check(readFile(dest + "/switch/.overlays/x.ovl") == "NEW-OVL", "file transaction replaced content");
        check(readFile(ur.backupDir + "/switch/.overlays/x.ovl") == "OLD-OVL", "file transaction backup old");
        check(exists(ur.manifestPath), "file transaction manifest");
    }
    {
        std::string dest = base + "/d15", bak = base + "/b15";
        mkdirs(dest);
        writeFile(dest + "/switch/.overlays/y.ovl", "OLD-Y");
        std::string src = base + "/newy.ovl";
        writeFile(src, "NEW-Y");
        zipSetTestFailCommitAt(1);
        UnzipResult ur;
        bool ok = fileInstallTransaction(src, dest, "switch/.overlays/y.ovl", bak, &ur);
        zipSetTestFailCommitAt(0);
        check(!ok && ur.rolledBack, "file transaction failure rollback");
        check(readFile(dest + "/switch/.overlays/y.ovl") == "OLD-Y", "file transaction restores old content");
    }

    system(("rm -rf " + base).c_str());
    printf("unzip_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
