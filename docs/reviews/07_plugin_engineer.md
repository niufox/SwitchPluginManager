# 评审 07 · Switch 插件专业工程师（Ultrahand/Tesla、sysmodules、GitHub 生态）

评审范围：strings.cpp（kDb 13 条）、app.cpp（checkUpdates/pickAsset/installEntry/scanCard/toggleModule/runDiag）、net.cpp、unzip.cpp。结论按 P0/P1/P2。

## P0（阻断 / 数据风险）

**1. 安装无备份、无回滚，覆盖即不可逆**
- 位置：app.cpp:671-685（installEntry）、unzip.cpp:114-157（zipExtract）。
- 问题：解压直接以 `wb` 覆盖 SD 根目录同名文件；中途失败时旧文件已被截断或删除，仅失败文件才 remove。文案（S_INSTALL_DESC）只是口头提醒备份，代码无任何兜底。sysmodule/覆盖菜单混版后可能不开机。
- 建议：解压前把将被覆盖的条目复制到 `switch/PluginManager/backup/<entry>/`；先写临时文件再原子替换；失败自动回滚并提示“已还原旧版”。

**2. DBI 资产误选源码包，安装后无有效程序**
- 位置：pickAsset app.cpp:619-633；kDb strings.cpp:72-77。
- 问题：DBI 最新 tag 为 `912ru`，资产含 `DBI.nro` 与 `latest.zip`（源码包）。步骤 2“任意 zip”会选中 latest.zip，解包后无 nsp/ovl/nro，安装判定失败但用户已下载错误包。
- 建议：扩展名与 hint 双命中优先；排除 `latest.zip`、源码 tarball/zipball；nro/ovl 直链资产优先于 zip 包。

## P1（兼容性 / 安全）

**3. 版本兜底格式不一致，新旧比较失真**
- 位置：netCleanTag net.cpp:67-82；strings.cpp:79-84（JKSV `12/19/2026`）、72-77（DBI `800`）。
- 问题：JKSV tag 即日期（真实 `12/02/2025`），清洗后只剩 `12`；DBI tag `912ru` 清洗为 `912`，兜底 `800` 不可比。版本号列会误报“可升级”。
- 建议：日期型 tag 保留 YYYYMMDD 串；比较按构建号/日期双轨；兜底值标注“离线参考，非实时版本”。

**4. SSL 校验整体关闭，存在中间人替换包风险**
- 位置：net.cpp:109-110、194-195（VERIFYPEER/VERIFYHOST=0）。
- 问题：联网拉取 release 与下载资产均不校验证书，自制程序包可被替换后安装到主机。
- 建议：启用 mbedTLS CA 校验；至少对下载域名做证书固定或指纹校验。

**5. 覆盖菜单 / 加载器依赖未建模**
- 位置：kDb strings.cpp:23,44,51,86；scanCard app.cpp:470-488。
- 问题：Ultrahand、Status Monitor、ReverseNX-RT、ovlSysmodules 均依赖 nx-ovlloader；诊断与详情不提示“加载器缺失”，单独装 ovl 后组合键唤不出，用户无法定位。
- 建议：诊断项检查 ovlloader TID 是否存在；推荐页标注依赖链，缺依赖时给出“先装 nx-ovlloader”引导。

**6. 解包未校验顶层目录，路径易错位**
- 位置：unzip.cpp:96、badName 32-43。
- 问题：部分 release zip 带一层外层文件夹，按原名解包后 atmosphere/switch 路径错位；`..` 子串判定会误伤含该字符的合法文件名。
- 建议：识别单一根目录并剥离后再落盘；路径规范化后再做越界判断。

## P2（健壮性 / 覆盖度）

**7. GitHub API 限额与资产截断**
- 位置：net.cpp:130-140；checkUpdates app.cpp:594-606。
- 问题：无鉴权、无 ETag 缓存，资产上限 40；串行轮询全部已装条目，60 次/小时限额下易 403。
- 建议：预留 token 配置；支持分页；请求间隔与缓存版本复用。

**8. 诊断项覆盖有缺口**
- 位置：runDiag app.cpp:723-885。
- 问题：未检查 hekate/bootloader、loader.kip、emuMMC 类型（仅探 SD00）、SD 文件系统、Atmosphere 与固件代差、sigpatch 与固件匹配；DNS 按日志出现次数统计偏弱。
- 建议：补充上述检查；emuMMC 遍历 SD00/SD01；DNS 改读 mitm 规则清单。

**9. toggleModule 边界与二次确认**
- 位置：app.cpp:1571-1581。
- 问题：flags 目录不存在时 rename 直接失败；停用 sys-patch、ovlloader 等 essential 模块无确认。
- 建议：先 mkdirP；essential 停用弹确认；切换后以 flag 实际存在刷新状态。

**10. 库内版本/日期需对照真实 release 复核**
- 位置：strings.cpp:30,37,51,58,86,93。
- 问题：sys-clk、MissionControl、ReverseNX-RT、sys-ftpd、ovlSysmodules、fs-patch 的兜底版本与日期需逐一核对；fs-patch 无 repo，不可在线安装，应标注“离线组件”。
- 建议：随 DB_DATE 周期刷新；无 repo 条目的“安装”按钮置灰并说明。
