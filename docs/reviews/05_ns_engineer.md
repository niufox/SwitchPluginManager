# 评审 05：NS 工程师（Switch/Atmosphère 系统工程师）

评审范围：`source/app.cpp` 的 preparePayload / findHekatePayload / setBootwait / scanCard / toggleModule / runDiag，`source/net.cpp`、`Makefile`。只读未改源码。已知 Bug（bpcInitialize+bpcRebootSystem、dst 存在不覆盖）上游修法已核对，本评审聚焦其余坑。

## P0（阻断，可能进正版或变砖）

**1. 重启链路缺权限判断与失败回退（preparePayload 1262-1278）**
- 原理：NRO 经 hbmenu/applet 运行，`bpc:ams`、`spsm` 并非 applet 默认可连；且 setsys/spsm/sm 有固定初始化顺序。任一环节失败若继续走关机/重启，会静默进正版。
- 修复：按上游 troposphere 实现：setsysInitialize → setsysGetProductModel 排除 Nx(1)/Copper(2) → spsmInitialize → smExit() → svcConnectToNamedPort("bpc:ams") + serviceCreate → serviceDispatch(65001, buffer In|HipcMapAlias, 0x24000 静态零填充缓冲) → spsmShutdown(true)。任一步失败即弹窗中止，**禁止**回退 bpcRebootSystem；smExit 后不得再 smInitialize；bpc 句柄用完配对 bpcExit。
- payload 校验：源包大小 ≤0x24000(147456)、非空、非全零；dst 必须无条件覆盖，先备份为 `reboot_payload.bin.bak` 再写，写完 fclose/fsync。
- 真机验收：hekate 菜单实际拉起；手动删 payload、断端口模拟失败时，只提示不进正版；超限 payload 被拒并提示。

**2. dst 存在即跳过复制（preparePayload 1266-1270）**
- 原理：旧 reboot_payload.bin 残留被当作有效载荷，更换 hekate 版本后不生效。
- 修复：每次进入都备份→覆盖；不校验 dst 自身大小/魔数，只信源文件。验收：连点两次“准备”，dst mtime/大小与源一致。

## P1（功能缺陷或误报）

**3. 模块启停 rename 边界（toggleModule 1565-1582）**
- 原理：目标文件已存在时，switch-fs 上 rename 覆盖行为不确定；flags 目录缺失时 off→on 必失败；未校验 key 为 16 位 TitleID；改名后未复核。
- 修复：先 unlink 对端再 rename，校验目录合法，rename 后 stat 复核并回写 it.enabled。验收：同一模块反复开关 10 次，与 AMS 实际加载状态一致。

**4. setBootwait 写 ini 不可靠（1228-1260）**
- 原理：ini 不存在直接 return 不创建；无 `[config]` 节时插入失败；备份只做一次；CRLF/注释/大小写未归一；写失败无反馈。
- 修复：缺失则新建 `[config]` 节，归一化换行，备份覆盖写，返回写结果；纯 fusee 机型不写该文件。验收：改值后 ini 能被 hekate 正常解析；无 hekate 机型不留残文件。

**5. 扫描逻辑漏判（scanCard 443-527）**
- 原理：仅认 `exefs.nsp`，未认新版 `exefs/` 目录结构；目录名未按 TitleID 合法性过滤；`switch/` 根目录不递归；`switch/PluginManager/dl` 临时残留可能被扫入。
- 修复：兼容两种布局，过滤非法目录，忽略 dl 目录。验收：sys-module/OVL/NRO 三类数量与 hbmenu、AMS 实载一致。

**6. 诊断准确性偏差（runDiag 723-885）**
- 原理：package3/fusee/hbl 仅按 mtime 和武断阈值（7 天/60 天）判定；现代 AMS fusee 已内嵌 package3，`bootloader/payloads/fusee.bin` 多为遗留，易误报。NCA 仅探 `emuMMC/SD00`，未查 SD01/SD02 与 hekate 配置；SD 上 `Nintendo/Contents` 不代表 emuMMC/NAND 内容，空目录误报；0 字节可能是稀疏/加密占位。DNS 按日志中 `127.0.0.1` 出现次数计规则数，应读 `config/dns_mitm` 配置；g_fw 不区分正版/虚拟系统。
- 修复：降低 mtime 权重并标注“遗留/内嵌”；枚举 emuMMC 目录并读 hekate ipl 配置；NCA 项改为说明性展示；DNS 改读配置文件。验收：虚拟系统与正版双环境结果与实际一致。

**7. 网络安全与重试（net.cpp 109/194 等）**
- 原理：SSL 校验关闭，中间人可篡改安装包；403/429 限流未处理；jsonStr 朴素解析遇转义/嵌套失真；netInit 失败后 g_inited 缓存错误不重试。
- 修复：开启证书校验或比对哈希，处理限流并重试。验收：弱网/劫持环境安装包哈希与上游一致。

## P2（健壮性与工程项）

- ROOT 硬编码 `sdmc:`，未检测 SD 挂载，扫描全空无提示；statvfs 仅统计 SD；崩溃报告目录口径与新版 AMS（fatal_reports）不一致；Makefile `APP_VERSION 1.0.0` 与 3.0 不符，未开 `-Werror`；findHekatePayload 仅按文件名前缀匹配，未校验可执行魔数。
