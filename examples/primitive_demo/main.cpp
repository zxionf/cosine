// primitive_demo：图元展示台
// 展示 Crisp / Smooth / FixedPhysical 三种像素对齐与缩放策略；左侧面板调节 ui_scale
//
// 环境变量：COSINE_EXIT_AFTER=秒；COSINE_EXPORT_PNG=路径；COSINE_EXPORT_DELAY=秒

#include "backend/render_backend.hpp"
#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/shapes/box.hpp"
#include "graphics/shapes/primitive.hpp"
#include "graphics/shapes/rectangle.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

namespace
{
using namespace xel;
namespace gfx = xel::graphics;

constexpr float kCellSize = 16.0f;

glm::vec2 logical_viewport(const Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

// 主区域：物理像素整数网格 + 三种图元策略示例 + 网格吸附单格选框
class GridSelector final : public ui::Node
{
public:
    glm::vec2 measure(glm::vec2) override { return {0.0f, 0.0f}; }
    bool hit_testable() const override { return true; }

    void set_pixel_scale(float scale)
    {
        scale_ = std::max(scale, 0.001f);
        recompute_hover();
        mark_layout_dirty();
    }

    void set_show_mode(int mode)
    {
        if (show_mode_ == mode) return;
        show_mode_ = mode;
        mark_layout_dirty();
    }

    void arrange(ui::Rect slot) override
    {
        set_geometry(slot);
        recompute_hover();
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        mouse_pos_ = pos;
        if (!bounds_.contains(pos)) {
            if (hovered_) {
                hovered_ = false;
                mark_layout_dirty();
            }
            return true;
        }
        hovered_ = true;
        recompute_hover();
        return true;
    }

    void on_mouse_leave() override
    {
        if (hovered_) {
            hovered_ = false;
            mark_layout_dirty();
        }
    }

    bool hovered() const { return hovered_; }
    int cell_x() const { return cell_x_; }
    int cell_y() const { return cell_y_; }
    int cell_px() const
    {
        return std::max(1, static_cast<int>(std::lround(kCellSize * scale_)));
    }

    void paint(ui::PaintContext& ctx) const override
    {
        gfx::DrawList& list = ctx.list;
        const glm::vec4 area{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        gfx::append_rounded_rect(list, area, 0.0f, {0.065f, 0.075f, 0.10f, 1.0f});
        gfx::push_pixel_clip(list, area);

        const float s = list.pixel_scale();
        const int origin_x = static_cast<int>(std::lround(bounds_.pos.x * s));
        const int origin_y = static_cast<int>(std::lround(bounds_.pos.y * s));
        const int cpx = cell_px();
        const int left = static_cast<int>(std::lround(bounds_.pos.x * s));
        const int top = static_cast<int>(std::lround(bounds_.pos.y * s));
        const int right = static_cast<int>(std::lround((bounds_.pos.x + bounds_.size.x) * s));
        const int bottom = static_cast<int>(std::lround((bounds_.pos.y + bounds_.size.y) * s));

        // Reference grid: FixedPhysical, 1 physical pixel, uniform physical spacing
        const glm::vec4 grid_color{1.0f, 1.0f, 1.0f, 0.06f};
        int nx = static_cast<int>(std::floor((left - origin_x) / static_cast<double>(cpx)));
        for (;; ++nx) {
            const int x = origin_x + nx * cpx;
            if (x > right) break;
            if (x < left) continue;
            gfx::append_fixed_vline(list, static_cast<float>(x) / s, bounds_.pos.y,
                                    bounds_.size.y, grid_color);
        }
        int ny = static_cast<int>(std::floor((top - origin_y) / static_cast<double>(cpx)));
        for (;; ++ny) {
            const int y = origin_y + ny * cpx;
            if (y > bottom) break;
            if (y < top) continue;
            gfx::append_fixed_hline(list, bounds_.pos.x, static_cast<float>(y) / s,
                                    bounds_.size.x, grid_color);
        }

        const bool show_crisp = show_mode_ == 0 || show_mode_ == 1;
        const bool show_smooth = show_mode_ == 0 || show_mode_ == 2;
        const bool show_fixed = show_mode_ == 0 || show_mode_ == 3;
        const float margin = 12.0f;
        const float sw = std::clamp((bounds_.size.x - margin * 4.0f) / 3.0f, 24.0f, 140.0f);
        const float sh = std::clamp(sw * 0.55f, 24.0f, 60.0f);
        const float y0 = bounds_.pos.y + margin;
        const float label_y = y0 + sh + 5.0f;
        const float line_y = y0 + sh + 22.0f;
        const float xs[3] = {bounds_.pos.x + margin,
                             bounds_.pos.x + margin * 2.0f + sw,
                             bounds_.pos.x + margin * 3.0f + sw * 2.0f};
        auto draw_label = [&](int idx, const char* text) {
            if (ctx.atlas != nullptr && xs[idx] + 4.0f < bounds_.pos.x + bounds_.size.x) {
                ctx.atlas->append_text(list, xs[idx], label_y, 11.0f, text,
                                       {0.78f, 0.84f, 0.92f, 1.0f});
            }
        };

        if (show_crisp) {
            const glm::vec4 box{xs[0], y0, sw, sh};
            gfx::append_pixel_rect(list, box, {0.18f, 0.30f, 0.42f, 1.0f});
            const gfx::PrimitivePolicy crisp_policy{};
            gfx::append_styled_frame(list, box, 0.0f, 1.0f, {0.45f, 0.9f, 1.0f, 1.0f},
                                     crisp_policy);
            // 1.0 逻辑像素 Crisp 线：1x=1px 1.5x=1px 2x=2px
            const gfx::PrimitivePolicy line_policy{};
            const float lt = gfx::primitive_line_width(list, 1.0f, line_policy);
            gfx::append_pixel_rect(list, {xs[0], line_y, sw, lt},
                                   {0.45f, 0.9f, 1.0f, 0.95f});
            draw_label(0, "Crisp");
        }
        if (show_smooth) {
            const glm::vec4 box{xs[1], y0, sw, sh};
            const float radius = std::min(14.0f, std::min(sw, sh) * 0.35f);
            gfx::append_smooth_rounded_rect(list, box, radius,
                                            {0.22f, 0.38f, 0.30f, 0.85f});
            gfx::append_smooth_ring(list, box, radius, 1.5f, {0.65f, 0.95f, 0.72f, 1.0f});
            gfx::append_smooth_rounded_rect(
                list, {xs[1], line_y, sw, 1.5f}, 0.75f, {0.65f, 0.95f, 0.72f, 0.95f});
            draw_label(1, "Smooth");
        }
        if (show_fixed) {
            const glm::vec4 box{xs[2], y0, sw, sh};
            gfx::append_pixel_rect(list, box, {0.30f, 0.24f, 0.22f, 1.0f});
            gfx::PrimitivePolicy fixed_policy;
            fixed_policy.line_mode = gfx::LineWidthMode::FixedPhysical;
            gfx::append_styled_frame(list, box, 0.0f, 1.0f, {1.0f, 0.68f, 0.45f, 1.0f},
                                     fixed_policy);
            gfx::append_fixed_hline(list, xs[2], line_y, sw, {1.0f, 0.68f, 0.45f, 0.95f});
            draw_label(2, "Fixed");
        }

        // Crisp 选框：先按物理像素网格对齐，再使用量化线宽
        if (hovered_ && bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) {
            const float x = static_cast<float>(origin_x + cell_x_ * cpx) / s;
            const float y = static_cast<float>(origin_y + cell_y_ * cpx) / s;
            const float size = static_cast<float>(cpx) / s;
            const glm::vec4 box{x, y, size, size};
            gfx::append_pixel_rect(list, box, {0.42f, 0.86f, 1.0f, 0.22f});
            gfx::append_styled_frame(list, box, 0.0f, 1.0f, {0.45f, 0.9f, 1.0f, 1.0f},
                                     gfx::PrimitivePolicy{});
        }
        list.pop_clip();
    }

private:
    void recompute_hover()
    {
        const int new_cpx = cell_px();
        const int old_cx = cell_x_;
        const int old_cy = cell_y_;
        if (!hovered_ || bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) {
            cell_x_ = 0;
            cell_y_ = 0;
        } else {
            const int origin_x = static_cast<int>(std::lround(bounds_.pos.x * scale_));
            const int origin_y = static_cast<int>(std::lround(bounds_.pos.y * scale_));
            const int mx = static_cast<int>(std::floor(mouse_pos_.x * scale_));
            const int my = static_cast<int>(std::floor(mouse_pos_.y * scale_));
            const int max_cx = std::max(0, (static_cast<int>(std::ceil(bounds_.size.x * scale_)) - 1) / new_cpx);
            const int max_cy = std::max(0, (static_cast<int>(std::ceil(bounds_.size.y * scale_)) - 1) / new_cpx);
            cell_x_ = std::clamp((mx - origin_x) / new_cpx, 0, max_cx);
            cell_y_ = std::clamp((my - origin_y) / new_cpx, 0, max_cy);
        }
        if (old_cx != cell_x_ || old_cy != cell_y_ || abs_cpx_ != new_cpx) {
            abs_cpx_ = new_cpx;
            mark_layout_dirty();
        }
    }

    float scale_ = 1.0f;
    int show_mode_ = 0;
    bool hovered_ = false;
    glm::vec2 mouse_pos_{0.0f, 0.0f};
    int cell_x_ = 0;
    int cell_y_ = 0;
    int abs_cpx_ = 16;
};
} // namespace

int main()
{
    Application::Options options;
    options.width = 1180;
    options.height = 760;
    options.title = "cosine primitive demo";

    Application app{options};

    auto root_owned = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Hbox* root = root_owned.get();
    root->set_padding(0.0f);
    root->set_spacing(0.0f);
    root->set_cross_align(ui::Align::v_stretch());
    root->set_fill(true, true);

    auto panel_owned = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::ScrollPanel* panel = panel_owned.get();
    panel->set_padding(8.0f);
    panel->set_spacing(6.0f);
    panel->set_cross_align(ui::Align::h_stretch());
    panel->set_size_percent({0.28f, 0.0f});
    panel->set_fill(false, true);
    panel->content()->set_cross_align(ui::Align::h_stretch());

    auto grid_owned = std::make_unique<GridSelector>();
    GridSelector* grid = grid_owned.get();
    grid->set_fill(false, true);
    grid->set_flex_grow(1.0f);

    float pending_scale = app.ui_scale();
    ui::Slider* scale_slider = nullptr;
    ui::Label* info_label = nullptr;
    ui::Dropdown* mode_dd = nullptr;

    {
        auto title = std::make_unique<ui::Label>("图元展示台", 15.0f);
        title->set_wrap(true);
        panel->add(std::move(title));
    }
    {
        auto label = std::make_unique<ui::Label>("ui_scale  0.25 ~ 4.0", 12.0f);
        label->set_wrap(true);
        label->set_text_color(ui::srgb_hex(0x98A3B3));
        panel->add(std::move(label));
    }
    {
        auto slider = std::make_unique<ui::Slider>(160.0f);
        slider->set_range(0.25f, 4.0f);
        slider->set_step(0.05f);
        slider->set_format("{:.2f}");
        slider->set_value(pending_scale);
        slider->set_fill(true, false);
        scale_slider = slider.get();
        slider->set_on_change([&](float value) { pending_scale = value; });
        panel->add(std::move(slider));
    }
    {
        auto apply = std::make_unique<ui::Button>("应用", [&]() {
            pending_scale = std::clamp(scale_slider ? scale_slider->value() : pending_scale,
                                       0.25f, 4.0f);
            app.set_ui_scale(pending_scale);
            if (grid) grid->set_pixel_scale(app.ui_scale());
        });
        apply->set_fill(true, false);
        panel->add(std::move(apply));
    }
    {
        auto label = std::make_unique<ui::Label>("示例模式", 12.0f);
        label->set_wrap(true);
        label->set_text_color(ui::srgb_hex(0x98A3B3));
        panel->add(std::move(label));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"全部", "Crisp", "Smooth", "FixedPhysical"}, 0);
        mode_dd = widget.get();
        widget->set_fill(true, false);
        widget->set_on_change([&](int index) {
            if (grid) grid->set_show_mode(index);
        });
        panel->add(std::move(widget));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "网格线=FixedPhysical 1px；选框=像素整数对齐+Crisp 量化线宽；Smooth=连续缩放+SDF AA",
            12.0f);
        hint->set_wrap(true);
        hint->set_text_color(ui::srgb_hex(0x6B7585));
        panel->add(std::move(hint));
    }
    {
        auto info = std::make_unique<ui::Label>("待应用 --", 12.0f);
        info->set_wrap(true);
        info->set_text_color(ui::srgb_hex(0xC8D2E0));
        info_label = info.get();
        panel->add(std::move(info));
    }

    root->add(std::move(panel_owned));
    root->add(std::move(grid_owned));
    app.ui().root().add(std::move(root_owned));

    grid->set_pixel_scale(app.ui_scale());

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.7f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    float elapsed = 0.0f;
    bool exported = false;

    app.run([&](float dt) {
        if (const char* raw = std::getenv("COSINE_EXIT_AFTER")) {
            const float exit_after = static_cast<float>(std::atof(raw));
            if (exit_after > 0.0f && elapsed >= exit_after) app.request_quit();
        }
        for (const auto& event : app.window().events()) {
            if (event.type == event::InputEvent::Type::KeyDown) {
                if (event.key == event::KeyCode::Escape) app.request_quit();
                if (event.key == event::KeyCode::R) {
                    pending_scale = 1.0f;
                    if (scale_slider) scale_slider->set_value(1.0f);
                    app.set_ui_scale(1.0f);
                    grid->set_pixel_scale(app.ui_scale());
                }
            }
        }
        grid->set_pixel_scale(app.ui_scale());
        const glm::vec2 viewport = logical_viewport(app);
        const auto extent = app.window().get_extent();
        if (info_label) {
            const int crisp_px = std::max(
                1, static_cast<int>(std::floor(1.0f * app.ui_scale() + 0.5f - 1.0e-4f)));
            char buffer[320];
            const int cx = grid->hovered() ? grid->cell_x() : -1;
            const int cy = grid->hovered() ? grid->cell_y() : -1;
            std::snprintf(buffer, sizeof(buffer),
                          "待应用 %.2f  当前 %.2f\n逻辑 %.0fx%.0f  物理 %ux%u\n网格格 %.0fpx 物理=%dpx\n"
                          "Crisp 1px 线=%dpx  Fixed=1px\n格 (%d,%d)",
                          static_cast<double>(pending_scale),
                          static_cast<double>(app.ui_scale()),
                          static_cast<double>(viewport.x), static_cast<double>(viewport.y),
                          extent.width, extent.height,
                          static_cast<double>(kCellSize),
                          grid->cell_px(), crisp_px, cx, cy);
            info_label->set_text(buffer);
        }

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const graphics::Scene3D empty_scene{};
            const auto pixels = app.renderer().capture_scene3d(
                empty_scene, app.ui().root(), static_cast<std::uint32_t>(options.width),
                static_cast<std::uint32_t>(options.height));
            const bool ok =
                backend::write_png(export_path, options.width, options.height, pixels);
            std::printf("%s %s (%dx%d)\n", ok ? "exported" : "export failed",
                        export_path.c_str(), options.width, options.height);
            app.request_quit();
        }
    });

    return 0;
}
