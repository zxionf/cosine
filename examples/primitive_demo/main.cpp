// primitive_demo：图元展示台
// 展示 Crisp / Smooth / FixedPhysical 三种像素对齐与缩放策略；左侧面板调节 ui_scale 与图元参数
//
// 环境变量：COSINE_EXIT_AFTER=秒；COSINE_EXPORT_PNG=路径；COSINE_EXPORT_DELAY=秒

#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "xel_application.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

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

enum class ColumnKind
{
    Crisp,
    Smooth,
    Fixed,
};

struct DemoParams
{
    int page = 1; // 0 总览 1 图元
    int show_mode = 3; // 0 Crisp 1 Smooth 2 Crisp+Fixed 3 全部对比
    float line_width = 1.0f;
    float min_physical_px = 1.0f;
    gfx::WidthMode width_mode = gfx::WidthMode::Quantized;
    bool snap_physical = true;
};

std::vector<ColumnKind> active_columns(int show_mode)
{
    switch (show_mode) {
        case 0:
            return {ColumnKind::Crisp};
        case 1:
            return {ColumnKind::Smooth};
        case 2:
            return {ColumnKind::Crisp, ColumnKind::Fixed};
        case 3:
        default:
            return {ColumnKind::Crisp, ColumnKind::Smooth, ColumnKind::Fixed};
    }
}

const char* column_name(ColumnKind kind)
{
    switch (kind) {
        case ColumnKind::Crisp: return "Crisp";
        case ColumnKind::Smooth: return "Smooth";
        case ColumnKind::Fixed: return "Fixed";
    }
    return "";
}

glm::vec4 column_accent(ColumnKind kind)
{
    switch (kind) {
        case ColumnKind::Crisp: return {0.42f, 0.82f, 1.0f, 1.0f};
        case ColumnKind::Smooth: return {0.56f, 0.95f, 0.68f, 1.0f};
        case ColumnKind::Fixed: return {1.0f, 0.70f, 0.42f, 1.0f};
    }
    return {1.0f, 1.0f, 1.0f, 1.0f};
}

gfx::ShapeStyle make_style(ColumnKind kind, const DemoParams& params, glm::vec4 fill,
                               glm::vec4 stroke)
{
    gfx::ShapeStyle style;
    style.fill = fill;
    style.stroke = stroke;
    style.stroke_width = params.line_width;
    style.raster = kind == ColumnKind::Smooth ? gfx::RasterMode::Smooth : gfx::RasterMode::Crisp;
    style.width_mode = kind == ColumnKind::Fixed ? gfx::WidthMode::FixedPhysical
                                                 : params.width_mode;
    style.fixed_physical_px = 1.0f;
    style.min_physical_px = std::max(0.0f, params.min_physical_px);
    style.snap_physical = params.snap_physical;
    style.stroke_align = gfx::StrokeAlign::Inside;
    style.cap = gfx::LineCap::Round;
    style.join = gfx::LineJoin::Round;
    return style;
}

glm::vec4 inset_rect(glm::vec4 r, float dx, float dy)
{
    return {r.x + dx, r.y + dy, std::max(0.0f, r.z - dx * 2.0f),
            std::max(0.0f, r.w - dy * 2.0f)};
}

glm::vec4 centered_rect(glm::vec4 r, float fw, float fh)
{
    const float w = std::clamp(r.z * fw, 4.0f, std::max(4.0f, r.z - 4.0f));
    const float h = std::clamp(r.w * fh, 4.0f, std::max(4.0f, r.w - 4.0f));
    return {r.x + (r.z - w) * 0.5f, r.y + (r.w - h) * 0.5f, w, h};
}

