# PluginManager 3.6 重设计建议

基线：`feat/haixing/spm-audit-redesign`（基于 `main` / v3.5.2）
范围：模块边界、数据流、关键风险、重构优先级。本文只给建议，不在本次审查中做结构重写。

## 1. 现状模块边界

| 模块 | 文件 | 当前职责 | 主要耦合/问题 |
|---|---|---|---|
| 应用控制器 + UI | `source/app.cpp` (5500+ 行) | 全局状态、扫描、下载/安装任务、重启/修复、诊断、全部渲染与输入 | UI、业务、线程、文件系统、网络全部混在一个编译单元；大量 `static` 全局量；并发与状态机靠约定 |
| 网络层 | `source/net.cpp` / `net.h` | libcurl 拉 API、镜像探测/排序、Range 续传、下载、config.ini 读写、MCP token 生成 | 与 applet 主线程/任务线程共享全局状态；TLS 校验关闭；配置写入依赖 FAT rename 语义；返回文本未本地化 |
| JSON | `source/ghjson.cpp` / `ghjson.h` | GitHub Release 解析（纯 C++） | 已替换旧的 `jsonStr()`，但 `app.cpp` 本地 `jsonVersion()` 仍是手写截取；解析器对尾随垃圾/非标准数字偏宽松 |
| 解压 | `source/unzip.cpp` / `unzip.h` | stored/deflate 解压、路径校验、单根剥离、单文件 `.pmtmp`、覆盖前备份 | 逐文件落盘，无事务/回滚；无总解压大小/剩余空间限制；FAT rename 窗口 |
| MCP | `source/mcp.cpp` / `mcp.h` | Streamable HTTP、JSON-RPC、SD 工具、鉴权、备份/回收站/恢复、重启请求 | 单线程阻塞服务；无连接级读写超时；鉴权/Origin/路径策略；备份时间戳碰撞；append 非原子 |
| 纯逻辑核心 | `source/core.cpp` / `core.h` | 版本比较、筛选、限流/退避、大小格式化 | 可宿主单测；3.6 应继续吸收版本归一化、路径/资产名校验、配置解析等纯逻辑 |
| 预设/依赖 | `source/preset.cpp` / `preset.h` | 套餐与依赖解析 | 与 kDb 强绑定；presetApply 直接绕过 `startInstall` 的兼容确认 |
| 适配表 | `source/compat.cpp` / `compat.h` | 插件 × 固件声明范围 | 与 kDb 手工一一对应，缺自动一致性测试（本次已补） |
| 数据/文案 | `source/strings.cpp` / `strings.h` | kDb 28 条 + 三语文案 + 版本宏 | kDb 字段被在线结果原地改写；JKSV/DBI 版本号不可比 |
| 字体/背景 | `source/font.cpp`、`bg.cpp`、`font_data.cpp`、`bg_jpg.cpp` | 渲染资源 | 静态字库/背景约占额外内存；宿主 `host_test` 覆盖字体解码 |
| 测试 | `tools/*_test.cpp` | 宿主端纯逻辑/解压/MCP/字体测试 | 3.5 仅 net/core/mcp/host；本次补 compat/unzip 与安全回归 |

### 1.1 建议的 3.6 边界

```
core/            纯函数：版本策略、资产名/路径规范化、配置解析、安装计划、限流/退避
platform/        fs（原子替换/fsync/剩余空间/临时名）、time、rng、curl 适配、线程
services/
  net_client     单飞 worker + 镜像策略 + TLS/重定向策略 + 流式/限额解析
  installer      暂存目录 -> 校验清单 -> 备份快照 -> 原子切换 -> 失败回滚
  config_store   config.ini 单读写入口（net + mcp 共用；校验 + 原子写 + 默认值）
  mcp_server     鉴权/Origin/Host 中间件、请求限额、工具分发、路径策略
  diagnostics    扫描/诊断按任务拆分为可取消步骤
ui/              app 拆为 state / controller / pages / widgets（先拆页再拆状态）
```

迁移原则：不一次性重写 `app.cpp`。先把带副作用的高风险逻辑下沉到 `services/` + 无副作用判断下沉到 `core/`，UI 只保留状态与绘制；每步保留现有宿主测试并补回归。

