// 极简 zip 解包（stored + deflate，靠 zlib 的 inflate）
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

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
        if (p[i] == '/' && i > 2) mkdir(p.substr(0, i).c_str(), 0777);
    }
}

static bool readAt(FILE* f, long off, void* buf, size_t n)
{
    if (fseek(f, off, SEEK_SET) != 0) return false;
    return fread(buf, 1, n, f) == n;
}

static bool badName(const std::string& name)
{
    if (name.empty()) return true;
    if (name[0] == '/') return true;
    if (name.find("..") != std::string::npos) return true;
    if (name.find("__MACOSX/") != std::string::npos) return true;
    if (name.find(".DS_Store") != std::string::npos) return true;
    size_t sl = name.find_last_of('/');
    std::string base = (sl == std::string::npos) ? name : name.substr(sl + 1);
    if (base.size() >= 2 && base[0] == '.' && base[1] == '_') return true;
    return false;
}

bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out)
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
    if ((long)cdOff + (long)cdSize > fsz) { fclose(f); if (out) out->err = "bad-cd"; return false; }

    std::vector<uint8_t> cd(cdSize);
    if (!readAt(f, (long)cdOff, cd.data(), cd.size())) { fclose(f); if (out) out->err = "read-cd"; return false; }

    std::vector<uint8_t> inbuf(65536), outbuf(65536);
    size_t pos = 0;
    int okFiles = 0, okDirs = 0, skipped = 0;
    bool anyErr = false;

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

        std::string name((const char*)&cd[pos + 46], nameLen);
        pos += 46 + nameLen + extraLen + cmtLen;

        if (badName(name)) { skipped++; continue; }

        std::string target = destRoot + "/" + name;
        if (name[name.size() - 1] == '/') {
            mkpath(target);
            mkdir(target.c_str(), 0777);
            okDirs++;
            continue;
        }

        mkpath(target);
        if (method != 0 && method != 8) { skipped++; anyErr = true; continue; }
        if (usize > 300u * 1024 * 1024) { skipped++; anyErr = true; continue; }

        uint8_t lh[30];
        if (!readAt(f, (long)lho, lh, 30) || rd32(lh) != 0x04034b50u) { skipped++; anyErr = true; continue; }
        uint16_t lnl = rd16(lh + 26);
        uint16_t lel = rd16(lh + 28);
        long dataOff = (long)lho + 30 + lnl + lel;

        FILE* fo = fopen(target.c_str(), "wb");
        if (!fo) { skipped++; anyErr = true; continue; }

        bool fail = false;
        if (method == 0) {
            if (fseek(f, dataOff, SEEK_SET) != 0) fail = true;
            uint64_t left = csize;
            while (!fail && left > 0) {
                size_t want = left > inbuf.size() ? inbuf.size() : (size_t)left;
                if (fread(inbuf.data(), 1, want, f) != want) { fail = true; break; }
                if (fwrite(inbuf.data(), 1, want, fo) != want) { fail = true; break; }
                left -= want;
            }
        } else {
            z_stream zs;
            memset(&zs, 0, sizeof(zs));
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) fail = true;
            if (!fail) {
                if (fseek(f, dataOff, SEEK_SET) != 0) fail = true;
                uint64_t left = csize;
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
                    if (have > 0 && fwrite(outbuf.data(), 1, have, fo) != have) { fail = true; break; }
                }
                inflateEnd(&zs);
            }
        }
        fclose(fo);

        if (fail) { anyErr = true; skipped++; remove(target.c_str()); }
        else {
            okFiles++;
            if (out && out->written.size() < 40) out->written.push_back(name);
        }
    }

    fclose(f);
    if (out) {
        out->ok = okFiles > 0 && !(okFiles == 0 && anyErr);
        out->files = okFiles;
        out->dirs = okDirs;
        out->skipped = skipped;
        if (!out->ok && out->err.empty()) out->err = "no-files";
    }
    return okFiles > 0;
}