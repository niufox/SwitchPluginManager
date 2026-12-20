# PluginManager 3.1 多角色评审纪要

- 评审对象：PluginManager 3.0（commit `24f4cf6`，libnx C++，1280×720 自制应用）
- 评审日期：2026-12-20
- 评审角色：项目经理、UI 设计师、程序员、游戏玩家、NS 工程师、任天堂平台程序员、Switch 插件专业工程师（7 份原始意见见 `docs/reviews/01_pm.md` ~ `07_plugin_engineer.md`）
- 结论用途：作为 3.1.0 重构的输入与验收依据；由 NS 工程师 + 任天堂程序员视角落地。

## 一、各角色核心意见

| 角色 | 一句话结论 | 最关键的问题 |
|---|---|---|
| 项目经理 | 功能闭环已成型，但版本号、文档、备份回滚、错误提示四项不达标，不能直接发版 | 版本号四处打架；覆盖安装无备份；README 与实现矛盾；CI 无发布门禁 |
| UI 设计师 | 当前是「彩虹多强调色」，必须按 03 NEXUS 蓝地球三色法则整体收敛 | `C_ACCENT2` 紫、青/绿/黄/粉图标色；行内文字与右侧胶囊重叠；命中区与按键提示不匹配 |
| 程序员 | 两个 P0 都是「协议/边界」问题：手写 JSON 不认空格与转义；下载/解压非原子 | `jsonStr()` 匹配 `"key":"`；直接写目标文件；触屏详情任意点即关闭；重扫后详情索引越界 |
| 游戏玩家 | 重启和安装都缺「安全感」：不知道会发生什么、失败了怎么办 | 一键重启无二次确认；payload/hekate 术语看不懂；失败原因一闪而过；覆盖旧文件心里没底 |
| NS 工程师 | 重启链路必须完全照 Atmosphère `reboot_to_payload` 上游实现，失败即中止并报错误码 | `bpcRebootSystem` 只是普通重启；`dst` 存在就跳过覆盖；`boot2.flag` 切换边界；bootwait 写入不可靠 |
| 任天堂平台程序员 | HOS 平台层要守住元数据、原子写盘、服务配对与 applet 内存边界 | NACP 版本仍 1.0.0；smExit/spsm/bpc:ams 顺序与清理；JSON 整包无上限；写盘非临时文件+rename |
| Switch 插件工程师 | 插件数据与资产选择策略要贴合真实 Release 生态 | DBI 的 `latest.zip` 源码包会被误选；JKSV/DBI 版本串不可比；ovl 依赖 nx-ovlloader 未提示；解压含外层目录会错位 |

## 二、合并后的问题清单（P0 必修）

1. **重启到 hekate 实际进入正版系统**（NS 工程师 / 任天堂程序员）
   - 根因：`preparePayload()` 使用 `bpcInitialize()+bpcRebootSystem()`，Atmosphère 不会读取 `atmosphere/reboot_payload.bin`；且 `if (!fileExists(dst))` 导致旧/错 payload 永不覆盖。
   - 决策：严格按 Atmosphère 上游 `troposphere/reboot_to_payload` 实现：`setsysInitialize` → `setsysGetProductModel`（允许 Nx / Copper，其余拒绝）→ `spsmInitialize` →（备份 `bpc` 会话用于失败兜底）→ `smExit()` → `svcConnectToNamedPort("bpc:ams")` + `serviceCreate` → `serviceDispatch(65001, SfBufferAttr_In|SfBufferAttr_HipcMapAlias, 0x24000 零填充静态缓冲)` → `spsmShutdown(true)`；任一步失败即中止并 toast 具体 `0x%08X` 错误码，不静默进正版。
   - payload 管理：源文件从 hekate 候选（根目录 `hekate*.bin`、`bootloader/payloads/hekate*.bin`、`payload.bin`）中挑选，校验 `0 < size ≤ 0x24000`，超限自动回退 `bootloader/update.bin`；每次重启前无条件「备份旧 dst 为 `.bak` → 写 `.tmp` → rename 覆盖」；`bootwait=15` 写入 `hekate_ipl.ini` 也改为备份 + 临时文件原子替换。
   - 纠偏：原始 NS 评审中「排除 Nx(1)/Copper(2)」的枚举编号表述有误，以上游源码为准：仅 `SetSysProductModel_Nx` 与 `SetSysProductModel_Copper` 允许。
2. **联网/下载完全不工作**（程序员 / 插件工程师）
   - 根因：`jsonStr()` 只匹配 `"key":"value"`，GitHub API 实际为 `"key": "value"`（冒号后有空格），导致 `tag_name`、`browser_download_url` 全部为空。
   - 决策：新增纯 C++ `ghjson.h/cpp`（无 libnx/curl 依赖）实现完整 JSON DOM：任意空白、`\" \\ \/ \b \f \n \r \t`、`\uXXXX` 与代理对、assets 数组顺序遍历、API `message` 错误透出；`netFetchLatest` 增加 HTTP 状态判断、超时、直连 2 次重试 + `gh-proxy.com` / `ghfast.top` 镜像回退；`netDownload` 改为 `.part` 临时文件 + `rename` 原子落盘、`CURLOPT_XFERINFOFUNCTION` 真实进度（Content-Length 总大小）、重定向上限 6、低速超时、大小一致性校验、可读错误原因；宿主单测 `tools/net_test.cpp` 覆盖空格/紧凑/转义/Unicode/错误响应（CI 中执行）。
