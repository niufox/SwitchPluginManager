# 插件 × 固件适配表 / Plugin × Firmware Compatibility

核对日期 / Checked: **2026-12-21**  
当前应用内置核对环境 / Reference environment: **Atmosphère 1.12.3 + 固件 23.6.0 + hekate 6.5.6 / Nyx 1.9.5 + sys-patch 1.6.3.0 + Ultrahand 2.6.5 + nx-ovlloader 2.0.4**

> 原则：只记录各项目 **README / GitHub Release 说明中明确声明** 的支持范围。没有声明的诚实标为「未声明（未验证）」，不做猜测；应用内数据位于 `source/compat.cpp`，与 `source/strings.cpp` 的 `kDb` 28 条一一对应。

## 判定规则 / Rules

| 状态 | 颜色 | 含义 |
| --- | --- | --- |
| 适配 / fit | 强调蓝 | 声明范围包含当前固件 |
| 注意 / note | `#F4B57E` | 在范围内，但项目说明有使用前提/注意事项 |
| 不适配 / unsupported | `#D31636` | 明确超出声明范围（例如声明最高支持 21.0.0，当前 23.6.0） |
| 未验证 / unverified | 灰 | 项目未声明固件支持范围 |

- 版本比较按数字逐段进行（`23.6.0` < `23.10.0`），实现见 `source/compat.cpp` 的 `compatVerCmp`。
- 推荐页：不适配的条目沉底并置灰；已安装页：不兼容项名称与状态标红；详情页显示「适配固件：声明范围 ｜ 当前固件」、注意事项与依据链接。
- 安装前拦截：任一非「适配」状态按 A 安装时，会弹出确认框「仍要下载吗？（默认取消）」；明确不适配需手动选择「仍要下载」二次确认。
- 诊断页第 11 项「插件固件适配」会列出已安装但不适配/需注意的插件，未验证项单独说明但不判异常。

## 28 条适配表 / Full table (28 entries)

