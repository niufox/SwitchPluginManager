# 3.6.0 P0 收口说明（TLS / 安装事务 / 重启链路）

基线：`main`（v3.5.2 / `506821a`）
分支：`feat/haixing/spm-p0-hardening`
范围：仅 P0-1（网络传输与资产完整性）、P0-2（安装整包事务/回滚）、P0-3（payload 校验与重启前置条件）。未修改 `README.md` / `README.en.md` / `README.ru.md` 与 `docs/reviews/`。

---

## P0-1 TLS 校验、重定向安全、资产 SHA-256

### 1. TLS 校验（失败关闭）
- `source/net.cpp` 的 API / 探测 / 下载全部通过 `applyTlsOpts()` 统一设置：
  - `CURLOPT_SSL_VERIFYPEER=1`
  - `CURLOPT_SSL_VERIFYHOST=2`
  - `CURLOPT_CAINFO=<sdmc:/switch/PluginManager/ca_bundle.pem>`
- 根证书内置于 `source/ca_bundle.cpp`（26 个公共根 CA，覆盖 GitHub / Sectigo / USERTrust / ISRG / Google Trust Services / GlobalSign / DigiCert / Amazon / COMODO / SSL.com），首次网络请求时原子写入 SD：`switch/PluginManager/ca_bundle.pem`。
- 写盘失败、根证书缺失、CA 文件无法加载时**直接失败**（返回清晰错误），绝不静默降级为 `VERIFYPEER=0 / VERIFYHOST=0`。
- 设备时钟无效导致的证书 `notBefore/notAfter` 校验失败同样按失败处理（错误文本提示检查主机时钟/CA），不会跳过校验；处于离线缓存/已下载缓存的流程不受影响。

### 2. 重定向策略
- 禁止 libcurl 自动跟随（`CURLOPT_FOLLOWLOCATION=0`），由 `source/net.cpp` 手动跟随，策略纯函数在 `source/core.cpp`：
  - 只允许 `http` / `https`，拒绝 `file:` / `ftp:` / `javascript:` 等 scheme；
  - 限制次数（探测 4、API 5、下载 6）；
  - 禁止 `https -> http` 降级；
  - 跨源（scheme/host/port 任一不同）重定向返回 `stripSensitive=true`，调用方剥离 `Authorization` 与 `If-None-Match`（本项目不发送 Cookie；自定义 Authorization 不再随重定向泄露）；
  - 相对 / 协议相对 / 根路径 / 带 `..` 的 Location 由 `coreResolveUrl` 解析并做路径归一化。
- 资产文件名白名单 `coreSafeAssetName`，并在 `pickAsset` / 修复下载 / 安装入口校验；资产 URL 必须通过 `coreUrlAllowed`。自定义镜像前缀同样只允许合法 `http/https` URL。

### 3. 资产完整性（SHA-256）
- `source/ghjson.cpp` 解析 GitHub release API 的 `digest`（`sha256:<hex>`）到 `AssetInfo::sha256`。
- 下载前依次取得期望摘要：
  1. API `digest`（若提供）；
  2. 上游 release 中若存在 `<asset>.sha256` / `<asset>.sha256.txt` 资产，则下载并解析第一个合法 64 位 hex；解析/下载失败按失败关闭处理；
  3. 都没有时，下载后计算实际 SHA-256，记录到 `switch/PluginManager/cache/<key>/meta.ini` 的 `sha256=`，并在等待安装弹框显示（`(local)` 标记）。
- 有期望摘要时，下载后（以及复用缓存时）比对 SHA-256；不一致删除缓存并报 `sha256 mismatch`，不进入安装。
- 适用范围：插件在线下载/缓存复用、自身更新（`PluginManager.nro`）、Atmosphere 修复资产（zip / fusee.bin）。
- UI：等待安装弹框显示 `SHA-256: <短摘要>` 及 `✓`（已校验）/`(local)`（上游未提供）；关于页新增安全与风险声明（`S_ABOUT_SECURITY`）。

