#include "strings.h"
#include <stddef.h>

const char* const DB_DATE = "2026-12-20";

const DbEntry kDb[] = {
    // key(contents 目录 TID / 文件名), name, repo, 兜底最新版, 日期, 下载页, desc[zh,en,ru],
    // kind, essential, icon, color, asset_hint
    // 图标底色统一走 NEXUS 蓝系低饱和明度阶，不再使用彩虹高饱和色
    { "420000000000000B", "sys-patch", "Impeeza/sys-patch",
      "1.6.3.0", "2026-10-19", "https://github.com/Impeeza/sys-patch/releases",
      { "运行时签名补丁，让未签名自制程序能被系统加载。破解机必装。",
        "Runtime signature patches so unsigned homebrew can load. Required on CFW.",
        "Патчи подписи во время работы — без них homebrew не запускается." },
      KIND_SYS, 1, "SP", RGB24(19, 56, 133), "sys-patch" },

    { "420000000007E51A", "nx-ovlloader", "ppkantorski/nx-ovlloader",
      "2.0.4", "2026-11-28", "https://github.com/ppkantorski/nx-ovlloader/releases",
      { "Ultrahand/Tesla 覆盖菜单的加载器，没有它组合键唤不出任何覆盖菜单。",
        "Loader for Ultrahand/Tesla overlays. Without it the overlay key combo does nothing.",
        "Загрузчик оверлеев Ultrahand/Tesla — без него комбинация клавиш не работает." },
      KIND_SYS, 1, "OL", RGB24(23, 62, 128), "ovlloader" },

    { "ovlmenu.ovl", "Ultrahand Overlay", "ppkantorski/Ultrahand-Overlay",
      "2.6.5", "2026-12-06", "https://github.com/ppkantorski/Ultrahand-Overlay/releases",
      { "覆盖菜单本体：插件开关、超频、截图、包管理，Tesla 的现代替代品。",
        "The overlay menu itself: module toggles, overclock, screenshots, package manager.",
        "Само меню оверлея: модули, разгон, скриншоты, пакеты." },
      KIND_OVL, 1, "UH", RGB24(28, 66, 122), "ultrahand" },

    { "00FF0000636C6BFF", "sys-clk", "retronx-team/sys-clk",
      "2.0.2", "2026-11-29", "https://github.com/retronx-team/sys-clk/releases",
      { "按游戏设置 CPU/GPU/内存频率，省电或拉高性能，配合 sys-clk-overlay 使用。",
        "Per-game CPU/GPU/RAM clocks. Pairs with sys-clk-overlay.",
        "Частоты CPU/GPU/RAM для каждой игры, вместе с sys-clk-overlay." },
      KIND_SYS, 0, "CK", RGB24(21, 52, 112), "sys-clk" },

    { "010000000000bd00", "MissionControl", "ndeadly/MissionControl",
      "0.16.2", "2026-12-11", "https://github.com/ndeadly/MissionControl/releases",
      { "让 PS4/PS5、Xbox、Switch Pro 等第三方手柄原生连上 Switch。",
        "Use PS4/PS5, Xbox and other third-party controllers natively.",
        "Поддержка геймпадов PS4/PS5, Xbox и других." },
      KIND_SYS, 0, "MC", RGB24(32, 72, 138), "missioncontrol" },

    { "Status-Monitor-Overlay.ovl", "Status Monitor", "masagrator/Status-Monitor-Overlay",
      "1.4.1", "2026-05-19", "https://github.com/masagrator/Status-Monitor-Overlay/releases",
      { "实时显示帧率、温度、频率、电量，排查掉帧和过热的第一工具。",
        "Real-time FPS, temperature, clocks and battery — first tool for stutter/heat.",
        "FPS, температура, частоты и батарея в реальном времени." },
      KIND_OVL, 0, "SM", RGB24(24, 58, 120), "status-monitor" },

    { "ReverseNX-RT.ovl", "ReverseNX-RT", "masagrator/ReverseNX-RT",
      "2.2.1", "2025-11-15", "https://github.com/masagrator/ReverseNX-RT/releases",
      { "运行时切换掌机/主机模式，让掌机跑主机画质或反之。",
        "Switch handheld/docked mode at runtime.",
        "Переключение режима портативка/док на ходу." },
      KIND_OVL, 0, "RX", RGB24(30, 70, 126), "reversenx" },

    { "420000000000000E", "sys-ftpd", "cathery/sys-ftpd",
      "3.1.0", "2024-11-17", "https://github.com/cathery/sys-ftpd/releases",
      { "后台 FTP 服务，开机自动启动，电脑可直接传文件，不用拔卡。",
        "Background FTP server, auto-starts, transfer files without removing the SD.",
        "Фоновый FTP-сервер: передача файлов без извлечения карты." },
      KIND_SYS, 0, "FT", RGB24(20, 50, 104), "sys-ftpd" },

    { "ftpd.nro", "ftpd", "mtheall/ftpd",
      "3.2.1", "2024-11-17", "https://github.com/mtheall/ftpd/releases",
      { "手动启动的 FTP 客户端工具，功能简单但稳。",
        "Manual FTP server app, simple but stable.",
        "Ручной FTP-сервер, простой и надёжный." },
      KIND_TOOL, 0, "ftp", RGB24(26, 64, 132), "ftpd" },

    { "DBI.nro", "DBI", "rashevskyv/dbi",
      "800", "2026-11-20", "https://github.com/rashevskyv/dbi/releases",
      { "装 NSP/XCI、MTP 连电脑、清理重复文件，装机必备工具。",
        "Install NSP/XCI, MTP to PC, dedupe files. Essential installer tool.",
        "Установка NSP/XCI, MTP к ПК, очистка дублей." },
      KIND_TOOL, 1, "DB", RGB24(18, 46, 96), "dbi" },

    { "JKSV.nro", "JKSV", "J-D-K/JKSV",
      "2026-12-19", "2026-12-19", "https://github.com/J-D-K/JKSV/releases",
      { "存档备份与还原，支持批量导出到 SD 卡。",
        "Save backup and restore, batch export to SD.",
        "Резервные копии сохранений и восстановление." },
      KIND_TOOL, 0, "JK", RGB24(34, 74, 134), "jksv" },

    { "ovlSysmodules.ovl", "ovlSysmodules", "Impeeza/ovlSysmodules",
      "2.0", "2025-09-01", "https://github.com/Impeeza/ovlSysmodules/releases",
      { "在覆盖菜单里直接开关系统模块（sys-clk、MissionControl 等）。",
        "Toggle system modules from the overlay.",
        "Включение системных модулей из оверлея." },
      KIND_OVL, 0, "OS", RGB24(22, 56, 116), "sysmodules" },

    { "6900000000000420", "fs-patch", "",
      "1.0.0", "2026-04-05", "",
      { "文件系统补丁，部分自制程序读卡需要；旧机型一般可关。",
        "Filesystem patches, needed by some homebrew on older units.",
        "Патчи файловой системы для части homebrew." },
      KIND_SYS, 0, "FP", RGB24(27, 60, 108), "fs-patch" },
};

