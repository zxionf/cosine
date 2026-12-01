#include "pages.hpp"

#include "util.hpp"

#include <algorithm>

namespace gdemo::pages
{
void build_batching(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    const int n = std::clamp(ctx.options.density, 4, 24);
    c.text({-780.0f, -500.0f}, 22.0f, "批处理 / 裁剪：格子越多，draw call 不变", kInk);

    const float cell = 660.0f / static_cast<float>(n);
    for (int row = 0; row < n; ++row) {
        for (int col = 0; col < n; ++col) {
            const glm::vec4 base = ((row + col) % 2 == 0) ? kBlue : kPanel;
            const float shade = 0.55f + 0.45f * static_cast<float>(col + row) / (2.0f * n);
            const glm::vec4 color{base.r * shade, base.g * shade, base.b * shade, 1.0f};
            c.rect({-780.0f + static_cast<float>(col) * cell, -440.0f + static_cast<float>(row) * cell},
                   {cell - 2.0f, cell - 2.0f}, color);
        }
    }
    c.text({-780.0f, -440.0f + static_cast<float>(n) * cell + 10.0f}, 14.0f,
           count_label("cells", n * n), kMuted);

    const glm::vec4 colors[3] = {kGreen, kOrange, kPink};
    for (int i = 0; i < 3; ++i) {
        const float top = -440.0f + static_cast<float>(i) * 220.0f;
        const glm::vec2 origin{60.0f, top};
        c.push_clip(origin, {700.0f, 190.0f});
        c.gradient_rect(origin, {900.0f, 190.0f}, colors[i], kPanel);
        c.text({origin.x + 16.0f, origin.y + 16.0f}, 18.0f,
               label("clip card", static_cast<float>(i + 1)), kDarkInk);
        c.pop_clip();
        c.outline(origin, {700.0f, 190.0f}, 1.0f, kMuted);
    }
    c.text({60.0f, 236.0f}, 14.0f, "渐变按 900 宽画，超出 700 的部分被 scissor 裁掉",
           kMuted);

    const glm::vec2 raw{60.0f, 320.0f};
    c.gradient_rect(raw, {800.0f, 150.0f}, kBlue, kPanel);
    c.outline(raw, {700.0f, 150.0f}, 1.0f, kMuted);
    c.text({raw.x + 16.0f, raw.y + 16.0f}, 18.0f, "no clip · 渐变 800 / 框 700", kDarkInk);
    c.text({raw.x, raw.y + 164.0f}, 14.0f,
           "同一渐变不裁剪：右侧溢出 100 照样画出 —— 裁剪切的是 batch，不是几何", kMuted);
}
} // namespace gdemo::pages
