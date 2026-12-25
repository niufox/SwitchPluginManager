// 极简 zip 解包（stored + deflate，靠 zlib 的 inflate）
// 3.6 P0-2：整包事务（预检 -> staging -> 唯一时间戳备份 + manifest -> 提交 / 失败回滚）
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cerrno>
#include <string>
#include <vector>
#include <algorithm>
#include <ctime>

#include <zlib.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <unistd.h>

#include "unzip.h"

static int g_testFailCommitAt = 0;
void zipSetTestFailCommitAt(int n) { g_testFailCommitAt = n; }

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool pathIsDir(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

static bool pathIsFile(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static bool pathExists(const std::string& p)
{
    struct stat st;
    return lstat(p.c_str(), &st) == 0;
}

static long long pathSize(const std::string& p)
{
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return -1;
    return (long long)st.st_size;
}

static bool mkdirOne(const std::string& p)
{
    if (p.empty() || p == "sdmc:" || p == ".") return true;
    if (mkdir(p.c_str(), 0777) == 0) return true;
    return pathIsDir(p);
}

// 递归创建目录（忽略 "sdmc:" 这类设备前缀）
static bool mkdirP(const std::string& p)
{
    if (p.empty()) return false;
    if (pathIsDir(p)) return true;
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i] == '/' && i > 0) {
            std::string pre = p.substr(0, i);
            if (!pre.empty() && pre[pre.size() - 1] != ':' && !mkdirOne(pre)) return false;
        }
    }
    return mkdirOne(p);
}

// 创建目录并记录本次新建的目录，回滚时可尝试 rmdir
static bool mkdirPTracked(const std::string& p, std::vector<std::string>* created, bool skipSelf)
{
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i] == '/' && i > 0) {
            std::string pre = p.substr(0, i);
            if (pre.empty() || pre[pre.size() - 1] == ':') continue;
            if (pathIsDir(pre)) continue;
            if (pathExists(pre)) return false;
            if (mkdir(pre.c_str(), 0777) == 0) {
                if (created) created->push_back(pre);
            } else if (!pathIsDir(pre)) {
                return false;
            }
        }
    }
    if (skipSelf || p.empty() || p[p.size() - 1] == ':') return true;
    if (pathIsDir(p)) return true;
    if (pathExists(p)) return false;
    if (mkdir(p.c_str(), 0777) == 0) {
        if (created) created->push_back(p);
        return true;
    }
    return pathIsDir(p);
}

static void removeAll(const std::string& p)
{
    struct stat st;
    if (lstat(p.c_str(), &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR* d = opendir(p.c_str());
        if (d) {
            struct dirent* e;
            while ((e = readdir(d)) != nullptr) {
                if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
                removeAll(p + "/" + e->d_name);
            }
            closedir(d);
        }
        rmdir(p.c_str());
    } else {
        remove(p.c_str());
    }
}

static bool copyRaw(const std::string& from, const std::string& to)
{
    FILE* fi = fopen(from.c_str(), "rb");
    if (!fi) return false;
    FILE* fo = fopen(to.c_str(), "wb");
    if (!fo) { fclose(fi); return false; }
    char buf[8192];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), fi)) > 0) {
        if (fwrite(buf, 1, n, fo) != n) { ok = false; break; }
    }
    if (ferror(fi)) ok = false;
    if (fflush(fo) != 0) ok = false;
    if (fclose(fo) != 0) ok = false;
    fclose(fi);
    return ok;
}

// 生成唯一子路径：<parent>/<prefix><YYYYMMDD-HHMMSS>[-N]，不覆盖历史备份/staging
static std::string makeUniqueChild(const std::string& parent, const std::string& prefix)
{
    time_t tt = time(nullptr);
    struct tm tmv;
    localtime_r(&tt, &tmv);
    char stamp[32];
    strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tmv);
    std::string base = parent + "/" + prefix + stamp;
    for (int n = 2; n < 10000; n++) {
        std::string p = (n == 2) ? base : (base + "-" + std::to_string(n));
        if (!pathExists(p)) return p;
    }
    return base + "-x";
}

