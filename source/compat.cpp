#include "compat.h"

const char* const COMPAT_CHECKED = "2026-12-21";

// 28 条，与 strings.cpp 的 kDb 一一对应。
const CompatEntry kCompat[] = {
    // sys-patch：README 未声明固件范围；release note 仅提到 22.0.0 的 am hbxfix 修正。
    { "420000000000000B", false, "", "", false,
      { "运行时补丁：fs/es 每次固件更新需新补丁，ldr 随 Atmosphère 更新；1.6.3.0 release 提到固件 22.0.0 的修正。",
        "Runtime patcher: new fs/es patches per firmware; 1.6.3.0 notes a firmware 22.0.0 fix.",
        "Патчер: fs/es требуют новых патчей под каждую прошивку, ldr — под Atmosphère; 1.6.3.0 упоминает прошивку 22.0.0." },
      "https://github.com/Impeeza/sys-patch/releases/tag/v1.6.3.0", COMPAT_CHECKED },

    // nx-ovlloader：README 标题 "HOS 16.0.0+"，正文要求 Atmosphère 与 HOS 9.0.0+。
    { "420000000007E51A", true, "16.0.0", "", false,
      { "需要 Atmosphère；README 标题标注 HOS 16.0.0+。",
        "Requires Atmosphère; README title states HOS 16.0.0+.",
        "Требует Atmosphère; в заголовке README — HOS 16.0.0+." },
      "https://github.com/ppkantorski/nx-ovlloader", COMPAT_CHECKED },

    // Ultrahand Overlay：README 标题 "HOS 16.0.0+"。
    { "ovlmenu.ovl", true, "16.0.0", "", false,
      { "README 标题标注 HOS 16.0.0+。",
        "README title states HOS 16.0.0+.",
        "В заголовке README — HOS 16.0.0+." },
      "https://github.com/ppkantorski/Ultrahand-Overlay", COMPAT_CHECKED },

    // sys-clk：2.0.2 release 仅写 "recompiled for support on the latest firmwares"，未写具体固件号。
    { "00FF0000636C6BFF", false, "", "", false,
      { "2.0.2 release 仅写“为支持最新固件重新编译”，未声明具体固件号。",
        "2.0.2 notes only say recompiled for the latest firmwares, no explicit firmware number.",
        "2.0.2: только «пересобрано для последних прошивок», без номера." },
      "https://github.com/retronx-team/sys-clk/releases/tag/2.0.2", COMPAT_CHECKED },

    // MissionControl：v0.16.2 明确 "adds support for firmware 23.6.0"。
    { "010000000000bd00", true, "", "23.6.0", true,
      { "v0.16.2 声明支持固件 23.6.0；旧版在 23.x 上不保证可用，需搭配新版 Atmosphère。",
        "v0.16.2 adds firmware 23.6.0 support; older builds are not guaranteed on 23.x.",
        "v0.16.2 добавляет поддержку прошивки 23.6.0; старые версии на 23.x не гарантированы." },
      "https://github.com/ndeadly/MissionControl/releases/tag/v0.16.2", COMPAT_CHECKED },

    // Status Monitor：README 只说明 FW < 5.0.0 部分功能不可用，未声明上限。
    { "Status-Monitor-Overlay.ovl", false, "", "", false,
      { "README 仅说明 FW < 5.0.0 时部分监控项不可用，未声明支持上限。",
        "README only notes readouts limited below FW 5.0.0; no upper bound.",
        "README: часть показателей недоступна на FW < 5.0.0; верхняя граница не заявлена." },
      "https://github.com/masagrator/Status-Monitor-Overlay", COMPAT_CHECKED },

    // ReverseNX-RT：2.2.1 release 声明兼容 Atmosphère 1.10.0+，未声明固件范围，另需 SaltyNX 1.6.0+。
    { "ReverseNX-RT.ovl", false, "", "", false,
      { "2.2.1 声明兼容 Atmosphère 1.10.0+（向前兼容），需 SaltyNX 1.6.0+；未声明固件范围。",
        "2.2.1 works with Atmosphère 1.10.0+ and needs SaltyNX 1.6.0+; no firmware range stated.",
        "2.2.1 заявляет совместимость с Atmosphère 1.10.0+ и требует SaltyNX 1.6.0+; диапазон прошивок не указан." },
      "https://github.com/masagrator/ReverseNX-RT/releases/tag/2.2.1", COMPAT_CHECKED },

    // sys-ftpd：cathery/sys-ftpd 最新 release 1.0.5 写 "latest Atmosphere/FW (19.0.0)"。
    // 注意：应用内数据库条目版本为 3.1.0，与 GitHub 实际最新 release 不一致，已在 docs/COMPATIBILITY.md 注明。
    { "420000000000000E", true, "", "19.0.0", false,
      { "最新 release 1.0.5 声明适配到 Atmosphere/FW 19.0.0；更高固件未声明。",
        "Release 1.0.5 supports up to Atmosphere/FW 19.0.0; newer firmware not declared.",
        "Последний релиз 1.0.5 заявляет поддержку до Atmosphere/FW 19.0.0." },
      "https://github.com/cathery/sys-ftpd/releases/tag/1.0.5", COMPAT_CHECKED },

    // ftpd：v3.2.1 release note "Rebuild nro for switch 21.0.0 update"。
    { "ftpd.nro", true, "", "21.0.0", false,
      { "v3.2.1 release 注明为 Switch 21.0.0 更新重新编译；更高固件未声明。",
        "v3.2.1 rebuilt for Switch 21.0.0; newer firmware not declared.",
        "v3.2.1: пересобрано для обновления Switch 21.0.0; более новые прошивки не заявлены." },
      "https://github.com/mtheall/ftpd/releases/tag/v3.2.1", COMPAT_CHECKED },

    // DBI：README 未声明固件支持范围。
    { "DBI.nro", false, "", "", false,
      { "README 未声明固件支持范围。",
        "README does not declare a firmware support range.",
        "README не указывает диапазон поддерживаемых прошивок." },
      "https://github.com/rashevskyv/dbi", COMPAT_CHECKED },

    // JKSV：README / release notes 未声明固件支持范围。
    { "JKSV.nro", false, "", "", false,
      { "README 与 release notes 未声明固件支持范围。",
        "README and release notes do not declare a firmware support range.",
        "README и release notes не указывают диапазон прошивок." },
      "https://github.com/J-D-K/JKSV", COMPAT_CHECKED },

    // ovlSysmodules：kDb 中仓库 Impeeza/ovlSysmodules 在 GitHub API 返回 404，无官方 release 说明。
    { "ovlSysmodules.ovl", false, "", "", false,
      { "未找到可核对的官方仓库/release（原链接返回 404），未声明固件范围。",
        "No verifiable official repo/release found (listed URL returns 404); no firmware range declared.",
        "Официальный репозиторий/релиз не найден (ссылка 404); диапазон не заявлен." },
      "https://github.com/Impeeza/ovlSysmodules", COMPAT_CHECKED },

    // fs-patch：kDb 无仓库，没有官方 GitHub release。
    { "6900000000000420", false, "", "", false,
      { "无官方 GitHub 仓库/release，未声明固件范围；通常随 CFW 附带。",
        "No official GitHub repo/release; no firmware range declared; usually bundled with CFW packs.",
        "Официального GitHub-репозитория нет; диапазон не заявлен; обычно входит в CFW." },
      "", COMPAT_CHECKED },

    // ---- 3.4 补充 15 条，与 kDb 后半段一一对应 ----

    // TorrentShopNX：README（ru / en / zh）未写固件或 Atmosphère 版本要求。
    { "TorrentShopNX.nro", false, "", "", false,
      { "已核对 README 与 2.33（2026-12-20）：未声明固件范围，仅依赖 Atmosphère。",
        "Checked README and 2.33 (2026-12-20): no firmware range declared, only requires Atmosphère.",
        "Проверены README и 2.33 (2026-12-20): диапазон прошивок не заявлен, нужна только Atmosphère." },
      "https://github.com/Langegen/TorrentShopNX/releases/tag/2.33", COMPAT_CHECKED },

    // Goldleaf：README 只提到 7.x 固件退出时的旧 USB bug，未声明支持区间。
    { "Goldleaf.nro", false, "", "", false,
      { "已核对 README 与 1.2.1（2026-09-22）：未声明固件范围（仅提到 7.x 固件退出时的旧 USB 问题）。",
        "Checked README and 1.2.1 (2026-09-22): no firmware range (only a legacy USB bug when exiting on 7.x).",
        "Проверены README и 1.2.1 (2026-09-22): диапазон не указан (упомянут старый USB-баг на 7.x)." },
      "https://github.com/XorTroll/Goldleaf/releases/tag/1.2.1", COMPAT_CHECKED },

    // Checkpoint：README 与 release notes 未声明固件支持范围。
    { "Checkpoint.nro", false, "", "", false,
      { "已核对 README 与 v5.3.0（2026-10-13）：未声明固件范围，需 Atmosphère（Switch）。",
        "Checked README and v5.3.0 (2026-10-13): no firmware range declared, requires Atmosphère on Switch.",
        "Проверены README и v5.3.0 (2026-10-13): диапазон не заявлен, требуется Atmosphère." },
      "https://github.com/BernardoGiordano/Checkpoint/releases/tag/v5.3.0", COMPAT_CHECKED },

    // SysDVR：README "Requires at least firmware 6.0.0"。
    { "00FF0000A53BB665", true, "6.0.0", "", false,
      { "README 要求固件至少 6.0.0；串流需另配电脑或手机端客户端。",
        "README requires firmware 6.0.0 or later; streaming needs the desktop/mobile client.",
        "README требует прошивку 6.0.0+; для трансляции нужен клиент на ПК/телефоне." },
      "https://github.com/exelix11/SysDVR", COMPAT_CHECKED },

    // hb-appstore：最后更新 2023-03，README 未声明固件范围。
    { "appstore.nro", false, "", "", false,
      { "已核对 README 与最后版本 v2.3.2（2023-03-23）：未声明固件范围，停更较久。",
        "Checked README and last release v2.3.2 (2023-03-23): no firmware range declared, dormant.",
        "Проверены README и последний релиз v2.3.2 (2023-03-23): диапазон не заявлен, проект не обновляется." },
      "https://github.com/fortheusers/hb-appstore/releases/tag/v2.3.2", COMPAT_CHECKED },

    // Moonlight-Switch：README 未声明固件范围，只建议 Title Redirection 启动。
    { "Moonlight-Switch.nro", false, "", "", false,
      { "已核对 README 与 v1.5.0（2026-05-24）：未声明固件范围；建议用 Title Redirection 启动（完整内存）。",
        "Checked README and v1.5.0 (2026-05-24): no firmware range declared; use Title Redirection for full RAM.",
        "Проверены README и v1.5.0 (2026-05-24): диапазон не заявлен; запуск через Title Redirection." },
      "https://github.com/XITRIX/Moonlight-Switch/releases/tag/v1.5.0", COMPAT_CHECKED },

    // sphaira：README 未声明固件支持范围。
    { "sphaira.nro", false, "", "", false,
      { "已核对 README 与 1.1.4（2026-12-16）：未声明固件范围，仅说明基于 Atmosphère。",
        "Checked README and 1.1.4 (2026-12-16): no firmware range declared, built around Atmosphère.",
        "Проверены README и 1.1.4 (2026-12-16): диапазон не заявлен, основано на Atmosphère." },
      "https://github.com/NaGaa95/sphaira/releases/tag/1.1.4", COMPAT_CHECKED },

    // NX-Shell：最后更新 2022-08，README 未声明固件范围。
    { "NX-Shell.nro", false, "", "", false,
      { "已核对 README 与最后版本 4.01（2022-08-07）：未声明固件范围，三年未更新，新固件不保证可用。",
        "Checked README and last release 4.01 (2022-08-07): no firmware range, dormant since 2022, not guaranteed on new firmware.",
        "Проверены README и последний релиз 4.01 (2022-08-07): диапазон не указан, с 2022 не обновлялся." },
      "https://github.com/joel16/NX-Shell/releases/tag/4.01", COMPAT_CHECKED },

    // sys-con：README 标题 "Switch FW 5.0.0+"；v0.6.5 "Updated for latest Atmosphere/FW (19.0.0)"。
    { "690000000000000D", true, "5.0.0", "19.0.0", false,
      { "v0.6.5 仅针对 FW 19.0.0 / Atmosphère 1.8.0+ 构建，更高固件未声明。",
        "v0.6.5 built for FW 19.0.0 / Atmosphère 1.8.0+; newer firmware not declared.",
        "v0.6.5 собран под FW 19.0.0 / Atmosphère 1.8.0+; новые прошивки не заявлены." },
      "https://github.com/cathery/sys-con/releases/tag/v0.6.5", COMPAT_CHECKED },

    // emuiibo：README 未声明固件范围；zip 自带 emuiibo.ovl，依赖 nx-ovlloader。
    { "0100000000000352", false, "", "", false,
      { "已核对 README 与 1.1.3（2026-03-14）：未声明固件范围；zip 自带 emuiibo 覆盖菜单，需 nx-ovlloader。",
        "Checked README and 1.1.3 (2026-03-14): no firmware range; bundles the overlay and needs nx-ovlloader.",
        "Проверены README и 1.1.3 (2026-03-14): диапазон не указан; нужен nx-ovlloader." },
      "https://github.com/XorTroll/emuiibo/releases/tag/1.1.3", COMPAT_CHECKED },

    // ldn_mitm：README 版本表按 Atmosphère 版本配对，未声明固件范围。
    { "4200000000000010", false, "", "", false,
      { "已核对 README 与 v1.25.1（2026-04-08）：版本表按 Atmosphère 配对（1.25.1 ↔ 1.11.1），未声明固件范围；新 AMS 需 nightly。",
        "Checked README and v1.25.1 (2026-04-08): keyed to Atmosphère (1.25.1 ↔ 1.11.1), no firmware range; newer AMS needs nightlies.",
        "Проверены README и v1.25.1 (2026-04-08): привязка к Atmosphère (1.25.1 ↔ 1.11.1), диапазон прошивок не указан." },
      "https://github.com/spacemeowx2/ldn_mitm/releases/tag/v1.25.1", COMPAT_CHECKED },

    // sys-botbase：README 未声明固件支持范围。
    { "430000000000000B", false, "", "", false,
      { "已核对 README 与 v2.5（2026-05-24）：未声明固件范围，为 CFW sys-module。",
        "Checked README and v2.5 (2026-05-24): no firmware range declared; it is a CFW sys-module.",
        "Проверены README и v2.5 (2026-05-24): диапазон не заявлен; это CFW sys-module." },
      "https://github.com/olliz0r/sys-botbase/releases/tag/v2.5", COMPAT_CHECKED },

    // SaltyNX：README "It is required to have FW installed at least 10.0.0 version"；
    // "No technical support for anything else than stock Atmosphere"。
    { "0000000000534C56", true, "10.0.0", "", true,
      { "README 要求固件 ≥ 10.0.0，仅支持原版 Atmosphère（stock）。",
        "README requires FW 10.0.0+ and only supports stock Atmosphère.",
        "README: FW 10.0.0+ и только стоковая Atmosphère." },
      "https://github.com/masagrator/SaltyNX", COMPAT_CHECKED },

    // tailscale-nx：README 写明仅在 Atmosphère 1.12.0 + FW 22.5.0（Mariko）实机测试。
    { "4200000000005453", false, "", "", false,
      { "已核对 README 与 v1.5.0（2026-12-09）：仅在 FW 22.5.0 / Atmosphère 1.12.0（Mariko）实机测试，其他未验证。",
        "Checked README and v1.5.0 (2026-12-09): tested only on FW 22.5.0 / Atmosphère 1.12.0 (Mariko).",
        "Проверены README и v1.5.0 (2026-12-09): проверено только на FW 22.5.0 / Atmosphère 1.12.0 (Mariko)." },
      "https://github.com/UnderwaterOverground/tailscale-nx/releases/tag/v1.5.0", COMPAT_CHECKED },

    // fastCFWswitch：v1.3.2 "21.0.0 compatibility"，用 libnx 4.10.0 重新编译。
    { "fastCFWswitch.ovl", true, "", "21.0.0", false,
      { "v1.3.2 为兼容 21.0.0 用 libnx 4.10.0 重新编译；更高固件未声明。",
        "v1.3.2 rebuilt with libnx 4.10.0 for 21.0.0 compatibility; newer firmware not declared.",
        "v1.3.2 пересобран на libnx 4.10.0 для 21.0.0; новые прошивки не заявлены." },
      "https://github.com/Hartie95/fastCFWswitch/releases/tag/v1.3.2", COMPAT_CHECKED },
};

