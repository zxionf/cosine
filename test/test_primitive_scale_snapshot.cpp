// Crisp / Smooth / FixedPhysical 对比场景在多 ui_scale 下的 GPU 快照基线
// 固定 640x360 离屏目标 分别以 0.75 / 1.0 / 1.5 / 2.0 / 4.0 逻辑缩放渲染
// 基线环境敏感（同 GPU/驱动）；无 Vulkan 时 skip
#include "platform/png_writer.hpp"
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/primitive.hpp"
#include "xel_application.hpp"

#include <cstdint>
#include <cstdio>
#include <string>

namespace
{
using namespace xel;
namespace gfx = xel::graphics;

constexpr uint32_t kTargetWidth = 640;
constexpr uint32_t kTargetHeight = 360;
constexpr float kScales[] = {0.75f, 1.0f, 1.5f, 2.0f, 4.0f};
constexpr uint32_t kBaselines[] = {0xa7a30e84, 0xb4036404, 0xd3a651f4, 0xc7eb7e19, 0xa536176b};

uint32_t fnv1a(const unsigned char* data, std::size_t n)
{
    uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < n; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

class ScaleComparisonScene final : public gfx::Drawable
{
public:
    ScaleComparisonScene(float logical_w, float logical_h)
        : w_{logical_w}, h_{logical_h}
    {}

    void append_to(gfx::DrawList& list) const override
    {
        const float s = list.pixel_scale();
        const float w = w_;
        const float h = h_;

        // 背景走 Smooth SDF 不参与 Crisp 像素扫描
        gfx::Primitive backdrop;
        backdrop.shape = gfx::PrimitiveShape::RoundedRect;
        backdrop.rect = {0.0f, 0.0f, w, h};
        backdrop.radius = 0.0f;
        backdrop.style.fill = {0.065f, 0.075f, 0.10f, 1.0f};
        backdrop.style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
        backdrop.style.stroke_width = 0.0f;
        backdrop.style.raster = gfx::RasterMode::Smooth;
        backdrop.style.snap_physical = false;
        gfx::draw_primitive(list, backdrop);

        // FixedPhysical 16px 物理参考网格
        const int step = std::max(1, static_cast<int>(std::lround(16.0f * s)));
        const int pw = static_cast<int>(std::lround(w * s));
        const int ph = static_cast<int>(std::lround(h * s));
        const glm::vec4 grid{1.0f, 1.0f, 1.0f, 0.10f};
        for (int x = step; x < pw; x += step) {
            gfx::append_fixed_vline(list, static_cast<float>(x) / s, 0.0f, h, grid);
        }
        for (int y = step; y < ph; y += step) {
            gfx::append_fixed_hline(list, 0.0f, static_cast<float>(y) / s, w, grid);
        }

        const float margin = std::max(2.0f, w * 0.035f);
        const float gap = std::max(2.0f, w * 0.025f);
        const float card_w = std::max(4.0f, (w - margin * 2.0f - gap * 2.0f) / 3.0f);
        const float card_h = std::max(4.0f, h * 0.46f);
        const float y0 = std::max(2.0f, h * 0.10f);

        const glm::vec4 accent_crisp{0.42f, 0.82f, 1.0f, 1.0f};
        const glm::vec4 accent_smooth{0.56f, 0.95f, 0.68f, 1.0f};
        const glm::vec4 accent_fixed{1.0f, 0.70f, 0.42f, 1.0f};

        // Crisp：rect + 量化边框 + 斜线 + 折线
        const glm::vec4 crisp_rect{margin, y0, card_w, card_h};
        gfx::Primitive crisp_card;
        crisp_card.shape = gfx::PrimitiveShape::Rect;
        crisp_card.rect = crisp_rect;
        crisp_card.style.fill = {0.18f, 0.30f, 0.42f, 1.0f};
        crisp_card.style.stroke = accent_crisp;
        crisp_card.style.stroke_width = 1.25f;
        crisp_card.style.raster = gfx::RasterMode::Crisp;
        crisp_card.style.width_mode = gfx::WidthScaleMode::Quantized;
        crisp_card.style.snap_physical = true;
        gfx::draw_primitive(list, crisp_card);
        gfx::Primitive crisp_line;
        crisp_line.shape = gfx::PrimitiveShape::Segment;
        crisp_line.a = {crisp_rect.x + card_w * 0.12f, crisp_rect.y + card_h * 0.78f};
        crisp_line.b = {crisp_rect.x + card_w * 0.88f, crisp_rect.y + card_h * 0.22f};
        crisp_line.style = crisp_card.style;
        crisp_line.style.fill = {0, 0, 0, 0};
        crisp_line.style.stroke = {0.72f, 0.95f, 1.0f, 0.9f};
        crisp_line.style.stroke_width = 1.25f;
        crisp_line.style.cap = gfx::LineCap::Butt;
        gfx::draw_primitive(list, crisp_line);

        // Smooth：圆角矩形 + 环 + 圆角线 + 椭圆环
        const glm::vec4 smooth_rect{margin + card_w + gap, y0, card_w, card_h};
        gfx::Primitive smooth_card;
        smooth_card.shape = gfx::PrimitiveShape::RoundedRect;
        smooth_card.rect = smooth_rect;
        smooth_card.radius = std::min(card_w, card_h) * 0.24f;
        smooth_card.style.fill = {0.22f, 0.38f, 0.30f, 0.85f};
        smooth_card.style.stroke = accent_smooth;
        smooth_card.style.stroke_width = 1.25f;
        smooth_card.style.raster = gfx::RasterMode::Smooth;
        smooth_card.style.width_mode = gfx::WidthScaleMode::Continuous;
        smooth_card.style.min_physical_px = 0.75f;
        smooth_card.style.snap_physical = false;
        gfx::draw_primitive(list, smooth_card);
        gfx::Primitive smooth_line;
        smooth_line.shape = gfx::PrimitiveShape::Segment;
        smooth_line.a = {smooth_rect.x + card_w * 0.15f, smooth_rect.y + card_h * 0.75f};
        smooth_line.b = {smooth_rect.x + card_w * 0.85f, smooth_rect.y + card_h * 0.25f};
        smooth_line.style = smooth_card.style;
        smooth_line.style.fill = {0, 0, 0, 0};
        smooth_line.style.stroke = {0.80f, 1.0f, 0.84f, 0.90f};
        smooth_line.style.stroke_width = 1.5f;
        smooth_line.style.cap = gfx::LineCap::Round;
        gfx::draw_primitive(list, smooth_line);
        gfx::Primitive smooth_ring;
        smooth_ring.shape = gfx::PrimitiveShape::EllipseRing;
        smooth_ring.center = {smooth_rect.x + card_w * 0.5f, smooth_rect.y + card_h * 0.5f};
        smooth_ring.rx = std::min(card_w, card_h) * 0.34f;
        smooth_ring.ry = std::min(card_w, card_h) * 0.20f;
        smooth_ring.style = smooth_card.style;
        smooth_ring.style.fill = {0, 0, 0, 0};
        smooth_ring.style.stroke_width = 1.5f;
        gfx::draw_primitive(list, smooth_ring);

        // FixedPhysical：矩形 + 1px 边框 + 正交线
        const glm::vec4 fixed_rect{margin + (card_w + gap) * 2.0f, y0, card_w, card_h};
        gfx::Primitive fixed_card;
        fixed_card.shape = gfx::PrimitiveShape::Rect;
        fixed_card.rect = fixed_rect;
        fixed_card.style.fill = {0.30f, 0.24f, 0.22f, 1.0f};
        fixed_card.style.stroke = accent_fixed;
        fixed_card.style.stroke_width = 1.25f;
        fixed_card.style.raster = gfx::RasterMode::Crisp;
        fixed_card.style.width_mode = gfx::WidthScaleMode::FixedPhysical;
        fixed_card.style.fixed_physical_px = 1.0f;
        fixed_card.style.snap_physical = true;
        gfx::draw_primitive(list, fixed_card);
        gfx::append_fixed_hline(list, fixed_rect.x + card_w * 0.15f,
                                fixed_rect.y + card_h * 0.50f, card_w * 0.70f,
                                {1.0f, 0.68f, 0.45f, 0.95f});
        gfx::append_fixed_vline(list, fixed_rect.x + card_w * 0.50f,
                                fixed_rect.y + card_h * 0.22f, card_h * 0.56f,
                                {1.0f, 0.68f, 0.45f, 0.95f});

        // Smooth 圆角裁剪 + Crisp 边缘交叉
        const glm::vec4 clip_rect{margin, h * 0.62f, std::max(4.0f, w - margin * 2.0f),
                                  std::max(4.0f, h * 0.30f)};
        gfx::push_smooth_rounded_clip(list, clip_rect, std::min(w, h) * 0.07f, 1.0f);
        gfx::append_pixel_rect(list, {clip_rect.x, clip_rect.y, clip_rect.z * 0.10f,
                                      clip_rect.w * 0.30f},
                               {1.0f, 0.40f, 0.40f, 0.9f});
        gfx::append_smooth_circle(list, {clip_rect.x + clip_rect.z * 0.22f,
                                         clip_rect.y + clip_rect.w * 0.45f},
                                  std::min(w, h) * 0.08f, {1.0f, 0.90f, 0.30f, 0.8f});
        gfx::append_smooth_ring(list,
                                {clip_rect.x + clip_rect.z * 0.38f,
                                 clip_rect.y + clip_rect.w * 0.15f, clip_rect.z * 0.54f,
                                 clip_rect.w * 0.70f},
                                std::min(w, h) * 0.04f, 1.5f,
                                {0.78f, 0.72f, 1.0f, 0.95f});
        list.pop_clip();
    }

private:
    float w_ = 1.0f;
    float h_ = 1.0f;
};
} // namespace

int main()
{
    try {
        Application app{{static_cast<int>(kTargetWidth), static_cast<int>(kTargetHeight),
                         "primitive scale snapshot"}};
        bool failed = false;
        bool has_zero = false;
        for (std::size_t i = 0; i < sizeof(kScales) / sizeof(kScales[0]); ++i) {
            const float scale = kScales[i];
            ScaleComparisonScene scene{static_cast<float>(kTargetWidth) / scale,
                                       static_cast<float>(kTargetHeight) / scale};
            const graphics::Scene3D empty_scene{};
            const auto pixels = app.renderer().capture_scene3d(
                empty_scene, scene, kTargetWidth, kTargetHeight, scale);
            if (pixels.empty()) {
                std::printf("skip: render returned empty\n");
                return 0;
            }
            const uint32_t hash = fnv1a(pixels.data(), pixels.size());
            std::printf("primitive scale snapshot %.2fx: %zu pixels, fnv1a=%08x\n",
                        static_cast<double>(scale), pixels.size(), hash);
            if (kBaselines[i] == 0) {
                has_zero = true;
            } else if (hash != kBaselines[i]) {
                std::printf("FAIL %.2fx: expected %08x\n", static_cast<double>(scale),
                            kBaselines[i]);
                const std::string name = "primitive_scale_" +
                    std::to_string(i) + ".png";
                xel::backend::write_png(name, static_cast<int>(kTargetWidth),
                                        static_cast<int>(kTargetHeight), pixels);
                failed = true;
            }
        }
        if (has_zero) return 0;
        if (failed) return 1;
        std::printf("primitive scale snapshots match\n");
        return 0;
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }
}
