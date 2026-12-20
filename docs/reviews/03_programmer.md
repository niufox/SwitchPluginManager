# 03 程序员评审（C++/libnx 代码质量）

范围：app.cpp、net.cpp/h、unzip.cpp/h、font.cpp/h、strings.cpp/h（font_data.cpp 仅核头部），只读未改。

## 1. P0（必须修）

**P0-1 JSON 手写解析无转义处理** — net.cpp `jsonStr()`（21-40）、app.cpp `jsonVersion()`（328-337）。
问题：只认 `\n \t`，漏 `\"`、`\\`、`\/`、`\uXXXX`；遇 value 内引号即截断，release body/URL 含转义时错位；`jsonVersion` 未校验所属对象。
修复：改用 cJSON 或在状态机内完整处理转义（`\"` 不计结束、`\\` 成对跳过、`\u` 转 UTF-8），提取后反转义。

**P0-2 解压穿越与边界校验不足** — unzip.cpp `badName()`（32-43）、`mkpath()`（19-24）、主循环（80-112、118-153）。
问题：`find("..")` 误伤合法文件名；未滤反斜杠/盘符/`:`；`mkpath` 的 `i>2` 段跳过错误；`dataOff+csize<=fsz` 未校验；stored 模式未核对 csize 与 usize，伪造条目可越界读写。
修复：规范化后做 destRoot 前缀白名单；校验偏移、压缩/解压大小与实测字节；`lho` 越界即跳过；失败路径统一删临时文件。

**P0-3 下载/解压非原子，中断残留半截** — net.cpp `netDownload()`（167-217）、unzip.cpp `zipExtract()`（45-172）、app.cpp `installEntry()`（638-690）。
问题：直接写目标文件，断电留半截；解压逐文件落地，失败仅删当前文件；`ur.err` 未展示。
修复：先写 `*.tmp` 再 `rename`；解压先入临时目录，校验通过后整体改名；失败回滚并把 `ur.err` 进 toast。

**P0-4 关闭 TLS 校验** — net.cpp（109-110、194-195）`VERIFYPEER/HOST=0`，中间人可篡改包。修复：恢复默认校验并内置根证书。

## 2. P1（应修）

**P1-1 主循环同步阻塞** — app.cpp `checkUpdates()`（581-612）、`installEntry()`（638-690）、`runDiag()`/`scanNcaDir()`（693-710、723-885）。
问题：网络串行、解压、NCA 递归扫描均在主线程，期间 UI 冻结。
修复：挪后台线程，主线程轮询状态刷新；扫描分批让出 `svcSleepThread`。

**P1-2 重扫后状态不一致** — app.cpp `scanCard()`（443-527）、`installEntry()`（687）、`drawFooter()`（959）。
问题：重建 `g_inst/g_rec/g_crash` 后未重置 `g_sel/g_scroll/g_detailIdx`；footer 在详情 1 下直接 `g_inst[g_detailIdx]` 无边界检查；`toggleModule` 可能用失效下标。
修复：按名称回填选中项，越界复位；入口先校验 size；重扫后同步详情层。

**P1-3 UTF-8 续字节越界读** — font.cpp `font_utf8_next()`（20-22）：末尾截断字符直读 `p[1..3]`，未校验存在性与 0x80-0xBF。修复：先查越界，非法即按 `0xFFFD` 单字节返回。

**P1-4 返回值未检查** — net.cpp `netInit()`（47-48）未查 init 码；app.cpp `writeFileAll()`（268-275）、`copyFile()`（292-307）未校验 fwrite/fclose；`setBootwait()`（1228-1260）不判写结果。修复：核对各返回码，写失败回 false 并提示。

**P1-5 触屏边界缺失** — app.cpp `handleTouch()`（1636-1686）：列表命中只按 y 算行，x 越界也选中；详情层任意点击即关闭；命中后 `g_sel` 未同步。修复：补 x∈[x,x+w]；仅面板外关闭；同步按键选中态。

**P1-6 异常/资源防御** — 全局 vector `push_back` 无容量检查、无 try/catch（OOM 即 abort）；`preparePayload()`（1276）`bpcInitialize` 后未 `bpcExit`；hdrs 错误路径未释放。修复：先 `reserve`；RAII 封装 FILE/curl_slist/bpc。

## 3. P2（建议）

- `installedByDb()`（529-534）返回 `g_inst` 指针，重建即悬垂，勿缓存。
- `netFetchLatest`（126）body 截断应按字符边界，防切 UTF-8。
- 可测试性：全 static + 全局耦合；`cmpVer`、`badName`、`crashParse`、`pickAsset` 未剥离纯函数，IO/网络未抽接口。

### 3.1 重构验收清单

1. 无手写脆弱 JSON：转义/`\u`/多字段取值由统一解析函数处理，单测覆盖转义与空响应。
2. 解压安全：穿越条目全拒；偏移/压缩/解压大小边界齐全；伪造条目不越界；失败临时目录整体回滚。
3. 下载原子化：tmp+rename；TLS 校验开启；错误原因透传 UI。
4. 主循环不卡顿：网络/解压/扫描在后台线程，主线程仅刷新进度，可中断。
5. 状态一致：重扫后选中项/详情索引可追溯、不越界，入口先校验 size。
6. 系统调用与文件写全查返回值，错误路径资源确定性释放。
7. 触屏 x/y 双边边界，详情关闭区域明确，触摸与按键选中一致。
8. 版本比较、名称过滤、TID 解析、资产匹配剥离全局依赖，PC 侧可跑单元测试。
