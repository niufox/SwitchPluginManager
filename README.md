# Plugin Manager（Switch 插件管理器）

一个纯 libnx 编写的 Switch 自制应用：把卡上的 sysmodule / overlay / 工具集中管理起来，按内置数据库判断版本新旧、给出推荐，并解析 Atmosphère 的崩溃报告告诉你该查谁。

- 语言：中文 / English / Русский，运行中按 `Y` 实时切换
- 依赖：只有 libnx（无 libcurl、无 romfs、无外部字体文件）
- 界面：自绘 1280×720 帧缓冲，内置位图字库（CJK + 西里尔 + 拉丁）

---

## 四个页面

| 页面 | 内容 |
|---|---|
| **已装插件** | 扫描 `sdmc:/atmosphere/contents/*`，读 `toolbox.json` 拿名称与 Title ID，显示启用状态（有无 `flags/boot2.flag`）、`exefs.nsp` 大小与文件日期；命中数据库时显示“最新版本 / 按文件日期推断是否可能过期” |
| **推荐** | 内置数据库清单，按类别（sysmodule / overlay / tool）列出最新版本、发布日期、官方地址、已装未装标记。蓝字为“推荐必装” |
| **崩溃分析** | 扫描 `atmosphere/fatal_errors`、`fatal_reports`、`crash_reports`，按时间倒序；选中后自动抽取报告里的可读字符串、识别 Title ID、匹配已知 panic 类型（`std::abort 0xFFE`、`Data Abort`）给出排查建议，并把结果导出成 txt |
| **关于** | 版本、用途、数据来源、语言说明 |

### 按键

```
← →      切换页面
↑ ↓      移动选择
A        打开详情（崩溃页会同时导出 txt 到 switch/PluginManager/）
B        返回
Y        切换语言（中文 → English → Русский）
+        退出
```

---

## 安装

1. 编译出 `PluginManager.nro`（见下）。
2. 拷到卡上：`sdmc:/switch/PluginManager.nro`。
3. 相册 → hbmenu → 运行。用 Atmosphère 的 title override 也能从主界面直接启动。

导出的崩溃摘要会写到 `sdmc:/switch/PluginManager/crash_<报告名>.txt`，里面带一条 GitHub 搜索链接，拷到电脑上一搜就有对应 issue。

---

## 编译

需要 devkitPro + devkitA64 + libnx。

```bash
# 1) 装 devkitPro（macOS/Linux）
sudo dkp-pacman -Syu
sudo dkp-pacman -S switch-dev

# 2) 编译
export DEVKITPRO=/opt/devkitpro
./build.sh          # 产物：PluginManager.nro
```

Windows 用 devkitPro 安装器勾选 Switch development，然后在 MSYS2 里 `make`。

改了文案（`source/strings.cpp` / `source/app.cpp`）之后要重新生成字库，否则新出现的汉字不会被渲染：

```bash
pip install pillow
python3 tools/gen_font.py     # 重新生成 source/font_data.cpp
```

`build.sh` 支持 `REGEN_FONT=1 ./build.sh` 一步完成。

---

## 维护插件数据库

全部数据在 `source/strings.cpp` 的 `kDb[]` 里，一条一个插件：

```cpp
{ "420000000000000B",                  // Title ID（工具类留空串）
  "sys-patch",                         // 显示名
  "1.6.3.0",                           // 最新版本
  "2026-10-19",                        // 最新发布日期
  "https://github.com/Impeeza/sys-patch",
  { "中文简介", "English desc", "Русский" },
  KIND_SYSMOD,                         // KIND_SYSMOD / KIND_OVERLAY / KIND_TOOL
  1 },                                 // 1 = 推荐必装
```

改完记得跑一次 `tools/gen_font.py`（俄文/中文新字要进字库）。

判断“可能过期”的规则：`exefs.nsp` 的文件日期 + 40 天 < 数据库发布日期。这是启发式判断——文件日期来自解压时保留的时间戳，所以只作提示，不作断言。

---

## 已验证 / 未验证

已经验证（在 macOS 上跑过主机端测试）：

