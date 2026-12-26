#pragma once
// 3.6.1 版本指纹：用文件 SHA-256 判定「本地这份插件到底是哪个版本」
//
// 背景：Switch 插件的本地版本没有统一来源。sysmodule 只有部分带 toolbox.json，
// overlay（.ovl）和普通工具（.nro）根本没有版本字段，于是「可升级/已最新」全是未知。
// GitHub release 的 asset 自带 digest（sha256），拿它和本地文件哈希一比就能确定版本，
// 不依赖任何插件自觉申报版本号。
//
// 三个纯文本缓存（都在 <root>/switch/PluginManager/cache/）：
//   hashes.tsv   path \t size \t mtime \t sha256        本地文件哈希缓存，size+mtime 未变则复用
//   digests.tsv  repo \t tag \t size \t sha256          历史版本指纹台账，逐次检查累积
//
// 本文件只做文本解析与匹配，不碰文件系统，便于宿主测试。
#include <string>
#include <vector>

struct VhHashEntry {
    std::string path;
    long long size = 0;
    long mtime = 0;
    std::string sha;
};

struct VhLedgerEntry {
    std::string repo;
    std::string tag;
    long long size = 0;
    std::string sha;
};

// 归一化为小写 64 位 hex：接受 "sha256:<hex>" / "SHA256:<hex>" / 纯 hex。非法返回空串。
std::string vhNormSha(const std::string& s);
bool vhShaValid(const std::string& s);
bool vhShaEqual(const std::string& a, const std::string& b);

// hashes.tsv
void vhParseHashCache(const std::string& text, std::vector<VhHashEntry>* out);
std::string vhFormatHashLine(const std::string& path, long long size, long mtime, const std::string& sha);
// path 命中且 size/mtime 一致才返回 true
bool vhHashCacheLookup(const std::vector<VhHashEntry>& cache, const std::string& path,
                       long long size, long mtime, std::string* sha);

// digests.tsv
void vhParseLedger(const std::string& text, std::vector<VhLedgerEntry>* out);
std::string vhFormatLedgerLine(const std::string& repo, const std::string& tag, long long size, const std::string& sha);
// 同 (repo,tag,size,sha) 已在台账里则返回 false（不必重复追加）
bool vhLedgerNeedsAppend(const std::vector<VhLedgerEntry>& ledger, const std::string& repo,
                         const std::string& tag, long long size, const std::string& sha);
// 按 (repo 可选, size, sha) 反查 tag。repo 传空表示不限仓库。命中最新优先（后写入的覆盖前者）。
bool vhLookupTag(const std::vector<VhLedgerEntry>& ledger, const std::string& repo,
                 long long size, const std::string& sha, std::string* tag);