// ------------------------------------------------------------------ 名称校验
// 返回：true=可写入；false=junk（忽略）或非法（通过 junk/err 区分）
static bool checkEntryName(const std::string& raw, bool* junk, bool* invalid)
{
    if (junk) *junk = false;
    if (invalid) *invalid = false;
    if (raw.empty() || raw.size() > 512) { if (invalid) *invalid = true; return false; }
    if (raw[0] == '/') { if (invalid) *invalid = true; return false; }
    for (size_t i = 0; i < raw.size(); i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c < 0x20 || c == 0x7F || c == '\\' || c == ':') { if (invalid) *invalid = true; return false; }
    }
    std::string s = raw;
    bool isDir = !s.empty() && s[s.size() - 1] == '/';
    if (isDir) s.erase(s.size() - 1);
    bool junkName = false;
    size_t start = 0;
    while (start <= s.size()) {
        size_t sl = s.find('/', start);
        std::string seg = (sl == std::string::npos) ? s.substr(start) : s.substr(start, sl - start);
        if (seg.empty() || seg == "." || seg == "..") { if (invalid) *invalid = true; return false; }
        if (seg == "__MACOSX" || seg == ".DS_Store" || (seg.size() >= 2 && seg[0] == '.' && seg[1] == '_'))
            junkName = true;
        if (sl == std::string::npos) break;
        start = sl + 1;
    }
    if (junkName) { if (junk) *junk = true; return false; }
    return true;
}

struct ZipEntry {
    std::string name;
    std::string rel;
    uint16_t method = 0;
    uint32_t csize = 0;
    uint32_t usize = 0;
    uint32_t crc = 0;
    uint32_t lho = 0;
    long dataOff = 0;
    bool isDir = false;
};

static bool endsWithSlash(const std::string& s) { return !s.empty() && s[s.size() - 1] == '/'; }

static std::string stripRoot(const std::string& name, const std::string& root)
{
    if (!root.empty() && name.size() >= root.size() && name.compare(0, root.size(), root) == 0)
        return name.substr(root.size());
    return name;
}

static bool readAt(FILE* f, long off, void* buf, size_t n)
{
    if (off < 0) return false;
    if (fseek(f, off, SEEK_SET) != 0) return false;
    return fread(buf, 1, n, f) == n;
}

// ------------------------------------------------------------------ manifest
struct ManifestItem {
    std::string rel;
    bool backedUp = false;
};

static bool writeManifest(const std::string& path, const std::string& destRoot,
                          const std::string& backupDir, const std::vector<ManifestItem>& items)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fprintf(f, "# spm-install-manifest v1\n");
    fprintf(f, "# created=%lld\n", (long long)time(nullptr));
    fprintf(f, "# dest_root=%s\n", destRoot.c_str());
    fprintf(f, "# backup_dir=%s\n", backupDir.c_str());
    fprintf(f, "# files=%d\n", (int)items.size());
    for (size_t i = 0; i < items.size(); i++) {
        fprintf(f, "F\t%s\t%d\n", items[i].rel.c_str(), items[i].backedUp ? 1 : 0);
    }
    bool ok = fflush(f) == 0 && fclose(f) == 0;
    if (!ok) remove(path.c_str());
    return ok;
}

// 按 manifest 回滚：backedUp=1 从备份恢复，backedUp=0 删除新文件
static bool rollbackFromManifest(const std::string& manifestPath, const std::string& backupDir,
                                 const std::string& destRoot)
{
    FILE* f = fopen(manifestPath.c_str(), "rb");
    if (!f) return false;
    bool allOk = true;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] != 'F' || line[1] != '\t') continue;
        std::string rest(line + 2);
        while (!rest.empty() && (rest[rest.size() - 1] == '\n' || rest[rest.size() - 1] == '\r'))
            rest.erase(rest.size() - 1);
        size_t tab = rest.find_last_of('\t');
        if (tab == std::string::npos) { allOk = false; continue; }
        std::string rel = rest.substr(0, tab);
        std::string flag = rest.substr(tab + 1);
        if (rel.empty() || rel.find("..") != std::string::npos || rel[0] == '/') { allOk = false; continue; }
        std::string dst = destRoot + "/" + rel;
        if (flag == "1") {
            std::string bak = backupDir + "/" + rel;
            std::string tmp = dst + ".pmtmp";
            if (!copyRaw(bak, tmp)) { allOk = false; remove(tmp.c_str()); continue; }
            remove(dst.c_str());
            if (rename(tmp.c_str(), dst.c_str()) != 0) {
                // FAT rename 覆盖兜底：再试一次
                remove(dst.c_str());
                if (rename(tmp.c_str(), dst.c_str()) != 0) { remove(tmp.c_str()); allOk = false; }
            }
        } else {
            remove(dst.c_str());
        }
    }
    fclose(f);
    return allOk;
}

