// 主机端冒烟测试：只在 macOS/Linux 上编译 font.cpp + font_data.cpp，
// 验证 UTF-8 解码、字宽计算、位图渲染是否正常（不依赖 libnx）。
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "font.h"

int main()
{
    const char* samples[] = {
        "Plugin Manager v1.0",
        "插件管理器 已装插件",
        "Менеджер плагинов сбоев",
        "sys-patch 1.6.3.0 已启用",
    };
    for (auto s : samples) {
        printf("w=%4d  %s\n", font_width(s), s);
    }

    // 渲染一块画布，统计点亮像素
    const int W = 600, H = 60;
    const int stride = W * 4;
    static uint8_t buf[H * 600 * 4];
    memset(buf, 0, sizeof(buf));
    font_draw(buf, stride, W, H, 4, 4, "插件 AБ 1.6 — ok", 0xFFFFFFFFu);
    int lit = 0;
    for (int i = 0; i < H * W; i++) if (((uint32_t*)buf)[i]) lit++;
    printf("pixels lit: %d\n", lit);

    // 换行测试
    memset(buf, 0, sizeof(buf));
    int endy = font_draw_wrapped(buf, stride, W, H, 0, 0, 120, "插件管理器 已装插件 Plugin Manager", 0xFFFFFFFFu);
    printf("wrapped end y: %d\n", endy);
    return lit > 500 ? 0 : 1;
}
