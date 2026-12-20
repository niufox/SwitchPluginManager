# Plugin Manager 3.1.0（Switch 插件管理器）

纯 libnx 编写的 Switch 自制应用：把卡上的 sysmodule / overlay / 工具集中管理，按内置数据库比对版本、给出推荐，联网检查 GitHub Release 并一键下载安装；同时提供「重启到 hekate」与 Atmosphère 诊断 / 崩溃分析。

- **界面规范**：03 NEXUS 蓝地球三色调（底色 `#0A0D1E`、面板蓝阶、唯一强调色 `#4176E9`，语义色 正常/提醒/危险），60/30/10 面积比
- **语言**：中文 / English / Русский，运行中按 `Y` 实时切换
- **网络**：libcurl + mbedTLS；`api.github.com` 直连，失败自动走 `gh-proxy.com` / `ghfast.top` 镜像；下载到 `.part` 后原子落盘
- **依赖**：libnx、libcurl、mbedTLS、zlib；无 romfs、无外部字体文件（字库编译进 `font_data.cpp`）

---

## 五个页面

| 页面 | 内容 |
|---|---|
| **已装** | 扫描 `sdmc:/atmosphere/contents/*`，读 `toolbox.json` 拿名称与 Title ID，显示启用状态（`flags/boot2.flag`）；命中数据库时显示本地/最新版本与「已是最新 / 可能过期 / 版本未知」结论 |
| **推荐** | 内置数据库清单，按必装优先排序，显示最新版本、发布日期、已装未装；`A` 查看详情并安装 / 更新 |
| **重启引导** | 一键把 `sdmc:/atmosphere/reboot_payload.bin` 更新为 hekate payload 并设置 `bootwait=15`，随后重启进入 hekate 菜单（可直接进 Tools → USB Mass Storage）。`X` 仅准备文件不重启 |
| **诊断** | 大气层主包 / fusee / hbl / exefs_patches / 系统模块 / emuMMC / 真实 NAND 空间 / 联网 / 崩溃报告等检查；按 `A` 查看详情、错误码对照表与崩溃报告 |
| **关于** | 版本、用途、数据来源、备份与恢复说明、语言说明 |

### 按键

```
← →      切换页面
↑ ↓      移动选择
A        打开详情 / 安装 / 确认
B        返回 / 关闭弹窗
X        检查更新（已装页）/ 启用停用模块（已装详情）/ 仅准备引导文件（重启引导）
Y        切换语言（中文 → English → Русский）
+        退出
```

触屏可用：点侧栏切页、点语言胶囊切换、点列表行选择/打开、点底部键位等同按键；重启确认框默认选中「取消」。

---

## 3.1.0 重点修复

1. **重启到 hekate 进入正版系统**：旧版未向 `bpc:ams` 发送 payload 就调用 `spsmShutdown`。现按 Atmosphère `reboot_to_payload` 顺序实现：校验机型（仅 Erista / Mariko）→ 读取 payload 到 0x24000 对齐缓冲（hekate 6.5.6 为 110268 字节）→ `bpc:ams` 65001 发送 → `spsmShutdown(true)`；失败时回退 `bpc` 关机并恢复 `sm` 服务，toast 显示错误码。每次覆盖前把旧 `reboot_payload.bin` / `hekate_ipl.ini` 备份为 `.bak`。
2. **联网 / 下载不可用**：旧版 JSON 解析不能处理带空格 / 转义 / `\uXXXX` 的 GitHub 响应。现新增无依赖 `ghjson` 解析器（含代理对转 UTF-8、API 错误 `message` 透出），网络层重写为直连 + 双镜像回退、12s 超时、重定向与 HTTP 状态检查、可读错误（DNS / 超时 / 403 限流）；下载写 `.part`，校验 Content-Length 后原子替换。
3. **安装 / 解压安全**：解压前检查每个路径（拒绝 `..`、绝对路径、盘符、`__MACOSX`、`._*`），限制单文件大小与条目数；覆盖前把旧文件备份到 `sdmc:/switch/PluginManager/backup/<插件key>/`；写入先 `.pmtmp` 再 rename；资产选择修正 DBI 等仓库误选 `latest.zip` 的问题。

---

## 安装

1. 获取 `PluginManager.nro`（Release 资产或自行编译）。
2. 拷到卡上：`sdmc:/switch/PluginManager.nro`。
3. 相册 → hbmenu → 运行；也可用 Atmosphère title override 从主界面启动。

备份目录：`sdmc:/switch/PluginManager/backup/`；崩溃报告导出：`sdmc:/switch/PluginManager/crash_<报告名>.txt`。