| # | 插件 | 应用内版本 | 声明固件范围 | 23.6.0 结论 | 依据（README / release note） |
| --- | --- | --- | --- | --- | --- |
| 1 | sys-patch | 1.6.3.0 | 未声明 | 未验证 | [v1.6.3.0 release](https://github.com/Impeeza/sys-patch/releases/tag/v1.6.3.0)：运行时补丁，fs/es 每次固件更新需新补丁，ldr 随 Atmosphère 更新；该 release 提到固件 22.0.0 的 am hbxfix 修正 |
| 2 | nx-ovlloader | 2.0.4 | ≥ 16.0.0 | 适配 | [README](https://github.com/ppkantorski/nx-ovlloader)：标题 "HOS 16.0.0+"，正文要求 Atmosphère（并提到 HOS 9.0.0+ 的旧说明，取标题下限 16.0.0） |
| 3 | Ultrahand Overlay | 2.6.5 | ≥ 16.0.0 | 适配 | [README](https://github.com/ppkantorski/Ultrahand-Overlay)：标题 "HOS 16.0.0+" |
| 4 | sys-clk | 2.0.2 | 未声明 | 未验证 | [2.0.2 release](https://github.com/retronx-team/sys-clk/releases/tag/2.0.2)：仅写 "recompiled for support on the latest firmwares"，未写具体固件号 |
| 5 | MissionControl | 0.16.2 | ≤ 23.6.0 | 注意 | [v0.16.2 release](https://github.com/ndeadly/MissionControl/releases/tag/v0.16.2)："adds support for firmware 23.6.0"；旧版在 23.x 上不保证可用 |
| 6 | Status Monitor | 1.4.1 | 未声明 | 未验证 | [README](https://github.com/masagrator/Status-Monitor-Overlay)：仅说明 FW < 5.0.0 时部分监控项不可用，无上限 |
| 7 | ReverseNX-RT | 2.2.1 | 未声明 | 未验证 | [2.2.1 release](https://github.com/masagrator/ReverseNX-RT/releases/tag/2.2.1)：声明兼容 Atmosphère 1.10.0+（含 1.12.3），需 SaltyNX 1.6.0+；未声明固件范围 |
| 8 | sys-ftpd | 3.1.0（见备注） | ≤ 19.0.0 | 不适配 | [cathery/sys-ftpd v1.0.5 release](https://github.com/cathery/sys-ftpd/releases/tag/1.0.5)：声明适配到 Atmosphere/FW 19.0.0，更高固件未声明 |
| 9 | ftpd | 3.2.1 | ≤ 21.0.0 | 不适配 | [v3.2.1 release](https://github.com/mtheall/ftpd/releases/tag/v3.2.1)：为 Switch 21.0.0 更新重新编译；更高固件未声明 |
| 10 | DBI | 800 | 未声明 | 未验证 | [README](https://github.com/rashevskyv/dbi) 未声明固件范围 |
| 11 | JKSV | — | 未声明 | 未验证 | [README](https://github.com/J-D-K/JKSV) 与 release notes 未声明固件范围 |
| 12 | ovlSysmodules | 2.0 | 未声明 | 未验证 | 原仓库 `Impeeza/ovlSysmodules` 在 GitHub API 返回 404，无法核对官方说明 |
| 13 | fs-patch | 1.0.0 | 未声明 | 未验证 | 无官方 GitHub 仓库/release，通常随 CFW 整合包附带 |
| 14 | TorrentShopNX | 2.33 | 未声明 | 未验证 | 已核对 [README](https://github.com/Langegen/TorrentShopNX) 与 [2.33](https://github.com/Langegen/TorrentShopNX/releases/tag/2.33)（2026-12-20）：未声明固件范围，仅依赖 Atmosphère |
| 15 | Goldleaf | 1.2.1 | 未声明 | 未验证 | 已核对 [README](https://github.com/XorTroll/Goldleaf) 与 [1.2.1](https://github.com/XorTroll/Goldleaf/releases/tag/1.2.1)（2026-09-22）：未声明固件范围（只提到 7.x 退出时的旧 USB 问题） |
| 16 | Checkpoint | 5.3.0 | 未声明 | 未验证 | 已核对 [README](https://github.com/BernardoGiordano/Checkpoint) 与 [v5.3.0](https://github.com/BernardoGiordano/Checkpoint/releases/tag/v5.3.0)（2026-10-13）：未声明固件范围，需 Atmosphère（Switch） |
| 17 | SysDVR | 6.3 | ≥ 6.0.0 | 适配 | [README](https://github.com/exelix11/SysDVR)："Requires at least firmware 6.0.0" |
| 18 | hb-appstore | 2.3.2 | 未声明 | 未验证 | 已核对 [README](https://github.com/fortheusers/hb-appstore) 与最后版本 [v2.3.2](https://github.com/fortheusers/hb-appstore/releases/tag/v2.3.2)（2023-03-23）：未声明固件范围，停更较久 |
| 19 | Moonlight | 1.5.0 | 未声明 | 未验证 | 已核对 [README](https://github.com/XITRIX/Moonlight-Switch) 与 [v1.5.0](https://github.com/XITRIX/Moonlight-Switch/releases/tag/v1.5.0)（2026-05-24）：未声明固件范围；建议用 Title Redirection 启动（完整内存） |
| 20 | Sphaira | 1.1.4 | 未声明 | 未验证 | 已核对 [README](https://github.com/NaGaa95/sphaira) 与 [1.1.4](https://github.com/NaGaa95/sphaira/releases/tag/1.1.4)（2026-12-16）：未声明固件范围，仅说明基于 Atmosphère |
| 21 | NX-Shell | 4.01 | 未声明 | 未验证 | 已核对 [README](https://github.com/joel16/NX-Shell) 与最后版本 [4.01](https://github.com/joel16/NX-Shell/releases/tag/4.01)（2022-08-07）：未声明固件范围，三年未更新，新固件不保证可用 |
| 22 | sys-con | 0.6.5 | 5.0.0 – 19.0.0 | 不适配 | [v0.6.5 release](https://github.com/cathery/sys-con/releases/tag/v0.6.5)：README 标题 "Switch FW 5.0.0+"（仅 Atmosphère）；v0.6.5 针对 FW 19.0.0 / Atmosphère 1.8.0+ 构建，更高固件未声明 |
| 23 | emuiibo | 1.1.3 | 未声明 | 未验证 | 已核对 [README](https://github.com/XorTroll/emuiibo) 与 [1.1.3](https://github.com/XorTroll/emuiibo/releases/tag/1.1.3)（2026-03-14）：未声明固件范围；zip 自带 emuiibo 覆盖菜单，需 nx-ovlloader |
| 24 | ldn_mitm | 1.25.1 | 未声明 | 未验证 | 已核对 [README](https://github.com/spacemeowx2/ldn_mitm) 与 [v1.25.1](https://github.com/spacemeowx2/ldn_mitm/releases/tag/v1.25.1)（2026-04-08）：版本表按 Atmosphère 配对（1.25.1 ↔ 1.11.1），未声明固件范围；新 AMS 需 nightly |
| 25 | sys-botbase | 2.5 | 未声明 | 未验证 | 已核对 [README](https://github.com/olliz0r/sys-botbase) 与 [v2.5](https://github.com/olliz0r/sys-botbase/releases/tag/v2.5)（2026-05-24）：未声明固件范围，为 CFW sys-module |
| 26 | SaltyNX | 2.1.5 | ≥ 10.0.0 | 注意 | [README](https://github.com/masagrator/SaltyNX)：要求固件至少 10.0.0，且仅支持原版 Atmosphère（stock） |
| 27 | tailscale-nx | 1.5.0 | 未声明 | 未验证 | 已核对 [README](https://github.com/UnderwaterOverground/tailscale-nx) 与 [v1.5.0](https://github.com/UnderwaterOverground/tailscale-nx/releases/tag/v1.5.0)（2026-12-09）：仅在 Atmosphère 1.12.0 + FW 22.5.0（Mariko）实机测试，其他固件未验证 |
| 28 | fastCFWswitch | 1.3.2 | ≤ 21.0.0 | 不适配 | [v1.3.2 release](https://github.com/Hartie95/fastCFWswitch/releases/tag/v1.3.2)："21.0.0 compatibility"，用 libnx 4.10.0 重新编译；更高固件未声明 |

### 数据核对备注 / Notes on data discrepancies

- **sys-ftpd**：应用数据库条目显示版本 `3.1.0`（2024-11-17），但 `cathery/sys-ftpd` 在 GitHub 上最新公开 release 为 `v1.0.5`（2024-11-06，声明支持到 FW 19.0.0）。适配表按可核对到的官方 release 结论记为「不适配 23.6.0」；如需实际使用请以项目仓库最新说明为准。
- **ovlSysmodules**：原数据库仓库地址当前 404，故标为「未验证」，来源链接保留以便后续复核。
- 未声明范围的插件并非一定不能用，只是项目方没有给出可核对的固件区间；应用不会把它们判为「不适配」。
- **3.4 新增 15 条**（#14–#28）：均按各自 README / release note 原文录入。sys-con、fastCFWswitch 的声明上限低于 23.6.0，判为「不适配」；NX-Shell（2022-08）、hb-appstore（2023-03）长期未更新，虽未声明范围，但在新固件上属未验证。

## 应用内如何呈现 / How it appears in the app

1. **推荐页 / 已安装页**：每行有适配徽章（适配=强调蓝、注意=`#F4B57E`、不适配=`#D31636`、未验证=灰）。推荐页按「适配/注意 → 未验证 → 不适配」排序，不适配沉底并置灰。
2. **详情页**：新增一行「适配固件：声明范围 ｜ 当前固件」，下方为注意事项与「依据：<URL>（核对日期）」。
3. **安装前拦截**：按 A 安装非「适配」插件时弹确认框，默认选中「取消」；明确不适配需要用户手动选「仍要下载」二次确认。
4. **诊断页**：第 11 项「插件固件适配」列出已安装但不适配/需注意的插件；未验证项单独说明，不判异常。
5. **关于页**：显示当前固件与「适配 N · 注意 N · 不适配 N · 未验证 N」摘要，并列出不适配/注意的插件名。
6. **fix.txt**：导出文件末尾附完整 28 条适配结论与来源，便于交给 AI 时一并参考。
- **3.5 复核**：3.4 中 11 条「未验证」已逐条重新核对 README 与最新 Release（2026-12-21），均确认原作者未声明固件区间，结论维持「未验证」，并在备注中写明核对到的版本与日期；一旦上游补充声明再改写为「适配/不适配」。