### 4. 风险声明（显式）
> HTTPS 已启用内置根证书校验并隔离跨源重定向；若上游 Release 未提供 SHA-256（API digest 或 `.sha256` 资产），本程序只能在下载后本地计算并记录 SHA-256，**本地计算的 SHA-256 只能用于后续一致性与排障，不能证明文件来源或未被篡改**。使用自定义镜像/代理时，若其证书链不在内置根证书集合内会校验失败（失败关闭），请改用受信任镜像或等待后续更新根证书包；设备时钟错误也会导致校验失败，请先校准主机时间。请仅从可信网络下载并自行评估上游资产来源风险。

---

## P0-2 安装整包事务 / 自动回滚

### 实现位置
- `source/unzip.cpp` / `source/unzip.h`（宿主可编译，`tools/unzip_test.cpp` 覆盖）：
  - `zipInstallTransaction(zipPath, destRoot, ZipInstallOptions, UnzipResult*)`
  - `zipExtract(...)` 兼容入口内部走同一事务
  - `fileInstallTransaction(...)` 用于 `.ovl` / `.ovls` / `.nro` 与修复 `fusee.bin` 单文件事务
- `source/core.cpp`：`coreInstallAccepted(extractOk, skipped)`，`skipped > 0` 明确判失败。
- `source/app.cpp`：`installFromFile`、`runFixJob`（HBL zip / fusee.bin）全部改成事务调用；staging 固定为 `switch/PluginManager/staging/txn-*`（MCP 等其它调用方使用 `destRoot/.pmstage-*`）。

### 事务流程
1. **预检（写盘前）**：
   - 条目名：拒绝绝对路径、`..`、`.` 段、反斜杠、盘符/冒号、控制字符、超长名、空段；`__MACOSX` / `.DS_Store` / `._*` 作为可忽略元数据（`ignored`）不写入；
   - 压缩方法与大小：仅 stored/deflate；单条目 >300MB、总解压 >512MB（可选项覆盖）拒绝；stored 的 csize != usize 拒绝；
   - 本地头：偏移、签名、数据范围越界拒绝；
   - 目标路径：父级必须是目录、目标自身不能是目录；
   - 剩余空间：`总解压大小 + 覆盖备份大小 <= statvfs 可用空间`（宿主测试可注入）；
   - 任一条目非法/不支持即 `skipped>0` 返回失败，**不写目标文件、不建备份、不建 staging**。
2. **staging**：全部选中文件先解到唯一 staging 目录（`txn-<时间戳>[-N]` / `.pmstage-<时间戳>`），逐个校验解压大小与 CRC32；任何失败立即清理 staging，不触碰目标与备份。
3. **唯一备份 + 清单**：覆盖前把原文件复制到 `backup/<key>/<YYYYMMDD-HHMMSS>[-N]/<相对路径>`（同一秒重复安装自动追加序号，绝不覆盖历史备份），并写 `manifest.tsv`：
   ```
   # spm-install-manifest v1
   # created=...
   # dest_root=...
   # backup_dir=...
   # files=N
   F<TAB>相对路径<TAB>1|0   # 1=已备份可恢复；0=新文件，回滚时删除
   ```
4. **提交**：先建 zip 目录条目，再逐个把 staging 文件 rename 覆盖目标（FAT 覆盖失败时先删目标再 rename）；仅当全部成功才返回成功并清理 staging，保留备份目录与 manifest 作为历史/手动恢复依据。
5. **失败回滚**：任一文件提交失败时读取 `manifest.tsv`：`1` 从备份复制回目标（`tmp+rename`），`0` 删除新文件；清理回滚中新建的空目录与 staging；备份目录与 manifest 保留供审计/手动恢复；错误文本标记 `(rolled back from manifest)` 或 `ROLLBACK INCOMPLETE`。
- `skipped > 0`：事务在预检/解压阶段直接返回失败（`UnzipResult::skipped` 明确），`installFromFile` 仍用 `coreInstallAccepted` 二次拦截；UI 走安装失败提示与错误条，不再显示「安装完成」。
- 单文件 `.ovl/.ovls/.nro` 安装使用同一套 staging + 唯一备份 + manifest + 回滚。

---

## P0-3 重启链路 payload 校验 + 任务中禁止重启

