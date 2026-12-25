#pragma once
#include <string>
#include <vector>

struct UnzipResult {
    bool ok = false;
    int files = 0;
    int dirs = 0;
    int skipped = 0;
    int ignored = 0;
    int backedUp = 0;
    bool rolledBack = false;
    unsigned long long bytes = 0;
    std::vector<std::string> written;   // 最多记 40 条
    std::string err;
    std::string backupDir;              // 3.6：唯一备份目录（backupRoot 非空时保留）
    std::string manifestPath;           // 3.6：事务清单 manifest.tsv
};

struct ZipInstallOptions {
    std::string backupRoot;              // 非空：在其下创建唯一时间戳备份目录并保留历史
    std::string stagingRoot;             // 非空：在其下创建唯一 staging；否则放在 destRoot/.pmstage-*
    std::vector<std::string> onlyFiles;  // 非空：只解出文件名（剥离顶层目录后）匹配项
    unsigned long long freeBytesOverride = 0; // 宿主测试可覆盖剩余空间；0 = statvfs
    unsigned long long maxTotalBytes = 0;     // 0 = 默认 512 MB
};

// 3.6：整包事务安装。
//   1) 预检：条目名/路径穿越/方法/大小/本地头/CRC 参数/剩余空间/目标目录冲突；
//   2) 全部解到唯一 staging 并校验大小与 CRC；
//   3) 覆盖前把原文件备份到唯一时间戳目录并写 manifest.tsv；
//   4) 全部提交成功才算成功；任一失败按 manifest 自动回滚并清理 staging。
// 任何非法/不支持条目（skipped>0）都在预检阶段拒绝，不写目标文件。
bool zipInstallTransaction(const std::string& zipPath, const std::string& destRoot,
                           const ZipInstallOptions& opt, UnzipResult* out);

// 兼容旧入口：内部走事务实现；backupRoot 非空时在其下生成唯一备份目录。
bool zipExtract(const std::string& zipPath, const std::string& destRoot, UnzipResult* out,
                const std::string& backupRoot = std::string(),
                const std::vector<std::string>* onlyFiles = nullptr);

// 单文件事务安装（.ovl/.nro 等）：staging + 唯一备份/清单 + 失败回滚。
bool fileInstallTransaction(const std::string& srcPath, const std::string& destRoot,
                            const std::string& relPath, const std::string& backupRoot,
                            UnzipResult* out);

// 宿主回归测试注入：让提交阶段在第 N 个文件（1-based）替换前失败；0 = 关闭。
void zipSetTestFailCommitAt(int n);