- `font.cpp` + 生成的字库可独立编译运行，中文/俄文/拉丁都能正确渲染、换行、测宽
- 全部文案共 34143 个字符，字库里 **0 缺失**
- `app.cpp` 用 libnx 桩头文件做过 `-fsyntax-only` 全量语法检查，无错误

未验证：

- **尚未用 devkitA64 真正链接成 `.nro`**（本机没有 devkitPro 且无 sudo）。首次 `make` 若有报错，多半集中在 libnx 头文件路径或 `framebuffer*` 的签名上，把报错发过来我改。

---

## 已知限制

- **不联网。** Switch 端不做 HTTP，插件版本对照靠内置数据库；崩溃报告的“查资料”方式是导出 txt + 搜索链接。
- 数据库是编译期固化的，更新要重新编译（这是刻意的：避免运行时依赖和 TLS 复杂度）。
- 崩溃报告 `.bin` 是 Atmosphère 的私有序列化格式，这里只做字符串抽取和模式匹配，不解析结构。
- 版本号不做二进制解析（多数 sysmodule 的 NPDM 版本字段是 0.0.0），改用“文件日期 vs 数据库日期”推断。

---

## 目录

```
source/
  font.h / font.cpp      位图字体渲染（UTF-8 解码、测宽、换行）
  font_data.cpp          自动生成的字库（勿手改）
  strings.h / strings.cpp 三语文案 + 插件数据库
  app.cpp                界面与逻辑（扫描、崩溃解析、绘制、按键）
tools/
  gen_font.py            从系统 CJK 字体生成 font_data.cpp
  host_test.cpp          主机端字体冒烟测试
Makefile                 标准 libnx 模板
build.sh                 一键构建
icon.jpg                 应用图标
```

---

## 编译路线（国内网络实测）

`pkg.devkitpro.org` 的每个包（含 keyring、数据库、源码包）在国内直连一律返回 **403 Cloudflare 拦截**，清华 / 中科大 / 阿里 / 上交 / 南大 / 北外镜像都没有 devkitPro 同步。所以“本地装 devkitPro”这条路必须有代理，否则一定卡在 `dkp-pacman -Syu`。

### 路线 A：GitHub Actions（推荐，本地零依赖）

不需要在自己电脑装任何东西，用 GitHub 的海外机器编译。

1. 建一个空仓库（Private 也可以）。
2. 把本工程整个文件夹拖进网页上传，或本地：

   ```bash
   cd SwitchPluginManager
   git init && git add . && git commit -m "init"
   git branch -M main
   git remote add origin https://github.com/<你的账号>/<仓库名>.git
   git push -u origin main
   ```

3. 进仓库 → **Actions** → `build-nro` → 等 2～4 分钟。
4. 打开这次运行 → 页面底部 **Artifacts** → 下载 `PluginManager-nro.zip`，里面就是 `PluginManager.nro`。

工作流已内含（`.github/workflows/build.yml`），用的是官方镜像 `devkitpro/devkita64`，不需要再配任何密钥。

### 路线 B：本地装 devkitPro（需要代理）

```bash
# 1) 装 pacman（安装包已放在桌面：devkitpro-pacman-installer.pkg，双击即可）
sudo installer -pkg ~/Desktop/devkitpro-pacman-installer.pkg -target /

# 2) 关键：让 pacman 走代理，否则 403
export https_proxy=http://127.0.0.1:7890
export http_proxy=http://127.0.0.1:7890

# 3) 拉包
sudo -E /opt/devkitpro/pacman/bin/pacman -Syu
sudo -E /opt/devkitpro/pacman/bin/pacman -S switch-dev

# 4) 编译
export DEVKITPRO=/opt/devkitpro
./build.sh
```

Apple Silicon 若报 `bad CPU type`，先 `softwareupdate --install-rosetta`。

### 路线 C：Windows 那台

devkitPro 安装器勾选 “Switch development”，然后在 MSYS2 里进工程目录执行 `make -j8`。同样受 403 影响，需要代理。

### 编完怎么装

```bash
# 卡挂载在 /Volumes/SWITCH SD
cp PluginManager.nro "/Volumes/SWITCH SD/switch/"
```

Switch 上：相册 → hbmenu → Plugin Manager。