// 主区域：物理像素整数网格 + 图元展示 + 网格吸附单格选框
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
        if (params_.show_mode == mode) return;
        params_.show_mode = mode;
        mark_layout_dirty();
    }

    void set_params(const DemoParams& params)
    {
        if (params_.page == params.page && params_.show_mode == params.show_mode &&
            params_.line_width == params.line_width &&
            params_.min_physical_px == params.min_physical_px &&
            params_.width_mode == params.width_mode &&
            params_.snap_physical == params.snap_physical) {
            return;
        }
        params_ = params;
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

        gfx::Primitive backdrop;
        backdrop.shape = gfx::PrimitiveShape::RoundedRect;
        backdrop.rect = area;
        backdrop.radius = 0.0f;
        backdrop.style.fill = {0.065f, 0.075f, 0.10f, 1.0f};
        backdrop.style.stroke = {0.0f, 0.0f, 0.0f, 0.0f};
        backdrop.style.stroke_width = 0.0f;
        backdrop.style.raster = gfx::RasterMode::Smooth;
        backdrop.style.snap_physical = false;
        gfx::draw_primitive(list, backdrop);

        gfx::push_pixel_clip(list, area);
        draw_grid_reference(list);
        if (params_.page == 0) {
            draw_overview_page(ctx);
        } else {
            draw_primitives_page(ctx);
        }
        draw_selection_box(list);
        list.pop_clip();
    }