## 2. 关键数据流（现状与目标）

### 2.1 启动

现状：
```
main -> setsys 取固件 -> netSetRoot/netReloadConfig(可能生成 mcp_token)
     -> mcpSetRoot/System -> loadVerCache()（versions.txt，applyLiveToDb 改 kDb 指针）
     -> scanCard()（全盘同步）-> tidyEmptyDirs/pruneStorage/fwCheckupOnStartup
     -> startUpdThread()（后台刷新）-> 主循环
```
风险：`kDb[i].latest/date/url` 指向 `g_liveVer` 内字符串的 `c_str()`；任何 map 值重赋值/清理后未再次 `applyLiveToDb` 即悬垂。目标：`kDb` 只存静态兜底，运行时结果用独立 `LiveCatalog` 查询，不原地改全局指针。

### 2.2 在线安装（当前主路径）

```
用户 A -> startInstall(兼容确认) -> startInstallNow
  -> ensureDepsQueued / stopUpdThreadAndJoin -> 启动 g_jobThread
  -> jobEntry:
       netFetchLatest(repo) -> ghParseRelease -> pickAsset(校验资产名)
       -> cache/<key>/<asset> 下载(netDownload: .part 多线路/Range/大小校验/moveFile)
       -> BG_WAIT 等用户确认 -> installFromFile
          zip: zipExtract(dest=ROOT, backup=backup/<key>) 逐文件 .pmtmp+rename
          ovl/nro: backupExisting -> copyFileAtomic
       -> 成功 cleanCache + scanCard / 失败 BG_DONE_FAIL
```
关键缺口：
- 无「整包事务」：zip 中途失败时前面文件已替换；`skipped>0` 仍按成功返回并 toast「安装完成」。
- `moveFile`/多处 `remove(dest)+rename` 在 FAT/rename 失败或掉电时存在目标缺失/半截窗口。
- 资产名已加白名单校验（本次），但下载前未校验大小/哈希签名，且 TLS 关闭。
- 缓存目录缺失问题本次已修（`mkdirP(dir)`）；3.6 应把缓存路径构造封装进 `installer`。

目标：
```
planner(core): 目标清单 + 覆盖清单 + 依赖顺序
installer:
  下载到 staging（带大小/哈希）
  -> 预检（zip 全量清单/总大小/剩余空间）
  -> 备份快照 manifest.json（原文件列表 + 备份路径）
  -> 逐文件原子写入 staging/目标（先写 .tmp 再替换，优先 rename 覆盖，失败才走可恢复替换）
  -> 全部成功后提交；任意一步失败用 manifest 回滚并清理临时文件
```

### 2.3 检查更新

现状：自动刷新在后台线程；手动 X 的 `checkUpdates()` 仍在主线程同步串行请求所有 repo，且可能和安装任务线程同时进入 `net.cpp` 全局状态（本次已加任务互斥拦截，但主线程阻塞仍在）。目标：统一进入单个更新 worker 队列，主线程只轮询进度/取消；网络层全局状态加锁或改为实例上下文；失败与限流原因结构化返回。

### 2.4 配置

现状：`config.ini` 被 `net.cpp` 与 `mcp.cpp` 各自解析一遍；`net.cpp` 写 token 使用 tmp+rename，FAT 上目标存在时 rename 失败会回退（本次已修失败兜底）；MCP 页 X 切换只读不写回配置。目标：`config_store` 单一读写、严格 key 校验、原子替换（tmp -> rename，失败走保留旧内容的替换并校验），`mcp_token` 为空时的默认安全策略明确化（首次运行生成并回读验证；失败时 MCP 应拒绝启动或显式提示）。

### 2.5 MCP

现状：`POST /mcp` 单请求单线程处理，工具直接操作 SD；鉴权/Origin/Host 检查在 `mcpHttpHandle`；备份走 `backup/mcp/<ts>/<rel>`，回收站 `trash/<ts>/<rel>`。本次已修：Bearer token 大小写、Origin 前缀绕过、自移动/自恢复数据丢失、备份目录秒级碰撞、mkdir-on-file。仍存在：单线程阻塞与慢连接可拖住 stop/退出、append 非原子、无请求频率限制、无 Host/防 DNS rebinding、备份第二次拷贝失败未上报、Content-Length/分块请求支持有限。目标：中间件统一、连接读写超时与响应大小上限、write 全部 staging+替换、备份唯一化并校验、无 token 模式默认仅本机/明确风险确认。