### payload 校验（纯函数 `coreValidatePayload`）
- 位于 `source/core.cpp`，宿主测试覆盖：
  - 拒绝空/过短（最小 1024 字节）与超长（`IRAM_PAYLOAD_MAX_SIZE=147456`）；
  - 拒绝全零 payload（明确错误 `payload is all zero`）；
  - 识别 hekate（前 4KB 内包含 `ICTC` 版本标识）与 fusee（包含 `Atmosphere`/`Atmosph`/`fusee` 标识）；同时提供已知官方 payload 的 SHA-256 白名单（hekate 6.5.6 / ram8GB、fusee 1.12.3），命中白名单也可通过；
  - 其它未知内容拒绝并返回 `payload is not hekate/fusee ...`。
- `findHekatePayload` 现在会校验文件内容（带路径+大小+mtime 缓存避免 boot 页每帧读盘），坏文件不会被当作就绪；`preparePayloadFile` 复制到 `.tmp` 后再次校验内容；`rebootToPayloadNow` 读入 IRAM 缓冲后再次校验再调用 `bpc:ams 65001`。
- `setBootwait()` 返回值在所有调用处检查：`preparePayloadFile` 中 `setBootwait("15")` 失败会删除 `.tmp` 并中止（此时旧 payload 尚未替换）；此外 `setBootwait` 本身在备份 `hekate_ipl.ini` 失败时返回失败。

### 任务进行中禁止重启
- 纯函数 `coreRebootPrecondition(jobActive, jobThreadRunning)`；`g_jobThreadRunning` 改为 `std::atomic<bool>`，可供 MCP 线程安全检查。
- `doRebootConfirmed()` 在准备 payload 前检查 `coreRebootPrecondition(jobIsActive(), g_jobThreadRunning.load())`，不满足时 toast `S_RB_BUSY` 并拒绝重启（MCP 请求也走此兜底）。
- `mcpSetRebootGate()`：主程序注册门禁回调；`toolReboot` 在入队前调用门禁，后台任务进行中直接返回 `isError`（`reboot refused: background job is still running`），不产生待处理重启请求。
- 相关 UI 文案新增 `S_RB_BUSY`（中/英/俄）与 `S_ABOUT_SECURITY`（中/英/俄），并重新生成 `source/font_data.cpp` 以覆盖新增字形。

---

## 宿主回归测试

一键命令：

```bash
bash tools/run_host_tests.sh
```

本机（macOS，无 devkitPro）实测全 PASS：

| 测试 | 结果 | 覆盖 |
|---|---|---|
| `net_test` | 32 passed, 0 failed | JSON 解析、release digest（`sha256:`）与 sidecar 资产解析 |
| `core_test` | 162 passed, 0 failed | URL/重定向策略、跨源剥离、降级/次数限制、safe asset、SHA-256 向量与文件摘要、sidecar 解析、`coreInstallAccepted`、payload 大小/全零/魔数/白名单/未知拒绝、重启前置条件 |
| `compat_test` | 165 passed, 0 failed | 插件×固件兼容表一致性 |
| `host_test` | 15 passed, 0 failed | UTF-8 解码边界与字体渲染冒烟 |
| `unzip_test` | 57 passed, 0 failed | 成功提交、唯一备份、单文件失败回滚恢复原文件、新文件回滚删除、skipped>0 失败、路径穿越/非法条目预检拒绝且不写盘、大小/剩余空间预检、CRC/大小伪造、deflate、重复条目只备份一次、单文件事务成功/回滚 |
| `mcp_test` | 80 passed, 0 failed | 原 MCP 回归 + reboot 门禁（任务中拒绝、放行后入队/消费） |

> 无 zlib 头的环境（部分 CI 镜像）：脚本自动跳过 `unzip_test` 并以 `-DMCP_TEST_NO_ZLIB` 跑 `mcp_test`；此时 `unzip_test` 需在带 zlib 的环境或 CI 安装 zlib 后补跑。

---

## 只能靠 CI / 真机验收的改动

本机无 `/opt/devkitpro`，无法编译 NRO/ELF；以下项目**未在本机编译或实机验证**，需 CI 与真机验收：

