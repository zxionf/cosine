#include "pages.hpp"

#include "util.hpp"

namespace gdemo::pages
{
void build_shapes(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    c.text({-780.0f, -500.0f}, 22.0f, "矩形 / 圆 / 环 / 圆角 / 三角 / 描边 / 渐变", kInk);

    for (int i = 0; i < 7; ++i) {
        const float x = -780.0f + static_cast<float>(i) * 224.0f;
        c.rect({x, -450.0f}, {180.0f, 150.0f}, kPalette[i]);
        c.text({x, -288.0f}, 14.0f, kPaletteNames[i], kMuted);
    }

    c.text({-780.0f, -252.0f}, 14.0f, "alpha 0.35 × 4（叠加顺序 = 提交顺序）", kMuted);
    c.rect({-780.0f, -232.0f}, {1560.0f, 200.0f}, kBackdrop);
    for (int i = 0; i < 4; ++i) {
        c.rect({-760.0f + static_cast<float>(i) * 366.0f, -222.0f}, {420.0f, 180.0f},
               {0.36f, 0.62f, 1.00f, 0.35f});
    }

    c.circle({-620.0f, 120.0f}, 96.0f, kBlue);
    c.ring({-380.0f, 120.0f}, 96.0f, 18.0f, kGreen);
    c.rounded_rect({-180.0f, 24.0f}, {192.0f, 192.0f}, 32.0f, kOrange);
    c.triangle({60.0f, 216.0f}, {180.0f, 24.0f}, {300.0f, 216.0f}, kPink);
    c.outline({360.0f, 24.0f}, {192.0f, 192.0f}, 4.0f, kInk);
    c.gradient_rect({600.0f, 24.0f}, {180.0f, 192.0f}, kViolet, kYellow);

    c.text({-620.0f, 250.0f}, 14.0f, "circle", kMuted);
    c.text({-380.0f, 250.0f}, 14.0f, "ring", kMuted);
    c.text({-180.0f, 250.0f}, 14.0f, "rounded", kMuted);
    c.text({60.0f, 250.0f}, 14.0f, "triangle", kMuted);
    c.text({360.0f, 250.0f}, 14.0f, "outline", kMuted);
    c.text({600.0f, 250.0f}, 14.0f, "gradient", kMuted);

    c.rect({-780.0f, 306.0f}, {1560.0f, 156.0f}, kBackdrop);
    c.text({-780.0f, 320.0f}, 14.0f, "圆角半径 8 / 32 / 45（已到半边高）：角上扇形段数随屏幕半径增加",
           kMuted);
    const float radii[3] = {8.0f, 32.0f, 45.0f};
    for (int i = 0; i < 3; ++i) {
        c.rounded_rect({-780.0f + static_cast<float>(i) * 200.0f, 350.0f}, {170.0f, 90.0f},
                       radii[i], kViolet);
    }
    c.text({-180.0f, 320.0f}, 14.0f, "描边宽度 1 / 4 / 10（屏幕下限 0.75px）", kMuted);
    const float outlines[3] = {1.0f, 4.0f, 10.0f};
    for (int i = 0; i < 3; ++i) {
        c.outline({-180.0f + static_cast<float>(i) * 200.0f, 350.0f}, {170.0f, 90.0f},
                  outlines[i], kCyan);
    }
    c.text({-780.0f, 470.0f}, 14.0f,
           "放大/缩小看：线宽、圆角段数、圆的段数都按屏幕尺寸重算", kMuted);
}
} // namespace gdemo::pages
