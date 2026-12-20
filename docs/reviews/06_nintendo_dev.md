# 评审 06：任天堂平台规范（HOS / applet / NACP / 目录）

范围：source/app.cpp、source/net.cpp、Makefile、.github/workflows/build.yml（只读，未改源码）。

## P0 阻断级

**P0-1 NACP 版本不符**
- 位置：Makefile:15-17，产物 `PluginManager.nro`。
- 依据：规范要求 NACP 携带标题/作者/版本，hbmenu 取自 NACP；当前 1.0.0 与标题 3.0 矛盾，作者为 `custom build`，亦未见 `nacptool` 生成步骤。
- 建议：显式生成 NACP，版本改 3.0.0，填真实作者与简体标题。
- 验收：解包 NACP 版本/作者/标题正确，hbmenu 一致。

**P0-2 bpc:ams 权限不足且未退出**
- 位置：app.cpp:1276-1277 `bpcInitialize()`/`bpcRebootSystem()`。
- 依据：相册 hbmenu 为 User 权限 applet，`bpc:ams` 属受限系统服务，通常不可访问；失败后未 `bpcExit()`；此前直写 `bootloader/hekate_ipl.ini`（1228-1259）易留半写配置。
- 建议：校验返回值，回退 `atmosphere/reboot_payload.bin` 方案，补齐退出，重启二次确认。
- 验收：无权限真机不报错、不泄漏句柄。

**P0-3 applet 内存与缓冲无上限**
- 位置：net.cpp:96、104-105；app.cpp:1709-1710；font_data.cpp 约 353KB。
- 依据：applet 内存池小，双缓冲≈7.3MB，叠加静态字体与 TLS/zlib 运行时，JSON 整包入串易 OOM。
- 建议：JSON 限 256KB，下载流式落盘；字体入 ROMFS 懒加载，必要时降单缓冲。
- 验收：在线操作内存平稳，大包不崩。

## P1 重要级

**P1-1 网络初始化失败回滚不完整**
- 位置：net.cpp:42-65。nifm/socket 成功后 `curl_global_init` 失败未逆序退出，`g_inited` 置位致不重试。
- 建议：逆序回滚，失败复位标志允许重试。
- 验收：断网恢复后可重新初始化。

**P1-2 写盘非原子，断电留残缺文件**
- 位置：app.cpp:268-275、678/683、1259；unzip.cpp:114。
- 依据：直覆目标，掉电、拔卡、休眠会留半截文件；引导配置损坏可影响后续启动。
- 建议：统一“写 `*.tmp` → fsync/fclose → rename”，旧版留 `.bak`，失败清半成品。
- 验收：中断后目标完整或保留旧版，无截断文件。

**P1-3 缺机型与固件校验**
- 位置：app.cpp:1694-1702。仅取固件版本，未调 `setsysGetProductModel`，初始化返回值未检。
- 建议：读机型/固件，不兼容机型禁用 hekate 引导与模块启停。
- 验收：非目标机型进入对应页面功能置灰并提示。

**P1-4 下载未校验写错误**
- 位置：net.cpp:154-165、198-216。仅看 curl/HTTP 码与 `now>0`，未查 `ferror/fclose`。
- 建议：文件错误与 `fclose` 返回值纳入成功判定。
- 验收：中途拔卡必走失败分支并清理半成品。

**P1-5 路径规范与临时残留**
- 位置：app.cpp:447/471/491/1230/654。
- 依据：`atmosphere/contents`、`switch/.overlays`、`switch/`、`bootloader/hekate_ipl.ini` 为标准目录；payload 候选含根目录非标准路径；`dl` 失败后残留。
- 建议：payload 仅查 `/bootloader/payloads/`，退出/失败清理 `dl` 临时文件。
- 验收：目录扫描准确，`dl` 无残留。

**P1-6 HTTPS 证书校验被关闭**
- 位置：net.cpp:109-110、194-195，`VERIFYPEER=0/VERIFYHOST=0`。
- 依据：关链校验存中间人篡改下载包风险。
- 建议：接入自带 CA 开启校验；确需关闭时 UI 显著提示。
- 验收：抓包篡改握手失败，安装包来源可验证。

**P1-7 退出清理与休眠处理不全**
- 位置：app.cpp:1717-1782。`hidInitializeTouchScreen` 等无配对退出；未处理睡眠/前台切换；退出前无 fsync。
- 建议：补齐退出配对，退出前冲刷缓存，监听 applet 状态以安全暂停/恢复下载。
- 验收：唤醒后状态一致，无句柄泄漏。

## P2 建议级

**P2-1 产物与 Release 命名不规范**
- 位置：build.yml:36-40。仅上传 artifact，未发 Release，NRO 不带版本。
- 建议：资产命名 `PluginManager-3.0.0.nro`，附 NACP/图标。
- 验收：Release 页可见带版本号 NRO 及元数据。

**P2-2 帧缓冲、字体与 JSON 健壮性**
- 位置：app.cpp:44-45、1709；font_data.cpp；net.cpp:21-40；app.cpp:1573。
- 建议：按分辨率适配缓冲，字体 ROMFS 懒加载；补全 JSON 转义/Unicode；flags 原子替换并校验目录。
- 验收：内存下降，转义 JSON 正确，flags 无中间态。