static void cleanupStaging(const std::string& stageDir, const std::string& stagingRoot)
{
    removeAll(stageDir);
    if (!stagingRoot.empty()) rmdir(stagingRoot.c_str());   // 只在空时成功
}

// 检查目标路径父级是否为目录，且目标自身不是目录
static bool checkTargetPath(const std::string& destRoot, const std::string& rel, std::string* err)
{
    std::string cur = destRoot;
    size_t start = 0;
    while (start <= rel.size()) {
        size_t sl = rel.find('/', start);
        bool last = (sl == std::string::npos);
        std::string seg = last ? rel.substr(start) : rel.substr(start, sl - start);
        if (seg.empty()) { if (err) *err = "bad target path"; return false; }
        cur += "/" + seg;
        if (!last) {
            if (pathExists(cur)) {
                if (!pathIsDir(cur)) { if (err) *err = "target parent is not a directory: " + rel; return false; }
            } else {
                break;  // 后续父级会在提交时创建
            }
        } else {
            if (pathIsDir(cur)) { if (err) *err = "target is a directory: " + rel; return false; }
        }
        if (last) break;
        start = sl + 1;
    }
    return true;
}

// ------------------------------------------------------------------ 事务实现
bool zipInstallTransaction(const std::string& zipPath, const std::string& destRoot,
                           const ZipInstallOptions& opt, UnzipResult* out)
{
    UnzipResult dummy;
    UnzipResult* R = out ? out : &dummy;
    *R = UnzipResult();
    FILE* f = fopen(zipPath.c_str(), "rb");
    if (!f) { R->err = "open"; return false; }

    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    if (fsz < 22) { fclose(f); R->err = "small"; return false; }

    // 找 EOCD
    long scan = fsz > 66000 ? fsz - 66000 : 0;
    std::vector<uint8_t> tail((size_t)(fsz - scan));
    if (!readAt(f, scan, tail.data(), tail.size())) { fclose(f); R->err = "read"; return false; }

    long eocd = -1;
    for (long i = (long)tail.size() - 22; i >= 0; i--) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) { eocd = i; break; }
    }
    if (eocd < 0) { fclose(f); R->err = "no-eocd"; return false; }

    uint32_t cdCount = rd16(&tail[eocd + 10]);
    uint32_t cdSize  = rd32(&tail[eocd + 12]);
    uint32_t cdOff   = rd32(&tail[eocd + 16]);
    if (cdCount == 0xFFFF || cdOff == 0xFFFFFFFFu) { fclose(f); R->err = "zip64"; return false; }
    if (cdCount > 20000 || (long)cdOff + (long)cdSize > fsz) { fclose(f); R->err = "bad-cd"; return false; }

    std::vector<uint8_t> cd(cdSize);
    if (!readAt(f, (long)cdOff, cd.data(), cd.size())) { fclose(f); R->err = "read-cd"; return false; }

    // ---- 预检：解析中央目录，拒绝任何非法/不支持条目，此时尚未写盘
    std::vector<ZipEntry> ents;
    int skipped = 0, ignored = 0;
    std::string firstBad;
    size_t pos = 0;
    for (uint32_t n = 0; n < cdCount && pos + 46 <= cd.size(); n++) {
        if (rd32(&cd[pos]) != 0x02014b50u) { skipped++; if (firstBad.empty()) firstBad = "(bad-cd-entry)"; break; }
        uint16_t method   = rd16(&cd[pos + 10]);
        uint32_t crc      = rd32(&cd[pos + 16]);
        uint32_t csize    = rd32(&cd[pos + 20]);
        uint32_t usize    = rd32(&cd[pos + 24]);
        uint16_t nameLen  = rd16(&cd[pos + 28]);
        uint16_t extraLen = rd16(&cd[pos + 30]);
        uint16_t cmtLen   = rd16(&cd[pos + 32]);
        uint32_t lho      = rd32(&cd[pos + 42]);
        if (pos + 46 + nameLen > cd.size()) { skipped++; if (firstBad.empty()) firstBad = "(bad-name-len)"; break; }

        ZipEntry e;
        e.name.assign((const char*)&cd[pos + 46], nameLen);
        e.method = method; e.csize = csize; e.usize = usize; e.crc = crc; e.lho = lho;
        e.isDir = endsWithSlash(e.name);
        pos += 46 + nameLen + extraLen + cmtLen;

        bool junk = false, invalid = false;
        if (!checkEntryName(e.name, &junk, &invalid)) {
            if (junk) { ignored++; continue; }
            skipped++;
            if (firstBad.empty()) firstBad = e.name;
            continue;
        }
        if (e.isDir) {
            ents.push_back(e);
            continue;
        }
        if (method != 0 && method != 8) { skipped++; if (firstBad.empty()) firstBad = e.name; continue; }
        if (usize > 300u * 1024u * 1024u || csize > 300u * 1024u * 1024u) {
            skipped++; if (firstBad.empty()) firstBad = e.name; continue;
        }
        if (method == 0 && csize != usize) { skipped++; if (firstBad.empty()) firstBad = e.name; continue; }
        uint8_t lh[30];
        if (lho > (uint32_t)fsz || lho + 30 > (uint32_t)fsz ||
            !readAt(f, (long)lho, lh, 30) || rd32(lh) != 0x04034b50u) {
            skipped++; if (firstBad.empty()) firstBad = e.name; continue;
        }
        uint16_t lnl = rd16(lh + 26);
        uint16_t lel = rd16(lh + 28);
        long long dataOff64 = (long long)lho + 30 + lnl + lel;
        if (dataOff64 < 0 || dataOff64 + (long long)csize > fsz) {
            skipped++; if (firstBad.empty()) firstBad = e.name; continue;
        }
        e.dataOff = (long)dataOff64;
        ents.push_back(e);
    }

    if (skipped > 0) {
        fclose(f);
        R->skipped = skipped;
        R->ignored = ignored;
        R->err = "preflight rejected " + std::to_string(skipped) + " invalid/unsupported entries";
        if (!firstBad.empty()) R->err += " (first: " + firstBad + ")";
        return false;
    }
    if (ents.empty()) {
        fclose(f);
        R->ignored = ignored;
        R->err = "no-files";
        return false;
    }

    // 检测单一顶层目录（全部条目都在其中才剥离）
    std::string commonRoot;
    {
        bool first = true;
        bool ok = !ents.empty();
        for (size_t i = 0; i < ents.size() && ok; i++) {
            const std::string& nm = ents[i].name;
            size_t sl = nm.find('/');
            if (sl == std::string::npos) { ok = false; break; }
            std::string top = nm.substr(0, sl + 1);
            if (first) { commonRoot = top; first = false; }
            else if (top != commonRoot) { ok = false; break; }
        }
        if (!ok || commonRoot.empty()) {
            commonRoot.clear();
        } else {
            std::string low = commonRoot;
            for (size_t i = 0; i < low.size(); i++)
                if (low[i] >= 'A' && low[i] <= 'Z') low[i] = (char)(low[i] + 32);
            if (low == "atmosphere/" || low == "switch/" || low == "bootloader/" ||
                low == "config/" || low == "nintendo/")
                commonRoot.clear();
        }
    }

    // 计算相对路径并按 onlyFiles 过滤
    std::vector<ZipEntry> selected;
    std::vector<std::string> targetRels;   // 唯一文件目标（保序）
    std::vector<std::string> dirRels;      // 唯一目录目标
    unsigned long long totalBytes = 0;
    for (size_t i = 0; i < ents.size(); i++) {
        ZipEntry e = ents[i];
        std::string rel = stripRoot(e.name, commonRoot);
        if (rel.empty()) continue;
        e.rel = rel;
        bool junk = false, invalid = false;
        if (!checkEntryName(e.rel, &junk, &invalid)) continue;
        if (e.isDir) {
            std::string drel = rel;
            while (!drel.empty() && drel[drel.size() - 1] == '/') drel.erase(drel.size() - 1);
            if (!drel.empty() && std::find(dirRels.begin(), dirRels.end(), drel) == dirRels.end())
                dirRels.push_back(drel);
            selected.push_back(e);
            continue;
        }
        if (!opt.onlyFiles.empty()) {
            bool want = false;
            for (size_t k = 0; k < opt.onlyFiles.size(); k++)
                if (opt.onlyFiles[k] == rel) { want = true; break; }
            if (!want) continue;
        }
        if (totalBytes + e.usize < totalBytes) { fclose(f); R->err = "size overflow"; return false; }
        totalBytes += e.usize;
        if (std::find(targetRels.begin(), targetRels.end(), rel) == targetRels.end())
            targetRels.push_back(rel);
        selected.push_back(e);
    }
    if (targetRels.empty()) {
        fclose(f);
        R->ignored = ignored;
        R->err = "no-files";
        return false;
    }

    unsigned long long maxTotal = opt.maxTotalBytes ? opt.maxTotalBytes : (512ULL * 1024ULL * 1024ULL);
    if (totalBytes > maxTotal) {
        fclose(f);
        R->skipped = 1;
        R->err = "archive too large (total uncompressed " + std::to_string(totalBytes) + " bytes)";
        return false;
    }

    // 目标路径冲突 + 覆盖备份体积 + 剩余空间预检
    unsigned long long backupBytes = 0;
    for (size_t i = 0; i < targetRels.size(); i++) {
        std::string perr;
        if (!checkTargetPath(destRoot, targetRels[i], &perr)) {
            fclose(f);
            R->err = perr;
            return false;
        }
        std::string dst = destRoot + "/" + targetRels[i];
        if (pathIsFile(dst)) {
            long long s = pathSize(dst);
            if (s > 0) backupBytes += (unsigned long long)s;
        }
    }
    unsigned long long need = totalBytes + backupBytes;
    unsigned long long freeBytes = 0;
    bool haveFree = false;
    if (opt.freeBytesOverride > 0) {
        freeBytes = opt.freeBytesOverride;
        haveFree = true;
    } else {
        struct statvfs sv;
        if (statvfs((destRoot + "/").c_str(), &sv) == 0 && sv.f_frsize > 0) {
            freeBytes = (unsigned long long)sv.f_bavail * (unsigned long long)sv.f_frsize;
            haveFree = true;
        }
    }
    if (haveFree && freeBytes < need) {
        fclose(f);
        R->err = "not enough free space (need " + std::to_string(need) + ", free " + std::to_string(freeBytes) + ")";
        return false;
    }

    // ---- 1) 解到唯一 staging 目录并校验大小/CRC
    std::string stagingRoot = opt.stagingRoot;
    if (!stagingRoot.empty()) {
        if (!mkdirP(stagingRoot)) { fclose(f); R->err = "staging dir create failed"; return false; }
    }
    std::string stageDir = stagingRoot.empty()
        ? makeUniqueChild(destRoot, ".pmstage-")
        : makeUniqueChild(stagingRoot, "txn-");
    if (!mkdirP(stageDir)) { fclose(f); R->err = "staging dir create failed"; return false; }

    std::vector<uint8_t> inbuf(65536), outbuf(65536);
    long long stagedBytes = 0;
    for (size_t n = 0; n < selected.size(); n++) {
        const ZipEntry& e = selected[n];
        if (e.isDir) continue;
        std::string stagePath = stageDir + "/" + e.rel;
        size_t sl = stagePath.find_last_of('/');
        if (sl != std::string::npos && !mkdirP(stagePath.substr(0, sl))) {
            fclose(f);
            cleanupStaging(stageDir, stagingRoot);
            R->err = "staging dir create failed";
            return false;
        }
        FILE* fo = fopen(stagePath.c_str(), "wb");
        if (!fo) {
            fclose(f);
            cleanupStaging(stageDir, stagingRoot);
            R->err = "staging open failed: " + e.rel;
            return false;
        }
        bool fail = false;
        uint64_t produced = 0;
        uLong crc = crc32(0L, Z_NULL, 0);
        if (e.method == 0) {
            if (fseek(f, e.dataOff, SEEK_SET) != 0) fail = true;
            uint64_t left = e.csize;
            while (!fail && left > 0) {
                size_t want = left > inbuf.size() ? inbuf.size() : (size_t)left;
                if (fread(inbuf.data(), 1, want, f) != want) { fail = true; break; }
                if (fwrite(inbuf.data(), 1, want, fo) != want) { fail = true; break; }
                crc = crc32(crc, inbuf.data(), (uInt)want);
                left -= want;
                produced += want;
            }
        } else if (e.usize == 0 && e.csize == 0) {
            // 空文件
        } else {
            z_stream zs;
            memset(&zs, 0, sizeof(zs));
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) fail = true;
            if (!fail) {
                if (fseek(f, e.dataOff, SEEK_SET) != 0) fail = true;
                uint64_t left = e.csize;
                int zr = Z_OK;
                while (!fail && zr != Z_STREAM_END) {
                    if (zs.avail_in == 0) {
                        if (left == 0) { fail = true; break; }
                        size_t want = left > inbuf.size() ? inbuf.size() : (size_t)left;
                        size_t got = fread(inbuf.data(), 1, want, f);
                        if (got == 0) { fail = true; break; }
                        left -= got;
                        zs.next_in = inbuf.data();
                        zs.avail_in = (uInt)got;
                    }
                    zs.next_out = outbuf.data();
                    zs.avail_out = (uInt)outbuf.size();
                    zr = inflate(&zs, Z_NO_FLUSH);
                    if (zr != Z_OK && zr != Z_STREAM_END) { fail = true; break; }
                    size_t have = outbuf.size() - zs.avail_out;
                    if (have > 0) {
                        produced += have;
                        if (produced > e.usize || produced > 300u * 1024 * 1024) { fail = true; break; }
                        if (fwrite(outbuf.data(), 1, have, fo) != have) { fail = true; break; }
                        crc = crc32(crc, outbuf.data(), (uInt)have);
                    }
                }
                inflateEnd(&zs);
            }
        }
        if (fclose(fo) != 0) fail = true;
        if (!fail && produced != e.usize) fail = true;
        if (!fail && (uint32_t)crc != e.crc) fail = true;
        if (fail) {
            fclose(f);
            cleanupStaging(stageDir, stagingRoot);
            R->skipped = 1;
            R->ignored = ignored;
            R->err = "extract/crc failed: " + e.rel;
            return false;
        }
        stagedBytes += (long long)produced;
    }
    fclose(f);
    f = nullptr;

    // ---- 2) 唯一备份目录 + manifest（先备份全部原文件，再提交）
    std::string persistentBackupRoot = opt.backupRoot;
    std::string backupDir;
    if (!persistentBackupRoot.empty()) {
        if (!mkdirP(persistentBackupRoot)) {
            cleanupStaging(stageDir, stagingRoot);
            R->err = "backup root create failed";
            return false;
        }
        backupDir = makeUniqueChild(persistentBackupRoot, "");
    } else {
        backupDir = stageDir + "/_backup";
    }
    if (!mkdirP(backupDir)) {
        cleanupStaging(stageDir, stagingRoot);
        R->err = "backup dir create failed";
        return false;
    }

    std::vector<ManifestItem> manifest;
    int backedUp = 0;
    for (size_t i = 0; i < targetRels.size(); i++) {
        const std::string& rel = targetRels[i];
        ManifestItem mi;
        mi.rel = rel;
        std::string dst = destRoot + "/" + rel;
        if (pathIsFile(dst)) {
            std::string bak = backupDir + "/" + rel;
            size_t sl = bak.find_last_of('/');
            if (sl != std::string::npos && !mkdirP(bak.substr(0, sl))) {
                cleanupStaging(stageDir, stagingRoot);
                if (!persistentBackupRoot.empty()) removeAll(backupDir);
                R->err = "backup dir create failed: " + rel;
                return false;
            }
            if (!copyRaw(dst, bak)) {
                cleanupStaging(stageDir, stagingRoot);
                if (!persistentBackupRoot.empty()) removeAll(backupDir);
                R->err = "backup failed: " + rel;
                return false;
            }
            mi.backedUp = true;
            backedUp++;
        }
        manifest.push_back(mi);
    }
    std::string manifestPath = backupDir + "/manifest.tsv";
    if (!writeManifest(manifestPath, destRoot, backupDir, manifest)) {
        cleanupStaging(stageDir, stagingRoot);
        if (!persistentBackupRoot.empty()) removeAll(backupDir);
        R->err = "manifest write failed";
        return false;
    }

    // ---- 3) 提交（全部成功才成功；任一失败按 manifest 回滚）
    std::vector<std::string> createdDirs;
    std::string commitErr;
    int committed = 0;
    // 先创建 zip 里的目录条目；失败时同样进入回滚
    for (size_t i = 0; i < dirRels.size(); i++) {
        std::string dd = destRoot + "/" + dirRels[i];
        if (!mkdirPTracked(dd, &createdDirs, false)) {
            commitErr = "commit mkdir failed: " + dirRels[i];
            break;
        }
    }
    for (size_t i = 0; i < targetRels.size() && commitErr.empty(); i++) {
        const std::string& rel = targetRels[i];
        std::string stagePath = stageDir + "/" + rel;
        std::string dst = destRoot + "/" + rel;
        if (g_testFailCommitAt > 0 && committed + 1 == g_testFailCommitAt) {
            commitErr = "injected commit failure: " + rel;
            break;
        }
        size_t sl = dst.find_last_of('/');
        if (sl != std::string::npos && !mkdirPTracked(dst.substr(0, sl), &createdDirs, false)) {
            commitErr = "commit mkdir failed: " + rel;
            break;
        }
        if (rename(stagePath.c_str(), dst.c_str()) != 0) {
            // FAT 上目标存在时 rename 可能失败：备份已就绪，删目标后重试
            remove(dst.c_str());
            if (rename(stagePath.c_str(), dst.c_str()) != 0) {
                commitErr = "commit replace failed: " + rel;
                break;
            }
        }
        committed++;
    }

    if (!commitErr.empty()) {
        bool rb = rollbackFromManifest(manifestPath, backupDir, destRoot);
        for (size_t i = createdDirs.size(); i > 0; i--) rmdir(createdDirs[i - 1].c_str());
        cleanupStaging(stageDir, stagingRoot);
        R->ok = false;
        R->rolledBack = rb;
        R->skipped = 0;
        R->ignored = ignored;
        R->backedUp = backedUp;
        R->files = 0;
        R->err = commitErr + (rb ? " (rolled back from manifest)" : " (ROLLBACK INCOMPLETE, see manifest)");
        if (!persistentBackupRoot.empty()) {
            R->backupDir = backupDir;
            R->manifestPath = manifestPath;
        }
        return false;
    }

    // ---- 4) 提交成功：清理 staging，保留唯一备份与 manifest
    cleanupStaging(stageDir, stagingRoot);
    R->ok = true;
    R->files = (int)targetRels.size();
    R->dirs = (int)dirRels.size();
    R->skipped = 0;
    R->ignored = ignored;
    R->backedUp = backedUp;
    R->bytes = (unsigned long long)stagedBytes;
    for (size_t i = 0; i < targetRels.size() && R->written.size() < 40; i++)
        R->written.push_back(targetRels[i]);
    if (!persistentBackupRoot.empty()) {
        R->backupDir = backupDir;
        R->manifestPath = manifestPath;
    }
    return R->files > 0;
}

bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out,
                const std::string& backupRoot, const std::vector<std::string>* onlyFiles)
{
    ZipInstallOptions opt;
    opt.backupRoot = backupRoot;
    if (onlyFiles) opt.onlyFiles = *onlyFiles;
    return zipInstallTransaction(zipPath, destRoot, opt, out);
}

// ------------------------------------------------------------------ 单文件事务安装
bool fileInstallTransaction(const std::string& srcPath, const std::string& destRoot,
                            const std::string& relPath, const std::string& backupRoot,
                            UnzipResult* out)
{
    UnzipResult dummy;
    UnzipResult* R = out ? out : &dummy;
    *R = UnzipResult();
    if (!pathIsFile(srcPath)) { R->err = "source not found"; return false; }
    bool junk = false, invalid = false;
    if (!checkEntryName(relPath, &junk, &invalid) || junk || invalid) { R->err = "bad target path"; return false; }
    std::string perr;
    if (!checkTargetPath(destRoot, relPath, &perr)) { R->err = perr; return false; }

    long long srcSize = pathSize(srcPath);
    if (srcSize < 0) { R->err = "source stat failed"; return false; }
    unsigned long long backupBytes = 0;
    std::string dst = destRoot + "/" + relPath;
    if (pathIsFile(dst)) {
        long long s = pathSize(dst);
        if (s > 0) backupBytes += (unsigned long long)s;
    }
    struct statvfs sv;
    if (statvfs((destRoot + "/").c_str(), &sv) == 0 && sv.f_frsize > 0) {
        unsigned long long freeB = (unsigned long long)sv.f_bavail * (unsigned long long)sv.f_frsize;
        unsigned long long need = (unsigned long long)srcSize + backupBytes;
        if (freeB < need) { R->err = "not enough free space"; return false; }
    }

    std::string stageDir = makeUniqueChild(destRoot, ".pmstage-");
    if (!mkdirP(stageDir)) { R->err = "staging dir create failed"; return false; }
    std::string stagePath = stageDir + "/" + relPath;
    size_t sl0 = stagePath.find_last_of('/');
    if (sl0 != std::string::npos && !mkdirP(stagePath.substr(0, sl0))) {
        cleanupStaging(stageDir, std::string());
        R->err = "staging dir create failed";
        return false;
    }
    if (!copyRaw(srcPath, stagePath)) {
        cleanupStaging(stageDir, std::string());
        R->err = "stage copy failed";
        return false;
    }
    if (pathSize(stagePath) != srcSize) {
        cleanupStaging(stageDir, std::string());
        R->err = "stage verify failed";
        return false;
    }

    std::string persistentBackupRoot = backupRoot;
    std::string backupDir;
    if (!persistentBackupRoot.empty()) {
        if (!mkdirP(persistentBackupRoot)) {
            cleanupStaging(stageDir, std::string());
            R->err = "backup root create failed";
            return false;
        }
        backupDir = makeUniqueChild(persistentBackupRoot, "");
    } else {
        backupDir = stageDir + "/_backup";
    }
    if (!mkdirP(backupDir)) {
        cleanupStaging(stageDir, std::string());
        R->err = "backup dir create failed";
        return false;
    }
    std::vector<ManifestItem> manifest;
    ManifestItem mi; mi.rel = relPath; mi.backedUp = false;
    bool backed = false;
    if (pathIsFile(dst)) {
        std::string bak = backupDir + "/" + relPath;
        size_t sl = bak.find_last_of('/');
        if (sl != std::string::npos && !mkdirP(bak.substr(0, sl))) {
            cleanupStaging(stageDir, std::string());
            if (!persistentBackupRoot.empty()) removeAll(backupDir);
            R->err = "backup dir create failed";
            return false;
        }
        if (!copyRaw(dst, bak)) {
            cleanupStaging(stageDir, std::string());
            if (!persistentBackupRoot.empty()) removeAll(backupDir);
            R->err = "backup failed";
            return false;
        }
        mi.backedUp = true;
        backed = true;
    }
    manifest.push_back(mi);
    std::string manifestPath = backupDir + "/manifest.tsv";
    if (!writeManifest(manifestPath, destRoot, backupDir, manifest)) {
        cleanupStaging(stageDir, std::string());
        if (!persistentBackupRoot.empty()) removeAll(backupDir);
        R->err = "manifest write failed";
        return false;
    }

    bool injectFail = (g_testFailCommitAt > 0 && g_testFailCommitAt == 1);
    std::string commitErr;
    if (injectFail) {
        commitErr = "injected commit failure: " + relPath;
    } else {
        size_t sl = dst.find_last_of('/');
        std::vector<std::string> createdDirs;
        if (sl != std::string::npos && !mkdirPTracked(dst.substr(0, sl), &createdDirs, false)) {
            commitErr = "commit mkdir failed";
        } else if (rename(stagePath.c_str(), dst.c_str()) != 0) {
            remove(dst.c_str());
            if (rename(stagePath.c_str(), dst.c_str()) != 0) commitErr = "commit replace failed";
        }
        if (!commitErr.empty()) {
            for (size_t i = createdDirs.size(); i > 0; i--) rmdir(createdDirs[i - 1].c_str());
        }
    }
    if (!commitErr.empty()) {
        bool rb = rollbackFromManifest(manifestPath, backupDir, destRoot);
        cleanupStaging(stageDir, std::string());
        R->rolledBack = rb;
        R->err = commitErr + (rb ? " (rolled back from manifest)" : " (ROLLBACK INCOMPLETE, see manifest)");
        if (!persistentBackupRoot.empty()) {
            R->backupDir = backupDir;
            R->manifestPath = manifestPath;
        }
        return false;
    }

    cleanupStaging(stageDir, std::string());
    R->ok = true;
    R->files = 1;
    R->backedUp = backed ? 1 : 0;
    R->bytes = (unsigned long long)srcSize;
    R->written.push_back(relPath);
    if (!persistentBackupRoot.empty()) {
        R->backupDir = backupDir;
        R->manifestPath = manifestPath;
    }
    return true;
}