### CI（devkitpro/devkita64）
- 触发/命令（当前仓库 workflow 为 `build-nro`，已增加 `Host regression suite` 步骤）：
  ```bash
  # 本地/容器等价命令
  make -j"$(nproc)"                 # 需 DEVKITPRO=/opt/devkitpro 与 switch-curl/switch-mbedtls
  sha256sum PluginManager.nro
  # GitHub Actions（手动指定分支）
  gh workflow run build-nro --ref feat/haixing/spm-p0-hardening
  # 或在容器中：
  docker run --rm -v "$PWD":/work -w /work devkitpro/devkita64:latest \
    bash -lc 'make -j"$(nproc)" && bash tools/run_host_tests.sh'
  ```
- 重点确认：
  - `source/ca_bundle.cpp`（PEM 原始字符串）、`source/core.cpp`、`source/unzip.cpp`、`source/net.cpp`（curl/mbedTLS 选项）、`source/app.cpp`（新增字段/atomic/MCP gate 回调）在 devkitA64 g++ 下无编译/链接错误；
  - `-lcurl -lmbedtls -lmbedx509 -lmbedcrypto` 与 `CURLOPT_CAINFO` / `CURLOPT_SSL_CACERT_BADFILE` 在 devkitPro 的 libcurl 头文件中可用；
  - NRO 带 NACP 版本与 `PluginManager.nro.sha256` 正常产出。

### 真机检查清单
1. **TLS 校验与时钟**：联网检查更新/下载成功；确认 `switch/PluginManager/ca_bundle.pem` 已生成；刻意把主机时间调错或断网/代理到自签证书 HTTPS，应显示 `TLS verify failed (check console clock/CA)` 且不降级成功。
2. **重定向与 Authorization**：配置 `github_token` 后检查 API 请求正常（ETag/304 正常）；抓包/代理确认跨域重定向（如 release 资产跳转）不带 `Authorization`；镜像返回 `http://` 降级或 `file://` 重定向应被拒绝。
3. **SHA-256**：上游 asset 有 API digest 或 `<asset>.sha256` 时应显示 `✓`；无摘要时等待弹框显示 `(local)`，`cache/<key>/meta.ini` 记录 `sha256=`；篡改缓存/镜像内容应报 `sha256 mismatch` 且不安装。
4. **安装事务/回滚**：正常安装 zip（覆盖旧插件）/ ovl / nro，检查 `switch/PluginManager/backup/<key>/<时间戳>/manifest.tsv`；同一秒连续安装两次产生两个不同备份目录；构造中途失败（如 SD 写满/目标被占用/损坏 zip/路径穿越 zip/不支持压缩方法）应拒绝或自动回滚，旧文件内容保持一致，`switch/PluginManager/staging` 无残留。
5. **MCP reboot 门禁**：`mcp_allow_reboot=1` 时，后台下载/安装任务进行中调用 `reboot_to_hekate` 应返回 `isError` 且不重启；任务结束后可正常入队并触发重启；UI 重启确认在任务进行中应 toast 后台任务进行中并拒绝。
6. **payload 校验/setBootwait**：放置全零/过短/随机损坏的 `hekate.bin` 或 `payload.bin`，准备 payload 应失败并给出具体原因且不覆盖旧 `reboot_payload.bin`；放置合法 hekate/fusee payload 后准备成功，`bootloader/hekate_ipl.ini` 的 `bootwait=15` 生效且 `.bak` 存在；若 `hekate_ipl.ini` 备份/写入失败应中止且旧 payload 不被替换。
7. **重启到 hekate**：确认 `reboot_payload.bin` 内容与源 payload 一致，重启进入 hekate 而非正版系统；验证 `bootloader/update.bin` 回退路径。
8. **其他回归**：MCP 读写/回收站/解压仍正常（`sd_unzip` 已走事务）；存储满时的错误提示可读且不破坏旧文件。

---

## 回滚步骤

### 代码回滚（不涉及 main / 不推送）
- 提交历史按 P0 拆分为独立 commit（见最终报告）；整分支回滚：
  ```bash
  git revert --no-edit <commit1> <commit2> <commit3> ...   # 按实际 commit 列表逆序
  # 或回到基线（仅本地分支操作）
  git switch -c backup/spm-p0-hardening-rollback
  git switch feat/haixing/spm-p0-hardening
  git reset --hard 506821a    # 仅在确认放弃本分支改动时
  ```
