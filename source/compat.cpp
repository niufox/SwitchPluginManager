#include "compat.h"

const char* const COMPAT_CHECKED = "2026-12-20";

// 13 条，与 strings.cpp 的 kDb 一一对应。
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