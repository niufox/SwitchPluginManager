// 极简 zip 解包（stored + deflate，靠 zlib 的 inflate）
// 3.1: 路径规范化/穿越校验、边界校验、单文件 .pmtmp 原子替换、覆盖前备份、单根目录剥离
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

#include <zlib.h>
#include <sys/stat.h>

#include "unzip.h"

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void mkpath(const std::string& p)
{
    for (size_t i = 0; i < p.size(); i++) {
        if (p[i] == '/' && i > 0) mkdir(p.substr(0, i).c_str(), 0777);
    }
}

static bool readAt(FILE* f, long off, void* buf, size_t n)
{
    if (off < 0) return false;
    if (fseek(f, off, SEEK_SET) != 0) return false;
    return fread(buf, 1, n, f) == n;
}

static bool existsFile(const std::string& p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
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
    if (fclose(fo) != 0) ok = false;
    fclose(fi);
    return ok;
}

// 拒绝绝对路径、反斜杠、盘符、.. 段、__MACOSX / ._* 等
static bool badName(const std::string& raw)
{
    if (raw.empty() || raw.size() > 512) return true;
    if (raw[0] == '/') return true;
    if (raw.find('\\') != std::string::npos) return true;
    if (raw.find(':') != std::string::npos) return true;
    std::string low = raw;
    for (size_t i = 0; i < low.size(); i++)
        if (low[i] >= 'A' && low[i] <= 'Z') low[i] = (char)(low[i] - 'A' + 'a');
    if (low.find("__macosx/") != std::string::npos) return true;
    if (low.find(".ds_store") != std::string::npos) return true;

    size_t start = 0;
    while (start <= raw.size()) {
        size_t sl = raw.find('/', start);
        std::string seg = (sl == std::string::npos) ? raw.substr(start) : raw.substr(start, sl - start);
        if (seg == "..") return true;
        if (seg.size() >= 2 && seg[0] == '.' && seg[1] == '_') return true;
        if (sl == std::string::npos) break;
        start = sl + 1;
    }
    return false;
}

struct ZipEntry {
    std::string name;
    uint16_t method = 0;
    uint32_t csize = 0;
    uint32_t usize = 0;
    uint32_t lho = 0;
};

static bool endsWithSlash(const std::string& s) { return !s.empty() && s[s.size() - 1] == '/'; }

static std::string stripRoot(const std::string& name, const std::string& root)
{
    if (!root.empty() && name.size() >= root.size() && name.compare(0, root.size(), root) == 0)
        return name.substr(root.size());
    return name;
}

bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out,
                const std::string& backupRoot, const std::vector<std::string>* onlyFiles)
{
    if (out) { *out = UnzipResult(); }
    FILE* f = fopen(zipPath.c_str(), "rb");
    if (!f) { if (out) out->err = "open"; return false; }

    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    if (fsz < 22) { fclose(f); if (out) out->err = "small"; return false; }

    // 找 EOCD
    long scan = fsz > 66000 ? fsz - 66000 : 0;
    std::vector<uint8_t> tail((size_t)(fsz - scan));
    if (!readAt(f, scan, tail.data(), tail.size())) { fclose(f); if (out) out->err = "read"; return false; }

    long eocd = -1;
    for (long i = (long)tail.size() - 22; i >= 0; i--) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4b && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) { eocd = i; break; }
    }
    if (eocd < 0) { fclose(f); if (out) out->err = "no-eocd"; return false; }

    uint32_t cdCount = rd16(&tail[eocd + 10]);
    uint32_t cdSize  = rd32(&tail[eocd + 12]);
    uint32_t cdOff   = rd32(&tail[eocd + 16]);
    if (cdCount == 0xFFFF || cdOff == 0xFFFFFFFFu) { fclose(f); if (out) out->err = "zip64"; return false; }
    if (cdCount > 20000 || (long)cdOff + (long)cdSize > fsz) { fclose(f); if (out) out->err = "bad-cd"; return false; }

    std::vector<uint8_t> cd(cdSize);
    if (!readAt(f, (long)cdOff, cd.data(), cd.size())) { fclose(f); if (out) out->err = "read-cd"; return false; }

    // 第一遍：解析中央目录，收集有效条目
    std::vector<ZipEntry> ents;
    size_t pos = 0;
    int skipped0 = 0;
    for (uint32_t n = 0; n < cdCount && pos + 46 <= cd.size(); n++) {
        if (rd32(&cd[pos]) != 0x02014b50u) break;
        uint16_t method   = rd16(&cd[pos + 10]);
        uint32_t csize    = rd32(&cd[pos + 20]);
        uint32_t usize    = rd32(&cd[pos + 24]);
        uint16_t nameLen  = rd16(&cd[pos + 28]);
        uint16_t extraLen = rd16(&cd[pos + 30]);
        uint16_t cmtLen   = rd16(&cd[pos + 32]);
        uint32_t lho      = rd32(&cd[pos + 42]);
        if (pos + 46 + nameLen > cd.size()) break;

        ZipEntry e;
        e.name.assign((const char*)&cd[pos + 46], nameLen);
        e.method = method; e.csize = csize; e.usize = usize; e.lho = lho;
        pos += 46 + nameLen + extraLen + cmtLen;

        if (badName(e.name)) { skipped0++; continue; }
        ents.push_back(e);
    }

    // 检测单一顶层目录（如 "Ultrahand-Overlay-2.6.5/atmosphere/..."），全部条目都在其中才剥离
    std::string commonRoot;
    {
        bool first = true;
        bool ok = !ents.empty();
        for (size_t i = 0; i < ents.size() && ok; i++) {
            const std::string& nm = ents[i].name;
            size_t sl = nm.find('/');
            if (sl == std::string::npos) { ok = false; break; }       // 根目录下有文件
            std::string top = nm.substr(0, sl + 1);
            if (first) { commonRoot = top; first = false; }
            else if (top != commonRoot) { ok = false; break; }
        }
        if (!ok || commonRoot.empty()) {
            commonRoot.clear();
        } else {
            // 不能把 atmosphere/ 或 switch/ 当外层目录剥掉
            std::string low = commonRoot;
            for (size_t i = 0; i < low.size(); i++) if (low[i] >= 'A' && low[i] <= 'Z') low[i] = (char)(low[i] + 32);
            if (low == "atmosphere/" || low == "switch/" || low == "bootloader/" || low == "config/" || low == "nintendo/")
                commonRoot.clear();
        }
    }

    std::vector<uint8_t> inbuf(65536), outbuf(65536);
    int okFiles = 0, okDirs = 0, skipped = skipped0, backed = 0;
    std::vector<std::string> backedRels;   // 同一 zip 内重复条目只备份最初旧文件一次

    for (size_t n = 0; n < ents.size(); n++) {
        const ZipEntry& e = ents[n];
        std::string rel = stripRoot(e.name, commonRoot);
        if (rel.empty()) continue;
        if (onlyFiles && !endsWithSlash(rel)) {
            bool want = false;
            for (size_t k = 0; k < onlyFiles->size(); k++) if ((*onlyFiles)[k] == rel) { want = true; break; }
            if (!want) continue;
        }
        std::string target = destRoot + "/" + rel;
        if (endsWithSlash(rel)) {
            mkpath(target);
            mkdir(target.c_str(), 0777);
            okDirs++;
            continue;
        }
        if (e.method != 0 && e.method != 8) { skipped++; continue; }
        if (e.usize > 300u * 1024 * 1024 || e.csize > 300u * 1024 * 1024) { skipped++; continue; }

        uint8_t lh[30];
        if (e.lho > (uint32_t)fsz || !readAt(f, (long)e.lho, lh, 30) || rd32(lh) != 0x04034b50u) { skipped++; continue; }
        uint16_t lnl = rd16(lh + 26);
        uint16_t lel = rd16(lh + 28);
        long long dataOff64 = (long long)e.lho + 30 + lnl + lel;
        if (dataOff64 < 0 || dataOff64 + (long long)e.csize > fsz) { skipped++; continue; }
        long dataOff = (long)dataOff64;
        if (e.method == 0 && e.csize != e.usize) { skipped++; continue; }

        mkpath(target);

        // 覆盖前备份旧文件（可回滚）
        if (!backupRoot.empty() && existsFile(target)) {
            bool alreadyBacked = std::find(backedRels.begin(), backedRels.end(), rel) != backedRels.end();
            if (!alreadyBacked) {
                std::string bak = backupRoot + "/" + rel;
                mkpath(bak);
                if (copyRaw(target, bak)) { backed++; backedRels.push_back(rel); }
                else { skipped++; continue; }   // 备份失败就不覆盖
            }
        }

        std::string tmp = target + ".pmtmp";
        FILE* fo = fopen(tmp.c_str(), "wb");
        if (!fo) { skipped++; continue; }

        bool fail = false;
        uint64_t produced = 0;
        if (e.method == 0) {
            if (fseek(f, dataOff, SEEK_SET) != 0) fail = true;
            uint64_t left = e.csize;
            while (!fail && left > 0) {
                size_t want = left > inbuf.size() ? inbuf.size() : (size_t)left;
                if (fread(inbuf.data(), 1, want, f) != want) { fail = true; break; }
                if (fwrite(inbuf.data(), 1, want, fo) != want) { fail = true; break; }
                left -= want;
                produced += want;
            }
        } else {
            z_stream zs;
            memset(&zs, 0, sizeof(zs));
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) fail = true;
            if (!fail) {
                if (fseek(f, dataOff, SEEK_SET) != 0) fail = true;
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
                    }
                }
                inflateEnd(&zs);
            }
        }
        if (fclose(fo) != 0) fail = true;
        if (!fail && produced != e.usize) fail = true;

        if (fail) {
            remove(tmp.c_str());
            skipped++;
        } else {
            remove(target.c_str());
            if (rename(tmp.c_str(), target.c_str()) != 0) { remove(tmp.c_str()); skipped++; continue; }
            okFiles++;
            if (out && out->written.size() < 40) out->written.push_back(rel);
        }
    }

    fclose(f);
    if (out) {
        out->ok = okFiles > 0;
        out->files = okFiles;
        out->dirs = okDirs;
        out->skipped = skipped;
        out->backedUp = backed;
        if (!out->ok && out->err.empty()) out->err = "no-files";
    }
    return okFiles > 0;
}
