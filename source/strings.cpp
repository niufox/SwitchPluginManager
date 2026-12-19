#include "strings.h"

const char* const DB_DATE = "2026-12-19";

const DbEntry kDb[] = {
    // key(contents 目录 TID / 文件名), name, repo, 兜底最新版, 日期, 下载页, desc[zh,en,ru], kind, essential
    { "420000000000000B", "sys-patch", "Impeeza/sys-patch",
      "1.6.3.0", "2026-10-19", "https://github.com/Impeeza/sys-patch/releases",
      { "运行时签名补丁，让未签名自制程序能被系统加载。破解机必装。",
        "Runtime signature patches so unsigned homebrew can load. Required on CFW.",
        "Патчи подписи во время работы — без них homebrew не запускается." },
      KIND_SYS, 1 },

    { "420000000007E51A", "nx-ovlloader", "ppkantorski/nx-ovlloader",
      "2.0.4", "2026-11-28", "https://github.com/ppkantorski/nx-ovlloader/releases",
      { "Ultrahand/Tesla 覆盖菜单的加载器，没有它组合键唤不出任何覆盖菜单。",
        "Loader for Ultrahand/Tesla overlays. Without it the overlay key combo does nothing.",
        "Загрузчик оверлеев Ultrahand/Tesla — без него комбинация клавиш не работает." },
      KIND_SYS, 1 },

    { "ovlmenu.ovl", "Ultrahand Overlay", "ppkantorski/Ultrahand-Overlay",
      "2.6.5", "2026-12-06", "https://github.com/ppkantorski/Ultrahand-Overlay/releases",
      { "覆盖菜单本体：插件开关、超频、截图、包管理，Tesla 的现代替代品。",
        "The overlay menu itself: module toggles, overclock, screenshots, package manager.",
        "Само меню оверлея: модули, разгон, скриншоты, пакеты." },
      KIND_OVL, 1 },

    { "00FF0000636C6BFF", "sys-clk", "retronx-team/sys-clk",
      "2.0.2", "2026-11-29", "https://github.com/retronx-team/sys-clk/releases",
      { "按游戏设置 CPU/GPU/内存频率，省电或拉高性能，配合 sys-clk-overlay 使用。",
        "Per-game CPU/GPU/RAM clocks. Pairs with sys-clk-overlay.",
        "Частоты CPU/GPU/RAM для каждой игры, вместе с sys-clk-overlay." },
      KIND_SYS, 0 },

    { "010000000000bd00", "MissionControl", "ndeadly/MissionControl",
      "0.16.2", "2026-12-11", "https://github.com/ndeadly/MissionControl/releases",
      { "让 PS4/PS5、Xbox、Switch Pro 等第三方手柄原生连上 Switch。",
        "Use PS4/PS5, Xbox and other third-party controllers natively.",
        "Поддержка геймпадов PS4/PS5, Xbox и других." },
      KIND_SYS, 0 },

    { "Status-Monitor-Overlay.ovl", "Status Monitor", "masagrator/Status-Monitor-Overlay",
      "1.4.1", "2026-05-19", "https://github.com/masagrator/Status-Monitor-Overlay/releases",
      { "实时显示帧率、温度、频率、电量，排查掉帧和过热的第一工具。",
        "Real-time FPS, temperature, clocks and battery — first tool for stutter/heat.",
        "FPS, температура, частоты и батарея в реальном времени." },
      KIND_OVL, 0 },

    { "ReverseNX-RT.ovl", "ReverseNX-RT", "masagrator/ReverseNX-RT",
      "2.2.1", "2025-11-15", "https://github.com/masagrator/ReverseNX-RT/releases",
      { "运行时切换掌机/主机模式，让掌机跑主机画质或反之。",
        "Switch handheld/docked mode at runtime.",
        "Переключение режима портативка/док на ходу." },
      KIND_OVL, 0 },

    { "420000000000000E", "sys-ftpd", "cathery/sys-ftpd",
      "3.1.0", "2024-11-17", "https://github.com/cathery/sys-ftpd/releases",
      { "后台 FTP 服务，开机自动启动，电脑可直接传文件，不用拔卡。",
        "Background FTP server, auto-starts, transfer files without removing the SD.",
        "Фоновый FTP-сервер: передача файлов без извлечения карты." },
      KIND_SYS, 0 },

    { "ftpd.nro", "ftpd", "mtheall/ftpd",
      "3.2.1", "2024-11-17", "https://github.com/mtheall/ftpd/releases",
      { "手动启动的 FTP 客户端工具，功能简单但稳。",
        "Manual FTP server app, simple but stable.",
        "Ручной FTP-сервер, простой и надёжный." },
      KIND_TOOL, 0 },

    { "DBI.nro", "DBI", "rashevskyv/dbi",
      "800", "2026-11-20", "https://github.com/rashevskyv/dbi/releases",
      { "装 NSP/XCI、MTP 连电脑、清理重复文件，装机必备工具。",
        "Install NSP/XCI, MTP to PC, dedupe files. Essential installer tool.",
        "Установка NSP/XCI, MTP к ПК, очистка дублей." },
      KIND_TOOL, 1 },

    { "JKSV.nro", "JKSV", "J-D-K/JKSV",
      "12/19/2026", "2026-12-19", "https://github.com/J-D-K/JKSV/releases",
      { "存档备份与还原，支持批量导出到 SD 卡。",
        "Save backup and restore, batch export to SD.",
        "Резервные копии сохранений и восстановление." },
      KIND_TOOL, 0 },

    { "ovlSysmodules.ovl", "ovlSysmodules", "Impeeza/ovlSysmodules",
      "2.0", "2025-09-01", "https://github.com/Impeeza/ovlSysmodules/releases",
      { "在覆盖菜单里直接开关系统模块（sys-clk、MissionControl 等）。",
        "Toggle system modules from the overlay.",
        "Включение системных модулей из оверлея." },
      KIND_OVL, 0 },

    { "6900000000000420", "fs-patch", "",
      "1.0.0", "2026-04-05", "",
      { "文件系统补丁，部分自制程序读卡需要；旧机型一般可关。",
        "Filesystem patches, needed by some homebrew on older units.",
        "Патчи файловой системы для части homebrew." },
      KIND_SYS, 0 },
};

