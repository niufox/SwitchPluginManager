// 主机端冒烟测试：只在 macOS/Linux 上编译 font.cpp + font_data.cpp，
// 验证 UTF-8 解码、字宽计算、位图渲染是否正常（不依赖 libnx）。
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "font.h"

static int g_fail = 0, g_pass = 0;
static void check(bool ok, const char* what)
{
    if (ok) g_pass++;
    else { g_fail++; printf("FAIL: %s\n", what); }
}

int main()
{
    // UTF-8 解码边界：合法字符 + 截断/非法续字节都返回 0xFFFD 且只前进 1 字节，不越界读
    {
        uint32_t cp = 0;
        check(font_utf8_next("", &cp) == 0, "utf8 empty");
        check(font_utf8_next("A", &cp) == 1 && cp == 'A', "utf8 ascii");
        check(font_utf8_next("\xE4\xB8\xAD", &cp) == 3 && cp == 0x4E2D, "utf8 3-byte CJK");
        check(font_utf8_next("\xF0\x9F\x98\x80", &cp) == 4 && cp == 0x1F600, "utf8 4-byte emoji");
        check(font_utf8_next("\xC3", &cp) == 1 && cp == 0xFFFD, "utf8 truncated 2-byte");
        check(font_utf8_next("\xE4\xB8", &cp) == 1 && cp == 0xFFFD, "utf8 truncated 3-byte");
        check(font_utf8_next("\xF0\x9F\x98", &cp) == 1 && cp == 0xFFFD, "utf8 truncated 4-byte");
        check(font_utf8_next("\xE4\x28\xAD", &cp) == 1 && cp == 0xFFFD, "utf8 bad continuation");
        check(font_utf8_next("\xFF", &cp) == 1 && cp == 0xFFFD, "utf8 invalid lead byte");
    }

    const char* samples[] = {
        "Plugin Manager v1.0",
        "插件管理器 已装插件",
        "Менеджер плагинов сбоев",
        "sys-patch 1.6.3.0 已启用",
    };
    for (auto s : samples) {
        printf("w=%4d  %s\n", font_width(s), s);
        check(font_width(s) > 0, "font_width positive");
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
    check(lit > 500, "glyph pixels rendered");

    // 换行测试
    memset(buf, 0, sizeof(buf));
    int endy = font_draw_wrapped(buf, stride, W, H, 0, 0, 120, "插件管理器 已装插件 Plugin Manager", 0xFFFFFFFFu);
    printf("wrapped end y: %d\n", endy);
    check(endy > 0, "wrapped text advances y");

    printf("host_test: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
