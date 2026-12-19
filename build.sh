#!/usr/bin/env bash
# 一键构建 PluginManager.nro
set -e

cd "$(dirname "$0")"

if [ -z "${DEVKITPRO:-}" ]; then
  if [ -d /opt/devkitpro ]; then
    export DEVKITPRO=/opt/devkitpro
  else
    cat <<'MSG'
未找到 devkitPro。

macOS / Linux 安装（任选其一）：
  1) 官方安装包：https://github.com/devkitPro/pacman/releases
     下载后：sudo installer -pkg devkitpro-pacman-installer.pkg -target /
  2) 装好 pacman 后执行：
     sudo dkp-pacman -Syu
     sudo dkp-pacman -S switch-dev

Windows：
  下载 devkitPro 安装器 https://github.com/devkitPro/installer/releases
  勾选 "Switch development"，再用 MSYS2 环境执行 make。
MSG
    exit 1
  fi
fi

export DEVKITARM=${DEVKITARM:-$DEVKITPRO/devkitARM}
export DEVKITPPC=${DEVKITPPC:-$DEVKITPRO/devkitPPC}
export PATH=$DEVKITPRO/tools/bin:$PATH

# 只改了 strings.cpp 的文案时，重新生成位图字体（可选）
if command -v python3 >/dev/null 2>&1; then
  if [ "${REGEN_FONT:-0}" = "1" ]; then
    echo "[font] 重新生成 font_data.cpp"
    python3 tools/gen_font.py
  fi
fi

make -j"$( (command -v nproc >/dev/null && nproc) || sysctl -n hw.ncpu 2>/dev/null || echo 4 )"
echo
echo "构建完成：$(pwd)/PluginManager.nro"
ls -lh PluginManager.nro 2>/dev/null || true
