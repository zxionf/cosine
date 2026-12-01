#include "pages.hpp"

#include "util.hpp"

#include <cmath>
#include <vector>

namespace gdemo::pages
{
void build_curves(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    const float time = ctx.time;
    c.text({-780.0f, -500.0f}, 22.0f, "贝塞尔 / 极坐标 / 细分段数", kInk);

    const glm::vec2 p0{-780.0f, -360.0f};
    const glm::vec2 p1{-620.0f, 220.0f};
    const glm::vec2 p2{-460.0f, -360.0f};
    const int steps[3] = {8, 24, 96};
    const glm::vec4 colors[3] = {kBlue, kGreen, kPink};
    for (int i = 2; i >= 0; --i) {
        const auto curve = sample(steps[i], [&](float t) { return quadratic(p0, p1, p2, t); });
        c.polyline(curve, i == 0 ? 3.0f : 1.5f, colors[i]);
    }
    c.text({-780.0f, -390.0f}, 14.0f, "quadratic · 96 / 24 / 8 段叠加（8 段最粗）", kMuted);

    const glm::vec2 q0{-380.0f, -360.0f};
    const glm::vec2 q1{-300.0f, 260.0f};
    const glm::vec2 q2{-140.0f, -400.0f};
    const glm::vec2 q3{-40.0f, -360.0f};
    for (int i = 2; i >= 0; --i) {
        const auto curve = sample(steps[i], [&](float t) { return cubic(q0, q1, q2, q3, t); });
        c.polyline(curve, i == 0 ? 3.0f : 1.5f, colors[i]);
    }
    c.text({-380.0f, -390.0f}, 14.0f, "cubic · 96 / 24 / 8 段叠加", kMuted);

    const glm::vec2 rose_center{220.0f, -140.0f};
    const auto rose = sample(720, [&](float t) {
        const float theta = t * 6.2831853f;
        const float r = 170.0f * std::cos(3.0f * theta);
        return rose_center + glm::vec2{r * std::cos(theta), r * std::sin(theta)};
    });
    c.polyline(rose, 2.0f, kViolet);
    c.text({100.0f, -390.0f}, 14.0f, "rose r = 170·cos 3θ", kMuted);

    const glm::vec2 spiral_center{600.0f, -140.0f};
    const auto spiral = sample(800, [&](float t) {
        const float theta = t * 18.8495559f + time * 0.6f;
        const float r = 12.0f + 9.0f * theta;
        return spiral_center + glm::vec2{r * std::cos(theta), r * std::sin(theta)};
    });
    c.polyline(spiral, 2.0f, kCyan);
    c.text({520.0f, -390.0f}, 14.0f, "spiral · 800 段", kMuted);

    const int segment_counts[3] = {12, 32, 96};
    for (int i = 0; i < 3; ++i) {
        const glm::vec2 center{-620.0f + static_cast<float>(i) * 260.0f, 240.0f};
        std::vector<glm::vec2> ring;
        const int count = segment_counts[i];
        for (int k = 0; k <= count; ++k) {
            const float theta = 6.2831853f * static_cast<float>(k) / static_cast<float>(count);
            ring.push_back(center + glm::vec2{90.0f * std::cos(theta), 90.0f * std::sin(theta)});
        }
        c.polyline(ring, 2.0f, kYellow);
        c.text({center.x - 60.0f, center.y + 110.0f}, 14.0f,
               label("segments", static_cast<float>(count)), kMuted);
    }
    c.text({-620.0f, 380.0f}, 14.0f,
           "Canvas::circle 的段数按屏幕半径自适应（放大后更圆）", kMuted);
}
} // namespace gdemo::pages