const int kCompatCount = (int)(sizeof(kCompat) / sizeof(kCompat[0]));

int compatVerCmp(const std::string& a, const std::string& b)
{
    const char* pa = a.c_str();
    const char* pb = b.c_str();
    for (int seg = 0; seg < 4; seg++) {
        while (*pa && (*pa < '0' || *pa > '9')) pa++;
        while (*pb && (*pb < '0' || *pb > '9')) pb++;
        int va = 0, vb = 0;
        bool ha = false, hb = false;
        while (*pa >= '0' && *pa <= '9') { va = va * 10 + (*pa - '0'); pa++; ha = true; }
        while (*pb >= '0' && *pb <= '9') { vb = vb * 10 + (*pb - '0'); pb++; hb = true; }
        if (!ha && !hb) break;
        if (va != vb) return va < vb ? -1 : 1;
    }
    return 0;
}

const CompatEntry* compatFind(const std::string& key)
{
    for (int i = 0; i < kCompatCount; i++)
        if (key == kCompat[i].key) return &kCompat[i];
    return nullptr;
}

CompatStatus compatEval(const CompatEntry* e, const std::string& fw)
{
    if (!e || !e->declared) return COMPAT_UNKNOWN;
    // 固件未知时不下结论
    if (fw.empty() || fw == "?") return COMPAT_UNKNOWN;
    if (e->minFw[0] && compatVerCmp(fw, e->minFw) < 0) return COMPAT_BAD;
    if (e->maxFw[0] && compatVerCmp(fw, e->maxFw) > 0) return COMPAT_BAD;
    return e->caveat ? COMPAT_NOTE : COMPAT_OK;
}

std::string compatRangeText(const CompatEntry* e)
{
    if (!e || !e->declared) return std::string();
    bool lo = e->minFw[0] != 0, hi = e->maxFw[0] != 0;
    if (lo && hi) return std::string(e->minFw) + " – " + e->maxFw;
    if (lo) return std::string("≥ ") + e->minFw;
    if (hi) return std::string("≤ ") + e->maxFw;
    return std::string();
}