## 3. 关键风险清单（按主题）

### R0 安全与不可逆操作（优先于功能）
1. **TLS 证书校验仍整体关闭**（`net.cpp` probe/api/download 三处 `SSL_VERIFYPEER=0`/`VERIFYHOST=0`）：MITM 可替换 release JSON/资产/自更新 NRO；自定义 `Authorization` 头随重定向有泄露 PAT 风险。需内置 CA 或资产签名/哈希清单；至少在 UI/README 显著记录风险。
2. **资产文件名/URL 来自不可信 JSON**：本次已拒绝含 `/ \ : ..`/控制字符的 asset.name，但 3.6 还需校验 URL host/协议、限制重定向域、校验下载内容哈希。
3. **MCP 鉴权/边界**：token 生成是时间/地址种子的 xorshift64（非 CSPRNG）；无失败限速；Origin/Host 策略需继续收紧；默认 token 写回失败会导致免鉴权暴露在内网。
4. **重启链路**：已移除 `bpcRebootSystem` 兜底并配对 `smExit/smInitialize`；仍需补 payload 非全零/魔数校验、禁止后台任务进行中重启。
5. **MCP 数据操作**：sd_move/sd_restore 自路径、backup 覆盖已修；路径受限仍基于字符串规范化，3.6 应统一到 `core` 的 path policy 并覆盖 `Nintendo/`、`emuMMC/`、`*.keys`、回收站/备份保留区。

### R1 安装/数据完整性
- zip 无事务、`skipped>0` 视为成功；备份目录无 manifest、按插件 key 覆盖旧备份；备份容量清理按顶层条目粗粒度删除。
- 原子写缺口：`writeFileAtomic`/`copyFileAtomic`/`preparePayloadFile`/MCP 写入/`unzip` 在 rename 失败时先 `remove(dest)`；`saveVerCache` 先删旧再 rename；`net.moveFile` 回退直接写目标；均需统一 `platform/fs` 的「可恢复替换」。
- `writeFileAll` 仅 `fflush` 无 `fsync`；掉电可能留半截文件。
- unzip 无总解压大小/剩余空间预检，恶意 zip 可填满 SD；重复条目、目录项、大小伪造已部分加固。

### R2 并发与资源
- `net.cpp` 全局（`g_mirrors`、`g_directBadDl/Api`、`g_apiProbed`、`g_rateLimited`）无锁；手动检查更新/自动刷新/任务线程/未来 MCP 网络工具存在竞争。
- MCP 单线程：慢连接/不读响应可拖住 `mcpStop` 与退出（`sendAll` 无超时、无 `MSG_NOSIGNAL`）；请求体/头超时按分片重置，缺连接总时限。
- applet 内存：双 framebuffer（1280×720×4×2 ≈ 7.4 MB）+ 较大静态资源 + 后台线程栈（各 0x40000）+ API body 上限 4 MB；建议 API 响应 256 KB 上限/流式解析、单缓冲可配置、线程栈按需。
- `g_liveVer` 与 kDb `c_str()` 指针生命周期脆弱；`g_job.routeBuf` 双缓冲读写在理论上仍可竞争。
- `checkUpdates` 主线程同步与手动取消缺失；`runDiag`/`scanCard`/`scanNcaDir` 主线程全盘 IO。

### R3 配置/状态/兼容性
- 版本体系：JKSV 日期 tag / DBI 构建号与 semver 混用；`netCleanTag` 会把 `2026-12-19` 截成 `2026`、`12/19/2026` 截成 `12`；`coreVerCmp` 无法表达日期/构建号，UI 误报可升级。建议在 `core` 引入 `VersionKey{scheme, value}` 与每 repo 策略。
- `scanCard` 只认 `exefs.nsp`，不认 `exefs/` 目录布局；未校验 contents 目录名是否是合法 TID；`switch/` 只扫一层子目录。
- `runDiag` 仍以 mtime 阈值和 DNS 日志 `127.0.0.1` 计数为主，emuMMC 仅探 SD00/01/02；模型校验只在重启时做。
- 配置解析两份实现（net/mcp），`config.ini` 截断 64 KB 时可能丢行；MCP 页切只读不持久化。