3. **覆盖安装无备份、无回滚**（项目经理 / 插件工程师）
   - 决策：在线安装 zip 解压前，把将被覆盖的同名旧文件备份到 `switch/PluginManager/backup/<插件 key>/<相对路径>`；`.ovl/.nro` 直装同样先备份；解压/拷贝失败保留旧文件并提示原因。
4. **配色全面违规**（UI 设计师）
   - 决策：删除 `C_ACCENT2` 与绿/紫/粉等多色；落地 03 NEXUS 蓝地球 Token：底 `#0A0D1E`、面板 `#0E1430`（`#133885` 低亮层）、面板 2 `#131E4D`、线 `#1B2C66`、正文 `#B0BBBC`、标题 `#E6ECF4`、唯一强调 `#4176E9`、提醒 `#F4B57E`、危险 `#D31636`；插件徽章色收敛为同蓝色系低饱和明度阶；语义正常态使用强调色。60/30/10 面积自检通过。
5. **版本与元数据不统一**（项目经理 / 任天堂程序员）
   - 决策：统一 `3.1.0`：`Makefile APP_VERSION`、关于页、User-Agent、README、Release tag `v3.1.0`；作者改为 `niufox`。
6. **详情/触屏/状态一致性缺陷**（程序员 / 游戏玩家）
   - 决策：详情层改为仅点击面板外或 B 关闭；底部按键提示可点；footer 先校验索引；重扫后同步/关闭失效详情；列表命中同时校验 x/y；触屏统一走热区表（侧栏、行、底部键位、引导页按钮）。

## 三、采纳的 P1/P2 改进（3.1 范围内）

- 引导页：重启改为「按钮 + 二次确认」流程，显示来源 payload、大小、写入目标；A=重启、X=仅准备；缺 payload 用白话提示放卡根目录；`bootloader/update.bin` 作为回退。
- 模块启停：`flags` 目录缺失自动创建；切换前清理对端文件、切换后 `stat` 复核并回写状态，避免 rename 覆盖不确定。
- 推荐安装：`pickAsset` 排除 `latest.zip` / 源码包（优先 hint 命中、优先 `.ovl/.nro` 直链，再选插件 zip）；`S_INSTALL_DESC` 说明自动备份位置。
- 文案本地化：关于页、错误提示更新到 3.1.0；安装失败 toast 带插件名与可读原因、停留更久、超长自动换行。
- 诊断：保留原有 10 项与错误码表；崩溃项可进入崩溃报告详情并在多份报告间左右切换、X 导出（带原始文件名区分，避免互相覆盖）。
- 在线检查更新：失败计数与成功数同时提示；详情页继续显示兜底版本。
- 构建：CI 增加宿主端 `tools/net_test.cpp` 单测；Release 附带 `PluginManager.nro` 与 `sha256` 校验文件。

## 四、明确不纳入 3.1 / 风险接受

- **后台线程化**：libnx applet 模式下新增线程与栈会挤压紧张内存，3.1 保持主线程 + 忙碌遮罩（已优化进度显示）；列入 3.2。
- **TLS 证书校验**：Switch 端 libnx 无系统 CA 包，证书校验保持关闭（沿用现状），在 README 记录风险；3.2 评估内置根证书。
- **在线回滚界面**：3.1 提供自动备份目录与说明，回滚由用户覆盖文件完成；图形化回滚列表列入 3.2。
- **数据库版本逐条联网复核**：本环境无法逐仓库验证所有上游 release，保留兜底版本并修正明显不可比项（JKSV 日期标注为离线参考）；列入后续维护。
- **俄文界面**：已完整实现且字库已生成，保留。
- 不做：崩溃 `.bin` 深度结构解析、批量自动升级、U 盘模式交互改造、DNS 配置解析改造。

## 五、3.1.0 验收标准

1. 真机/链路行为：A 重启实际进入 hekate 菜单并停留 15 秒；失败时出现带错误码的 toast 且不进入普通系统；payload 超过 147456 字节被拒并提示；连续两次准备后 `reboot_payload.bin` 与源文件一致且 `.bak` 为旧版。
2. 联网：`net_test` 26 项断言全过；真机在线检查更新能解析 `tag_name` 与资产；下载显示 `已下载/总大小/百分比`，失败给出可读原因；镜像回退生效。
3. 视觉：全屏仅 `#4176E9` 一个高饱和强调色 + 固定语义色；无青/紫/绿/粉；五页 + 详情 + 忙碌界面无文字重叠、无越界（1280×720 宿主渲染截图逐张检查）。
4. 功能：模块开/关可来回切换；推荐页可下载安装并生成备份；诊断 10 项、崩溃详情、错误码表可进入与返回；中/英/俄切换正常。
5. 交付：GitHub Actions 构建通过产出 `PluginManager.nro`（NACP 版本 3.1.0）；发布 Release `v3.1.0`；附多张 1280×720 渲染预览图。