// 页面背景图解码与绘制。
// 图像实体：data/bg.jpg（1280x720，NEXUS 蓝地球：行星弧线 + 蓝色大气辉光 + 星点）。
// JPEG 字节流由 tools/gen_bg.py 生成为 source/bg_jpg.cpp（bg_jpg / bg_jpg_len）链进 NRO；
// 宿主机预览构建（-DBG_HOST_FILE=...）则直接从磁盘读 JPEG。
#include "bg.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

#ifndef BG_HOST_FILE
extern "C" {
extern const unsigned char bg_jpg[];
extern const unsigned bg_jpg_len;
}
#endif

static const int BG_W = 1280;
static const int BG_H = 720;

static uint32_t g_px[BG_W * BG_H];
static bool     g_ok = false;

bool bgReady() { return g_ok; }

bool bgInit()
{
    if (g_ok) return true;

    int w = 0, h = 0, n = 0;
    unsigned char* img = nullptr;

#ifdef BG_HOST_FILE
    FILE* f = std::fopen(BG_HOST_FILE, "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) { std::fclose(f); return false; }
    unsigned char* buf = (unsigned char*)std::malloc((size_t)sz);
    if (!buf) { std::fclose(f); return false; }
    size_t got = std::fread(buf, 1, (size_t)sz, f);
    std::fclose(f);
    if (got != (size_t)sz) { std::free(buf); return false; }
    // STBI_NO_STDIO 下 stbi_load_from_memory 仍可用
    img = stbi_load_from_memory(buf, (int)sz, &w, &h, &n, 3);
    std::free(buf);
#else
    int sz = (int)bg_jpg_len;
    if (sz <= 0) return false;
    img = stbi_load_from_memory(bg_jpg, sz, &w, &h, &n, 3);
#endif

    if (!img || w <= 0 || h <= 0) {
        if (img) stbi_image_free(img);
        return false;
    }

    // 最近邻重采样到 1280x720（内嵌图本身就是 1280x720，这里是兜底）
    for (int y = 0; y < BG_H; y++) {
        int sy = (int)((long long)y * h / BG_H);
        const unsigned char* row = img + (size_t)sy * (size_t)w * 3;
        uint32_t* dst = g_px + (size_t)y * BG_W;
        for (int x = 0; x < BG_W; x++) {
            int sx = (int)((long long)x * w / BG_W);
            const unsigned char* p = row + (size_t)sx * 3;
            dst[x] = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | 0xFF000000u;
        }
    }
    stbi_image_free(img);
    g_ok = true;
    return true;
}

void bgDraw(uint8_t* fb, int stride, int w, int h)
{
    if (!g_ok || !fb || w <= 0 || h <= 0) return;
    int cw = (w < BG_W) ? w : BG_W;
    int ch = (h < BG_H) ? h : BG_H;
    size_t rowBytes = (size_t)cw * 4;
    for (int y = 0; y < ch; y++) {
        uint32_t* dst = (uint32_t*)(fb + (size_t)y * (size_t)stride);
        if (cw == BG_W) {
            std::memcpy(dst, g_px + (size_t)y * BG_W, rowBytes);
        } else {
            for (int x = 0; x < cw; x++) dst[x] = g_px[(size_t)y * BG_W + x];
        }
    }
}