const int kDbCount = (int)(sizeof(kDb) / sizeof(kDb[0]));

const char* const SZ[S_COUNT][LNG_COUNT] = {
    /* S_APP */        { "插件管家", "Plugin Manager", "Менеджер плагинов" },
    /* S_SUB */        { "插件 · 覆盖菜单 · 崩溃分析", "Plugins · Overlays · Crash analysis", "Плагины · Оверлеи · Краши" },

    /* S_T_INST */     { "已安装", "Installed", "Установлено" },
    /* S_T_REC */      { "推荐", "Recommended", "Рекомендуется" },
    /* S_T_CRASH */    { "崩溃分析", "Crashes", "Краши" },
    /* S_T_ABOUT */    { "关于", "About", "О программе" },

    /* S_KIND_SYS */   { "模块", "SYS", "SYS" },
    /* S_KIND_OVL */   { "覆盖", "OVL", "OVL" },
    /* S_KIND_TOOL */  { "工具", "APP", "APP" },

    /* S_ON */         { "已启用", "enabled", "включён" },
    /* S_OFF */        { "已停用", "disabled", "выключен" },

    /* S_LOCAL */      { "本地", "local", "локально" },
    /* S_LATEST */     { "最新", "latest", "последняя" },
    /* S_RELEASE */    { "发布", "released", "выпущено" },

    /* S_UPTODATE */   { "已是最新", "up to date", "актуально" },
    /* S_UPDATE */     { "可升级", "update available", "доступно обновление" },
    /* S_UNKNOWN */    { "版本未知", "version unknown", "версия неизвестна" },
    /* S_NOTINST */    { "未安装", "not installed", "не установлено" },

    /* S_CHECKING */   { "正在检查更新", "Checking updates", "Проверка обновлений" },
    /* S_DONE */       { "检查完成", "Check finished", "Проверка завершена" },
    /* S_NETFAIL */    { "联网失败，检查 Wi-Fi 后重试", "Network failed, check Wi-Fi", "Нет сети, проверьте Wi-Fi" },
    /* S_NOENTRY */    { "该插件没有配置仓库地址", "No repository configured", "Репозиторий не указан" },

    /* S_ESSENTIAL */  { "推荐必装", "essential", "обязательно" },

    /* S_HINT_MAIN */  { "←→ 切换页签   ↑↓ 选择   A 详情   X 检查更新   Y 语言   + 退出",
                         "←→ tabs   ↑↓ select   A details   X check updates   Y language   + exit",
                         "←→ вкладки   ↑↓ выбор   A детали   X обновления   Y язык   + выход" },
    /* S_HINT_DETAIL */{ "A 保存下载链接   B 返回", "A save download link   B back", "A сохранить ссылку   B назад" },

    /* S_EMPTY */      { "这一页是空的", "Nothing here yet", "Здесь пока пусто" },

    /* S_LINK_SAVED */ { "下载链接已写入 links.txt", "Links saved to links.txt", "Ссылки сохранены в links.txt" },

    /* S_EXPORTED */   { "报告摘要已导出", "Report exported", "Отчёт сохранён" },
    /* S_EXPORT_FAIL */{ "导出失败", "Export failed", "Ошибка сохранения" },

    /* S_CRASH_EMPTY */{ "没有找到崩溃报告", "No crash reports found", "Отчёты о крашах не найдены" },
    /* S_CRASH_TID */  { "故障模块", "Faulting title", "Сбойный модуль" },
    /* S_ADVICE */     { "排查建议", "What to do", "Что делать" },

    /* S_ABOUT */      { "插件管家 2.0 · 纯 libnx 自制程序，无第三方 UI 依赖。版本库取自各项目 GitHub Release，网络查询直连 api.github.com。",
                         "Plugin Manager 2.0 · pure libnx homebrew, no UI framework. Versions come from each project's GitHub releases.",
                         "Plugin Manager 2.0 · homebrew на чистом libnx. Версии берутся из GitHub." },
    /* S_HELP */       { "覆盖菜单唤不出时：先确认 nx-ovlloader 已启用，再用 L+↓+右摇杆长按 2 秒。",
                         "Overlay not opening: enable nx-ovlloader, then hold L+Down+RS for 2s.",
                         "Оверлей не открывается: включите nx-ovlloader и держите L+Down+RS 2с." },

    /* S_FW */         { "系统", "FW", "FW" },
    /* S_PLUGINS */    { "项目", "items", "пунктов" },
    /* S_DBDATE */     { "版本库", "database", "база" },

    /* S_BACK */       { "返回", "back", "назад" },
    /* S_OPEN */       { "保存链接", "save link", "сохранить" },
    /* S_CHECK */      { "检查", "check", "проверить" },

    /* S_DETAIL */     { "详情", "Details", "Детали" },
    /* S_PATH */       { "路径", "Path", "Путь" },
    /* S_STATUS */     { "状态", "Status", "Статус" },
    /* S_VERDICT */    { "结论", "Verdict", "Итог" },

    /* S_ADV_ABORT */  { "std::abort (0xFFE) 多为某个系统模块主动终止：先停用全部系统模块再逐个开回来，能定位到具体那个。",
                         "std::abort (0xFFE) usually means a sysmodule aborted: disable all sysmodules, re-enable one by one.",
                         "std::abort (0xFFE) обычно означает сбой системного модуля: отключайте по одному." },
    /* S_ADV_DATAABORT */ { "Data Abort 一般是内存读写异常：检查超频设置、金手指代码，或该游戏/插件的版本是否匹配当前固件。",
                         "Data Abort is a memory access fault: check overclock settings, cheats, or version mismatch.",
                         "Data Abort — ошибка доступа к памяти: проверьте разгон, читы, версии." },
    /* S_ADV_TID */    { "先卸掉该 Title ID 对应的插件/游戏再进系统；能进说明是它。",
                         "Remove the plugin/game with that Title ID first; if it boots, that was it.",
                         "Удалите плагин/игру с этим Title ID и проверьте загрузку." },
    /* S_ADV_GENERIC */{ "导出这份报告，按 Title ID 搜索 GitHub Issues 或 GBAtemp，多数情况已有结论。",
                         "Export this report and search the Title ID on GitHub Issues or GBAtemp.",
                         "Сохраните отчёт и поищите Title ID на GitHub Issues или GBAtemp." },

    /* S_TOUCH */      { "支持触屏：点侧栏切页，点条目看详情", "Touch enabled: tap sidebar or rows",
                         "Сенсор: нажимайте на панель и строки" },
    /* S_SCANNING */   { "正在扫描 SD 卡…", "Scanning SD card…", "Сканирование SD…" },

    /* S_T_TRANS */    { "引导", "Boot", "Загрузка" },
    /* S_FTP_TITLE */  { "内置 FTP 服务", "Built-in FTP server", "Встроенный FTP" },
    /* S_FTP_ON */     { "运行中", "running", "работает" },
    /* S_FTP_OFF */    { "已停止", "stopped", "остановлен" },
    /* S_FTP_HINT */   { "启动后电脑资源管理器地址栏输入下面的地址，可直接拖拽上传下载、改名、删除。Switch 与电脑需在同一 Wi-Fi。",
                         "After starting, type the address below into Explorer: drag to upload/download, rename, delete. Same Wi-Fi required.",
                         "После запуска введите адрес в проводнике: перетаскивание, переименование, удаление. Нужен общий Wi-Fi." },
    /* S_MTP_TITLE */  { "DBI MTP（USB 线，推荐）", "DBI MTP (USB cable, best)", "DBI MTP (USB-кабель)" },
    /* S_MTP_HINT */   { "跳到 DBI 后选 MTP，Windows 装好驱动会显示为便携设备，可浏览整个 SD 卡，速度比 FTP 快很多。",
                         "Launch DBI and pick MTP; Windows shows it as a portable device with full SD access, much faster than FTP.",
                         "Запустите DBI и выберите MTP: Windows увидит устройство с полным доступом к SD." },
    /* S_MTP_NOFILE */ { "卡上没找到 switch/DBI.nro，先装 DBI 才有 MTP", "switch/DBI.nro not found — install DBI first",
                         "switch/DBI.nro не найден — установите DBI" },
    /* S_UMS_TITLE */  { "真正 U 盘模式（需 hekate）", "True USB drive mode (needs hekate)", "Режим USB-диска (hekate)" },
    /* S_UMS_HINT */   { "应用内做不到：进入系统后 SD 卡已被占用。关机后用 hekate 引导，进 Tools → USB Mass Storage，电脑会把它当普通磁盘。",
                         "Impossible inside CFW: the SD is mounted. Boot hekate and use Tools → USB Mass Storage to expose a real disk.",
                         "Внутри CFW нельзя: SD занята. Загрузите hekate и выберите Tools → USB Mass Storage." },
    /* S_LAUNCH */     { "启动", "start", "запуск" },
    /* S_STOP */       { "停止", "stop", "стоп" },
    /* S_IPLINE */     { "地址", "address", "адрес" },

    /* S_RB_TITLE */   { "重启到 hekate", "Reboot to hekate", "Перезагрузка в hekate" },
    /* S_RB_HINT */    { "写入 /atmosphere/reboot_payload.bin 后重启。重启会自动进 hekate 主菜单，而不是回到大气层。",
                         "Writes /atmosphere/reboot_payload.bin then reboots. After reboot you land in hekate's menu, not CFW.",
                         "Записывает /atmosphere/reboot_payload.bin и перезагружает в меню hekate." },
    /* S_RB_OK */      { "payload 已就绪", "payload ready", "payload готов" },
    /* S_RB_MISS */    { "没找到 hekate payload：卡根目录放一个 hekate_*.bin 或 payload.bin",
                         "No hekate payload found: put hekate_*.bin or payload.bin at SD root",
                         "Не найден payload: положите hekate_*.bin в корень SD" },
    /* S_RB_SRC */     { "来源", "source", "источник" },
    /* S_RB_PREP */    { "仅准备不重启", "prepare only", "только подготовить" },
};
