#include "pages.hpp"

#include "util.hpp"

namespace gdemo::pages
{
void build_text(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    c.rect({-840.0f, -520.0f}, {1680.0f, 1040.0f}, {0.07f, 0.08f, 0.10f, 0.86f});
    c.text({-780.0f, -500.0f}, 22.0f, "字号阶梯 / 对齐 / 多行 / 缩放栅格化", kInk);

    const float sizes[6] = {12.0f, 16.0f, 22.0f, 30.0f, 42.0f, 58.0f};
    float y = -430.0f;
    for (const float size : sizes) {
        c.text({-780.0f, y}, size, "XEL graphics · 0123456789", kInk);
        c.text({-100.0f, y}, 12.0f, label("size", size), kMuted);
        y += size + 14.0f;
    }

    const float right = 780.0f;
    const char* const lines[3] = {"right aligned", "右对齐文本", "text_width() 反推起点"};
    y = -430.0f;
    for (const char* line : lines) {
        const float width = c.text_width(line, 18.0f);
        c.text({right - width, y}, 18.0f, line, kBlue);
        y += 30.0f;
    }

    c.text({-780.0f, 120.0f}, 18.0f, "多行（\\n 换行）：", kMuted);
    c.text({-780.0f, 150.0f}, 18.0f,
           "第一行：字号与行高成比例\n第二行：缩放时整体一起放大\n第三行：字形按整数像素尺寸重新栅格化",
           kInk);

    c.text({300.0f, 120.0f}, 96.0f, "Aa", kYellow);
    c.text({300.0f, 250.0f}, 14.0f, "96px 特写：放大后仍按实际字号栅格", kMuted);

    c.text({-780.0f, 320.0f}, 14.0f, "半透明文字叠在色块上（预乘 alpha，不是单纯降不透明度）", kMuted);
    c.rect({-780.0f, 350.0f}, {740.0f, 110.0f}, kViolet);
    c.text({-764.0f, 366.0f}, 46.0f, "alpha 0.5", {0.0f, 0.0f, 0.0f, 0.5f});
    c.rect({20.0f, 350.0f}, {740.0f, 110.0f}, kYellow);
    c.text({36.0f, 366.0f}, 46.0f, "alpha 0.5", {0.0f, 0.0f, 0.0f, 0.5f});

    c.text({-780.0f, 485.0f}, 14.0f, "文字与图元共用同一套预乘 alpha，颜色一致", kMuted);
}
} // namespace gdemo::pages