### R4 可测试性/可观测性
- 纯逻辑已部分下沉到 `core`，但安装规划、配置解析、路径策略、版本策略仍在 app/net/mcp 内部大量 `static`。
- 缺结构化错误码/日志；网络错误仍英文拼接；诊断快照与确实失败缺少可回放摘要。
- 本机无 devkitPro，无法编译 NRO；CI 宿主测试可覆盖纯逻辑，但真机链路（payload/重启/FAT rename/MCP socket/内存）需 CI 产物 + 真机验收。

## 4. 重构优先级（建议 3.6 分阶段）

### P0（3.6.0 必修，安全/数据）
1. TLS：内置/指定 CA 或对 release 资产与自更新做完整性校验；限制重定向跨域与 token 发送；更新 README 风险说明。
2. 资产与 URL 白名单、大小/哈希校验；下载/自更新/修复下载全部落 staging。
3. 安装事务化：清单预检、备份 manifest、失败自动回滚、`skipped>0` 不再当作完全成功；统一 `platform/fs` 可恢复原子替换与 fsync。
4. 重启链路收口：payload 非零/大小校验、禁止任务中重启、保留错误码提示；MCP reboot 请求与任务状态联动。
5. 配置单一入口与 FAT 安全写入；MCP 默认令牌生成回读验证；无令牌模式需显式确认。
6. MCP 安全回归常驻测试（本次已补 Origin/Bearer/自移动/备份/目录回归）。

### P1（3.6.x，稳定/一致性）
1. 网络单飞 worker：手动/自动/安装/MCP 共用队列与锁；检查更新后台化、可取消、进度可见。
2. `netInit` 失败可重试（本次已修 curl 失败回滚），补齐 nifm/socket 返回值检查与启动重试；API 响应 256 KB 上限/流式解析。
3. 版本策略：按 repo 归一化 tag（semver/日期/构建号），避免 JKSV/DBI 误报；离线兜底标注。
4. 扫描兼容 `exefs/` 目录；contents 目录名合法性；`switch/` 合理递归与忽略临时目录。
5. MCP 服务加固：连接读写超时/总时限、响应上限、`MSG_NOSIGNAL`、可选鉴权限速、Host/DNS rebinding 防护、append 原子化。
6. 内存预算：单缓冲/按需字体、降低响应/快照内存峰值、核算 applet 线程栈。
7. 诊断准确性：读 hekate/emuMMC/DNS 配置与 bootloader 结构，减少 mtime 误报；补充加载器/依赖检查。

### P2（3.6 后续，质量）
1. `app.cpp` 按页/控制器拆分；统一错误中文化与错误码。
2. 备份/回收站 manifest 化、可列出/回滚任一版本；容量清理按条目大小与时间策略；备份目录唯一化已起步。
3. CI 增加 compat/unzip 测试步骤（无 zlib 镜像可跳过 unzip 或安装 zlib 头）；补 NRO 构建的 `-Werror` 门禁与真机 smoke checklist。
4. `strings.cpp` 版本/日期定期核对；kDb 只读化，在线结果独立存储。

## 5. 3.6 验收清单（建议）

1. `tools/run_host_tests.sh` 全绿（当前基线：net 39 / core 107 / compat 165 / host 15 / unzip 32 / mcp 93）。
2. 无 devkitPro 环境下明确记录 NRO 未编译；CI `devkitpro/devkita64` 产出带 NACP 版本与 sha256 的 NRO。
3. 真机：断网/弱网/限流下检查更新可取消、不阻塞 UI；安装失败自动回滚旧版；连续两次准备 payload 与源一致；OTA/重启进 hekate 不落正版。
4. 真机 MCP：默认令牌生效且 Bearer/`?key=` 均可用；错误/大写令牌 401；伪造 Origin 403；sd_move 自路径不丢文件；备份可恢复。
5. 内存：安装 + 后台刷新 + MCP 开启时 applet 不 OOM；SD 满、zip 伪造、截断、路径穿越场景均有可读错误且不破坏旧文件。