const int kDbCount = (int)(sizeof(kDb) / sizeof(kDb[0]));

const char* const SZ[S_COUNT][LNG_COUNT] = {
    /* S_APP */        { "插件管家", "Plugin Manager", "Менеджер плагинов" },
    /* S_SUB */        { "插件 · 覆盖菜单 · 重启引导 · 诊断", "Plugins · Overlays · Boot · Diag", "Плагины · Оверлеи · Загрузка · Диаг." },

    /* S_T_INST */     { "已安装", "Installed", "Установл." },
    /* S_T_REC */      { "推荐", "Recommend", "Рекоменд." },
    /* S_T_BOOT */     { "重启引导", "Boot", "Загрузка" },
    /* S_T_DIAG */     { "诊断", "Diag", "Диагн." },
    /* S_T_ABOUT */    { "关于", "About", "О программе" },

    /* S_KIND_SYS */   { "模块", "SYS", "SYS" },
    /* S_KIND_OVL */   { "覆盖", "OVL", "OVL" },
    /* S_KIND_TOOL */  { "工具", "APP", "APP" },

    /* S_ON */         { "已启用", "enabled", "включён" },
    /* S_OFF */        { "已停用", "disabled", "выключен" },
    /* S_STATUS */     { "状态", "Status", "Статус" },
    /* S_ON_OFF */     { "启用/停用", "on/off", "вкл/выкл" },

    /* S_LOCAL */      { "本地", "local", "локально" },
    /* S_LATEST */     { "最新", "latest", "последняя" },
    /* S_RELEASE */    { "发布", "released", "выпущено" },

    /* S_UPTODATE */   { "已是最新", "up to date", "актуально" },
    /* S_UPDATE */     { "可升级", "update available", "доступно обновление" },
    /* S_UNKNOWN */    { "版本未知", "version unknown", "версия неизвестна" },

    /* S_INSTALLED */  { "已安装", "installed", "установлено" },
    /* S_NOTINST */    { "未安装", "not installed", "не установлено" },
    /* S_INSTALL */    { "安装", "install", "установить" },

    /* S_EMPTY */      { "这一页是空的", "Nothing here yet", "Здесь пока пусто" },
    /* S_HINT_MAIN */  { "←→ 页签  ↑↓ 选择  A 详情/进入  X 检查更新  Y 语言  + 退出",
                         "←→ tabs  ↑↓ select  A open  X check updates  Y language  + exit",
                         "←→ вкладки  ↑↓ выбор  A открыть  X обновления  Y язык  + выход" },
    /* S_HELP_KEYS */  { "B 返回", "B back", "B назад" },

    /* S_CHECKING */   { "正在检查更新", "Checking updates", "Проверка обновлений" },
    /* S_DONE */       { "检查完成", "Check finished", "Проверка завершена" },
    /* S_NETFAIL */    { "联网失败，请检查 Wi-Fi 后重试", "Network failed, check Wi-Fi", "Нет сети, проверьте Wi-Fi" },
    /* S_NOENTRY */    { "该插件没有配置仓库地址", "No repository configured", "Репозиторий не указан" },

    /* S_ESSENTIAL */  { "推荐必装", "essential", "обязательно" },

    /* S_DOWNLOADING */{ "正在下载", "Downloading", "Загрузка" },
    /* S_INSTALLING */ { "正在安装", "Installing", "Установка" },
    /* S_INSTALL_OK */ { "安装完成，重启后生效；旧文件已自动备份", "Installed. Reboot to apply; old files backed up.", "Установлено. Перезагрузите; старые файлы сохранены в backup." },
    /* S_INSTALL_FAIL */{ "安装失败", "Install failed", "Ошибка установки" },
    /* S_NOASSET */    { "该仓库没有可安装的 release 文件", "No installable asset in release", "В релизе нет подходящего файла" },
    /* S_INSTALL_DESC */{ "按 A 下载该插件最新 release 并解压到 SD 卡根目录；被覆盖的旧文件会自动备份到 switch/PluginManager/backup/。系统模块安装后需重启才会生效。",
                         "Press A to download the latest release and extract it to the SD root. Overwritten files are backed up to switch/PluginManager/backup/. Sysmodules need a reboot.",
                         "Нажмите A: скачать релиз и распаковать в корень SD. Заменённые файлы сохраняются в switch/PluginManager/backup/. Модулям нужна перезагрузка." },

    /* S_TOGGLED_ON */ { "模块已启用，重启后生效", "Module enabled, reboot to apply", "Модуль включён, перезагрузите" },
    /* S_TOGGLED_OFF */{ "模块已停用，重启后生效", "Module disabled, reboot to apply", "Модуль отключён, перезагрузите" },
    /* S_REBOOT_NEEDED */{ "（重启后生效）", "(reboot to apply)", "(перезагрузите)" },

    /* S_EXPORTED */   { "报告摘要已导出到 switch/PluginManager/", "Report exported to switch/PluginManager/", "Отчёт сохранён в switch/PluginManager/" },
    /* S_EXPORT_FAIL */{ "导出失败", "Export failed", "Ошибка сохранения" },
    /* S_CRASH_EMPTY */{ "没有找到崩溃报告", "No crash reports found", "Отчёты о крашах не найдены" },
    /* S_CRASH_TID */  { "故障模块", "Faulting title", "Сбойный модуль" },
    /* S_ADVICE */     { "排查建议", "What to do", "Что делать" },

    /* S_ADV_ABORT */  { "std::abort (0xFFE) 多为某个系统模块主动终止：先停用全部系统模块再逐个开回来，能定位到具体那个。",
                         "std::abort (0xFFE) usually means a sysmodule aborted: disable all sysmodules, re-enable one by one.",
                         "std::abort (0xFFE) обычно означает сбой системного модуля: отключайте по одному." },
    /* S_ADV_DATAABORT */{ "Data Abort 一般是内存读写异常：检查超频设置、金手指代码，或该游戏/插件的版本是否匹配当前固件。",
                         "Data Abort is a memory access fault: check overclock settings, cheats, or version mismatch.",
                         "Data Abort — ошибка доступа к памяти: проверьте разгон, читы, версии." },
    /* S_ADV_TID */    { "先卸掉该 Title ID 对应的插件/游戏再进系统；能进说明是它。",
                         "Remove the plugin/game with that Title ID first; if it boots, that was it.",
                         "Удалите плагин/игру с этим Title ID и проверьте загрузку." },
    /* S_ADV_GENERIC */{ "导出这份报告，按 Title ID 搜索 GitHub Issues 或 GBAtemp，多数情况已有结论。",
                         "Export this report and search the Title ID on GitHub Issues or GBAtemp.",
                         "Сохраните отчёт и поищите Title ID на GitHub Issues или GBAtemp." },

    /* S_RB_TITLE */   { "重启到 hekate（U 盘模式入口）", "Reboot to hekate (USB drive entry)", "Перезагрузка в hekate (USB-диск)" },
    /* S_RB_HINT */    { "每次都会先备份旧文件，再覆盖写入 /atmosphere/reboot_payload.bin，并设 bootwait=15。重启后停在 hekate 菜单，可直接进 Tools → USB Mass Storage。不会改动游戏和存档。",
                         "Each run backs up the old file, rewrites /atmosphere/reboot_payload.bin and sets bootwait=15. Reboot lands in hekate's menu, ready for Tools → USB Mass Storage. Games and saves are untouched.",
                         "Каждый раз старый файл сохраняется в .bak, затем перезаписывается /atmosphere/reboot_payload.bin и ставится bootwait=15. Перезагрузка попадёт в меню hekate. Игры и сохранения не затрагиваются." },
    /* S_RB_OK */      { "引导文件已就绪", "payload ready", "payload готов" },
    /* S_RB_MISS */    { "没找到 hekate 引导文件：把 hekate_*.bin 或 payload.bin 放到 SD 卡根目录",
                         "No hekate payload found: put hekate_*.bin or payload.bin at SD root",
                         "Не найден payload: положите hekate_*.bin в корень SD" },
    /* S_RB_NONE */    { "引导文件缺失", "payload missing", "нет payload" },
    /* S_RB_ACTION */  { "重启到 hekate", "Reboot to hekate", "Перезагрузить в hekate" },
    /* S_RB_SRC */     { "引导文件", "payload", "payload" },
    /* S_RB_PREP */    { "仅准备不重启", "prepare only, no reboot", "только подготовить" },
    /* S_RB_UMS */     { "进 hekate 后：Tools → USB Mass Storage → 选 SD 卡，电脑上就会出现盘符，可直接拷贝文件。",
                         "In hekate: Tools → USB Mass Storage → pick SD; it mounts as a normal drive on PC.",
                         "В hekate: Tools → USB Mass Storage → SD; диск появится на ПК." },

    /* S_ABOUT */      { "插件管家 3.1.0 · 纯 libnx 自制程序，无第三方 UI 依赖。版本信息来自各项目 GitHub Release；联网支持镜像回退，下载使用临时文件原子落盘，覆盖安装前自动备份旧文件。按 Y 切换中 / 英 / 俄。",
                         "Plugin Manager 3.1.0 · pure libnx homebrew, no UI framework. Versions come from GitHub Releases with mirror fallback; downloads are atomic and overwritten files are backed up. Press Y for 中文 / EN / RU.",
                         "Менеджер плагинов 3.1.0 · homebrew на чистом libnx. Версии из GitHub Releases с зеркалами; загрузка атомарная, старые файлы сохраняются в backup. Y — язык." },
    /* S_HELP */       { "覆盖菜单唤不出：确认 nx-ovlloader 已启用；Ultrahand 组合键是 L + ↓ + R（长按约 1 秒）。",
                         "Overlay not opening: make sure nx-ovlloader is enabled; Ultrahand combo is L + Down + R.",
                         "Оверлей не открывается: включите nx-ovlloader; комбинация L + вниз + R." },

    /* S_FW */         { "系统", "FW", "FW" },
    /* S_PLUGINS */    { "已装", "installed", "установлено" },
    /* S_DBDATE */     { "版本库更新", "db updated", "база обновлена" },
    /* S_TOUCH */      { "支持触屏：点侧栏切页，点列表项看详情，点底部键位等于按对应按键。", "Touch: tap sidebar, rows, or footer buttons.", "Сенсор: нажимайте на панель, строки и кнопки внизу." },
    /* S_BACK */       { "返回", "back", "назад" },
    /* S_VERDICT */    { "结论", "Verdict", "Итог" },
    /* S_LOCAL_VER */  { "本地版本", "local", "локально" },
    /* S_LATEST_VER */ { "最新版本", "latest", "последняя" },

    /* S_DIAG_SCANNING */{ "正在扫描 SD 卡…", "Scanning SD card…", "Сканирование SD…" },
    /* S_DIAG_RESCAN */{ "重新扫描", "rescan", "пересканировать" },
    /* S_LEVEL_OK */   { "正常", "OK", "норма" },
    /* S_LEVEL_WARN */ { "注意", "warn", "внимание" },
    /* S_LEVEL_BAD */  { "异常", "bad", "ошибка" },
    /* S_D_PKG */      { "大气层主包", "Atmosphere core", "Ядро Atmosphere" },
    /* S_D_FUSEE */    { "fusee.bin 注入", "fusee.bin payload", "payload fusee.bin" },
    /* S_D_HBL */      { "hbl.nsp / hbmenu", "hbl.nsp / hbmenu", "hbl.nsp / hbmenu" },
    /* S_D_PATCH */    { "exefs_patches 补丁", "exefs_patches", "exefs_patches" },
    /* S_D_MODS */     { "系统模块", "Sysmodules", "Системные модули" },
    /* S_D_NCA */      { "游戏内容 NCA", "Game content NCA", "NCA контента игр" },
    /* S_D_FREE */     { "SD 剩余空间", "SD free space", "Свободно на SD" },
    /* S_D_DNS */      { "DNS 拦截规则", "DNS block rules", "Правила DNS" },
    /* S_D_CRASH */    { "崩溃报告", "Crash reports", "Отчёты о крашах" },
    /* S_D_ERR */      { "错误码对照表", "Error code table", "Таблица кодов ошибок" },

    /* S_A_FUSEE */    { "fusee.bin 与 package3 不是同一批：从同一个 Atmosphère 包重新复制 bootloader/payloads/fusee.bin。",
                         "fusee.bin and package3 are from different builds: copy fusee.bin from the same Atmosphere package.",
                         "fusee.bin и package3 из разных сборок: скопируйте fusee.bin из того же пакета Atmosphere." },
    /* S_A_HBL */      { "hbl.nsp / hbmenu.nro 比主包旧：用同一版 Atmosphère 完整包覆盖 atmosphere/ 换掉 hbl.nsp，再把 hbmenu.nro 换成 3.6.1。旧 hbl 配新系统会报 2145-0001、2016-1601。",
                         "hbl.nsp / hbmenu.nro are older than package3: overwrite atmosphere/ with the matching Atmosphere package (replaces hbl.nsp) and update hbmenu.nro to 3.6.1.",
                         "hbl.nsp / hbmenu.nro старее package3: перезапишите atmosphere/ тем же пакетом Atmosphere и обновите hbmenu.nro." },
    /* S_A_PATCH */    { "签名补丁与主包不同代：换与当前固件匹配的 sigpatches，整体替换 atmosphere/exefs_patches（先备份旧目录）。",
                         "Sig patches mismatch: replace atmosphere/exefs_patches with sigpatches for the current firmware (back up first).",
                         "Патчи подписи не подходят: замените atmosphere/exefs_patches на sigpatches для текущей прошивки." },
    /* S_A_NCA */      { "发现 0 字节 NCA（拷贝中断）：用 DBI MTP 重传完整文件；若桌面仍报数据损坏，进 Daybreak 用同版本固件「保留数据」重装。",
                         "Zero-byte NCA found: re-copy the file via DBI MTP; if the home menu still complains, reinstall the same firmware in Daybreak keeping data.",
                         "Найден NCA нулевого размера: перекопируйте через DBI MTP; при ошибке — переустановите прошивку в Daybreak с сохранением данных." },
    /* S_A_FREE */     { "剩余空间不足 2GB：用 DBI 清理未使用内容，或删掉不再玩的游戏，给虚拟系统与更新留余量。",
                         "Less than 2GB free: clean unused content with DBI or delete games you no longer play.",
                         "Меньше 2 ГБ свободно: очистите данные через DBI или удалите ненужные игры." },
    /* S_A_ERRTABLE */ { "按错误码对照表找到上报程序，再按顺序换组件：① Atmosphère 完整包 ② hbmenu ③ sigpatches ④ Daybreak 保留数据重装。",
                         "Match the code to its reporter, then fix in order: Atmosphere package → hbmenu → sigpatches → Daybreak reinstall.",
                         "Определите программу по коду, затем по порядку: Atmosphere → hbmenu → sigpatches → Daybreak." },
    /* S_ERRTABLE_TXT */{ "4 类错误含义与处理：\n"
                         "2016-1601 / 2010-0610 qlaunch：桌面报「软件数据已损坏」，点游戏时出现。\n"
                         "2145-0001 AbortFlag hbl (01006bd001e06000)：自制程序菜单自身崩溃。\n"
                         "2162-0004 qlaunch：桌面 UI 崩溃。\n"
                         "2123-0011 nim：联网查询模块报错。\n"
                         "根因：CFW 组件版本混杂，不是游戏文件丢失。\n"
                         "处理顺序：\n"
                         "1) Atmosphère 完整包覆盖 atmosphere/（含 hbl.nsp、fusee.bin）\n"
                         "2) hbmenu.nro 换 3.6.1\n"
                         "3) 换对应固件的 sigpatches（exefs_patches）\n"
                         "4) 仍报 2016-1601：Daybreak 同版本固件 + 保留数据重装",
                         "Four error families:\n"
                         "2016-1601 / 2010-0610 qlaunch: home menu says data is corrupted when launching a game.\n"
                         "2145-0001 AbortFlag hbl (01006bd001e06000): homebrew menu itself aborts.\n"
                         "2162-0004 qlaunch: home menu UI crash.\n"
                         "2123-0011 nim: network module error.\n"
                         "Root cause: mixed CFW component versions, not lost games.\n"
                         "Fix in order:\n"
                         "1) Overwrite atmosphere/ with a full Atmosphere package\n"
                         "2) Update hbmenu.nro to 3.6.1\n"
                         "3) Replace exefs_patches with matching sigpatches\n"
                         "4) Still 2016-1601: reinstall same firmware in Daybreak keeping data",
                         "Четыре типа ошибок:\n"
                         "2016-1601 / 2010-0610 qlaunch: меню пишет «данные повреждены».\n"
                         "2145-0001 AbortFlag hbl (01006bd001e06000): сбой меню homebrew.\n"
                         "2162-0004 qlaunch: сбой UI меню.\n"
                         "2123-0011 nim: ошибка сетевого модуля.\n"
                         "Причина: разные версии компонентов CFW.\n"
                         "Порядок исправления:\n"
                         "1) Перезаписать atmosphere/ полным пакетом Atmosphere\n"
                         "2) Обновить hbmenu.nro до 3.6.1\n"
                         "3) Заменить exefs_patches подходящими sigpatches\n"
                         "4) Если 2016-1601 осталась: переустановить прошивку в Daybreak с данными" },

    /* S_RB_BADPAYLOAD */{ "引导文件超过 147456 字节或为空，已回退 bootloader/update.bin 也未找到可用文件",
                         "Payload is over 147456 bytes or empty; bootloader/update.bin fallback also invalid",
                         "Payload больше 147456 байт или пуст; резервный bootloader/update.bin тоже не подходит" },
    /* S_RB_PREPARED */{ "引导文件已更新并备份旧版（未重启）", "Payload updated and old file backed up (no reboot)", "Payload обновлён, старый файл в .bak (без перезагрузки)" },
    /* S_RB_PREP_FAIL */{ "准备引导文件失败", "Prepare payload failed", "Ошибка подготовки payload" },
    /* S_RB_REBOOTING */{ "正在重启到 hekate", "Rebooting to hekate", "Перезагрузка в hekate" },
    /* S_RB_FAIL */    { "重启到 hekate 失败", "Reboot to hekate failed", "Ошибка перезагрузки в hekate" },
    /* S_RB_CONFIRM_TITLE */{ "确认重启到 hekate？", "Reboot to hekate?", "Перезагрузить в hekate?" },
    /* S_RB_CONFIRM_BODY */{ "会先备份并覆盖引导文件，然后重启。游戏和存档不会被动到。",
                         "The payload will be backed up and rewritten, then the console reboots. Games and saves are untouched.",
                         "Payload будет сохранён и перезаписан, затем перезагрузка. Игры и сохранения не затрагиваются." },
    /* S_RB_CONFIRM_YES */{ "重启", "Reboot", "Перезагрузить" },
    /* S_RB_CONFIRM_NO */{ "取消", "Cancel", "Отмена" },
    /* S_RB_TARGET */  { "写入目标", "target", "цель" },
    /* S_CRASH_VIEW */ { "查看崩溃报告", "view crash report", "открыть отчёт" },
    /* S_CRASH_MORE */ { "←→ 切换报告", "←→ switch report", "←→ сменить отчёт" },
    /* S_FAIL */       { "失败", "failed", "ошибок" },
    /* S_BAK_NOTE */   { "旧文件备份在 switch/PluginManager/backup/", "Old files backed up in switch/PluginManager/backup/", "Старые файлы в switch/PluginManager/backup/" },
    /* S_EMPTY_HINT */ { "到「推荐」页按 A 查看并安装必装组件", "Open the Recommend tab and press A to install essentials", "Откройте «Рекоменд.» и установите обязательные компоненты" },
    /* S_RB_MODEL */   { "该机型不支持重启到 payload（仅 Erista / Mariko）", "This model cannot reboot to payload (Erista / Mariko only)", "Эта модель не поддерживает перезагрузку в payload" },
    /* S_LEVEL_INFO */ { "参考", "info", "справка" },
    /* S_HINT_BOOT */  { "A 重启到 hekate  X 仅准备不重启  Y 语言  + 退出",
                         "A reboot to hekate  X prepare only  Y language  + exit",
                         "A перезагрузка в hekate  X только подготовить  Y язык  + выход" },
    /* S_HINT_DIAG */  { "←→ 页签  ↑↓ 选择  A 详情  X 重新扫描  Y 语言  + 退出",
                         "←→ tabs  ↑↓ select  A open  X rescan  Y language  + exit",
                         "←→ вкладки  ↑↓ выбор  A открыть  X пересканировать  Y язык  + выход" },
    /* S_HINT_ABOUT */ { "←→ 页签  Y 语言  + 退出",
                         "←→ tabs  Y language  + exit",
                         "←→ вкладки  Y язык  + выход" },
};

static_assert((int)S_COUNT == 110, "SZ enum count changed: update strings.cpp");
static_assert(sizeof(SZ) / sizeof(SZ[0]) == (size_t)S_COUNT, "SZ rows != S_COUNT");
static_assert(sizeof(kDb) / sizeof(kDb[0]) == 13, "kDb count changed");