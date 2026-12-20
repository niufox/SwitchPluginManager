# Switch Plugin Manager（插件管家）

[![Release](https://img.shields.io/github/v/release/niufox/SwitchPluginManager)](https://github.com/niufox/SwitchPluginManager/releases)
[![Build](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml/badge.svg)](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-4176E9.svg)](LICENSE)

**简体中文** | [English](README.en.md) | [Русский](README.ru.md)

一个纯 libnx C++ 编写的 Nintendo Switch 自制插件管家：管理已安装插件/覆盖菜单/工具与系统模块，在线检查与安装推荐插件，重启引导到 hekate，并提供 CFW 诊断、一键修复与 fix.txt 导出。

- 更新地址 / Releases：<https://github.com/niufox/SwitchPluginManager/releases>
- 当前版本：**v3.2.0**（MIT License）

![已安装](docs/screenshots/zh/01-installed.png)
![后台下载](docs/screenshots/zh/05-job-bar.png)
![诊断一键修复](docs/screenshots/zh/10-diag-fix.png)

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
  ```
  - `mirrors=0` 关闭镜像只用直连；`direct_first=1` 直连排最前，`0` 镜像优先。
  - `custom_mirrors=` 填自定义前缀（逗号/分号分隔，如 `https://gh-proxy.com/`），自定义项始终优先。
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
  - 13 条插件×固件适配结论与来源链接。

### 5. 底栏提示语与更新检查
- 底栏主提示：`L/R 切换标签页   ↑/↓ 切换条目   A 进入   X 检查更新`，右侧保留 `+ 退出`（英/俄文同步）。
- 关于页显示更新地址：`https://github.com/niufox/SwitchPluginManager/releases`。
- `X 检查更新` 除了检查已安装插件，也会检查本应用自身在 GitHub Releases 上的最新版本；有新版本时在关于页与 toast 提示「插件管家有新版本 vX.Y.Z：<地址>」。

### 6. 插件 × 固件适配表
内置 13 条「插件 × 固件」适配数据（`source/compat.cpp`），运行时读取固件版本（如 `23.6.0`）判定：**适配 / 注意 / 不适配 / 未验证**。
- 推荐页、已安装页每行显示适配徽章（适配=强调蓝、注意=`#F4B57E`、不适配=`#D31636`、未验证=灰）；推荐页把不适配项沉底置灰，已安装页把不兼容项标红。
- 详情页显示「适配固件：声明范围 ｜ 当前固件」、注意事项与依据链接（含核对日期）。
- 安装前拦截：非「适配」插件按 A 会弹确认框，默认选中「取消」；明确不适配需要手动选择「仍要下载」二次确认。
- 诊断页新增「插件固件适配」检查；关于页显示当前固件与适配摘要（哪些适配/注意/不适配）。
- 完整 13 条表、依据 URL、核对日期（2026-12-20）与数据差异备注见 [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md)。

## 截图

### 中文
| 推荐列表（适配徽章） | 详情（声明范围与依据） | 安装前拦截 |
| --- | --- | --- |
| ![](docs/screenshots/zh/03-recommend-compat.png) | ![](docs/screenshots/zh/04-detail-compat.png) | ![](docs/screenshots/zh/07-compat-confirm.png) |
| 下载完成确认框 | fix.txt 导出引导 | 关于页（固件与适配摘要） |
| ![](docs/screenshots/zh/06-job-dialog.png) | ![](docs/screenshots/zh/08-fix-ums.png) | ![](docs/screenshots/zh/11-about.png) |

更多截图见 [`docs/screenshots/zh/`](docs/screenshots/zh/)，英文 [`docs/screenshots/en/`](docs/screenshots/en/)，俄文 [`docs/screenshots/ru/`](docs/screenshots/ru/)。

## 安装

1. 从 [Releases](https://github.com/niufox/SwitchPluginManager/releases/latest) 下载 `PluginManager.nro`（同页提供 `.sha256` 校验文件）。
2. 把 `PluginManager.nro` 放到 SD 卡：`sdmc:/switch/PluginManager.nro`。
3. 在 Atmosphère 环境下通过 hbmenu 启动；覆盖菜单/系统模块功能需要已安装 `nx-ovlloader` 与 Ultrahand。

## 按键

| 页面 | 按键 |
| --- | --- |
| 通用 | `L/R` 切换标签页；`+` 退出；关于/诊断列表 `Y` 切换语言（诊断页 `Y` 导出 fix.txt） |
| 已安装 / 推荐 | `↑/↓` 选择条目；`A` 进入详情；`X` 检查更新 |
| 详情 | `A` 安装/下载（已安装系统模块为启用/停用）；`B` 返回；推荐详情 `X` 清理缓存；诊断详情 `X` 一键修复；崩溃详情 `A` 查看 |
| 后台任务完成弹框 | `A` 立即安装；`B` 稍后（保留缓存） |
| 修复 / 引导弹框 | `A` 确认（重启到 hekate）；`B` 取消/关闭；不适配确认框 `←/→` 切换、默认取消 |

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
```

推送 `main` 后 GitHub Actions（`.github/workflows/build.yml`）会自动运行宿主测试、编译并上传 `PluginManager-nro` 构建产物。

截图由宿主渲染桩生成（仅用于文档展示，不参与 NRO 构建）：`tools/gen_font.py` 从系统 Arial Unicode 生成 `source/font_data.cpp`，`docs/screenshots/` 与 `preview/` 中的图片由同一套 `source/app.cpp` 绘制。

## 目录说明

- `source/app.cpp`：界面、输入、后台任务、诊断/修复、fix.txt 导出
- `source/net.cpp` / `net.h`：curl 网络层、镜像探测与排序、Range 续传、config.ini
- `source/ghjson.cpp`：极简 GitHub Releases JSON 解析
- `source/compat.cpp` / `compat.h`：13 条插件×固件适配数据与版本比较
- `source/strings.cpp` / `strings.h`：中/英/俄三语文案与数据库（13 个推荐插件）
- `source/unzip.cpp`：ZIP 解压（支持选择性解压与旧文件备份）
- `docs/COMPATIBILITY.md`：适配表依据、核对日期与备注
- `docs/REVIEW-3.1.md`、`docs/reviews/`：3.1.0 阶段评审记录
- `preview/`：17 张 3.2.0 预览图（与 `docs/screenshots/` 同源）

## 致谢

- [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / switch-curl / mbedTLS / zlib
- [Atmosphere-NX](https://github.com/Atmosphere-NX/Atmosphere)、[hekate](https://github.com/CTCaer/hekate)
- 所有被管理的插件与工具作者（sys-patch、nx-ovlloader、Ultrahand、sys-clk、MissionControl、Status-Monitor、ReverseNX-RT、sys-ftpd、ftpd、DBI、JKSV 等）

## 免责声明

本软件按「现状」提供，不附带任何明示或暗示的担保（详见 [LICENSE](LICENSE)）。修改系统文件、覆盖插件与补丁存在风险；本应用在覆盖前会备份旧文件，但仍请在操作前自行备份 SD 卡。请仅用于你合法拥有的设备与软件。