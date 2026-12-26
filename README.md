# Switch Plugin Manager（插件管家）

[![Release](https://img.shields.io/github/v/release/niufox/SwitchPluginManager)](https://github.com/niufox/SwitchPluginManager/releases)
[![Build](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml/badge.svg)](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-4176E9.svg)](LICENSE)

**简体中文** | [English](README.en.md) | [Русский](README.ru.md)

一个纯 libnx C++ 编写的 Nintendo Switch 自制插件管家：管理已安装插件/覆盖菜单/工具与系统模块，在线检查与安装推荐插件，重启引导到 hekate，提供 CFW 诊断、一键修复与 fix.txt 导出，还内置局域网 MCP 服务器让 AI 客户端直接读写 SD 卡。

- 更新地址 / Releases：<https://github.com/niufox/SwitchPluginManager/releases>
- 当前版本：**v3.7.3**（MIT License）

![已安装](docs/screenshots/zh/01-installed.png)
![后台下载](docs/screenshots/zh/05-job-bar.png)
![诊断一键修复](docs/screenshots/zh/10-diag-fix.png)

## v3.7.x 新特性

- **进入即自检更新**：启动后先用 1 个请求单独检查本体 release（1～2 秒出结果），有新版直接弹出确认框（显示 当前 → 最新、包大小、发布日期与替换/回滚说明），`A` 立即更新、`B` 稍后（本次运行不再打扰）；确认后走 SHA-256 校验 + 失败回滚的更新事务。检查完再跑全量插件刷新，两个网络任务串行，不会互相抢 curl。
- **字库补齐（3.7.3）**：扫描 `strings.cpp` / `app.cpp` / `compat.cpp` 用到的全部字符，补齐字表缺失的 48 个字形（及、深、藏、头、夹、律、堆 等），此前这些字在界面上会渲染成空白。
- **空文件夹清理（3.7.2）**：诊断页新增「空文件夹」项，扫描 SD 卡根目录一级与 `switch/` 下（深度≤3）的空目录，详情页列出将被删除的路径，按 `A` 弹出二次确认后才动。安全边界：只用 `rmdir`（非空必失败）、跳过 dot 隐藏目录（`.overlays`/`.packages`）、跳过 `atmosphere`/`Nintendo`/`bootloader`/`contents`/`config` 等结构白名单、单次最多 200 条。
- **移除对时页**：AMS 下 `time:u` 无 `SetCurrentTime` 权限，写系统时间不可能成功，整页删除；页签回到 6 个。
- **界面 P0**：侧栏改几何矢量图标（无线上位图资源）、新增 13px 小字档（26px 字形 2×2 降采样，用于页头副标/计数/日期等次要标签）、空状态改为居中的「图标 + 标题 + 说明」版式。

## v3.5.0 新特性

- **GitHub API 限流防护**：版本检查改用 ETag 条件请求（304 不耗配额），自动刷新改为 6 小时一次；撞到 403/429 立即熔断本次刷新并退避（1 小时后才重试，失败退避 5→15 分钟）。`config.ini` 新增可选 `github_token=`，配置后仅直连 GitHub 时携带 `Authorization: Bearer`，不会发给镜像。
- **推荐页筛选 + 搜索**：`Y` 循环切换 筛选（全部 / 仅适配 / 已安装 / 可更新 / 未安装），`ZR` 调起系统键盘按名称、简介、TID/文件名或仓库搜索，顶部实时显示 `命中数/28`。
- **一键套餐 + 插件依赖**：`ZL` 打开 4 套预设（新手基础包 / 折腾全家桶 / 文件与工具 / 串流与联机），自动展开硬依赖（如 `Ultrahand/ReverseNX-RT → nx-ovlloader`、`ReverseNX-RT → SaltyNX`）、去重并跳过已装项，加入等待池后按队列安装；单独安装覆盖菜单类插件时也会自动补依赖。
- **MCP 默认安全**：首次运行自动生成 24 位随机访问令牌写回 `config.ini` 的 `mcp_token`，MCP 页同步显示鉴权提示；只有手动清空该值才退回免鉴权（仅限内网）。
- **固件升级体检 + 一键全部更新**：启动时对比上次运行的固件号，发现升级就弹框列出需关注的已安装插件（不适配 / 注意 / 未验证）；已安装页按 `Y` 把所有可更新项一次性加入等待池。
- **存储上限**：`backup_cap_mb=1024`（默认 1 GB）限制回收站 + 备份总占用，启动时超限按最旧优先自动清理。
- **更稳的工程底座**：纯逻辑（版本比较、筛选/搜索、限流策略、预设与依赖）抽到 `core.cpp` / `preset.cpp`，94 条宿主单测接入 CI；构建加入 `-ffile-prefix-map`（可复现），CI 产出 `PluginManager.nro.sha256` 并生成 GitHub 构建来源证明。
- **适配表复核**：11 条「未验证」逐条复核 README 与最新 Release（2026-12-21），上游仍未声明固件范围，结论维持「未验证」并补全依据版本与日期。

## v3.4.0 新特性

- **推荐插件库从 13 个扩到 28 个**：新增 TorrentShopNX、Goldleaf、Checkpoint、SysDVR、hb-appstore、Moonlight、Sphaira、NX-Shell、sys-con、emuiibo、ldn_mitm、sys-botbase、SaltyNX、tailscale-nx、fastCFWswitch 共 15 个 GitHub 高星/活跃项目，三语简介、图标与固件适配结论一并补齐。
- **装进子目录的 NRO 也能识别**：已安装页额外扫描一层 `/switch/<目录>/*.nro`（如 `switch/sphaira/sphaira.nro`），同名只记一次。
- 15 个新条目沿用实时版本检测与本体自更新链路，无需写死版本号。

## v3.3.0 新特性

- **推荐插件版本实时检测**：不再依赖硬编码版本号，启动时和空闲时（缓存超 30 分钟）后台从 GitHub Releases 实时获取全部推荐插件最新版本与下载资产；离线时回退到 `switch/PluginManager/cache/versions.txt` 缓存；顶栏显示刷新进度，`X` 可随时手动全量刷新。
- **本体更新检测 + 一键自更新**：实时比对插件管家自身 Release，有新版本时在「关于」页提示；按 `A` 下载最新 `PluginManager.nro`、自动备份旧版到 `switch/PluginManager/backup/` 并替换自身，完成后退出重开即可生效。
- 实时版本数据同样驱动已安装页的「可更新」判定与推荐详情里的在线安装。

## v3.2.0 新特性

### 1. 后台线程下载 + 完成提醒安装
- 下载/安装在后台线程执行（libnx `threadCreate`，栈 0x40000），下载期间可继续浏览、切换标签页。
- 只在**后台下载中**才会出现底部任务条：插件名、阶段（获取版本 → 下载中 → 等待确认 → 安装中）、进度/大小、当前线路（`线路: 直连` / `镜像域名`）、百分比与进度条；失败时变红色错误条。
- 下载完成后弹出确认框：**A = 立即安装** / **B = 稍后**（保留缓存，可在推荐详情再次安装或清理缓存）。
- 缓存位于 `switch/PluginManager/cache/<key>/`（`meta.ini` + 安装包），推荐详情会显示缓存版本/大小/线路，并支持 `X` 清理缓存。
- 退出应用或 `+` 退出时会安全取消后台任务并回收线程（正在下载的 `.part` 保留，下次可续传）。

### 2. 国内网络加速（直连 + 镜像实测 / 探测 / 回退 / 续传）
- 先探测候选线路（HTTPS Range 0–1023，3.5 秒超时；API 4 秒），可用线路按延迟排序，直连优先可配置；坏镜像（下载/API 失败）自动降权，全部失败时给出汇总错误。
- `.part` 跨镜像 **Range 续传**，服务器不支持 Range 时自动从头重试；成功后原子替换目标文件；600 秒总超时 / 25 秒低速超时 / 6 次重定向。
- 配置文件 `sdmc:/switch/PluginManager/config.ini`（首次运行自动生成带注释的默认模板）：
  ```ini
  mirrors=1
  direct_first=1
  custom_mirrors=
  # 3.5：可选 GitHub token（只用于提升 API 配额，仅直连发送，不会发给镜像）
  github_token=
  # 3.5：回收站 + 备份总容量上限（MB，默认 1024）
  backup_cap_mb=1024
  # 内置 MCP 服务器（MCP 页按 A 启动）
  mcp_port=8765
  mcp_token=
  mcp_ro=0
  mcp_allow_reboot=0
  ```
  - `mirrors=0` 关闭镜像只用直连；`direct_first=1` 直连排最前，`0` 镜像优先。
  - `custom_mirrors=` 填自定义前缀（逗号/分号分隔，如 `https://gh-proxy.com/`），自定义项始终优先。
  - `github_token`（3.5 可选）：GitHub API token，仅直连请求携带；`backup_cap_mb`（3.5）：回收站+备份上限，默认 1024 MB。
  - `mcp_port` 监听端口（默认 8765）；`mcp_token` 访问令牌（3.5 起首次运行自动生成并写回；只有清空才免鉴权，仅限可信内网）；`mcp_ro=1` 默认只读；`mcp_allow_reboot=1` 额外暴露 `reboot_to_hekate`（默认关闭）。
- 关于页显示网络配置、可用镜像列表与配置路径；三语文案同步。

**2026-12-20 本机 curl 实测结果（测试资产 177,416 字节，sha256 前缀 `089ecb8c`）：**

| 镜像前缀 | 资产下载 | API 代理 | 结果 |
| --- | --- | --- | --- |
| `https://gh-proxy.com/` | 约 0.9–1.5 s | 可用 | 默认启用（apiCap） |
| `https://gh-proxy.org/` | 约 1.1–1.5 s（偶有超时） | 可用 | 默认启用（apiCap） |
| `https://gh.ddlc.top/` | 约 1.3 s | 不可用（404） | 默认启用（仅资产） |
| `https://ghproxy.net/` | 约 1.6–2.5 s | 不可用（403） | 默认启用（仅资产） |
| 直连 `github.com` | 177 KB 约 18 s，30 s 超时失败一次 | 很快 | 兜底 / 可配置为优先 |
| `ghfast.top`、`hub.gitmirror.com` | DNS 失败 | — | 不内置 |
| `github.moeyy.xyz`、`gh.llkk.cc` | 超时 | — | 不内置 |
| `ghproxy.cc` | 连接失败 | — | 不内置 |
| `ghproxy.homeboyc.cn` | 403 | — | 不内置 |
| `api.kkgithub.com` | 证书过期 / 403 限流 | 不可用 | 不内置 |

### 3. 诊断页：能直接解决的直接解决
诊断现在共 12 项（含新增「引导准备」「插件固件适配」）。**只有程序能自动修复的项才会显示动作键**；修复前一律把旧文件备份到 `sdmc:/switch/PluginManager/backup/`，修复在后台线程执行，完成后自动重扫诊断并 toast 结果。

| 诊断项 | 可修复条件 | 动作键 | 实现方式 |
| --- | --- | --- | --- |
| hbl.nsp / hbmenu.nro 缺失或比 package3 旧超过 60 天 | 总是可修 | `X 一键修复` | 查询 `Atmosphere-NX/Atmosphere` 最新 release，后台下载 `atmosphere-*.zip`（走镜像/续传逻辑），用 unzip 选择性解出 `atmosphere/hbl.nsp` 与 `hbmenu.nro` 到 SD 对应位置，旧文件备份到 `backup/atmo_fix/hbl/` |
| fusee.bin 缺失或与 package3 相差 > 7 天 | 总是可修 | `X 一键修复` | 下载同一 Atmosphere release 的 `fusee.bin` 资产，备份旧文件到 `backup/atmo_fix/fusee/bootloader/payloads/fusee.bin`，原子替换 `bootloader/payloads/fusee.bin` |
| exefs_patches 缺失 / 比 package3 旧超过 60 天 | 已安装 sys-patch 且目录存在 | `X 一键修复` | 把 `atmosphere/exefs_patches` 整体移到 `backup/atmo_fix/exefs_patches_<时间戳>`（交给 sys-patch 运行时打补丁）；未装 sys-patch 或目录不存在时只给 sigpatches 搜索提示，不画按钮 |
| 0 字节 NCA | 存在可清理残留（dl 或 cache/.part/.pmtmp） | `X 一键修复` | 清理 `switch/PluginManager/dl` 与 `cache` 中的 `.part/.pmtmp` 并释放空间；详情列出受影响 NCA 文件清单，建议连电脑删除后重新拷贝或用 DBI 重装 |
| SD 剩余空间不足（< 2 GB） | 存在可清理残留 | `X 一键修复` | 同上，详情列出可清理项与大小；无可清理项时只给建议 |
| reboot_payload.bin 缺失/大小异常 或 bootwait≠15 | SD 上存在可用 hekate payload（`hekate*.bin` / `payload.bin` / `update.bin` 等） | `X 一键修复` | 复用 `preparePayloadFile()`：备份旧文件 → 写 `atmosphere/reboot_payload.bin` → `bootloader/hekate_ipl.ini` 写回 `bootwait=15`；找不到 payload 源时只给提示 |
| 崩溃报告 | `g_crash` 非空 | `X 一键修复` | 先把报告备份到 `backup/crash/<原相对路径>` 再删除原文件；详情仍可按 `A` 查看 |
| 大气层主包 package3 缺失 | 不可自动修 | 无按钮 | 说明原因并建议重新拷贝 Atmosphère 或进 hekate U 盘模式补齐 |
| 系统模块 / DNS 拦截规则 / 错误码对照表 | 不可自动修 | 无按钮 | 信息项 + 下一步说明 |
| 插件固件适配 | 不可自动修 | 无按钮 | 列出已安装但不适配/需注意的插件，给出停用/更换版本建议 |

### 4. 导出 fix.txt + 引导用 AI 修复
- 诊断页按 `Y` 导出 `sdmc:/fix.txt`（UTF-8 纯文本，Markdown 友好）；导出后弹出引导框：**A = 直接重启到 hekate（U 盘模式）** / **B = 关闭**，提示把 SD 卡插到电脑（或 hekate → Tools → USB Mass Storage），把 `fix.txt` 交给豆包 / WorkBuddy / Claude / Codex 等 AI 按文件内容在 U 盘上修复。
- `fix.txt` 开头有中英双语「给 AI 的提示词」；正文包含：
  - 机型（通用 Nintendo Switch）与序列号脱敏（**不采集序列号**）、固件版本、PluginManager 版本、生成日期；
  - `package3` / `fusee.bin` / `hbl.nsp` / `hbmenu.nro` / `reboot_payload.bin` / `hekate_ipl.ini` / `exefs_patches` 的日期与大小、`hekate_ipl.ini` 摘要（bootwait、sections）；
  - 已装系统模块与启停状态、overlays / NRO 工具列表；
  - 12 项诊断逐条结果、建议与可修复动作、受影响文件清单；
  - 崩溃报告摘要（Title ID / 建议 / raw 片段）；
  - SD 剩余空间、0 字节 NCA 清单、可清理残留；
  - 28 条插件×固件适配结论与来源链接。

### 5. 底栏提示语与更新检查
- 底栏主提示：`L/R 切换标签页   ↑/↓ 切换条目   A 进入   X 检查更新`，右侧保留 `+ 退出`（英/俄文同步）。
- 关于页显示更新地址：`https://github.com/niufox/SwitchPluginManager/releases`。
- `X 检查更新` 除了检查已安装插件，也会检查本应用自身在 GitHub Releases 上的最新版本；有新版本时在关于页与 toast 提示「插件管家有新版本 vX.Y.Z：<地址>」。

### 6. 插件 × 固件适配表
内置 28 条「插件 × 固件」适配数据（`source/compat.cpp`），运行时读取固件版本（如 `23.6.2`）判定：**适配 / 注意 / 不适配 / 未验证**。
- 推荐页、已安装页每行显示适配徽章（适配=强调蓝、注意=`#F4B57E`、不适配=`#D31636`、未验证=灰）；推荐页把不适配项沉底置灰，已安装页把不兼容项标红。
- 详情页显示「适配固件：声明范围 ｜ 当前固件」、注意事项与依据链接（含核对日期）。
- 安装前拦截：非「适配」插件按 A 会弹确认框，默认选中「取消」；明确不适配需要手动选择「仍要下载」二次确认。
- 诊断页新增「插件固件适配」检查；关于页显示当前固件与适配摘要（哪些适配/注意/不适配）。
- 完整 28 条表、依据 URL、核对日期（2026-12-21）与数据差异备注见 [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md)。

### 7. 内置 MCP 服务器（局域网 SD 卡读写）
侧栏第 4 个页签是 **MCP**（关于第 5、重启引导第 6），点一下 `A` 即可在 Switch 上启动一个轻量的 **Streamable HTTP MCP 服务器**（C++ / libnx socket，无第三方依赖），让 Claude Code、Codex、WorkBuddy 等支持 MCP 的 AI 客户端直接读写 SD 卡。

- **端点**：`POST http://<Switch 局域网 IP>:8765/mcp`（JSON-RPC 2.0；`initialize` / `notifications/initialized` / `ping` / `tools/list` / `tools/call`）；响应 `Content-Type: application/json`，`Accept` 只接受 `text/event-stream` 时返回单条 SSE 事件（`event: message\ndata: {...}`）；带 `Mcp-Session-Id` 响应头；`GET /mcp` 返回 405；`GET /` 是浏览器可访问的状态页（服务名、版本、工具列表、只读/重启开关状态）。
- **MCP 页**：显示运行中/已停止、本机局域网 `IP:端口`、可直接贴进客户端的 URL（设置令牌时另给出 `?key=` 形式）、访问令牌、只读/读写模式、累计请求数、最近 5 条工具调用日志（时间 / OK·ERR / 工具名 / 耗时 ms / 结果摘要）。`A` 启动/停止，`X` 切换只读/读写，`Y` 切换语言，`B`/`+` 不变；退出应用（`+` 或 applet 关闭）时自动停止服务并回收线程。服务在后台线程 accept（可中断的 200ms select 轮询），不阻塞 60fps UI。
- **鉴权**：`config.ini` 的 `mcp_token` 非空时要求 `Authorization: Bearer <token>` 或 URL `?key=<token>`，否则 `401`；默认留空 = 免鉴权（仅限可信内网）；非本机/本 IP 的 `Origin` 头返回 `403`。
- **工具清单**（全部返回 `content=[{type:"text", text:"..."}]`，错误 `isError:true` 并附中英文说明；路径一律相对 SD 根 `sdmc:`，拒绝 `..` 与其它设备前缀）：

| 工具 | 级别 | 说明 |
| --- | --- | --- |
| `mcp_capabilities` | L0 只读 | 能力清单：能做 / 不能做 / 上限 / 当前访问模式与重启开关（结构化 JSON） |
| `switch_info` | L0 只读 | 机型、固件、Atmosphère 线索（package3 / hekate 配置 / emuMMC 检测）、SD 总量与剩余 |
| `sd_list_dir(path, include_hidden?, max_entries?)` | L0 只读 | 列目录：名称、类型、大小、mtime（`*.keys` 与 emuMMC 不列出；点文件默认隐藏） |
| `sd_stat(path)` | L0 只读 | exists / type / size / mtime |
| `sd_read_file(path, offset?, max_bytes?)` | L0 只读 | 文本按 UTF-8 返回，二进制按 base64；默认 64 KB、上限 256 KB（二进制 64 KB），并标注 `truncated` |
| `sd_search(path, pattern, max_depth?, max_results?)` | L0 只读 | 按文件名通配（`*` `?`）递归搜索，深度默认 4（≤8）、条数默认 100（≤500） |
| `diag_summary` | L0 只读 | 当前 12 项诊断快照（级别、详情、建议、可否修复） |
| `export_fix_txt(save_to_sd?)` | L0 只读 | 返回完整 fix.txt 文本；`save_to_sd=true` 时写 `sdmc:/fix.txt`（只读模式拒绝） |
| `sd_write_file(path, content, mode=overwrite\|append\|create)` | L1 写 | 目标已存在先备份到 `switch/PluginManager/backup/mcp/<时间戳>/<原路径>`（`atmosphere/`、`bootloader/`、`switch/PluginManager/config.ini` 等关键路径再存一份 `_b`）；先写 `.pmtmp` 再 rename；`content` 上限 512 KB，分块写入 |
| `sd_mkdir(path)` | L1 写 | 递归创建目录 |
| `sd_move(src, dst)` / `sd_rename(src, dst)` | L2 写 | 移动/重命名，目标已存在先备份 |
| `sd_delete(path)` | L2 写 | **不物理删除**：移到 `switch/PluginManager/trash/<时间戳>/<原路径>` 并返回去处 |
| `sd_restore(trash_path, dest?)` | L2 写 | 从回收站恢复到原位置（或 `dest`），目标已存在先备份 |
| `sd_unzip(zip_path, dest_dir)` | L2 写 | 解压 zip 到目录，路径穿越条目被拒绝，覆盖的旧文件备份到 `backup/mcp/unzip` |
| `reboot_to_hekate`（可选） | L3 | 仅 `mcp_allow_reboot=1` 且非只读时暴露：复用「引导准备 + 重启到 hekate(U 盘)」流程；默认不暴露 |

- **能力清单（能 / 不能）**：`initialize` 返回的 `instructions` 直接写明，客户端也可随时调用只读工具 `mcp_capabilities` 获取结构化 JSON（含当前只读/读写模式、`reboot_to_hekate` 是否启用、各项上限）：
  - **能做**：读 Switch 信息与 12 项诊断；列目录 / 查元数据 / 按名搜索 / 读文件（文本或 base64，单次 ≤256 KB，二进制 ≤64 KB）；写 UTF-8 文本（≤512 KB，原子替换 + 自动备份）；建目录、移动/重命名、解压 zip、安全删除进回收站与恢复；可选重启到 hekate。
  - **不能做**：访问 SD 卡以外（NAND / 网络下载 / 电脑文件）；读 `*.keys` 与 `/emuMMC/**`；写入、移动、解压、删除 `/Nintendo/**`、`/emuMMC/**`、`*.keys`；物理删除；只读模式下任何写入；上传二进制；安装插件、下载 Release、改设置、启动游戏；并行调用（单线程串行）；主机休眠、插件管家关闭或 MCP 未启动时不可用。
- **安全边界**：永远拒绝读取 `*.keys`（prod.keys / title.keys / dev.keys）；永远拒绝任何对 `/emuMMC/**` 的访问；禁止写入/删除/移入 `/Nintendo/**`；只读模式下所有写入类工具返回「服务处于只读模式」；`sd_delete` 只进回收站可恢复。
- **真机使用步骤**：① Switch 与电脑连同一个 Wi‑Fi；② 在 hbmenu 打开 Plugin Manager（确保联网一次以读取局域网 IP）；③ 进入 **MCP** 页按 `A`，页面显示 `运行中` 与 `http://192.168.x.x:8765/mcp`；④ 在支持 MCP 的客户端里添加服务器（类型 **Streamable HTTP**）：
  - Claude Code：`claude mcp add --transport http switch-mcp http://192.168.x.x:8765/mcp`（设了令牌则追加 `--header "Authorization: Bearer <token>"`）
  - Codex：`~/.codex/config.toml`
    ```toml
    [mcp_servers.switch]
    url = "http://192.168.x.x:8765/mcp"
    ```
  - WorkBuddy / Cursor：`~/.workbuddy/mcp.json` 或 `~/.cursor/mcp.json`
    ```json
    { "mcpServers": { "switch": { "url": "http://192.168.x.x:8765/mcp" } } }
    ```
  - 也可以直接浏览器打开 `http://192.168.x.x:8765/` 看状态页；用 `curl -X POST http://<ip>:8765/mcp -d '{"jsonrpc":"2.0","id":1,"method":"tools/list"}'` 自测。
  - 客户端在云端、连不到内网 `192.168.x.x` 时（如 Claude Desktop 云连接器）无法直连，需要本机可访问 Switch 的客户端或端口转发。
- **SD 卡上 MCP 的测试**：宿主侧 `tools/mcp_test.cpp` 覆盖 JSON-RPC 分发、读写/追加/删除进回收站、路径穿越拒绝、只读拦截、token 鉴权，并对真实 socket 层做 `POST /mcp` 冒烟（CI 每一步都会跑）。

## 截图

### 中文
| 推荐列表（适配徽章） | 详情（声明范围与依据） | 安装前拦截 |
| --- | --- | --- |
| ![](docs/screenshots/zh/03-recommend-compat.png) | ![](docs/screenshots/zh/04-detail-compat.png) | ![](docs/screenshots/zh/07-compat-confirm.png) |
| 下载完成确认框 | fix.txt 导出引导 | 关于页（固件与适配摘要） |
| ![](docs/screenshots/zh/06-job-dialog.png) | ![](docs/screenshots/zh/08-fix-ums.png) | ![](docs/screenshots/zh/11-about.png) |
| MCP 已停止 | MCP 运行中（URL + 调用日志） | MCP 只读模式（带令牌） |
| ![](docs/screenshots/zh/12-mcp-stopped.png) | ![](docs/screenshots/zh/13-mcp-running.png) | ![](docs/screenshots/zh/14-mcp-readonly.png) |

更多截图见 [`docs/screenshots/zh/`](docs/screenshots/zh/)，英文 [`docs/screenshots/en/`](docs/screenshots/en/)，俄文 [`docs/screenshots/ru/`](docs/screenshots/ru/)。

## 安装

1. 从 [Releases](https://github.com/niufox/SwitchPluginManager/releases/latest) 下载 `PluginManager.nro`（同页提供 `.sha256` 校验文件）。
2. 把 `PluginManager.nro` 放到 SD 卡：`sdmc:/switch/PluginManager.nro`。
3. 在 Atmosphère 环境下通过 hbmenu 启动；覆盖菜单/系统模块功能需要已安装 `nx-ovlloader` 与 Ultrahand。

## 按键

| 页面 | 按键 |
| --- | --- |
| 通用 | `L/R` 切换标签页；`+` 退出；关于/MCP/重启引导 `Y` 切换语言（诊断页 `Y` 导出 fix.txt） |
| 已安装 / 推荐 | `↑/↓` 选择条目；`A` 进入详情；`X` 检查更新；已安装 `Y` 一键全部更新；推荐 `Y` 筛选、`ZR` 搜索、`ZL` 一键套餐 |
| 详情 | `A` 安装/下载（已安装系统模块为启用/停用）；`B` 返回；推荐详情 `X` 清理缓存；诊断详情 `X` 一键修复；崩溃详情 `A` 查看 |
| 后台任务完成弹框 | `A` 立即安装；`B` 稍后（保留缓存） |
| 修复 / 引导弹框 | `A` 确认（重启到 hekate）；`B` 取消/关闭；不适配确认框 `←/→` 切换、默认取消 |
| MCP | `A` 启动/停止服务；`X` 切换只读/读写；`Y` 切换语言；`+` 退出（同时停止服务） |

触摸屏同样可用：点侧栏切页、点列表项看详情、点底部键位等同按键、点弹框按钮。

## 诊断项一览（12 项）

1. 大气层主包（package3 日期与当前固件）
2. fusee.bin 注入（与 package3 的时间差）
3. hbl.nsp / hbmenu.nro（是否缺失、是否比 package3 旧）
4. exefs_patches 补丁（目录日期；已装 sys-patch 时可一键停用旧目录）
5. 引导准备（reboot_payload.bin 与 bootwait=15）
6. 系统模块（启用/停用数量）
7. 游戏内容 NCA（数量、总大小、0 字节数量与受影响文件清单）
8. SD 剩余空间（含可清理残留列表）
9. DNS 拦截规则（dns_mitm_startup.log）
10. 崩溃报告（数量、备份清理、查看详情）
11. 插件固件适配（已安装插件中对当前固件不适配/需注意的项）
12. 错误码对照表（2145-0001、2016-1601 等排查参考）

## 从源码构建

依赖 [devkitPro](https://devkitpro.org/) 的 `devkitA64`、`libnx`、`switch-curl`、`switch-mbedtls`、`switch-zlib`：

```bash
export DEVKITPRO=/opt/devkitpro
make -j$(nproc)
# 产物：PluginManager.nro
```

宿主侧单元测试（无需 devkitPro）：

```bash
g++ -std=c++17 -Wall -Wextra -Isource tools/net_test.cpp source/ghjson.cpp -o /tmp/net_test && /tmp/net_test
g++ -std=c++17 -Wall -Wextra -Isource tools/mcp_test.cpp source/mcp.cpp source/unzip.cpp -lz -lpthread -o /tmp/mcp_test && /tmp/mcp_test
```

推送 `main` 后 GitHub Actions（`.github/workflows/build.yml`）会自动运行宿主测试、编译并上传 `PluginManager-nro` 构建产物。

截图由宿主渲染桩生成（仅用于文档展示，不参与 NRO 构建）：`tools/gen_font.py` 从系统 Arial Unicode 生成 `source/font_data.cpp`，`docs/screenshots/` 与 `preview/` 中的图片由同一套 `source/app.cpp` 绘制。

## 目录说明

- `source/app.cpp`：界面、输入、后台任务、诊断/修复、fix.txt 导出
- `source/net.cpp` / `net.h`：curl 网络层、镜像探测与排序、Range 续传、config.ini
- `source/ghjson.cpp`：极简 GitHub Releases JSON 解析
- `source/compat.cpp` / `compat.h`：28 条插件×固件适配数据与版本比较
- `source/strings.cpp` / `strings.h`：中/英/俄三语文案与数据库（28 个推荐插件）
- `source/unzip.cpp`：ZIP 解压（支持选择性解压与旧文件备份）
- `source/mcp.cpp` / `mcp.h`：内置 Streamable HTTP MCP 服务器（后台 socket 线程、JSON-RPC、SD 读写工具、回收站/备份/只读/令牌）
- `tools/mcp_test.cpp`：MCP 宿主单测与真实 socket 冒烟
- `docs/COMPATIBILITY.md`：适配表依据、核对日期与备注
- `docs/REVIEW-3.1.md`、`docs/reviews/`：3.1.0 阶段评审记录
- `preview/`：25 张 3.2.0 预览图（含 MCP 停止/运行/只读三语，与 `docs/screenshots/` 同源）

## 致谢

- [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / switch-curl / mbedTLS / zlib
- [Atmosphere-NX](https://github.com/Atmosphere-NX/Atmosphere)、[hekate](https://github.com/CTCaer/hekate)
- 所有被管理的插件与工具作者（sys-patch、nx-ovlloader、Ultrahand、sys-clk、MissionControl、Status-Monitor、ReverseNX-RT、sys-ftpd、ftpd、DBI、JKSV 等）

## 免责声明

本软件按「现状」提供，不附带任何明示或暗示的担保（详见 [LICENSE](LICENSE)）。修改系统文件、覆盖插件与补丁存在风险；本应用在覆盖前会备份旧文件，但仍请在操作前自行备份 SD 卡。请仅用于你合法拥有的设备与软件。