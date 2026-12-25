#pragma once
// 内置根证书（仅公共根 CA，用于 HTTPS 校验；构建时从系统 CA 包提取，见 docs/P0-HARDENING-3.6.md）
extern const char* const kRootCaPem;
