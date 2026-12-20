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
    /* S_HINT_MAIN */{ "L/R 切换标签页   ↑/↓ 切换条目   A 进入   X 检查更新",
                         "L/R switch tabs   ↑/↓ move selection   A open   X check updates",
                         "L/R вкладки   ↑/↓ выбор   A открыть   X проверка обновлений" },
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
    /* S_INSTALL_DESC */{ "按 A 在后台下载该插件最新 release，完成后弹窗确认安装；解压前会把旧文件备份到 switch/PluginManager/backup/。系统模块安装后需重启生效。",
                         "Press A to download the latest release in the background, then confirm install in the popup. Old files are backed up to switch/PluginManager/backup/. Sysmodules need a reboot.",
                         "A — фоновая загрузка последнего релиза, затем подтвердите установку во всплывающем окне. Старые файлы копируются в switch/PluginManager/backup/. Модулям нужна перезагрузка." },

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

    /* S_ABOUT */      { "插件管家 3.2.0 · 纯 libnx 自制程序，无第三方 UI 依赖。版本信息来自各项目 GitHub Release；支持后台下载、完成提醒、多镜像自动回退与缓存重装，覆盖安装前自动备份旧文件。按 Y 切换中 / 英 / 俄。",
                         "Plugin Manager 3.2.0 · pure libnx homebrew, no third-party UI. Versions come from GitHub Release; supports background downloads, install prompt, auto mirror fallback and cached reinstall; old files are backed up before overwrite. Press Y for 中文 / EN / RU.",
                         "Менеджер плагинов 3.2.0 · homebrew на чистом libnx без сторонних UI. Версии из GitHub Release; есть фоновая загрузка, запрос на установку, автоповтор через зеркала и установка из кэша; старые файлы сохраняются в backup. Y — язык." },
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
    /* S_A_PATCH */{ "旧补丁或目录缺失：已装 sys-patch 时可按 X 一键停用旧 exefs_patches 目录（移到备份区）；否则请自行在 GitHub 搜索 sigpatches（注意确认来源，本应用不内置第三方补丁源）。",
                         "Old/missing patches: with sys-patch installed press X to disable the old exefs_patches folder (moved to backup); otherwise search GitHub for sigpatches (verify the source yourself; no third-party patch source is bundled).",
                         "Старые/отсутствующие патчи: при установленном sys-patch нажмите X, чтобы отключить старый каталог exefs_patches (перенос в backup); иначе поищите sigpatches на GitHub (проверяйте источник)." },
    /* S_A_NCA */{ "发现 0 字节 NCA：多为拷贝中断或文件系统损坏。请列出受影响文件，连电脑删除后重新拷贝，或用 DBI 重装该游戏；也可先按 X 清理下载缓存腾出空间。",
                         "Zero-byte NCA found: usually an interrupted copy or filesystem issue. Note the affected files, delete them from a PC and re-copy, or reinstall the game with DBI; press X to clear download leftovers first.",
                         "Найдены NCA нулевого размера: обычно прерванное копирование. Удалите файлы с ПК и скопируйте заново или переустановите игру через DBI; X — очистить временные файлы." },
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
    /* S_HINT_BOOT */{ "A 重启到 hekate   X 仅准备不重启   Y 语言",
                         "A reboot to hekate   X prepare only   Y language",
                         "A перезагрузка в hekate   X только подготовить   Y язык" },
    /* S_HINT_DIAG */{ "L/R 标签页   ↑/↓ 条目   A 详情   X 重新扫描   Y 导出 fix.txt",
                         "L/R tabs   ↑/↓ items   A detail   X rescan   Y export fix.txt",
                         "L/R вкладки   ↑/↓ пункты   A подробнее   X перескан   Y экспорт fix.txt" },
    /* S_HINT_ABOUT */{ "L/R 切换标签页   Y 语言",
                         "L/R switch tabs   Y language",
                         "L/R вкладки   Y язык" },

    /* S_BG_STARTED */ { "已开始后台下载，可继续浏览", "Background download started; you can keep browsing", "Фоновая загрузка началась — можно продолжать просмотр" },
    /* S_BG_BUSY */    { "已有下载任务在进行：", "A download is already running: ", "Уже идёт загрузка: " },
    /* S_BG_FETCH */   { "正在获取版本信息…", "Fetching release info…", "Получение данных о релизе…" },
    /* S_BG_DOWNLOAD */{ "后台下载中", "Downloading in background", "Загрузка в фоне" },
    /* S_BG_INSTALL */ { "正在安装…", "Installing…", "Установка…" },
    /* S_BG_FAILED */  { "下载失败", "Download failed", "Ошибка загрузки" },
    /* S_BG_SOURCE */  { "线路", "route", "линия" },
    /* S_BG_DIRECT */  { "直连", "direct", "напрямую" },

    /* S_DL_DONE_TITLE */{ "下载完成，是否安装？", "Download complete — install now?", "Загрузка завершена — установить?" },
    /* S_DL_LATER_HINT */{ "选「稍后」会保留缓存，可在推荐详情里再次安装或清理。",
                         "Choose Later to keep the cached file; install or clean it from the Recommend detail.",
                         "«Позже» оставит файл в кэше — установить или удалить его можно в карточке «Рекоменд.»." },
    /* S_DL_INSTALL_NOW */{ "立即安装", "Install now", "Установить" },
    /* S_DL_LATER */   { "稍后", "Later", "Позже" },
    /* S_DL_HINT_JOBDLG */{ "A 立即安装   B 稍后", "A install now   B later", "A установить   B позже" },

    /* S_DL_CACHED */  { "已下载缓存", "cached", "в кэше" },
    /* S_DL_INSTALL_CACHE */{ "安装缓存", "install cache", "установить из кэша" },
    /* S_DL_CLEAN_CACHE */{ "清理缓存", "clean cache", "очистить кэш" },
    /* S_DL_CACHE_CLEANED */{ "缓存已清理", "Cache cleaned", "Кэш очищен" },
    /* S_DL_CACHE_SAVED */{ "已保留缓存，可在推荐详情里安装或清理",
                         "Cached; install or clean it from Recommend detail",
                         "Сохранено в кэш; установить или удалить в «Рекоменд.»" },
    /* S_NO_CACHE */   { "没有可用的缓存", "No cached file", "Кэш не найден" },

    /* S_NET_CONFIG */ { "网络", "Network", "Сеть" },
    /* S_NET_MIRRORS */{ "镜像回退", "mirrors", "зеркала" },
    /* S_NET_ON */     { "开启", "on", "вкл" },
    /* S_NET_OFF */    { "关闭", "off", "выкл" },
    /* S_NET_DIRECT_FIRST */{ "直连优先", "direct first", "сначала напрямую" },
    /* S_NET_MIRROR_FIRST */{ "镜像优先", "mirrors first", "сначала зеркала" },
    /* S_NET_MIRROR_LIST */{ "可用镜像", "mirrors", "зеркала" },
    /* S_NET_CONFIG_PATH */{ "配置 switch/PluginManager/config.ini（手改后重启生效）",
                         "config switch/PluginManager/config.ini (edit, restart to apply)",
                         "конфиг switch/PluginManager/config.ini (правка, затем перезапуск)" },

    /* S_D_BOOT */     { "引导准备", "Boot prep", "Подготовка загрузки" },
    /* S_A_PKG */      { "package3 缺失：请重新拷贝 Atmosphère 主包；也可在「重启引导」进 hekate 后使用 U 盘模式补齐。",
                         "package3 missing: re-copy the Atmosphère package, or use hekate UMS from the Boot tab.",
                         "package3 отсутствует: скопируйте пакет Atmosphère заново или используйте UMS в hekate." },
    /* S_A_BOOT */     { "reboot_payload.bin 缺失或 bootwait 不是 15：按 X 一键准备（先备份旧文件并写回 bootwait=15）。",
                         "reboot_payload.bin missing or bootwait != 15: press X to prepare it (backs up old files and writes bootwait=15).",
                         "reboot_payload.bin отсутствует или bootwait != 15: нажмите X (резервная копия и bootwait=15)." },

    /* S_FIX_HBL */    { "一键修复：下载 Atmosphere 最新 release 的 hbl.nsp 与 hbmenu.nro（备份旧文件后替换）",
                         "One-key fix: download hbl.nsp and hbmenu.nro from the latest Atmosphere release (old files backed up)",
                         "Исправить: скачать hbl.nsp и hbmenu.nro из последнего релиза Atmosphere (сохранение старых файлов)" },
    /* S_FIX_FUSEE */  { "一键修复：下载 Atmosphere release 的 fusee.bin 替换 bootloader/payloads/fusee.bin（先备份）",
                         "One-key fix: download fusee.bin from the Atmosphere release and replace bootloader/payloads/fusee.bin (backed up)",
                         "Исправить: скачать fusee.bin из релиза Atmosphere и заменить bootloader/payloads/fusee.bin (с резервной копией)" },
    /* S_FIX_PATCH */  { "一键修复：停用旧 exefs_patches 目录（移到 backup，依赖已安装的 sys-patch）",
                         "One-key fix: disable the old exefs_patches folder (moved to backup; needs sys-patch)",
                         "Исправить: отключить старый каталог exefs_patches (перенос в backup; нужен sys-patch)" },
    /* S_FIX_CLEAN */  { "一键清理：删除 switch/PluginManager/dl 缓存与 cache 里的 .part/.pmtmp 残留",
                         "One-key clean: remove switch/PluginManager/dl cache and .part/.pmtmp leftovers in cache",
                         "Очистить: удалить кэш switch/PluginManager/dl и остатки .part/.pmtmp" },
    /* S_FIX_BOOT */   { "一键准备：写入 reboot_payload.bin 并设置 bootwait=15（先备份旧文件）",
                         "One-key prepare: write reboot_payload.bin and set bootwait=15 (old files backed up)",
                         "Подготовить: записать reboot_payload.bin и bootwait=15 (с резервной копией)" },
    /* S_FIX_CRASH */  { "一键清理：先把崩溃报告备份到 backup/crash，再移除原文件",
                         "One-key clean: back up crash reports to backup/crash, then remove originals",
                         "Очистить: сохранить отчёты в backup/crash и удалить оригиналы" },

    /* S_FIX_HINT */   { "X 一键修复", "X one-key fix", "X исправить" },
    /* S_FIX_RUN */    { "正在后台修复…", "Fixing in background…", "Исправление в фоне…" },
    /* S_FIX_DONE */   { "修复完成，已重新检查", "Fixed; diagnostics refreshed", "Готово, проверка обновлена" },
    /* S_FIX_FAIL */   { "修复失败", "Fix failed", "Ошибка исправления" },
    /* S_FIX_CLEANED */{ "已清理临时文件", "Temporary files cleaned", "Временные файлы очищены" },

    /* S_FIXTXT_EXPORT */{ "导出 fix.txt", "export fix.txt", "экспорт fix.txt" },
    /* S_FIXTXT_DONE_TITLE */{ "fix.txt 已导出到 SD 根目录", "fix.txt exported to the SD root", "fix.txt сохранён в корень SD" },
    /* S_FIXTXT_BODY */{ "把 SD 卡插到电脑（或重启进 hekate → Tools → USB Mass Storage 当 U 盘），把 fix.txt 交给豆包 / WorkBuddy / Claude / Codex 等 AI，让它按文件内容在 U 盘上修复。",
                         "Connect the SD card to a PC (or reboot to hekate → Tools → USB Mass Storage), then give fix.txt to an AI such as Doubao / WorkBuddy / Claude / Codex to fix things on the drive.",
                         "Подключите SD к ПК (или hekate → Tools → USB Mass Storage) и передайте fix.txt ИИ (Doubao / WorkBuddy / Claude / Codex) для исправления." },
    /* S_FIXTXT_UMS */{ "重启到 hekate（U 盘模式）", "Reboot to hekate (USB)", "Перезагрузка в hekate (USB)" },
    /* S_FIXTXT_CLOSE */{ "关闭", "Close", "Закрыть" },
    /* S_FIXTXT_HINT */{ "A 重启到 hekate  U 盘模式   B 关闭", "A reboot to hekate USB mode   B close", "A перезагрузка в hekate USB   B закрыть" },
    /* S_FIXTXT_FAIL */{ "导出 fix.txt 失败", "Failed to export fix.txt", "Не удалось сохранить fix.txt" },

    /* S_UPDATE_SRC */ { "更新地址: https://github.com/niufox/SwitchPluginManager/releases",
                         "Updates: https://github.com/niufox/SwitchPluginManager/releases",
                         "Обновления: https://github.com/niufox/SwitchPluginManager/releases" },
    /* S_APP_UPDATE */ { "插件管家有新版本", "New PluginManager release", "Новая версия PluginManager" },

    /* S_COMPAT_OK */  { "适配", "fit", "ОК" },
    /* S_COMPAT_NOTE */{ "注意", "note", "вним." },
    /* S_COMPAT_BAD */ { "不适配", "unsupported", "нет" },
    /* S_COMPAT_UNKNOWN */{ "未验证", "unverified", "?" },
    /* S_COMPAT_LINE */{ "适配固件", "Supported firmware", "Поддержка прошивки" },
    /* S_COMPAT_SRC */ { "依据", "source", "источник" },
    /* S_COMPAT_RANGE */{ "声明范围", "declared", "заявлено" },
    /* S_COMPAT_CURRENT */{ "当前固件", "current", "текущая" },
    /* S_COMPAT_STILL_DL */{ "仍要下载吗？（默认取消）", "Download anyway? (cancel is default)", "Всё равно скачать? (по умолчанию отмена)" },
    /* S_COMPAT_YES */ { "仍要下载", "Download anyway", "Скачать" },
    /* S_COMPAT_NO */  { "取消", "Cancel", "Отмена" },
    /* S_COMPAT_D_MISSING */{ "未声明固件范围（未验证，通常跟随 Atmosphère 版本）",
                         "No firmware range declared (unverified; usually follows Atmosphère)",
                         "Диапазон прошивок не заявлен (не проверено; обычно следует за Atmosphère)" },
    /* S_COMPAT_SUM */ { "固件适配", "firmware fit", "совместимость" },
    /* S_COMPAT_CONFIRM_TITLE */{ "该插件可能不适配当前固件", "This plugin may not fit your firmware", "Плагин может не подойти вашей прошивке" },
    /* S_D_COMPAT */   { "插件固件适配", "Plugin firmware fit", "Совместимость плагинов" },
    /* S_A_COMPAT */   { "以下已安装插件与当前固件不适配或未验证：建议停用或更换对应版本；可在推荐详情查看声明范围与依据。",
                         "Installed plugins flagged below are unsupported or unverified for this firmware: disable them or switch versions; see Recommend detail for ranges and sources.",
                         "Установленные плагины ниже не подходят или не проверены для этой прошивки: отключите их или смените версию; диапазоны и источники — в карточке «Рекоменд.»." },
};


static_assert((int)S_COUNT == 176, "SZ enum count changed: update strings.cpp");
static_assert(sizeof(SZ) / sizeof(SZ[0]) == (size_t)S_COUNT, "SZ rows != S_COUNT");
static_assert(sizeof(kDb) / sizeof(kDb[0]) == 13, "kDb count changed");