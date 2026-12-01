#include "pages.hpp"

#include "util.hpp"

#include <cmath>
#include <vector>

namespace gdemo::pages
{
void build_lines(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    const float time = ctx.time;
    c.text({-780.0f, -500.0f}, 22.0f, "线宽 / 虚线 / 折线 / 采样曲线", kInk);

    c.rect({-790.0f, -445.0f}, {1580.0f, 330.0f}, kBackdrop);

    for (int i = 0; i < 6; ++i) {
        const float width = std::pow(2.0f, static_cast<float>(i));
        const float y = -420.0f + static_cast<float>(i) * 46.0f;
        c.line({-700.0f, y}, {-320.0f, y}, width, kInk);
        c.text({-780.0f, y - 11.0f}, 14.0f, label("width", width), kMuted);
    }

    c.dashed_line({-780.0f, -100.0f}, {-320.0f, -100.0f}, 3.0f, 16.0f, 10.0f, kBlue);
    c.dashed_line({-780.0f, -70.0f}, {-320.0f, -70.0f}, 2.0f, 4.0f, 4.0f, kBlue);
    c.text({-300.0f, -112.0f}, 14.0f, "dash 16/10", kMuted);
    c.text({-300.0f, -82.0f}, 14.0f, "dash 4/4", kMuted);

    std::vector<glm::vec2> zigzag;
    for (int i = 0; i < 24; ++i) {
        zigzag.push_back({-780.0f + static_cast<float>(i) * 20.0f,
                          -20.0f + ((i % 2 == 0) ? -40.0f : 40.0f)});
    }
    c.polyline(zigzag, 3.0f, kGreen);
    c.text({-300.0f, -30.0f}, 14.0f, "polyline 24 pts", kMuted);

    const auto sine = sample(400, [time](float t) {
        const float x = -780.0f + t * 1560.0f;
        return glm::vec2{x, 140.0f + 70.0f * std::sin(t * 12.0f + time * 0.8f)};
    });
    c.polyline(sine, 3.0f, kOrange);
    c.text({-780.0f, 40.0f}, 14.0f, "sine · 400 samples（随时间变化）", kMuted);

    c.rect({-790.0f, 285.0f}, {1580.0f, 190.0f}, kBackdrop);
    const float widths[5] = {3.0f, 2.0f, 1.5f, 1.0f, 0.5f};
    for (int i = 0; i < 5; ++i) {
        const float y = 300.0f + static_cast<float>(i) * 26.0f;
        c.line({-700.0f, y}, {780.0f, y}, widths[i], kInk);
        c.text({-780.0f, y - 10.0f}, 12.0f, label("width", widths[i]), kMuted);
    }
    c.text({-780.0f, 450.0f}, 14.0f,
           "同一条线在 0.5 / 1 / 1.5 / 2 / 3 世界宽度下：屏幕宽度下限 0.75px", kMuted);
}
} // namespace gdemo::pages
