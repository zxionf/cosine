#include "pages.hpp"

#include "sdf.hpp"
#include "util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace gdemo::pages
{
namespace
{
struct SdfDrawStats
{
    int samples = 0;
    int cells = 0;
    float step = 0.0f;
};

// screen_step 是希望的单格屏幕边长；上限 96×72 格，避免缩小时顶点爆炸。
template <typename DistanceFn>
SdfDrawStats draw_sdf(Canvas& c, glm::vec2 origin, glm::vec2 size, float screen_step,
                      glm::vec4 color, DistanceFn distance)
{
    const float zoom = std::max(c.camera().zoom, 1e-3f);
    const float step = std::max({screen_step / zoom, size.x / 96.0f, size.y / 72.0f});
    const glm::vec2 half = size * 0.5f;
    SdfDrawStats stats;
    stats.step = step;
    for (float y = 0.0f; y < size.y; y += step) {
        for (float x = 0.0f; x < size.x; x += step) {
            ++stats.cells;
            const glm::vec2 local{x + step * 0.5f, y + step * 0.5f};
            const float d = distance(local - half, half);
            const float alpha = sdf::coverage(d, step);
            if (alpha <= 0.0f) continue;
            ++stats.samples;
            c.rect(origin + glm::vec2{x, y}, {step + 0.4f, step + 0.4f},
                   {color.r, color.g, color.b, color.a * alpha});
        }
    }
    return stats;
}

glm::vec4 field_color(float d, float span)
{
    const float t = std::clamp(d / span, -1.0f, 1.0f);
    if (std::fabs(d) < span * 0.012f) return {0.95f, 0.96f, 0.98f, 1.0f};
    if (t < 0.0f) return glm::mix(kBlue * 0.6f, kBlue, 1.0f + t);
    return glm::mix(kPanel, kOrange, t);
}

using FieldFn = std::function<float(glm::vec2, glm::vec2)>;

void draw_sdf_field(Canvas& c, glm::vec2 origin, glm::vec2 size, float step, float span,
                    const FieldFn& distance)
{
    const glm::vec2 half = size * 0.5f;
    for (float y = 0.0f; y < size.y; y += step) {
        for (float x = 0.0f; x < size.x; x += step) {
            const glm::vec2 local{x + step * 0.5f, y + step * 0.5f};
            const float d = distance(local - half, half);
            c.rect(origin + glm::vec2{x, y}, {step + 0.4f, step + 0.4f}, field_color(d, span));
        }
    }
}
} // namespace

void build_sdf(PageContext& ctx)
{
    Canvas& c = ctx.canvas;
    c.text({-780.0f, -500.0f}, 22.0f, "SDF 对照：几何细分 vs 距离场采样", kInk);
    c.text({-780.0f, -462.0f}, 14.0f,
           "同一圆角矩形：左侧把边界拆成三角形（半径 56 → 每角 16 段），右侧逐格算到边界的距离",
           kMuted);

    const glm::vec2 box{340.0f, 220.0f};
    const float radius = 56.0f;
    const glm::vec2 geo_origin{-780.0f, -420.0f};
    const glm::vec2 sdf_origin{-400.0f, -420.0f};

    c.text({geo_origin.x, geo_origin.y - 22.0f}, 14.0f, "几何：rounded_rect", kMuted);
    c.rounded_rect(geo_origin, box, radius, kViolet);

    c.text({sdf_origin.x, sdf_origin.y - 22.0f}, 14.0f, "SDF：逐格覆盖率", kMuted);
    const SdfDrawStats box_stats = draw_sdf(
        c, sdf_origin, box, 1.5f, kViolet, [radius](glm::vec2 p, glm::vec2 half) {
            return sdf::rounded_box(p, half, radius);
        });

    const glm::vec2 circle_center_a{-610.0f, -90.0f};
    const glm::vec2 circle_center_b{-230.0f, -90.0f};
    const float circle_radius = 110.0f;
    c.text({circle_center_a.x - circle_radius, 60.0f}, 14.0f, "几何：circle", kMuted);
    c.circle(circle_center_a, circle_radius, kCyan);
    c.text({circle_center_b.x - circle_radius, 60.0f}, 14.0f, "SDF：逐格覆盖率", kMuted);
    draw_sdf(c, {circle_center_b.x - circle_radius, -200.0f},
             {circle_radius * 2.0f, circle_radius * 2.0f}, 1.5f, kCyan,
             [circle_radius](glm::vec2 p, glm::vec2) { return sdf::circle(p, circle_radius); });

    const glm::vec2 field_origin{60.0f, -420.0f};
    const glm::vec2 field_size{720.0f, 560.0f};
    c.text({field_origin.x, field_origin.y - 22.0f}, 14.0f,
           "SDF 距离场：蓝=内部，红=外部，白=零等值线", kMuted);
    draw_sdf_field(c, field_origin, field_size, 8.0f, 180.0f, [](glm::vec2 p, glm::vec2 half) {
        const float d_box = sdf::rounded_box(p, {half.x * 0.62f, half.y * 0.62f}, 60.0f);
        const float d_circle = sdf::circle(p - glm::vec2{half.x * 0.62f, 0.0f}, 70.0f);
        return std::min(d_box, d_circle);
    });
    c.outline(field_origin, field_size, 1.0f, kMuted);

    c.text({-780.0f, 220.0f}, 14.0f,
           "几何：顶点数固定（半径 56 → 每角 16 段），放大后是折线", kMuted);

    char sdf_text[200];
    std::snprintf(sdf_text, sizeof(sdf_text),
                  "SDF：%d 格 / 步长 %.2f world（屏幕 %.1fpx）→ %d 顶点；预算固定，放大后格子跟着变大",
                  box_stats.cells, static_cast<double>(box_stats.step),
                  static_cast<double>(box_stats.step * c.camera().zoom), box_stats.samples * 4);
    c.text({-780.0f, 248.0f}, 14.0f, sdf_text, kMuted);

    c.text({-780.0f, 276.0f}, 14.0f,
           "两者都是近似：几何受段数限制（放大见折线），CPU-SDF 受采样预算限制（放大见阶梯）", kMuted);

    c.text({-780.0f, 310.0f}, 14.0f,
           "SDF 的参数化：同一个 rounded_box，半径 0 / 32 / 64（格数不变，轮廓跟着变）", kMuted);
    const float radii[3] = {0.0f, 32.0f, 64.0f};
    for (int i = 0; i < 3; ++i) {
        const glm::vec2 origin{-780.0f + static_cast<float>(i) * 230.0f, 330.0f};
        const glm::vec4 tint = (i == 2) ? kGreen : kViolet;
        draw_sdf(c, origin, {200.0f, 120.0f}, 2.5f, tint, [&](glm::vec2 p, glm::vec2 half) {
            return sdf::rounded_box(p, half, radii[i]);
        });
        char text[48];
        std::snprintf(text, sizeof(text), "radius %.0f", static_cast<double>(radii[i]));
        c.text({origin.x, origin.y + 128.0f}, 14.0f, text, kMuted);
    }

    const char* const csg_names[3] = {"并集 min(a, b)", "交集 max(a, b)", "差集 max(a, -b)"};
    for (int i = 0; i < 3; ++i) {
        const glm::vec2 origin{60.0f + static_cast<float>(i) * 245.0f, 190.0f};
        const glm::vec2 size{210.0f, 210.0f};
        draw_sdf_field(c, origin, size, 8.0f, 90.0f, [i](glm::vec2 p, glm::vec2) {
            const float a = sdf::circle(p - glm::vec2{-28.0f, -22.0f}, 62.0f);
            const float b = sdf::circle(p - glm::vec2{30.0f, 24.0f}, 48.0f);
            if (i == 0) return std::min(a, b);
            if (i == 1) return std::max(a, b);
            return std::max(a, -b);
        });
        c.outline(origin, size, 1.0f, kMuted);
        c.text({origin.x, origin.y + 216.0f}, 14.0f, csg_names[i], kMuted);
    }

    c.text({60.0f, 468.0f}, 14.0f,
           "GPU 上的 SDF 在 fragment 里按像素算距离，与 zoom 无关：那是分辨率无关的那一档", kMuted);
}
} // namespace gdemo::pages