private:
    void draw_grid_reference(gfx::DrawList& list) const
    {
        const float s = list.pixel_scale();
        const int origin_x = static_cast<int>(std::lround(bounds_.pos.x * s));
        const int origin_y = static_cast<int>(std::lround(bounds_.pos.y * s));
        const int cpx = cell_px();
        const int left = origin_x;
        const int top = origin_y;
        const int right = static_cast<int>(std::lround((bounds_.pos.x + bounds_.size.x) * s));
        const int bottom = static_cast<int>(std::lround((bounds_.pos.y + bounds_.size.y) * s));

        // 参考网格：FixedPhysical 1 物理像素 均匀物理间距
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
    }

    void draw_text(ui::PaintContext& ctx, gfx::DrawList& list, float x, float y, float size,
                   const std::string& text, glm::vec4 color) const
    {
        if (ctx.atlas != nullptr) {
            ctx.atlas->append_text(list, x, y, size, text, color);
        }
    }

    void draw_overview_page(ui::PaintContext& ctx) const
    {
        gfx::DrawList& list = ctx.list;
        const std::vector<ColumnKind> cols = active_columns(params_.show_mode);
        const int n = static_cast<int>(cols.size());
        const float margin = 12.0f;
        const float gap = 10.0f;
        const float avail_w = std::max(1.0f, bounds_.size.x - margin * 2.0f);
        const float sw = std::clamp((avail_w - gap * static_cast<float>(n - 1)) / n, 24.0f, 240.0f);
        const float sh = std::clamp(sw * 0.55f, 22.0f, 90.0f);
        const float total_w = sw * static_cast<float>(n) + gap * static_cast<float>(n - 1);
        const float start_x = bounds_.pos.x + (bounds_.size.x - total_w) * 0.5f;
        const float y0 = bounds_.pos.y + margin;
        const float label_y = y0 + sh + 5.0f;
        const float line_y = label_y + 16.0f;

        for (int i = 0; i < n; ++i) {
            const ColumnKind kind = cols[static_cast<std::size_t>(i)];
            const glm::vec4 accent = column_accent(kind);
            const glm::vec4 box{start_x + static_cast<float>(i) * (sw + gap), y0, sw, sh};
            const glm::vec4 fill{accent.r * 0.24f, accent.g * 0.24f, accent.b * 0.24f, 1.0f};
            const glm::vec4 stroke{accent.r, accent.g, accent.b, 1.0f};

            gfx::Primitive card;
            if (kind == ColumnKind::Smooth) {
                card.shape = gfx::PrimitiveShape::RoundedRect;
                card.rect = box;
                card.radius = std::min(14.0f, std::min(sw, sh) * 0.35f);
            } else {
                card.shape = gfx::PrimitiveShape::Rect;
                card.rect = box;
            }
            card.style = make_style(kind, params_, fill, stroke);
            gfx::draw_primitive(list, card);

            const glm::vec4 inner = inset_rect(box, 6.0f, 6.0f);
            if (inner.z > 4.0f && inner.w > 4.0f) {
                if (kind == ColumnKind::Crisp) {
                    gfx::Primitive h;
                    h.shape = gfx::PrimitiveShape::Segment;
                    h.a = {inner.x, line_y};
                    h.b = {inner.x + sw, line_y};
                    h.style = make_style(kind, params_, {0, 0, 0, 0}, accent);
                    h.style.cap = gfx::LineCap::Butt;
                    gfx::draw_primitive(list, h);

                    gfx::Primitive diag;
                    diag.shape = gfx::PrimitiveShape::Segment;
                    diag.a = {inner.x + inner.z * 0.12f, inner.y + inner.w * 0.18f};
                    diag.b = {inner.x + inner.z * 0.88f, inner.y + inner.w * 0.80f};
                    diag.style = make_style(kind, params_, {0, 0, 0, 0},
                                            {accent.r, accent.g, accent.b, 0.90f});
                    diag.style.cap = gfx::LineCap::Butt;
                    gfx::draw_primitive(list, diag);

                    gfx::Primitive zig;
                    zig.shape = gfx::PrimitiveShape::Polyline;
                    zig.points = {{inner.x + inner.z * 0.10f, inner.y + inner.w * 0.62f},
                                  {inner.x + inner.z * 0.50f, inner.y + inner.w * 0.62f},
                                  {inner.x + inner.z * 0.50f, inner.y + inner.w * 0.90f}};
                    zig.style = make_style(kind, params_, {0, 0, 0, 0},
                                           {accent.r, accent.g, accent.b, 0.75f});
                    gfx::draw_primitive(list, zig);
                    gfx::Primitive circle;
                    circle.shape = gfx::PrimitiveShape::Ring;
                    circle.center = {inner.x + inner.z * 0.28f, inner.y + inner.w * 0.38f};
                    circle.radius = std::min(inner.z, inner.w) * 0.20f;
                    circle.style = make_style(kind, params_, {0, 0, 0, 0},
                                              {accent.r, accent.g, accent.b, 0.90f});
                    gfx::draw_primitive(list, circle);
                } else if (kind == ColumnKind::Smooth) {
                    gfx::Primitive h;
                    h.shape = gfx::PrimitiveShape::Segment;
                    h.a = {inner.x, line_y};
                    h.b = {inner.x + sw, line_y};
                    h.style = make_style(kind, params_, {0, 0, 0, 0}, accent);
                    h.style.cap = gfx::LineCap::Round;
                    gfx::draw_primitive(list, h);

                    gfx::Primitive diag;
                    diag.shape = gfx::PrimitiveShape::Segment;
                    diag.a = {inner.x + inner.z * 0.10f, inner.y + inner.w * 0.18f};
                    diag.b = {inner.x + inner.z * 0.90f, inner.y + inner.w * 0.82f};
                    diag.style = make_style(kind, params_, {0, 0, 0, 0},
                                            {accent.r, accent.g, accent.b, 0.85f});
                    diag.style.cap = gfx::LineCap::Round;
                    gfx::draw_primitive(list, diag);

                    gfx::Primitive circle;
                    circle.shape = gfx::PrimitiveShape::Circle;
                    circle.center = {inner.x + inner.z * 0.22f, inner.y + inner.w * 0.40f};
                    circle.radius = std::min(inner.z, inner.w) * 0.14f;
                    circle.style = make_style(kind, params_, accent, {0, 0, 0, 0});
                    gfx::draw_primitive(list, circle);

                    gfx::Primitive ellipse;
                    ellipse.shape = gfx::PrimitiveShape::EllipseRing;
                    ellipse.center = {inner.x + inner.z * 0.72f, inner.y + inner.w * 0.38f};
                    ellipse.rx = std::min(inner.z, inner.w) * 0.24f;
                    ellipse.ry = std::min(inner.z, inner.w) * 0.14f;
                    ellipse.style = make_style(kind, params_, {0, 0, 0, 0},
                                               {accent.r, accent.g, accent.b, 0.95f});
                    gfx::draw_primitive(list, ellipse);

                    gfx::Primitive arc;
                    arc.shape = gfx::PrimitiveShape::Arc;
                    arc.center = {inner.x + inner.z * 0.72f, inner.y + inner.w * 0.76f};
                    arc.radius = std::min(inner.z, inner.w) * 0.16f;
                    arc.start_rad = 0.0f;
                    arc.end_rad = 3.4f;
                    arc.style = make_style(kind, params_, {0, 0, 0, 0},
                                           {accent.r, accent.g, accent.b, 0.95f});
                    gfx::draw_primitive(list, arc);

                    gfx::Primitive zig;
                    zig.shape = gfx::PrimitiveShape::Polyline;
                    zig.points = {{inner.x + inner.z * 0.10f, inner.y + inner.w * 0.74f},
                                  {inner.x + inner.z * 0.29f, inner.y + inner.w * 0.86f},
                                  {inner.x + inner.z * 0.48f, inner.y + inner.w * 0.74f}};
                    zig.style = make_style(kind, params_, {0, 0, 0, 0},
                                           {accent.r, accent.g, accent.b, 0.85f});
                    gfx::draw_primitive(list, zig);
                } else {
                    gfx::Primitive frame;
                    frame.shape = gfx::PrimitiveShape::Rect;
                    frame.rect = inner;
                    frame.style = make_style(kind, params_, {0, 0, 0, 0}, accent);
                    frame.style.stroke_align = gfx::StrokeAlign::Inside;
                    gfx::draw_primitive(list, frame);

                    gfx::Primitive h;
                    h.shape = gfx::PrimitiveShape::Segment;
                    h.a = {inner.x + inner.z * 0.18f, line_y};
                    h.b = {inner.x + inner.z * 0.82f, line_y};
                    h.style = make_style(kind, params_, {0, 0, 0, 0}, accent);
                    h.style.cap = gfx::LineCap::Butt;
                    gfx::draw_primitive(list, h);

                    gfx::Primitive diag;
                    diag.shape = gfx::PrimitiveShape::Segment;
                    diag.a = {inner.x + inner.z * 0.18f, inner.y + inner.w * 0.22f};
                    diag.b = {inner.x + inner.z * 0.82f, inner.y + inner.w * 0.78f};
                    diag.style = make_style(kind, params_, {0, 0, 0, 0},
                                            {accent.r, accent.g, accent.b, 0.85f});
                    diag.style.cap = gfx::LineCap::Butt;
                    gfx::draw_primitive(list, diag);
                }
            }
            draw_text(ctx, list, box.x, label_y, 11.0f, column_name(kind),
                      {0.78f, 0.84f, 0.92f, 1.0f});
        }

        const std::string subtitle =
            params_.width_mode == gfx::WidthMode::Quantized
                ? "宽度=量化  网格=FixedPhysical 1px  选框=Crisp"
                : params_.width_mode == gfx::WidthMode::Continuous
                      ? "宽度=连续  网格=FixedPhysical 1px  选框=Crisp"
                      : "宽度=固定物理  网格=FixedPhysical 1px  选框=Crisp";
        draw_text(ctx, list, bounds_.pos.x + margin, bounds_.pos.y + margin + sh + 38.0f,
                  10.0f, subtitle, {0.45f, 0.50f, 0.58f, 1.0f});
    }

    void draw_primitives_page(ui::PaintContext& ctx) const
    {
        gfx::DrawList& list = ctx.list;
        const std::vector<ColumnKind> cols = active_columns(params_.show_mode);
        const int mode_count = static_cast<int>(cols.size());
        const int item_count = 8;
        const float margin = 12.0f;
        const float gap = 8.0f;
        const float avail_w = std::max(1.0f, bounds_.size.x - margin * 2.0f);
        const float avail_h = std::max(1.0f, bounds_.size.y - margin * 2.0f);
        const int grid_cols = bounds_.size.x >= 560.0f ? 2 : 1;
        const int grid_rows = (item_count + grid_cols - 1) / grid_cols;
        const float tile_w = (avail_w - gap * static_cast<float>(grid_cols - 1)) /
                             static_cast<float>(grid_cols);
        const float tile_h = (avail_h - gap * static_cast<float>(grid_rows - 1)) /
                             static_cast<float>(grid_rows);
        if (tile_w <= 1.0f || tile_h <= 1.0f) return;

        const char* titles[item_count] = {"矩形", "边框", "圆角矩形", "正交线",
                                          "斜线", "折线", "圆 / 环", "Cap / Join"};

        for (int item = 0; item < item_count; ++item) {
            const int gx = item % grid_cols;
            const int gy = item / grid_cols;
            const glm::vec4 tile{bounds_.pos.x + margin +
                                     static_cast<float>(gx) * (tile_w + gap),
                                 bounds_.pos.y + margin +
                                     static_cast<float>(gy) * (tile_h + gap),
                                 tile_w, tile_h};

            gfx::Primitive bg;
            bg.shape = gfx::PrimitiveShape::RoundedRect;
            bg.rect = inset_rect(tile, -2.0f, -2.0f);
            bg.radius = 6.0f;
            bg.style.fill = {0.10f, 0.115f, 0.15f, 0.72f};
            bg.style.stroke = {1.0f, 1.0f, 1.0f, 0.08f};
            bg.style.stroke_width = 1.0f;
            bg.style.raster = gfx::RasterMode::Smooth;
            bg.style.snap_physical = false;
            gfx::draw_primitive(list, bg);

            const bool show_title = tile_h > 16.0f;
            const float title_size = std::min(11.0f, std::max(8.0f, tile_h * 0.18f));
            const float title_h = show_title ? title_size * 1.35f + 2.0f : 0.0f;
            if (show_title) {
                std::string title = titles[item];
                const char* first_mode = column_name(cols.front());
                (void)first_mode;
                draw_text(ctx, list, tile.x + 7.0f, tile.y + 4.0f, title_size, title,
                          {0.80f, 0.86f, 0.94f, 1.0f});
            }

            const glm::vec4 content{tile.x + 6.0f, tile.y + 4.0f + title_h,
                                    std::max(1.0f, tile.z - 12.0f),
                                    std::max(1.0f, tile.w - title_h - 10.0f)};
            const float col_w = content.z / static_cast<float>(mode_count);
            for (int ci = 0; ci < mode_count; ++ci) {
                const ColumnKind kind = cols[static_cast<std::size_t>(ci)];
                const glm::vec4 col{content.x + static_cast<float>(ci) * col_w, content.y,
                                    std::max(1.0f, col_w - 2.0f), content.w};
                if (col.z <= 3.0f || col.w <= 3.0f) continue;
                draw_tile_item(ctx, list, item, kind, col);
            }
        }
    }

    void draw_tile_item(ui::PaintContext& ctx, gfx::DrawList& list, int item, ColumnKind kind,
                        glm::vec4 col) const
    {
        (void)ctx;
        const glm::vec4 accent = column_accent(kind);
        const glm::vec4 fill{accent.r, accent.g, accent.b, 0.30f};
        const glm::vec4 transparent{0, 0, 0, 0};
        const glm::vec4 stroke = accent;
        const float pad = 4.0f;
        const glm::vec4 r = inset_rect(col, pad, pad);
        if (r.z <= 2.0f || r.w <= 2.0f) return;

        auto style = [&](glm::vec4 f, glm::vec4 s) {
            return make_style(kind, params_, f, s);
        };

        switch (item) {
            case 0: { // 矩形
                const glm::vec4 box = centered_rect(r, 0.72f, 0.66f);
                gfx::Primitive p;
                p.shape = gfx::PrimitiveShape::Rect;
                p.rect = box;
                p.style = style(fill, stroke);
                gfx::draw_primitive(list, p);
                break;
            }
            case 1: { // 边框
                const glm::vec4 box = centered_rect(r, 0.76f, 0.68f);
                gfx::Primitive p;
                p.shape = gfx::PrimitiveShape::Rect;
                p.rect = box;
                p.style = style(transparent, stroke);
                p.style.stroke_align = gfx::StrokeAlign::Inside;
                gfx::draw_primitive(list, p);
                break;
            }
            case 2: { // 圆角矩形
                const glm::vec4 box = centered_rect(r, 0.78f, 0.70f);
                gfx::Primitive p;
                p.shape = gfx::PrimitiveShape::RoundedRect;
                p.rect = box;
                p.radius = std::min(box.z, box.w) * 0.28f;
                p.style = style(fill, stroke);
                gfx::draw_primitive(list, p);
                break;
            }
            case 3: { // 正交线
                gfx::Primitive h;
                h.shape = gfx::PrimitiveShape::Segment;
                h.a = {r.x + r.z * 0.12f, r.y + r.w * 0.36f};
                h.b = {r.x + r.z * 0.88f, r.y + r.w * 0.36f};
                h.style = style(transparent, stroke);
                h.style.cap = gfx::LineCap::Butt;
                gfx::draw_primitive(list, h);
                gfx::Primitive v;
                v.shape = gfx::PrimitiveShape::Segment;
                v.a = {r.x + r.z * 0.36f, r.y + r.w * 0.12f};
                v.b = {r.x + r.z * 0.36f, r.y + r.w * 0.88f};
                v.style = style(transparent, stroke);
                v.style.cap = gfx::LineCap::Butt;
                gfx::draw_primitive(list, v);
                break;
            }
            case 4: { // 斜线
                gfx::Primitive p;
                p.shape = gfx::PrimitiveShape::Segment;
                p.a = {r.x + r.z * 0.12f, r.y + r.w * 0.82f};
                p.b = {r.x + r.z * 0.88f, r.y + r.w * 0.18f};
                p.style = style(transparent, stroke);
                p.style.cap = gfx::LineCap::Round;
                gfx::draw_primitive(list, p);
                break;
            }
            case 5: { // 折线
                gfx::Primitive p;
                p.shape = gfx::PrimitiveShape::Polyline;
                p.points = {{r.x + r.z * 0.10f, r.y + r.w * 0.62f},
                            {r.x + r.z * 0.32f, r.y + r.w * 0.26f},
                            {r.x + r.z * 0.55f, r.y + r.w * 0.72f},
                            {r.x + r.z * 0.78f, r.y + r.w * 0.30f},
                            {r.x + r.z * 0.92f, r.y + r.w * 0.64f}};
                p.style = style(transparent, stroke);
                p.style.cap = gfx::LineCap::Round;
                p.style.join = gfx::LineJoin::Round;
                gfx::draw_primitive(list, p);
                break;
            }
            case 6: { // 圆 / 环
                const float cr = std::min(r.z * 0.20f, r.w * 0.30f);
                gfx::Primitive circle;
                circle.shape = gfx::PrimitiveShape::Circle;
                circle.center = {r.x + r.z * 0.30f, r.y + r.w * 0.50f};
                circle.radius = cr;
                circle.style = style(fill, stroke);
                gfx::draw_primitive(list, circle);

                gfx::Primitive ring;
                ring.shape = gfx::PrimitiveShape::Ring;
                ring.center = {r.x + r.z * 0.72f, r.y + r.w * 0.50f};
                ring.radius = cr;
                ring.style = style(transparent, stroke);
                gfx::draw_primitive(list, ring);
                break;
            }
            case 7: { // 线段 cap 与折线 join
                const float thick = std::max(params_.line_width, 2.0f);
                const float half_h = r.w * 0.5f;
                const float cap_y = r.y + r.w * 0.32f;
                const float cap_len = std::max(2.0f, r.z * 0.22f);
                const gfx::LineCap caps[3] = {gfx::LineCap::Butt, gfx::LineCap::Square,
                                              gfx::LineCap::Round};
                for (int i = 0; i < 3; ++i) {
                    const float cx = r.x + r.z * (0.18f + 0.32f * static_cast<float>(i));
                    gfx::Primitive p;
                    p.shape = gfx::PrimitiveShape::Segment;
                    p.a = {cx - cap_len * 0.5f, cap_y};
                    p.b = {cx + cap_len * 0.5f, cap_y};
                    p.style = style(transparent, stroke);
                    p.style.stroke_width = thick;
                    p.style.cap = caps[i];
                    gfx::draw_primitive(list, p);
                }
                const gfx::LineJoin joins[3] = {gfx::LineJoin::Miter, gfx::LineJoin::Bevel,
                                                gfx::LineJoin::Round};
                const float join_y = r.y + r.w * 0.72f;
                for (int i = 0; i < 3; ++i) {
                    const float cx = r.x + r.z * (0.18f + 0.32f * static_cast<float>(i));
                    const float half = std::max(2.0f, r.z * 0.11f);
                    const float rise = std::max(2.0f, half_h * 0.28f);
                    gfx::Primitive p;
                    p.shape = gfx::PrimitiveShape::Polyline;
                    p.points = {{cx - half, join_y - rise},
                                {cx, join_y + rise},
                                {cx + half, join_y - rise}};
                    p.style = style(transparent, stroke);
                    p.style.stroke_width = thick;
                    p.style.cap = gfx::LineCap::Butt;
                    p.style.join = joins[i];
                    gfx::draw_primitive(list, p);
                }
                break;
            }
            default:
                break;
        }
    }

    void draw_selection_box(gfx::DrawList& list) const
    {
        if (!hovered_ || bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) return;
        const float s = list.pixel_scale();
        const int origin_x = static_cast<int>(std::lround(bounds_.pos.x * s));
        const int origin_y = static_cast<int>(std::lround(bounds_.pos.y * s));
        const int cpx = cell_px();
        const float x = static_cast<float>(origin_x + cell_x_ * cpx) / s;
        const float y = static_cast<float>(origin_y + cell_y_ * cpx) / s;
        const float size = static_cast<float>(cpx) / s;
        gfx::Primitive sel;
        sel.shape = gfx::PrimitiveShape::Rect;
        sel.rect = {x, y, size, size};
        sel.style.fill = {0.42f, 0.86f, 1.0f, 0.22f};
        sel.style.stroke = {0.45f, 0.90f, 1.0f, 1.0f};
        sel.style.stroke_width = 1.0f;
        sel.style.raster = gfx::RasterMode::Crisp;
        sel.style.width_mode = gfx::WidthMode::Quantized;
        sel.style.snap_physical = true;
        gfx::draw_primitive(list, sel);
    }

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
            const int max_cx =
                std::max(0, (static_cast<int>(std::ceil(bounds_.size.x * scale_)) - 1) / new_cpx);
            const int max_cy =
                std::max(0, (static_cast<int>(std::ceil(bounds_.size.y * scale_)) - 1) / new_cpx);
            cell_x_ = std::clamp((mx - origin_x) / new_cpx, 0, max_cx);
            cell_y_ = std::clamp((my - origin_y) / new_cpx, 0, max_cy);
        }
        if (old_cx != cell_x_ || old_cy != cell_y_ || abs_cpx_ != new_cpx) {
            abs_cpx_ = new_cpx;
            mark_layout_dirty();
        }
    }

    DemoParams params_{};
    float scale_ = 1.0f;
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

    xel::ui::Theme base_theme = xel::ui::Theme::dark();
    base_theme = base_theme.with_rounding(false)
        .with_radius_scale(0.0f)
        .with_focus_policy(xel::ui::FocusPolicy::Keyboard)
        .with_transition_ms(60.0f);
    base_theme.scroll_mode = xel::ui::ScrollMode::Smooth;
    app.ui().root().set_theme(base_theme);
    app.set_ui_scale(2.0f);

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
    DemoParams params{};
    ui::Slider* scale_slider = nullptr;
    ui::Label* info_label = nullptr;
    ui::Dropdown* mode_dd = nullptr;
    ui::Dropdown* page_dd = nullptr;
    ui::Dropdown* width_dd = nullptr;

    auto sync_params = [&]() {
        if (grid) grid->set_params(params);
    };
    auto add_section_label = [&](const char* text) {
        auto label = std::make_unique<ui::Label>(text, 12.0f);
        label->set_wrap(true);
        label->set_text_color(ui::srgb_hex(0x98A3B3));
        panel->add(std::move(label));
    };
    auto add_slider = [&](const char* label_text, float min_v, float max_v, float step,
                          float value, const char* format) {
        add_section_label(label_text);
        auto slider = std::make_unique<ui::Slider>(160.0f);
        slider->set_range(min_v, max_v);
        slider->set_step(step);
        slider->set_format(format);
        slider->set_value(value);
        slider->set_fill(true, false);
        panel->add(std::move(slider));
        return slider.get();
    };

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

    add_section_label("页面");
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"总览", "图元"}, params.page);
        page_dd = widget.get();
        widget->set_fill(true, false);
        widget->set_on_change([&](int index) {
            params.page = index;
            sync_params();
        });
        panel->add(std::move(widget));
    }

    add_section_label("示例模式");
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"Crisp", "Smooth", "Crisp+Fixed", "全部对比"},
            params.show_mode);
        mode_dd = widget.get();
        widget->set_fill(true, false);
        widget->set_on_change([&](int index) {
            params.show_mode = index;
            sync_params();
        });
        panel->add(std::move(widget));
    }

    ui::Slider* line_width_slider =
        add_slider("线宽（逻辑像素）", 0.25f, 8.0f, 0.25f, params.line_width, "{:.2f}");
    if (line_width_slider) {
        line_width_slider->set_on_change([&](float value) {
            params.line_width = value;
            sync_params();
        });
    }

    ui::Slider* min_width_slider =
        add_slider("最小物理宽度", 0.0f, 4.0f, 0.25f, params.min_physical_px, "{:.2f}");
    if (min_width_slider) {
        min_width_slider->set_on_change([&](float value) {
            params.min_physical_px = value;
            sync_params();
        });
    }

    add_section_label("缩放策略");
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"量化 Quantized", "连续 Continuous", "固定物理 Fixed"},
            static_cast<int>(params.width_mode));
        width_dd = widget.get();
        widget->set_fill(true, false);
        widget->set_on_change([&](int index) {
            params.width_mode = static_cast<gfx::WidthMode>(index);
            sync_params();
        });
        panel->add(std::move(widget));
    }
    {
        auto snap = std::make_unique<ui::Checkbox>("吸附物理像素", params.snap_physical,
                                                   [&](bool checked) {
                                                       params.snap_physical = checked;
                                                       sync_params();
                                                   });
        snap->set_fill(true, false);
        panel->add(std::move(snap));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "网格线=FixedPhysical 1px；选框=Crisp；图元页含矩形/边框/正交线/斜线/折线/圆角矩形/圆环/cap-join",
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
    sync_params();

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
                1, static_cast<int>(std::floor(params.line_width * app.ui_scale() + 0.5f - 1.0e-4f)));
            const int cx = grid->hovered() ? grid->cell_x() : -1;
            const int cy = grid->hovered() ? grid->cell_y() : -1;
            char buffer[512];
            std::snprintf(buffer, sizeof(buffer),
                          "待应用 %.2f  当前 %.2f\n线宽 %.2f  最小 %.2f  策略 %d  snap %s\n"
                          "逻辑 %.0fx%.0f  物理 %ux%u\n网格格 %.0fpx 物理=%dpx  Crisp 线=%dpx  Fixed=1px\n"
                          "格 (%d,%d)  页面=%d  模式=%d",
                          static_cast<double>(pending_scale),
                          static_cast<double>(app.ui_scale()),
                          static_cast<double>(params.line_width),
                          static_cast<double>(params.min_physical_px),
                          static_cast<int>(params.width_mode),
                          params.snap_physical ? "on" : "off",
                          static_cast<double>(viewport.x), static_cast<double>(viewport.y),
                          extent.width, extent.height,
                          static_cast<double>(kCellSize),
                          grid->cell_px(), crisp_px, cx, cy,
                          params.page, params.show_mode);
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
