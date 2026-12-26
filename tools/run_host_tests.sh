#!/usr/bin/env bash
# 本地一键跑全部宿主端测试（不依赖 devkitPro；不编译 NRO）。
# 覆盖：net(ghjson) / core / compat / verhash / host(font) / emptydir(空目录) / unzip(事务) / mcp(含 reboot 门禁)
# 用法：bash tools/run_host_tests.sh
set -euo pipefail
cd "$(dirname "$0")/.."

CXX=${CXX:-g++}
OUT=${SPM_TEST_OUT:-/tmp/spm_host_tests}
mkdir -p "$OUT"

run() {
  echo ">>> $*"
  "$@"
}

run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/net_test.cpp source/ghjson.cpp -o "$OUT/net_test"
run "$OUT/net_test"

run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/core_test.cpp source/core.cpp source/preset.cpp source/strings.cpp -o "$OUT/core_test"
run "$OUT/core_test"

run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/compat_test.cpp source/compat.cpp source/strings.cpp -o "$OUT/compat_test"
run "$OUT/compat_test"

# 3.6.1 版本指纹：哈希缓存/台账解析、归一化、反查与去重（纯逻辑）
run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/verhash_test.cpp source/verhash.cpp -o "$OUT/verhash_test"
run "$OUT/verhash_test"

run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/host_test.cpp source/font.cpp source/font_data.cpp -o "$OUT/host_test"
run "$OUT/host_test"

# 3.7.2 空文件夹清理：白名单/层级判定 + 临时目录树扫描与 rmdir 行为
run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/emptydir_test.cpp source/emptydir.cpp -o "$OUT/emptydir_test"
run "$OUT/emptydir_test"

if printf '#include <zlib.h>\n' | "$CXX" -E - >/dev/null 2>&1; then
  run "$CXX" -std=c++17 -Wall -Wextra -Isource tools/unzip_test.cpp source/unzip.cpp -lz -o "$OUT/unzip_test"
  run "$OUT/unzip_test"
  run "$CXX" -std=gnu++17 -Wall -Wextra -Isource tools/mcp_test.cpp source/mcp.cpp source/unzip.cpp -lz -lpthread -o "$OUT/mcp_test"
  run "$OUT/mcp_test"
else
  echo "NOTE: zlib headers unavailable; fallback to MCP_TEST_NO_ZLIB (unzip_test skipped)"
  run "$CXX" -std=gnu++17 -Wall -Wextra -DMCP_TEST_NO_ZLIB -Isource tools/mcp_test.cpp source/mcp.cpp -lpthread -o "$OUT/mcp_test"
  run "$OUT/mcp_test"
fi