- 回滚后重新生成/恢复 `source/font_data.cpp`（由 `tools/gen_font.py` 生成，随 git 回滚即可）。

### 设备端数据/配置回滚
1. **插件安装回滚**：进入 `switch/PluginManager/backup/<key>/<时间戳>/`，按 `manifest.tsv` 中 `F<TAB>rel<TAB>1` 的文件，把备份目录内同名相对路径复制回 SD 根目录覆盖；`1` 对应旧版本文件，`0` 为本事务新增文件（如需完全回退可删除）。
2. **staging 残留清理**：断电/异常退出可能留下 `switch/PluginManager/staging/txn-*`（启动只自动清理空目录，不自动删除非空目录）；确认无需手动恢复后可直接删除整个 `staging/`。
3. **hekate / payload 回滚**：
   - 恢复旧 payload：`atmosphere/reboot_payload.bin.bak` -> `atmosphere/reboot_payload.bin`；
   - 恢复 hekate 配置：`bootloader/hekate_ipl.ini.bak` -> `bootloader/hekate_ipl.ini`；
   - 注意 `.bak` 是“最后一次准备前”的版本，更早版本需从自己的 SD 备份恢复。
4. **配置回滚**：`switch/PluginManager/config.ini` 若被手动改过，按原备份恢复；删除 `switch/PluginManager/ca_bundle.pem` 后下次联网会按内置根证书重新生成（不会降级关闭 TLS）。
5. **自更新回滚**：`switch/PluginManager/backup/PluginManager.nro.before-v<版本>-<时间戳>[-N]` 复制回 `switch/PluginManager.nro`，退出重开应用。
6. **版本缓存**：必要时删除 `switch/PluginManager/cache/versions.txt` 与对应 `cache/<key>/meta.ini`，强制下次重新获取 release 与 SHA-256。

---

## 剩余风险

- **上游无摘要时的来源真实性**：若 Release 无 digest 且无 `.sha256` 资产，程序只能本地计算并记录 SHA-256，不能替代签名/可信来源；HTTPS 仍可在传输层防篡改，但上游账号/发布流程被攻破时无法发现。
- **根证书集合维护**：内置 26 个公共根 CA；若镜像或 GitHub 未来切换新根 CA 会校验失败（失败关闭，安全但可用性受影响）；自定义镜像使用私有/不常见 CA 也会失败，需要后续版本更新 `source/ca_bundle.cpp`。
- **设备时钟无效**：mbedTLS 会拒绝有效期校验；当前策略是失败并提示检查时钟，不会自动跳过证书有效期；首次联网前需确保主机时间正确。
- **payload 校验启发式**：hekate/fusee 通过公开版本标识字符串 + 已知官方哈希双重策略识别；自定义/未来大幅改结构的 payload 可能被误拒（可通过后续更新白名单/标识解决），但不会接受全零/短文件/随机损坏文件。
- **未在本机编译 NRO**：`app.cpp`/`net.cpp` 的 libnx/curl/mbedTLS 集成、FAT rename/掉电窗口、真机 SD 满/大 zip 性能、`statvfs` 在 `sdmc:` 上的行为、MCP socket 与重启链路均需 CI + 真机验收。
- **事务崩溃恢复**：事务中途整机掉电（非普通返回失败）后目标可能处于部分替换状态；`manifest.tsv` 与备份目录仍在，可按上述手动恢复步骤还原；当前启动不会自动扫描未完成 manifest 并回滚（后续版本可加启动恢复）。
- **512MB 总解压上限**：作为防御性上限，极大但合法的插件包会被拒绝；可通过 `ZipInstallOptions::maxTotalBytes` 调整（当前 app 使用默认值）。
- **sidecar 命名匹配**：目前只识别 `<asset>.sha256` / `<asset>.sha256.txt` 精确名；上游若使用 `SHA256SUMS` 等其它命名会走本地记录路径（不会误校验失败，但也不提供上游期望摘要）。
