# Switch Plugin Manager

[![Release](https://img.shields.io/github/v/release/niufox/SwitchPluginManager)](https://github.com/niufox/SwitchPluginManager/releases)
[![Build](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml/badge.svg)](https://github.com/niufox/SwitchPluginManager/actions/workflows/build.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-4176E9.svg)](LICENSE)

[简体中文](README.md) | **English** | [Русский](README.ru.md)

A Nintendo Switch homebrew plugin manager written in pure libnx C++: manage installed plugins / overlays / tools and sysmodules, check and install recommended plugins online, reboot into hekate, and run CFW diagnostics with one-key fixes and fix.txt export, plus a built-in LAN MCP server that lets AI clients read and write the SD card.

- Releases / updates: <https://github.com/niufox/SwitchPluginManager/releases>
- Current version: **v3.7.3** (MIT License)

![Installed](docs/screenshots/en/01-installed.png)
![Job dialog](docs/screenshots/en/05-job-dialog.png)
![Diagnostics](docs/screenshots/en/07-diag.png)

## What's new in v3.5.0

- **GitHub API rate-limit protection**: version checks use ETag conditional requests (304 costs no quota), auto refresh is now every 6 hours; on 403/429 the run trips a circuit breaker and backs off (retry after 1 h, failure backoff 5 → 15 min). New optional `github_token=` in `config.ini`, sent as `Authorization: Bearer` only on direct GitHub requests (never to mirrors).
- **Recommend tab filter + search**: `Y` cycles filters (All / Compatible / Installed / Updatable / Not installed), `ZR` opens the system keyboard to search name, description, TID/filename or repo; the top bar shows `hits/28`.
- **One-click presets + dependencies**: `ZL` opens 4 presets (Starter kit / Power-user bundle / Files & tools / Streaming & LAN). Hard dependencies (e.g. `Ultrahand/ReverseNX-RT → nx-ovlloader`, `ReverseNX-RT → SaltyNX`) are expanded, de-duplicated and already-installed items skipped, then queued; installing an overlay item solo also queues its dependencies.
- **MCP secure by default**: first run generates a 24-char random token and writes it back to `mcp_token` in `config.ini`; the MCP tab shows an auth hint. Clearing the value is the only way to disable auth (trusted LAN only).
- **Firmware-upgrade checkup + update all**: on startup the app compares the firmware version with the previous run; after an upgrade it lists installed plugins needing attention (unsupported / note / unverified). On the Installed tab, `Y` queues every updatable plugin at once.
- **Storage cap**: `backup_cap_mb=1024` (default 1 GB) caps trash + backups combined; on startup the oldest entries are pruned first when over the cap.
- **Engineering**: pure logic (version compare, filter/search, rate-limit policy, presets & deps) moved to `core.cpp` / `preset.cpp` with 94 host unit tests in CI; `-ffile-prefix-map` reproducible build; CI publishes `PluginManager.nro.sha256` and a GitHub build provenance attestation.
- **Compatibility re-check**: all 11 "unverified" entries re-checked against README and latest releases (2026-12-21); upstream still declares no firmware range, so they remain "unverified" with the checked versions and dates recorded.

## What's new in v3.4.0

- **Recommended plugins expanded from 13 to 28**: added 15 popular, actively maintained GitHub projects — TorrentShopNX, Goldleaf, Checkpoint, SysDVR, hb-appstore, Moonlight, Sphaira, NX-Shell, sys-con, emuiibo, ldn_mitm, sys-botbase, SaltyNX, tailscale-nx and fastCFWswitch — each with zh/en/ru descriptions, icon and firmware compatibility verdict.
- **NROs inside subfolders are detected**: the Installed tab also scans one level of `/switch/<folder>/*.nro` (e.g. `switch/sphaira/sphaira.nro`), de-duplicated by filename.
- All 15 entries use the same live version detection and self-update pipeline; no hard-coded versions.

## What's new in v3.3.0

- **Live version detection for recommended plugins**: no more hard-coded version numbers. Latest versions and download assets are fetched from GitHub Releases in the background at startup and when idle (cache older than 30 min); falls back to `switch/PluginManager/cache/versions.txt` offline; the header shows refresh progress and `X` forces a full refresh.
- **App update check + one-key self-update**: Plugin Manager compares its own Release in real time and shows a banner on the About tab; press `A` to download the latest `PluginManager.nro`, back up the old one to `switch/PluginManager/backup/` and replace itself. Exit and reopen to apply.
- Live version data also drives the "update available" verdict on the Installed tab and online install in the Recommend detail page.

## What's new in v3.2.0

### 1. Background download + install prompt
- Downloads and installs run on a background thread (libnx `threadCreate`, 0x40000 stack); you can keep browsing and switching tabs.
- A bottom job bar appears only while a background job is active: plugin name, phase (fetch release → downloading → waiting → installing), progress/size, current route (`route: direct` / mirror domain), percent and progress bar; failures turn into a red error bar.
- When the download finishes a dialog asks: **A = Install now** / **B = Later** (keep the cache; reinstall or clean it from the Recommend detail page later).
- Cache lives in `switch/PluginManager/cache/<key>/` (`meta.ini` + package). Recommend detail shows cached version/size/route and supports `X` to clean the cache.
- Quitting (or `+`) cancels the background job safely and joins the thread (the `.part` file is kept for resume).

### 2. Faster networking in China (measured mirrors / probing / fallback / resume)
- Candidate routes are probed first (HTTPS Range 0–1023, 3.5 s timeout, API 4 s), usable routes are sorted by latency; direct-first is configurable. Bad mirrors (download/API failures) are demoted; if all fail, a combined error is shown.
- `.part` files resume across mirrors with **Range**; if a server ignores Range the download restarts from 0; successful files replace the target atomically. 600 s total / 25 s low-speed / 6 redirects.
- Config file `sdmc:/switch/PluginManager/config.ini` (a commented default template is created on first run):
  ```ini
  mirrors=1
  direct_first=1
  custom_mirrors=
  # built-in MCP server (press A on the MCP tab to start)
  mcp_port=8765
  mcp_token=
  mcp_ro=0
  mcp_allow_reboot=0
  ```
  - `mirrors=0` disables mirrors (direct only); `direct_first=1` puts direct first, `0` prefers mirrors.
  - `custom_mirrors=` accepts comma/semicolon-separated prefixes (e.g. `https://gh-proxy.com/`); custom entries always come first.
  - `mcp_port` listening port (default 8765); `mcp_token` access token (empty = no auth, trusted LAN only); `mcp_ro=1` starts in read-only mode; `mcp_allow_reboot=1` additionally exposes `reboot_to_hekate` (off by default).
- The About page shows network config, available mirrors and config path in all three languages.

**Measured on 2026-12-20 with curl (test asset 177,416 bytes, sha256 prefix `089ecb8c`):**

| Mirror prefix | Asset download | API proxy | Verdict |
| --- | --- | --- | --- |
| `https://gh-proxy.com/` | ~0.9–1.5 s | works | Enabled by default (apiCap) |
| `https://gh-proxy.org/` | ~1.1–1.5 s (occasional timeout) | works | Enabled by default (apiCap) |
| `https://gh.ddlc.top/` | ~1.3 s | fails (404) | Enabled by default (assets only) |
| `https://ghproxy.net/` | ~1.6–2.5 s | fails (403) | Enabled by default (assets only) |
| Direct `github.com` | 177 KB in ~18 s, one 30 s timeout | fast | Fallback / configurable first |
| `ghfast.top`, `hub.gitmirror.com` | DNS failure | — | Not bundled |
| `github.moeyy.xyz`, `gh.llkk.cc` | timeout | — | Not bundled |
| `ghproxy.cc` | connection failed | — | Not bundled |
| `ghproxy.homeboyc.cn` | 403 | — | Not bundled |
| `api.kkgithub.com` | expired cert / 403 rate limit | fails | Not bundled |

### 3. Diagnostics: fix what can be fixed
Diagnostics now has 12 items (including new “Boot prep” and “Plugin firmware fit”). **Only items the app can repair automatically show an action key.** Every fix backs up old files to `sdmc:/switch/PluginManager/backup/` first, runs on a background thread, then rescans diagnostics and shows a toast.

| Diagnostic | Fixable when | Key | How it is implemented |
| --- | --- | --- | --- |
| hbl.nsp / hbmenu.nro missing or > 60 days older than package3 | always | `X One-key fix` | Fetches the latest `Atmosphere-NX/Atmosphere` release, downloads `atmosphere-*.zip` in the background (mirrors/resume), selectively extracts `atmosphere/hbl.nsp` and `hbmenu.nro` via unzip, backs up old files to `backup/atmo_fix/hbl/` |
| fusee.bin missing or > 7 days apart from package3 | always | `X One-key fix` | Downloads the `fusee.bin` asset of the same Atmosphere release, backs up to `backup/atmo_fix/fusee/bootloader/payloads/fusee.bin`, atomically replaces `bootloader/payloads/fusee.bin` |
| exefs_patches missing / > 60 days older than package3 | sys-patch installed and folder exists | `X One-key fix` | Moves `atmosphere/exefs_patches` to `backup/atmo_fix/exefs_patches_<timestamp>` (leaving patches to sys-patch); otherwise only a sigpatches search hint, no button |
| Zero-byte NCA | cleanable leftovers exist (`dl` or cache `.part/.pmtmp`) | `X One-key fix` | Cleans `switch/PluginManager/dl` and `.part/.pmtmp` in `cache`, frees space; detail lists affected NCA files and advises deleting/re-copying from a PC or reinstalling with DBI |
| Low SD free space (< 2 GB) | cleanable leftovers exist | `X One-key fix` | Same cleanup; detail lists cleanable items and sizes; advice only when nothing is cleanable |
| reboot_payload.bin missing/bad size or bootwait != 15 | a usable hekate payload exists on SD (`hekate*.bin` / `payload.bin` / `update.bin`, etc.) | `X One-key fix` | Reuses `preparePayloadFile()`: backup old file → write `atmosphere/reboot_payload.bin` → write `bootwait=15` to `bootloader/hekate_ipl.ini`; hint only when no payload source exists |
| Crash reports | `g_crash` non-empty | `X One-key fix` | Backs up each report to `backup/crash/<original relative path>` before deleting; `A` still views details |
| package3 missing | not auto-fixable | no button | Explains why and suggests re-copying Atmosphère or using hekate UMS |
| Sysmodules / DNS rules / error-code table | not auto-fixable | no button | Info items with next steps |
| Plugin firmware fit | not auto-fixable | no button | Lists installed unsupported / caution plugins with disable or replace advice |

### 4. Export fix.txt + AI-guided repair
- Press `Y` on the Diagnostics tab to export `sdmc:/fix.txt` (UTF-8 plain text, Markdown-friendly). A guide dialog then offers **A = reboot straight to hekate (USB mass storage mode)** / **B = close**, telling you to connect the SD card to a PC (or hekate → Tools → USB Mass Storage) and hand `fix.txt` to an AI such as Doubao / WorkBuddy / Claude / Codex to repair the drive.
- `fix.txt` starts with a bilingual (EN/ZH) prompt for the AI, then includes:
  - generic model, **redacted serial (never collected)**, firmware, PluginManager version, generation date;
  - dates/sizes of `package3` / `fusee.bin` / `hbl.nsp` / `hbmenu.nro` / `reboot_payload.bin` / `hekate_ipl.ini` / `exefs_patches`, plus a `hekate_ipl.ini` summary (bootwait, sections);
  - installed sysmodules with enabled/disabled state, overlays / NRO tools list;
  - all 12 diagnostic results, advice, fix availability and affected-file lists;
  - crash summary (Title ID / advice / raw snippet);
  - SD free space, zero-byte NCA list, cleanable leftovers;
  - all 28 plugin × firmware compatibility verdicts with sources.

### 5. Footer hint and update check
- Footer hint: `L/R switch tabs   ↑/↓ move selection   A open   X check updates`, with `+ exit` on the right (zh / ru synchronized).
- About page shows the update source: `https://github.com/niufox/SwitchPluginManager/releases`.
- `X check updates` checks installed plugins and also the latest GitHub Releases version of this app itself; when a newer version exists, About and the toast show `New PluginManager release vX.Y.Z: <url>`.

### 6. Plugin × firmware compatibility table
Built-in data for 28 plugins (`source/compat.cpp`). At runtime the app reads the firmware version (e.g. `23.6.2`) and classifies each plugin as **fit / note / unsupported / unverified**.
- Recommend and Installed rows show a compatibility badge (fit = accent blue, note = `#F4B57E`, unsupported = `#D31636`, unverified = grey). Recommend sinks unsupported entries to the bottom and dims them; Installed turns incompatible names red.
- Detail shows `Supported firmware: declared range | current`, caveats and the source link with check date.
- Install gate: pressing A on a non-“fit” plugin opens a confirm dialog with **Cancel selected by default**; explicitly unsupported plugins require manually choosing “Download anyway” as a second confirmation.
- Diagnostics has a “Plugin firmware fit” check; About shows current firmware plus a fit/note/unsupported summary.
- Full 28-row table, source URLs, check date (2026-12-21) and data discrepancy notes: [`docs/COMPATIBILITY.md`](docs/COMPATIBILITY.md).

### 7. Built-in MCP server (LAN SD-card read/write)
The sidebar’s 4th tab is **MCP** (About is 5th, Boot payload 6th). Press `A` to start a lightweight **Streamable HTTP MCP server** right on the Switch (C++ / libnx sockets, no third-party dependencies), so MCP-capable AI clients such as Claude Code, Codex and WorkBuddy can read and write the SD card directly.

- **Endpoint**: `POST http://<Switch LAN IP>:8765/mcp` (JSON-RPC 2.0: `initialize`, `notifications/initialized`, `ping`, `tools/list`, `tools/call`). Responses use `Content-Type: application/json`; when the client only accepts `text/event-stream` a single SSE event is returned (`event: message\ndata: {...}`); an `Mcp-Session-Id` header is included. `GET /mcp` returns 405; `GET /` serves a browser-friendly status page (service name, version, tool list, read-only/reboot flags).
- **MCP tab**: shows running/stopped, the LAN `IP:port`, the URL to paste into your client (plus the `?key=` form when a token is set), the access token, read-only/read-write mode, total requests, and the last 5 tool calls (time / OK·ERR / tool / ms / summary). `A` start/stop, `X` toggle read-only/read-write, `Y` language, `B`/`+` unchanged. Exiting the app (`+` or applet close) stops the server and joins the thread. The server thread accepts connections in the background (interruptible 200 ms select loop) and never blocks the 60 fps UI.
- **Auth**: when `mcp_token` in `config.ini` is non-empty, requests must send `Authorization: Bearer <token>` or `?key=<token>`, otherwise `401`. Empty (default) = no auth, trusted LAN only. A foreign `Origin` header gets `403`.
- **Tools** (all return `content=[{type:"text", text:"..."}]`, errors use `isError:true` with a readable EN/ZH message; paths are relative to the SD root `sdmc:` and `..` or other device prefixes are rejected):

| Tool | Level | Description |
| --- | --- | --- |
| `mcp_capabilities` | L0 read | Capability list: can / cannot / limits / current access mode and reboot flag (structured JSON) |
| `switch_info` | L0 read | Model, firmware, Atmosphere clues (package3 / hekate config / emuMMC), SD total & free |
| `sd_list_dir(path, include_hidden?, max_entries?)` | L0 read | Directory listing: name, type, size, mtime (`*.keys` and emuMMC hidden) |
| `sd_stat(path)` | L0 read | exists / type / size / mtime |
| `sd_read_file(path, offset?, max_bytes?)` | L0 read | Text as UTF-8, binary as base64; default 64 KB, max 256 KB (binary 64 KB), sets `truncated` |
| `sd_search(path, pattern, max_depth?, max_results?)` | L0 read | Recursive filename glob (`*`, `?`); depth default 4 (max 8), results default 100 (max 500) |
| `diag_summary` | L0 read | Snapshot of the 12 diagnostics (level, detail, advice, fixable) |
| `export_fix_txt(save_to_sd?)` | L0 read | Returns the full fix.txt text; `save_to_sd=true` writes `sdmc:/fix.txt` (refused in read-only mode) |
| `sd_write_file(path, content, mode=overwrite\|append\|create)` | L1 write | Existing target is backed up to `switch/PluginManager/backup/mcp/<timestamp>/<path>` (critical paths like `atmosphere/`, `bootloader/`, `switch/PluginManager/config.ini` get a second `_b` copy); writes `.pmtmp` then renames; `content` max 512 KB, written in chunks |
| `sd_mkdir(path)` | L1 write | Recursive mkdir |
| `sd_move(src, dst)` / `sd_rename(src, dst)` | L2 write | Move/rename; existing destination is backed up |
| `sd_delete(path)` | L2 write | **Never physically deletes**: moves to `switch/PluginManager/trash/<timestamp>/<path>` and returns where it went |
| `sd_restore(trash_path, dest?)` | L2 write | Restores from trash to the original path (or `dest`); existing destination is backed up |
| `sd_unzip(zip_path, dest_dir)` | L2 write | Extracts a zip; traversal entries are rejected, overwritten files are backed up under `backup/mcp/unzip` |
| `reboot_to_hekate` (optional) | L3 | Only exposed when `mcp_allow_reboot=1` and not read-only: reuses the Boot prepare + reboot-to-hekate(USB) flow |

- **Capability list (CAN / CANNOT)**: the `initialize` result's `instructions` states it inline, and clients can call the read-only `mcp_capabilities` tool at any time for a structured JSON list (current read-only/read-write mode, whether `reboot_to_hekate` is enabled, and all limits):
  - **Can**: read Switch info and the 12 diagnostics items; list directories, stat, search by name, read files (UTF-8 text or base64, max 256 KB per call, binary max 64 KB); write UTF-8 text (max 512 KB, atomic replace + auto backup); mkdir, move/rename, unzip, safe-delete to trash and restore; optional reboot to hekate.
  - **Cannot**: reach anything outside the SD card (NAND, internet downloads, PC files); read `*.keys` or `/emuMMC/**`; write/move/unzip/delete `/Nintendo/**`, `/emuMMC/**`, `*.keys`; physically delete; write in read-only mode; upload binary files; install plugins, download releases, change settings or launch titles; run tools in parallel (single-threaded); work while the console is asleep, Plugin Manager is closed or MCP is stopped.
- **Safety**: reading `*.keys` (prod.keys / title.keys / dev.keys) is always refused; any access to `/emuMMC/**` is refused; writing/deleting/moving into `/Nintendo/**` is forbidden; in read-only mode every write tool answers "read-only mode"; `sd_delete` only moves to trash and can be restored.
- **On-console usage**: ① connect Switch and PC to the same Wi-Fi; ② open Plugin Manager from hbmenu (network once so the LAN IP is known); ③ open the **MCP** tab and press `A` — it shows `running` and `http://192.168.x.x:8765/mcp`; ④ add a **Streamable HTTP** MCP server in your client:
  - Claude Code: `claude mcp add --transport http switch-mcp http://192.168.x.x:8765/mcp` (append `--header "Authorization: Bearer <token>"` when a token is set)
  - Codex (`~/.codex/config.toml`):
    ```toml
    [mcp_servers.switch]
    url = "http://192.168.x.x:8765/mcp"
    ```
  - WorkBuddy / Cursor (`~/.workbuddy/mcp.json` or `~/.cursor/mcp.json`):
    ```json
    { "mcpServers": { "switch": { "url": "http://192.168.x.x:8765/mcp" } } }
    ```
  - You can also open `http://192.168.x.x:8765/` in a browser, or self-test with `curl -X POST http://<ip>:8765/mcp -d '{"jsonrpc":"2.0","id":1,"method":"tools/list"}'`.
  - Cloud-only clients that cannot reach `192.168.x.x` (e.g. Claude Desktop cloud connectors) cannot connect directly; use a local client or port forwarding.
- **Tests**: host-side `tools/mcp_test.cpp` covers JSON-RPC dispatch, read/write/append, delete-to-trash + restore, traversal refusal, read-only blocking, token auth, and a real-socket `POST /mcp` smoke test; CI runs it on every push.

## Screenshots

| Recommend (badges) | Detail (range & source) | Install gate |
| --- | --- | --- |
| ![](docs/screenshots/en/02-recommend.png) | ![](docs/screenshots/en/03-detail-note.png) | ![](docs/screenshots/en/04-detail-bad.png) |
| Job dialog | fix.txt guide | About (firmware & fit summary) |
| ![](docs/screenshots/en/05-job-dialog.png) | ![](docs/screenshots/en/06-fix-ums.png) | ![](docs/screenshots/en/08-about.png) |
| MCP running (URL + call log) | MCP read-only with token | MCP stopped |
| ![](docs/screenshots/en/08-mcp-running.png) | ![](docs/screenshots/en/09-mcp-readonly.png) | ![](docs/screenshots/en/07-mcp-stopped.png) |

More: [`docs/screenshots/en/`](docs/screenshots/en/), [`docs/screenshots/zh/`](docs/screenshots/zh/), [`docs/screenshots/ru/`](docs/screenshots/ru/).

## Installation

1. Download `PluginManager.nro` from [Releases](https://github.com/niufox/SwitchPluginManager/releases/latest) (a `.sha256` file is attached).
2. Copy it to `sdmc:/switch/PluginManager.nro` on your SD card.
3. Launch it from hbmenu under Atmosphère. Overlay and sysmodule management require `nx-ovlloader` and Ultrahand.

## Controls

| Screen | Buttons |
| --- | --- |
| Global | `L/R` switch tabs; `+` exit; `Y` cycles language on About / MCP / Boot (on Diagnostics `Y` exports fix.txt) |
| Installed / Recommend | `↑/↓` select; `A` open detail; `X` check updates; Installed `Y` update all; Recommend `Y` filter, `ZR` search, `ZL` presets |
| Detail | `A` install/download (enable/disable for installed sysmodules); `B` back; `X` clean cache in Recommend detail; `X` one-key fix in Diagnostics detail; `A` view crash report |
| Job finished dialog | `A` install now; `B` later (cache kept) |
| Fix / guide dialogs | `A` confirm (reboot to hekate); `B` cancel/close; firmware confirm dialog `←/→` to switch, cancel is default |
| MCP | `A` start/stop server; `X` toggle read-only/read-write; `Y` language; `+` exit (stops the server) |

Touch works too: tap the sidebar to switch tabs, tap rows for details, tap footer keys like buttons, tap dialog buttons.

## Diagnostics (12 items)

1. Atmosphère package (package3 date and current firmware)
2. fusee.bin payload (age gap vs package3)
3. hbl.nsp / hbmenu.nro (missing or older than package3)
4. exefs_patches (folder date; one-key disable when sys-patch is installed)
5. Boot prep (reboot_payload.bin and bootwait=15)
6. Sysmodules (enabled/disabled counts)
7. Game content NCA (count, total size, zero-byte count and affected files)
8. SD free space (with cleanable leftovers)
9. DNS redirection rules (dns_mitm_startup.log)
10. Crash reports (count, backup & clean, view details)
11. Plugin firmware fit (installed plugins unsupported / caution on this firmware)
12. Error-code reference table (2145-0001, 2016-1601, etc.)

## Build from source

Requires devkitPro `devkitA64`, `libnx`, `switch-curl`, `switch-mbedtls`, `switch-zlib`:

```bash
export DEVKITPRO=/opt/devkitpro
make -j$(nproc)
# output: PluginManager.nro
```

Host unit tests (no devkitPro needed):

```bash
g++ -std=c++17 -Wall -Wextra -Isource tools/net_test.cpp source/ghjson.cpp -o /tmp/net_test && /tmp/net_test
g++ -std=c++17 -Wall -Wextra -Isource tools/mcp_test.cpp source/mcp.cpp source/unzip.cpp -lz -lpthread -o /tmp/mcp_test && /tmp/mcp_test
```

Pushing to `main` triggers GitHub Actions (`.github/workflows/build.yml`): host tests, build, and upload of the `PluginManager-nro` artifact.

Screenshots are rendered by a host stub for documentation only (not part of the NRO build): `tools/gen_font.py` generates `source/font_data.cpp` from system Arial Unicode, and both `docs/screenshots/` and `preview/` are drawn by the same `source/app.cpp`.

## Repository layout

- `source/app.cpp`: UI, input, background jobs, diagnostics/fixes, fix.txt export
- `source/net.cpp` / `net.h`: curl layer, mirror probing/sorting, Range resume, config.ini
- `source/ghjson.cpp`: tiny GitHub Releases JSON parser
- `source/compat.cpp` / `compat.h`: 28 compatibility entries and version comparison
- `source/strings.cpp` / `strings.h`: zh/en/ru strings and database (28 recommended plugins)
- `source/unzip.cpp`: ZIP extraction (selective extraction and backup)
- `source/mcp.cpp` / `mcp.h`: built-in Streamable HTTP MCP server (background socket thread, JSON-RPC, SD tools, trash/backup/read-only/token)
- `tools/mcp_test.cpp`: MCP host unit + real-socket smoke tests
- `docs/COMPATIBILITY.md`: compatibility sources, check date and notes
- `docs/REVIEW-3.1.md`, `docs/reviews/`: 3.1.0 review archive
- `preview/`: 25 preview images for 3.2.0 (incl. MCP stopped/running/read-only in three languages)

## Credits

- [devkitPro](https://devkitpro.org/) / [libnx](https://github.com/switchbrew/libnx) / switch-curl / mbedTLS / zlib
- [Atmosphere-NX](https://github.com/Atmosphere-NX/Atmosphere), [hekate](https://github.com/CTCaer/hekate)
- All plugin and tool authors (sys-patch, nx-ovlloader, Ultrahand, sys-clk, MissionControl, Status-Monitor, ReverseNX-RT, sys-ftpd, ftpd, DBI, JKSV, etc.)

## Disclaimer

Provided “as is”, without warranty of any kind (see [LICENSE](LICENSE)). Modifying system files and overwriting plugins/patches carries risk; old files are backed up before overwrite, but please back up your SD card yourself. Use only with devices and software you legally own.