---

## 编译

### GitHub Actions（推荐）

`push` 到 `main` 或手动 `workflow_dispatch` 触发 `.github/workflows/build.yml`：容器 `devkitpro/devkita64:latest`，先跑宿主单测 `tools/net_test.cpp`（26 项断言），再 `make -j` 产出 `PluginManager.nro` 并上传 artifact `PluginManager-nro`。仓库需自动安装 `switch-curl` / `switch-mbedtls`。

### 本地 devkitPro

```bash
sudo dkp-pacman -S switch-dev switch-curl switch-mbedtls
export DEVKITPRO=/opt/devkitpro
./build.sh            # 或 make -j
# 宿主单测（任意 g++）
g++ -std=c++17 -Wall -Wextra -Isource tools/net_test.cpp source/ghjson.cpp -o /tmp/net_test && /tmp/net_test
```

改了 `source/strings.cpp` / `source/app.cpp` 中出现的汉字后需重新生成字库：

```bash
pip install pillow
python3 tools/gen_font.py     # 重新生成 source/font_data.cpp
```

---

## 维护插件数据库

全部数据在 `source/strings.cpp` 的 `kDb[]`，一条一个插件：

```cpp
{ "420000000000000B",                  // Title ID（工具类留空串）
  "sys-patch",                         // 显示名
  "1.6.3.0",                           // 兜底最新版本
  "2026-10-19",                        // 最新发布日期
  "https://github.com/Impeeza/sys-patch",
  { "中文简介", "English desc", "Русский" },
  KIND_SYSMOD,                         // KIND_SYSMOD / KIND_OVERLAY / KIND_TOOL
  1,                                   // 1 = 推荐必装
  0x4176E9, 0x284A96, 0x0E1430 },      // RGB24 图标色（仅蓝色系低饱和明度阶）
```

联网后最新版本由 GitHub Release 实时覆盖，`kDb` 中的版本仅作离线兜底。改完记得跑 `tools/gen_font.py`。

---

## 已实现 / 验证与已知限制

已验证：

- 宿主端单元测试：`net_test` 26/26 通过（JSON 空格 / 紧凑 / 混合空白 / 代理对 / 转义 / 错误 JSON / API message / `netCleanTag`）
- 宿主端整套 UI 渲染（libnx 桩）1280×720 截图 14 张，位于 `preview/`，中 / 英 / 俄界面无重叠、无截断
- GitHub Actions 实际编译产出 3.1.0 的 `PluginManager.nro`

已知限制 / 待真机验证：

- **重启到 hekate 与联网下载需在真机实测**（宿主无法模拟 `bpc:ams` / `spsm` 与真实网络）；若重启失败，界面会 toast 错误码
- **TLS 证书校验关闭**：Switch 无系统 CA 库，当前未内置根证书（3.2 评估）。请知悉中间人风险
- 下载 / 检查更新在主线程同步执行（applet 模式下内存吃紧，线程化列入 3.2）；大文件下载期间界面不响应按键
- 崩溃 `.bin` 仅做字符串抽取与模式匹配，不解析内部结构
- 版本号不做 NPDM 二进制解析，以「文件日期 + 40 天 < 数据库日期」作为可能过期的启发式提示
- 图形化回滚界面未做：旧文件备份在 `switch/PluginManager/backup/`，需手动拷回

---

## 目录

```
source/
  app.cpp                 UI 与业务逻辑（五页、热区、确认框、诊断、崩溃）
  net.h / net.cpp         网络层（GET 文本 / 下载 / 镜像回退 / 原子落盘）
  ghjson.h / ghjson.cpp   零依赖 JSON DOM 解析（GitHub Release）
  unzip.h / unzip.cpp     安全解压（路径校验 / 备份 / 单根目录剥离）
  strings.h / strings.cpp 三语文案 + 插件数据库（kDb）
  font.h / font.cpp       位图字体渲染（UTF-8、按词换行）
  font_data.cpp           自动生成的字库（勿手改）
tools/
  net_test.cpp            宿主单测（JSON / 版本标签）
  gen_font.py             从系统字体生成 font_data.cpp
docs/
  REVIEW-3.1.md           七角色评审汇总纪要（3.1.0 依据）
  reviews/                项目经理 / UI / 程序员 / 玩家 / NS 工程师 / 任天堂程序员 / 插件工程师原始评审
preview/                  1280×720 宿主渲染预览图（14 张）
.github/workflows/build.yml
Makefile / build.sh / icon.jpg
```