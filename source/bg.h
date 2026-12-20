// 页面背景图（内嵌 JPEG，启动时解码一次并缓存为 1280x720 的 RGBA_8888 像素）
#pragma once
#include <stdint.h>

// 解码内嵌背景图（data/bg.jpg → bg_jpg / bg_jpg_end）。成功返回 true；可重复调用。
bool bgInit();

// 是否已就绪
bool bgReady();

// 把背景铺到帧缓冲（w/h 固定 1280x720，stride 为字节跨距）
void bgDraw(uint8_t* fb, int stride, int w, int h);