// primitive_demo 图元像素对齐渲染快照安全网
// 固定 640x360 离屏渲染 Crisp / Smooth / FixedPhysical 图元 输出 FNV-1a 哈希
// 基线环境敏感（同 GPU/驱动/字体）；无 Vulkan 时 skip
#include "graphics/shapes.hpp"
#include "platform/png_writer.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "xel_application.hpp"

#include <cstdint>
#include <cstdio>
#include <memory>

namespace
{
using namespace xel;
namespace gfx = xel::graphics;

constexpr uint32_t kBaselineHash = 0x01534afe; // 首次运行记录

uint32_t fnv1a(const unsigned char* data, std::size_t n)
{
    uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < n; ++i) {
        h ^= data[i];
        h *= 16777619u;
    }
    return h;
}

class PrimitiveScene final : public ui::Node
{
public:
    glm::vec2 measure(glm::vec2) override { return {640.0f, 360.0f}; }
    bool hit_testable() const override { return false; }

    void paint(ui::PaintContext& ctx) const override
    {
        gfx::DrawList& list = ctx.list;
        gfx::draw_rounded_rect(list, {0, 0, bounds_.size.x, bounds_.size.y}, 0.0f,
                                 {0.065f, 0.075f, 0.10f, 1.0f});
        gfx::push_pixel_clip(list, {0.0f, 0.0f, bounds_.size.x, bounds_.size.y});

        // 参考网格 FixedPhysical 1px uniform physical spacing
        const float s = list.pixel_scale();
        const int cpx = std::max(1, static_cast<int>(std::lround(16.0f * s)));
        const int origin_x = static_cast<int>(std::lround(16.0f * s));
        const int origin_y = static_cast<int>(std::lround(16.0f * s));
        for (int x = origin_x; x <= static_cast<int>(bounds_.size.x * s); x += cpx) {
            gfx::append_fixed_vline(list, static_cast<float>(x) / s, 0.0f, bounds_.size.y,
                                    {1.0f, 1.0f, 1.0f, 0.10f});
        }
        for (int y = origin_y; y <= static_cast<int>(bounds_.size.y * s); y += cpx) {
            gfx::append_fixed_hline(list, 0.0f, static_cast<float>(y) / s, bounds_.size.x,
                                    {1.0f, 1.0f, 1.0f, 0.10f});
        }

        // Crisp 填充 + 量化边框 + 1px 量化线
        const glm::vec4 crisp{40.0f, 40.0f, 150.0f, 88.0f};
        gfx::append_pixel_rect(list, crisp, {0.18f, 0.30f, 0.42f, 1.0f});
        gfx::append_styled_frame(list, crisp, 0.0f, 1.0f, {0.45f, 0.9f, 1.0f, 1.0f},
                                 gfx::PrimitivePolicy{});
        gfx::append_pixel_rect(list, {40.0f, 146.0f, 150.0f,
                                      gfx::crisp_line_logical(list, 1.0f)},
                               {0.45f, 0.9f, 1.0f, 0.95f});

        // Smooth SDF 圆角矩形 + 圆角环 + 细线
        const glm::vec4 smooth{235.0f, 40.0f, 170.0f, 88.0f};
        gfx::append_smooth_rounded_rect(list, smooth, 14.0f, {0.22f, 0.38f, 0.30f, 0.85f});
        gfx::append_smooth_ring(list, smooth, 14.0f, 1.5f, {0.65f, 0.95f, 0.72f, 1.0f});
        gfx::append_smooth_rounded_rect(list, {235.0f, 146.0f, 170.0f, 1.5f}, 0.75f,
                                        {0.65f, 0.95f, 0.72f, 0.95f});

        // FixedPhysical 边框 + 辅助线 + 极小边框退化
        const glm::vec4 fixed{450.0f, 40.0f, 150.0f, 88.0f};
        gfx::append_pixel_rect(list, fixed, {0.30f, 0.24f, 0.22f, 1.0f});
        gfx::PrimitivePolicy fixed_policy;
        fixed_policy.line_mode = gfx::LineWidthMode::FixedPhysical;
        gfx::append_styled_frame(list, fixed, 0.0f, 1.0f, {1.0f, 0.68f, 0.45f, 1.0f},
                                 fixed_policy);
        gfx::append_fixed_hline(list, 450.0f, 146.0f, 150.0f, {1.0f, 0.68f, 0.45f, 0.95f});
        gfx::append_crisp_frame(list, {450.0f, 180.0f, 2.0f, 2.0f}, 1.0f,
                                {1.0f, 1.0f, 1.0f, 0.8f});

        // Smooth 裁剪带 1px 余量
        gfx::push_smooth_rounded_clip(list, {40.0f, 190.0f, 260.0f, 110.0f}, 24.0f, 1.0f);
        gfx::append_pixel_rect(list, {40.0f, 190.0f, 14.0f, 14.0f}, {1.0f, 0.4f, 0.4f, 0.9f});
        gfx::append_smooth_circle(list, {50.0f, 202.0f}, 10.0f, {1.0f, 0.9f, 0.3f, 0.8f});
        gfx::append_smooth_rounded_rect(list, {50.0f, 200.0f, 240.0f, 90.0f}, 20.0f,
                                        {0.35f, 0.28f, 0.55f, 0.8f});
        gfx::append_smooth_ring(list, {50.0f, 200.0f, 240.0f, 90.0f}, 20.0f, 2.0f,
                                {0.78f, 0.72f, 1.0f, 1.0f});
        list.pop_clip();

        list.pop_clip();

        // Crisp GPU 二值覆盖路径：斜线 圆 环 圆角矩形 三角形 顶点数恒定
        gfx::ShapeStyle crisp_style = gfx::pixel_style();
        crisp_style.snap_physical = false;
        crisp_style.stroke = {0.45f, 0.90f, 1.0f, 1.0f};
        crisp_style.stroke_width = 2.0f;
        gfx::Primitive crisp_line;
        crisp_line.shape = gfx::PrimitiveShape::Segment;
        crisp_line.a = {380.0f, 220.0f};
        crisp_line.b = {590.0f, 310.0f};
        crisp_line.style = crisp_style;
        gfx::draw_primitive(list, crisp_line);

        gfx::Primitive crisp_circle;
        crisp_circle.shape = gfx::PrimitiveShape::Circle;
        crisp_circle.center = {420.0f, 290.0f};
        crisp_circle.radius = 26.0f;
        crisp_circle.style = crisp_style;
        crisp_circle.style.fill = {1.0f, 0.55f, 0.35f, 0.9f};
        crisp_circle.style.stroke = {0, 0, 0, 0};
        crisp_circle.style.stroke_width = 0.0f;
        gfx::draw_primitive(list, crisp_circle);

        gfx::Primitive crisp_rr;
        crisp_rr.shape = gfx::PrimitiveShape::RoundedRect;
        crisp_rr.rect = {470.0f, 235.0f, 90.0f, 60.0f};
        crisp_rr.radius = 14.0f;
        crisp_rr.style = crisp_style;
        crisp_rr.style.fill = {0.25f, 0.45f, 0.35f, 0.85f};
        gfx::draw_primitive(list, crisp_rr);

        gfx::Primitive crisp_tri;
        crisp_tri.shape = gfx::PrimitiveShape::Triangle;
        crisp_tri.a = {540.0f, 320.0f};
        crisp_tri.b = {610.0f, 320.0f};
        crisp_tri.c = {575.0f, 270.0f};
        crisp_tri.style = crisp_style;
        crisp_tri.style.fill = {0.85f, 0.80f, 0.35f, 0.9f};
        crisp_tri.style.stroke = {0, 0, 0, 0};
        crisp_tri.style.stroke_width = 0.0f;
        gfx::draw_primitive(list, crisp_tri);
    }
};
} // namespace

int main()
{
    try {
        Application app{{640, 360, "primitive snapshot"}};
        auto scene = std::make_unique<PrimitiveScene>();
        scene->set_pos(0.0f, 0.0f);
        scene->set_size(640.0f, 360.0f);
        app.ui().root().add(std::move(scene));
        app.ui().tick();
        auto pixels = app.gfx().capture(app.ui().root(), 640, 360);
        if (pixels.empty()) {
            std::printf("skip: render_offscreen returned empty\n");
            return 0;
        }
        const uint32_t hash = fnv1a(pixels.data(), pixels.size());
        std::printf("primitive snapshot: %zu pixels, fnv1a=%08x\n", pixels.size(), hash);
        if (kBaselineHash == 0) {
            std::printf("record baseline: set kBaselineHash = 0x%08x\n", hash);
            return 0;
        }
        if (hash != kBaselineHash) {
            std::printf("FAIL: expected %08x\n", kBaselineHash);
            xel::backend::write_png("primitive_snapshot.png", 640, 360, pixels);
            return 1;
        }
        std::printf("snapshot match\n");
        return 0;
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
        return 0;
    }
}
