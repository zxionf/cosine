// pixel_light_studio：星露谷风格 2D 物理光照与像素编辑工作台（正式地图 + 可组合元素测试场）
//
// 素材由 tools/stardew_import 从 xnbcli 解包目录烘焙到 build/pixel_light_studio/stardew
// 环境变量：COSINE_STARDEW_DIR=素材目录
//           COSINE_PIXEL_LIGHT_PRESET=0..3 或 dawn/noon/dusk/night
//           COSINE_PIXEL_LIGHT_DISPLAY=0..5；COSINE_PIXEL_LIGHT_TIME=秒
//           COSINE_PIXEL_LIGHT_EXAMPLE=1；COSINE_PIXEL_LIGHT_IMPORT_MAP=1
//           COSINE_EXIT_AFTER=秒；COSINE_EXPORT_PNG=路径；COSINE_EXPORT_DELAY=秒

#include "map_scene.hpp"
#include "lighting_config.hpp"
#include "world_board.hpp"
#include "resource_map.hpp"
#include "studio_scene.hpp"
#include "shadow_baker.hpp"

#include "backend/render_backend.hpp"
#include "graphics/mesh.hpp"
#include "graphics/shapes.hpp"
#include "graphics/text/font_atlas.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "ui/widgets/composites/dropdown.hpp"
#include "ui/widgets/composites/scroll_panel.hpp"
#include "ui/widgets/containers/hbox.hpp"
#include "ui/widgets/containers/panel.hpp"
#include "ui/widgets/containers/vbox.hpp"
#include "ui/widgets/primitives/button.hpp"
#include "ui/widgets/primitives/checkbox.hpp"
#include "ui/widgets/primitives/label.hpp"
#include "ui/widgets/primitives/slider.hpp"
#include "ui/widgets/primitives/spacer.hpp"
#include "ui/widgets/primitives/splitter.hpp"
#include "ui/widgets/primitives/tab_bar.hpp"
#include "xel_application.hpp"

#include <stb_image.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace
{
using namespace xel;
namespace gfx = xel::graphics;
using namespace xstudio;

struct StackedDrawable final : gfx::Drawable
{
    StackedDrawable(const gfx::Drawable* a, const gfx::Drawable* b) : first(a), second(b) {}
    const gfx::Drawable* first = nullptr;
    const gfx::Drawable* second = nullptr;
    void append_to(gfx::DrawList& list) const override
    {
        if (first != nullptr) first->append_to(list);
        if (second != nullptr) second->append_to(list);
    }
    gfx::TextureHandle texture() const override { return gfx::kWhiteTexture; }
};

// 原始材质图选取栏：完整显示原始材质图 支持缩放/平移和矩形框选
class MaterialSheetView final : public ui::Node
{
public:
    void set_content(const xstudio::ResourceAtlas* resources,
                     const std::vector<gfx::TextureHandle>* sheet_textures)
    {
        resources_ = resources;
        sheet_textures_ = sheet_textures;
        needs_fit_ = true;
        reset_view();
        mark_layout_dirty();
    }

    void set_on_select_rect(
        std::function<void(int, int, int, int, int)> on_select_rect)
    {
        on_select_rect_ = std::move(on_select_rect);
    }

    void set_snap16(bool snap) { snap16_ = snap; }
    bool snap16() const { return snap16_; }

    int sheet() const { return sheet_; }

    void set_sheet(int sheet)
    {
        if (resources_ == nullptr || sheet < 0 ||
            sheet >= static_cast<int>(resources_->sheets.size())) {
            return;
        }
        if (sheet_ == sheet) return;
        sheet_ = sheet;
        has_rect_ = false;
        dragging_box_ = false;
        needs_fit_ = true;
        reset_view();
        mark_layout_dirty();
    }

    void set_rect(int sheet, int x, int y, int w, int h)
    {
        if (resources_ == nullptr || sheet < 0 ||
            sheet >= static_cast<int>(resources_->sheets.size())) {
            return;
        }
        if (sheet_ != sheet) {
            sheet_ = sheet;
            needs_fit_ = true;
            reset_view();
        }
        rect_x_ = x;
        rect_y_ = y;
        rect_w_ = std::max(1, w);
        rect_h_ = std::max(1, h);
        has_rect_ = true;
        if (!needs_fit_ && bounds_.size.x > 1.0f && bounds_.size.y > 1.0f) {
            const glm::vec2 rc = {rect_x_ + rect_w_ * 0.5f, rect_y_ + rect_h_ * 0.5f};
            const float hx = bounds_.size.x / (2.0f * std::max(zoom_, 0.001f));
            const float hy = bounds_.size.y / (2.0f * std::max(zoom_, 0.001f));
            if (std::fabs(rc.x - center_.x) > hx || std::fabs(rc.y - center_.y) > hy) {
                center_ = rc;
                clamp_view();
            }
        }
        mark_layout_dirty();
    }

    void arrange(ui::Rect slot) override
    {
        const bool changed = slot.size.x != bounds_.size.x || slot.size.y != bounds_.size.y;
        set_geometry(slot);
        if (needs_fit_ || changed) {
            needs_fit_ = false;
            reset_view();
            if (has_rect_) {
                center_ = {rect_x_ + rect_w_ * 0.5f, rect_y_ + rect_h_ * 0.5f};
                clamp_view();
            }
        }
    }

    void reset_view()
    {
        if (resources_ == nullptr || sheet_ < 0 ||
            sheet_ >= static_cast<int>(resources_->sheets.size())) {
            zoom_ = 1.0f;
            center_ = {0.0f, 0.0f};
            return;
        }
        const auto& sheet = resources_->sheets[static_cast<std::size_t>(sheet_)];
        if (bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) {
            zoom_ = 0.5f;
            center_ = {sheet.atlas_w * 0.5f, sheet.atlas_h * 0.5f};
            return;
        }
        const float fit_w = std::max(1.0f, bounds_.size.x - 16.0f) /
                            std::max(1, sheet.atlas_w);
        const float fit_h = std::max(1.0f, bounds_.size.y - 16.0f) /
                            std::max(1, sheet.atlas_h);
        zoom_ = std::clamp(std::min(fit_w, fit_h), min_zoom(), 32.0f);
        center_ = {sheet.atlas_w * 0.5f, sheet.atlas_h * 0.5f};
        clamp_view();
    }

    bool hit_testable() const override { return true; }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if (!bounds_.contains(pos) || resources_ == nullptr || sheet_ < 0 ||
            sheet_ >= static_cast<int>(resources_->sheets.size())) {
            return false;
        }
        if (button == 2) {
            panning_ = true;
            pan_start_mouse_ = pos;
            pan_start_center_ = center_;
            return true;
        }
        if (button == 0) {
            dragging_box_ = true;
            drag_start_ = snap_point(screen_to_source(pos), false);
            drag_current_ = drag_start_;
            mark_layout_dirty();
            return true;
        }
        return button == 1;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        if (panning_) {
            const float z = std::max(zoom_, 0.001f);
            center_ = pan_start_center_ - (pos - pan_start_mouse_) / z;
            clamp_view();
            mark_layout_dirty();
            return true;
        }
        if (dragging_box_) {
            drag_current_ = snap_point(screen_to_source(pos), false);
            mark_layout_dirty();
            return true;
        }
        return false;
    }

    bool on_mouse_up(glm::vec2 pos, int button) override
    {
        if (button == 2 && panning_) {
            panning_ = false;
            return true;
        }
        if (button == 0 && dragging_box_) {
            dragging_box_ = false;
            drag_current_ = snap_point(screen_to_source(pos), false);
            finish_drag_rect();
            mark_layout_dirty();
            return true;
        }
        return false;
    }

    bool on_scroll(glm::vec2 pos, glm::vec2 delta) override
    {
        if (!bounds_.contains(pos) || resources_ == nullptr) return false;
        const float wheel = std::fabs(delta.y) > 0.0001f ? delta.y : delta.x;
        if (std::fabs(wheel) < 0.0001f) return false;
        const float before = zoom_;
        const float after = std::clamp(before * std::pow(1.2f, wheel), min_zoom(), 32.0f);
        if (after == before) return false;
        const glm::vec2 src_before = screen_to_source(pos);
        zoom_ = after;
        const glm::vec2 widget_center = bounds_.pos + bounds_.size * 0.5f;
        center_ = src_before - (pos - widget_center) / zoom_;
        clamp_view();
        mark_layout_dirty();
        return true;
    }

    void on_mouse_leave() override
    {
        if (!dragging_box_ && !panning_) mark_layout_dirty();
    }

    void paint(ui::PaintContext& ctx) const override
    {
        gfx::DrawList& list = ctx.list;
        gfx::draw_rounded_rect(
            list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y}, 4.0f,
            {0.07f, 0.08f, 0.10f, 1.0f});
        if (resources_ == nullptr || sheet_ < 0 ||
            sheet_ >= static_cast<int>(resources_->sheets.size())) {
            return;
        }
        const auto& sheet = resources_->sheets[static_cast<std::size_t>(sheet_)];
        if (sheet.atlas_w <= 0 || sheet.atlas_h <= 0) return;
        list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});
        const glm::vec2 widget_center = bounds_.pos + bounds_.size * 0.5f;
        const glm::vec2 origin = widget_center - center_ * zoom_;
        const float img_w = sheet.atlas_w * zoom_;
        const float img_h = sheet.atlas_h * zoom_;
        // 透明区域棋盘格底色
        gfx::draw_rounded_rect(list, {origin.x, origin.y, img_w, img_h}, 0.0f,
                                 {0.12f, 0.13f, 0.16f, 1.0f});
        gfx::TextureHandle tex = gfx::kNoTexture;
        if (sheet_textures_ != nullptr && sheet_ < static_cast<int>(sheet_textures_->size())) {
            tex = (*sheet_textures_)[static_cast<std::size_t>(sheet_)];
        }
        if (gfx::is_valid_texture_handle(tex)) {
            gfx::draw_sprite(list, tex, {origin.x, origin.y, img_w, img_h},
                             glm::vec4{1.0f, 1.0f, 1.0f, 1.0f},
                             glm::vec4{0.0f, 0.0f, 1.0f, 1.0f},
                             gfx::TextureUsage::PixelArt);
        }
        // 16px 网格
        if (snap16_ && zoom_ * 16.0f >= 8.0f) {
            const glm::vec2 src_min = screen_to_source({bounds_.pos.x, bounds_.pos.y});
            const glm::vec2 src_max = screen_to_source(
                {bounds_.pos.x + bounds_.size.x, bounds_.pos.y + bounds_.size.y});
            const int x0 = std::max(0, static_cast<int>(std::floor(src_min.x / 16.0f)) * 16);
            const int y0 = std::max(0, static_cast<int>(std::floor(src_min.y / 16.0f)) * 16);
            const int x1 = std::min(sheet.atlas_w,
                                    (static_cast<int>(std::ceil(src_max.x / 16.0f)) + 1) * 16);
            const int y1 = std::min(sheet.atlas_h,
                                    (static_cast<int>(std::ceil(src_max.y / 16.0f)) + 1) * 16);
            const glm::vec4 grid_color{1.0f, 1.0f, 1.0f, 0.10f};
            for (int x = x0; x <= x1; x += 16) {
                const float sx = origin.x + x * zoom_;
                gfx::draw_rect(list, {sx, origin.y, 1.0f, img_h}, grid_color);
            }
            for (int y = y0; y <= y1; y += 16) {
                const float sy = origin.y + y * zoom_;
                gfx::draw_rect(list, {origin.x, sy, img_w, 1.0f}, grid_color);
            }
        }
        // 当前选中或正在拖拽的框选矩形
        int rx = 0, ry = 0, rw = 0, rh = 0;
        bool show_rect = false;
        if (dragging_box_) {
            const int sx = static_cast<int>(std::floor(std::min(drag_start_.x, drag_current_.x)));
            const int sy = static_cast<int>(std::floor(std::min(drag_start_.y, drag_current_.y)));
            const int ex = static_cast<int>(std::ceil(std::max(drag_start_.x, drag_current_.x)));
            const int ey = static_cast<int>(std::ceil(std::max(drag_start_.y, drag_current_.y)));
            rx = std::clamp(sx, 0, sheet.atlas_w - 1);
            ry = std::clamp(sy, 0, sheet.atlas_h - 1);
            const int ex2 = std::clamp(ex, rx + 1, sheet.atlas_w);
            const int ey2 = std::clamp(ey, ry + 1, sheet.atlas_h);
            if (snap16_) {
                rx = (rx / 16) * 16;
                ry = (ry / 16) * 16;
                const int ex3 = std::min(sheet.atlas_w, ((ex2 + 15) / 16) * 16);
                const int ey3 = std::min(sheet.atlas_h, ((ey2 + 15) / 16) * 16);
                rw = std::max(16, ex3 - rx);
                rh = std::max(16, ey3 - ry);
                if (rx + rw > sheet.atlas_w) rw = sheet.atlas_w - rx;
                if (ry + rh > sheet.atlas_h) rh = sheet.atlas_h - ry;
            } else {
                rw = ex2 - rx;
                rh = ey2 - ry;
            }
            show_rect = true;
        } else if (has_rect_) {
            rx = rect_x_;
            ry = rect_y_;
            rw = rect_w_;
            rh = rect_h_;
            show_rect = true;
        }
        if (show_rect && rw > 0 && rh > 0) {
            const float x0 = origin.x + rx * zoom_;
            const float y0 = origin.y + ry * zoom_;
            const float x1 = origin.x + (rx + rw) * zoom_;
            const float y1 = origin.y + (ry + rh) * zoom_;
            gfx::draw_rect(list, {x0, y0, x1 - x0, y1 - y0},
                           {0.3f, 0.8f, 1.0f, 0.16f});
            const glm::vec4 edge{0.45f, 0.9f, 1.0f, 0.98f};
            const float thick = 1.6f;
            gfx::draw_rect(list, {x0, y0, x1 - x0, thick}, edge);
            gfx::draw_rect(list, {x0, y1 - thick, x1 - x0, thick}, edge);
            gfx::draw_rect(list, {x0, y0, thick, y1 - y0}, edge);
            gfx::draw_rect(list, {x1 - thick, y0, thick, y1 - y0}, edge);
        }
        list.pop_clip();
        if (ctx.atlas != nullptr) {
            char info[96];
            if (show_rect) {
                std::snprintf(info, sizeof(info), "%s  [%d,%d %dx%d]", sheet.name.c_str(), rx,
                              ry, rw, rh);
            } else {
                std::snprintf(info, sizeof(info), "%s  %.2fx", sheet.name.c_str(),
                              static_cast<double>(zoom_));
            }
            ctx.atlas->append_text(list, bounds_.pos.x + 8.0f, bounds_.pos.y + 5.0f, 11.0f,
                                   info, {0.85f, 0.90f, 0.96f, 1.0f});
        }
    }

private:
    const xstudio::ResourceSheet* current_sheet() const
    {
        if (resources_ == nullptr || sheet_ < 0 ||
            sheet_ >= static_cast<int>(resources_->sheets.size())) {
            return nullptr;
        }
        return &resources_->sheets[static_cast<std::size_t>(sheet_)];
    }

    float min_zoom() const
    {
        const auto* sheet = current_sheet();
        if (sheet == nullptr || bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) {
            return 0.05f;
        }
        const float fit_w = std::max(1.0f, bounds_.size.x - 16.0f) /
                            std::max(1, sheet->atlas_w);
        const float fit_h = std::max(1.0f, bounds_.size.y - 16.0f) /
                            std::max(1, sheet->atlas_h);
        return std::max(0.02f, std::min(fit_w, fit_h) * 0.75f);
    }

    glm::vec2 screen_to_source(glm::vec2 pos) const
    {
        const glm::vec2 widget_center = bounds_.pos + bounds_.size * 0.5f;
        return center_ + (pos - widget_center) / std::max(zoom_, 0.001f);
    }

    glm::vec2 snap_point(glm::vec2 src, bool ceil_side) const
    {
        const auto* sheet = current_sheet();
        if (sheet == nullptr) return src;
        if (snap16_) {
            const float snapped = ceil_side
                                      ? std::ceil(src.x / 16.0f) * 16.0f
                                      : std::floor(src.x / 16.0f) * 16.0f;
            const float snapped_y = ceil_side
                                        ? std::ceil(src.y / 16.0f) * 16.0f
                                        : std::floor(src.y / 16.0f) * 16.0f;
            return {std::clamp(snapped, 0.0f, static_cast<float>(sheet->atlas_w)),
                    std::clamp(snapped_y, 0.0f, static_cast<float>(sheet->atlas_h))};
        }
        return {std::clamp(std::floor(src.x), 0.0f, static_cast<float>(sheet->atlas_w)),
                std::clamp(std::floor(src.y), 0.0f, static_cast<float>(sheet->atlas_h))};
    }

    void finish_drag_rect()
    {
        const auto* sheet = current_sheet();
        if (sheet == nullptr) return;
        int sx = 0, sy = 0, ex = 0, ey = 0;
        if (snap16_) {
            sx = (static_cast<int>(std::floor(std::min(drag_start_.x, drag_current_.x))) / 16) *
                 16;
            sy = (static_cast<int>(std::floor(std::min(drag_start_.y, drag_current_.y))) / 16) *
                 16;
            ex = (static_cast<int>(std::ceil(std::max(drag_start_.x, drag_current_.x))) / 16) *
                 16;
            ey = (static_cast<int>(std::ceil(std::max(drag_start_.y, drag_current_.y))) / 16) *
                 16;
            if (ex <= sx) ex = sx + 16;
            if (ey <= sy) ey = sy + 16;
        } else {
            sx = static_cast<int>(std::floor(std::min(drag_start_.x, drag_current_.x)));
            sy = static_cast<int>(std::floor(std::min(drag_start_.y, drag_current_.y)));
            ex = static_cast<int>(std::ceil(std::max(drag_start_.x, drag_current_.x)));
            ey = static_cast<int>(std::ceil(std::max(drag_start_.y, drag_current_.y)));
            if (ex <= sx) ex = sx + 1;
            if (ey <= sy) ey = sy + 1;
        }
        sx = std::clamp(sx, 0, sheet->atlas_w - 1);
        sy = std::clamp(sy, 0, sheet->atlas_h - 1);
        ex = std::clamp(ex, sx + 1, sheet->atlas_w);
        ey = std::clamp(ey, sy + 1, sheet->atlas_h);
        const int w = ex - sx;
        const int h = ey - sy;
        rect_x_ = sx;
        rect_y_ = sy;
        rect_w_ = w;
        rect_h_ = h;
        has_rect_ = true;
        if (on_select_rect_) on_select_rect_(sheet_, sx, sy, w, h);
    }

    void clamp_view()
    {
        const auto* sheet = current_sheet();
        if (sheet == nullptr) return;
        if (bounds_.size.x <= 1.0f || bounds_.size.y <= 1.0f) return;
        const float half_w = bounds_.size.x / (2.0f * std::max(zoom_, 0.001f));
        const float half_h = bounds_.size.y / (2.0f * std::max(zoom_, 0.001f));
        if (half_w * 2.0f >= static_cast<float>(sheet->atlas_w)) {
            center_.x = static_cast<float>(sheet->atlas_w) * 0.5f;
        } else {
            center_.x = std::clamp(center_.x, half_w,
                                   static_cast<float>(sheet->atlas_w) - half_w);
        }
        if (half_h * 2.0f >= static_cast<float>(sheet->atlas_h)) {
            center_.y = static_cast<float>(sheet->atlas_h) * 0.5f;
        } else {
            center_.y = std::clamp(center_.y, half_h,
                                   static_cast<float>(sheet->atlas_h) - half_h);
        }
    }

    const xstudio::ResourceAtlas* resources_ = nullptr;
    const std::vector<gfx::TextureHandle>* sheet_textures_ = nullptr;
    std::function<void(int, int, int, int, int)> on_select_rect_;
    int sheet_ = 0;
    float zoom_ = 1.0f;
    glm::vec2 center_{0.0f, 0.0f};
    bool snap16_ = true;
    bool has_rect_ = false;
    int rect_x_ = 0;
    int rect_y_ = 0;
    int rect_w_ = 0;
    int rect_h_ = 0;
    bool dragging_box_ = false;
    glm::vec2 drag_start_{0.0f, 0.0f};
    glm::vec2 drag_current_{0.0f, 0.0f};
    bool panning_ = false;
    glm::vec2 pan_start_mouse_{0.0f, 0.0f};
    glm::vec2 pan_start_center_{0.0f, 0.0f};
    bool needs_fit_ = true;
};

// 元素资源像素编辑器：放大预览并用笔刷修改资源默认法线/遮罩
class ResourceEditCanvas final : public ui::Node
{
public:
    void setup(xstudio::ResourceAtlas* resources, std::function<void()> on_change)
    {
        resources_ = resources;
        on_change_ = std::move(on_change);
    }

    void set_selected(int index) { selected_ = index; }

    void set_tool(int layer, float angle_deg, float tilt, float value, float brush)
    {
        layer_ = layer;
        angle_ = angle_deg * 0.01745329251994f;
        tilt_ = std::clamp(tilt, 0.0f, 0.98f);
        value_ = std::clamp(value, 0.0f, 1.0f);
        brush_ = std::max(1.0f, brush);
    }

    glm::vec2 measure(glm::vec2) override { return {260.0f, 200.0f}; }
    bool hit_testable() const override { return true; }

    void paint(ui::PaintContext& ctx) const override
    {
        gfx::DrawList& list = ctx.list;
        const glm::vec4 bg{bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y};
        gfx::draw_rounded_rect(list, bg, 4.0f, ctx.theme.text_input_bg);
        if (resources_ == nullptr || selected_ < 0 ||
            selected_ >= static_cast<int>(resources_->items.size())) {
            return;
        }
        const auto& item = resources_->items[static_cast<std::size_t>(selected_)];
        if (item.w <= 0 || item.h <= 0) return;
        if (item.sheet < 0 || item.sheet >= static_cast<int>(resources_->sheets.size())) return;
        const ResourceSheet& sheet = resources_->sheets[static_cast<std::size_t>(item.sheet)];
        list.push_clip({bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y});
        for (int pane = 0; pane < 2; ++pane) {
            const PaneGeometry g = pane_geometry(item, pane);
            gfx::draw_rounded_rect(list, g.rect, 3.0f, {0.07f, 0.08f, 0.10f, 1.0f});
            list.push_clip(g.rect);
            for (int py = 0; py < item.h; ++py) {
                for (int px = 0; px < item.w; ++px) {
                    const int sx = item.ax + px;
                    const int sy = item.ay + py;
                    if (sx < 0 || sy < 0 || sx >= sheet.atlas_w ||
                        sy >= sheet.atlas_h) {
                        continue;
                    }
                    const std::size_t i =
                        (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                    glm::vec4 color{0.08f, 0.09f, 0.11f, 1.0f};
                    if (pane == 0) {
                        const float checker = ((px / 2 + py / 2) & 1) ? 0.13f : 0.20f;
                        const glm::vec3 base{checker, checker + 0.01f, checker + 0.02f};
                        const float af = sheet.atlas[i + 3] / 255.0f;
                        color = {base.x * (1.0f - af) + sheet.atlas[i] / 255.0f * af,
                                 base.y * (1.0f - af) + sheet.atlas[i + 1] / 255.0f * af,
                                 base.z * (1.0f - af) + sheet.atlas[i + 2] / 255.0f * af,
                                 1.0f};
                    } else if (layer_ == 0 && i + 3 < sheet.normal_atlas.size()) {
                        color = {sheet.normal_atlas[i] / 255.0f,
                                 sheet.normal_atlas[i + 1] / 255.0f,
                                 sheet.normal_atlas[i + 2] / 255.0f, 1.0f};
                    } else if (layer_ >= 1 && i + 3 < sheet.mask_atlas.size()) {
                        const int ch = layer_ == 1 ? 2 : (layer_ == 2 ? 0 : (layer_ == 3 ? 1 : 3));
                        const float v = sheet.mask_atlas[i + ch] / 255.0f;
                        color = (layer_ == 1) ? glm::vec4{0.1f + 0.2f * v, 0.25f + 0.35f * v,
                                                          0.35f + 0.65f * v, 1.0f}
                                              : glm::vec4{v, v, v, 1.0f};
                    } else {
                        color = {sheet.atlas[i] / 255.0f,
                                 sheet.atlas[i + 1] / 255.0f,
                                 sheet.atlas[i + 2] / 255.0f, 1.0f};
                    }
                    gfx::draw_rect(list, {g.ox + px * g.scale, g.oy + py * g.scale,
                                g.scale + 0.35f, g.scale + 0.35f}, color);
                }
            }
            if (hover_valid_) {
                const int size = brush_size();
                const int start = -((size - 1) / 2);
                const int bx0 = std::clamp(hover_px_ + start, 0, item.w);
                const int by0 = std::clamp(hover_py_ + start, 0, item.h);
                const int bx1 = std::clamp(hover_px_ + start + size, 0, item.w);
                const int by1 = std::clamp(hover_py_ + start + size, 0, item.h);
                if (bx1 > bx0 && by1 > by0) {
                    const bool erasing_now = dragging_ && erasing_;
                    const glm::vec4 color = erasing_now ? glm::vec4{1.0f, 0.55f, 0.3f, 0.95f}
                                                        : glm::vec4{0.45f, 0.9f, 1.0f, 0.95f};
                    const float x0 = g.ox + bx0 * g.scale;
                    const float y0 = g.oy + by0 * g.scale;
                    const float x1 = g.ox + bx1 * g.scale;
                    const float y1 = g.oy + by1 * g.scale;
                    gfx::draw_rect(list, {x0, y0, x1 - x0, 1.2f}, color);
                    gfx::draw_rect(list, {x0, y1 - 1.2f, x1 - x0, 1.2f}, color);
                    gfx::draw_rect(list, {x0, y0, 1.2f, y1 - y0}, color);
                    gfx::draw_rect(list, {x1 - 1.2f, y0, 1.2f, y1 - y0}, color);
                }
            }
            if (ctx.atlas != nullptr) {
                const char* title = pane == 0 ? "纹理参考" : "当前图层";
                const glm::vec2 ts = ctx.atlas->measure(title, 11.0f);
                ctx.atlas->append_text(list, g.rect.x + (g.rect.z - ts.x) * 0.5f,
                                       g.rect.y + 3.0f, 11.0f, title,
                                       {0.70f, 0.76f, 0.84f, 1.0f});
            }
            list.pop_clip();
        }
        list.pop_clip();
    }

    bool on_mouse_down(glm::vec2 pos, int button) override
    {
        if ((button != 0 && button != 1) || !bounds_.contains(pos)) return false;
        dragging_ = true;
        erasing_ = button == 1;
        update_hover(pos);
        paint_at(pos, erasing_);
        return true;
    }

    bool on_mouse_move(glm::vec2 pos) override
    {
        update_hover(pos);
        mark_layout_dirty();
        if (!dragging_) return false;
        paint_at(pos, erasing_);
        return true;
    }

    void on_mouse_leave() override
    {
        hover_valid_ = false;
        mark_layout_dirty();
    }

    bool on_mouse_up(glm::vec2, int) override
    {
        if (!dragging_) return false;
        dragging_ = false;
        erasing_ = false;
        if (on_change_) on_change_();
        return true;
    }

private:
    struct PaneGeometry
    {
        glm::vec4 rect;
        float scale = 1.0f;
        float ox = 0.0f;
        float oy = 0.0f;
        float dw = 0.0f;
        float dh = 0.0f;
    };

    PaneGeometry pane_geometry(const xstudio::AtlasResource& item, int pane) const
    {
        const float gap = 8.0f;
        const float pane_w = std::max(1.0f, (bounds_.size.x - gap) * 0.5f);
        const float x = bounds_.pos.x + (pane == 0 ? 0.0f : pane_w + gap);
        const float y = bounds_.pos.y;
        const float top_reserve = 18.0f;
        const float avail_w = std::max(1.0f, pane_w - 8.0f);
        const float avail_h = std::max(1.0f, bounds_.size.y - top_reserve - 6.0f);
        const float scale =
            std::max(0.5f, std::min(avail_w, avail_h) /
                                static_cast<float>(std::max(item.w, item.h)));
        const float dw = item.w * scale;
        const float dh = item.h * scale;
        const float ox = x + (pane_w - dw) * 0.5f;
        const float oy = y + top_reserve + (avail_h - dh) * 0.5f;
        return {{x, y, pane_w, bounds_.size.y}, scale, ox, oy, dw, dh};
    }

    int pane_at(glm::vec2 pos) const
    {
        if (!bounds_.contains(pos)) return -1;
        const float gap = 8.0f;
        const float pane_w = std::max(1.0f, (bounds_.size.x - gap) * 0.5f);
        const float rel = pos.x - bounds_.pos.x;
        if (rel >= 0.0f && rel < pane_w) return 0;
        if (rel > pane_w + gap && rel <= pane_w * 2.0f + gap) return 1;
        return -1;
    }

    void update_hover(glm::vec2 pos)
    {
        hover_valid_ = false;
        if (resources_ == nullptr || selected_ < 0 ||
            selected_ >= static_cast<int>(resources_->items.size())) {
            return;
        }
        const auto& item = resources_->items[static_cast<std::size_t>(selected_)];
        if (item.w <= 0 || item.h <= 0) return;
        const int pane = pane_at(pos);
        if (pane < 0) return;
        const PaneGeometry g = pane_geometry(item, pane);
        const int px = static_cast<int>(std::floor((pos.x - g.ox) / g.scale));
        const int py = static_cast<int>(std::floor((pos.y - g.oy) / g.scale));
        if (px < 0 || py < 0 || px >= item.w || py >= item.h) return;
        hover_px_ = px;
        hover_py_ = py;
        hover_valid_ = true;
    }

    int brush_size() const { return std::max(1, static_cast<int>(std::lround(brush_))); }

    void paint_at(glm::vec2 pos, bool erase)
    {
        if (resources_ == nullptr || selected_ < 0 ||
            selected_ >= static_cast<int>(resources_->items.size())) {
            return;
        }
        const auto& item = resources_->items[static_cast<std::size_t>(selected_)];
        if (item.w <= 0 || item.h <= 0) return;
        if (item.sheet < 0 || item.sheet >= static_cast<int>(resources_->sheets.size())) return;
        ResourceSheet& sheet = resources_->sheets[static_cast<std::size_t>(item.sheet)];
        const int pane = pane_at(pos);
        if (pane < 0) return;
        const PaneGeometry g = pane_geometry(item, pane);
        const int center_px = static_cast<int>(std::floor((pos.x - g.ox) / g.scale));
        const int center_py = static_cast<int>(std::floor((pos.y - g.oy) / g.scale));
        const int size = brush_size();
        const int start = -((size - 1) / 2);
        const float bnx = std::cos(angle_) * tilt_;
        const float bny = std::sin(angle_) * tilt_;
        const float bnz = std::sqrt(std::max(0.0f, 1.0f - bnx * bnx - bny * bny));
        for (int dy = 0; dy < size; ++dy) {
            for (int dx = 0; dx < size; ++dx) {
                const int px = center_px + start + dx;
                const int py = center_py + start + dy;
                if (px < 0 || py < 0 || px >= item.w || py >= item.h) continue;
                const int sx = item.ax + px;
                const int sy = item.ay + py;
                if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) continue;
                const std::size_t i = (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                if (erase) {
                    if (layer_ == 0 && i + 3 < sheet.base_normal_atlas.size()) {
                        for (int c = 0; c < 4; ++c)
                            sheet.normal_atlas[i + c] = sheet.base_normal_atlas[i + c];
                    } else if (layer_ >= 1 && i + 3 < sheet.base_mask_atlas.size()) {
                        for (int c = 0; c < 4; ++c)
                            sheet.mask_atlas[i + c] = sheet.base_mask_atlas[i + c];
                    }
                    continue;
                }
                const float w = 1.0f;
                if (layer_ == 0) {
                    if (i + 3 >= sheet.normal_atlas.size()) continue;
                    float nx = sheet.normal_atlas[i] / 255.0f * 2.0f - 1.0f;
                    float ny = sheet.normal_atlas[i + 1] / 255.0f * 2.0f - 1.0f;
                    float nz = sheet.normal_atlas[i + 2] / 255.0f * 2.0f - 1.0f;
                    nx = nx * (1.0f - w) + bnx * w;
                    ny = ny * (1.0f - w) + bny * w;
                    nz = nz * (1.0f - w) + bnz * w;
                    const float inv = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz + 1.0e-6f);
                    nx *= inv;
                    ny *= inv;
                    nz *= inv;
                    sheet.normal_atlas[i + 0] = static_cast<std::uint8_t>(
                        std::lround((nx * 0.5f + 0.5f) * 255.0f));
                    sheet.normal_atlas[i + 1] = static_cast<std::uint8_t>(
                        std::lround((ny * 0.5f + 0.5f) * 255.0f));
                    sheet.normal_atlas[i + 2] = static_cast<std::uint8_t>(
                        std::lround((nz * 0.5f + 0.5f) * 255.0f));
                    sheet.normal_atlas[i + 3] = 255;
                } else if (i + 3 < sheet.mask_atlas.size()) {
                    if (layer_ == 1) {
                        if (w < 0.5f) continue;
                        const std::uint8_t v = value_ >= 0.5f ? 255 : 0;
                        sheet.mask_atlas[i + 2] = v;
                        if (v) {
                            if (sheet.mask_atlas[i] < 20) sheet.mask_atlas[i] = 107;
                            sheet.mask_atlas[i + 1] = 0;
                            sheet.mask_atlas[i + 3] = 0;
                        }
                    } else {
                        const int ch = layer_ == 2 ? 0 : (layer_ == 3 ? 1 : 3);
                        const std::uint8_t old = sheet.mask_atlas[i + ch];
                        const std::uint8_t value =
                            static_cast<std::uint8_t>(std::lround(value_ * 255.0f));
                        sheet.mask_atlas[i + ch] = static_cast<std::uint8_t>(
                            std::lround(old * (1.0f - w) + value * w));
                    }
                }
            }
        }
        mark_layout_dirty();
    }

    xstudio::ResourceAtlas* resources_ = nullptr;
    std::function<void()> on_change_;
    int selected_ = -1;
    int layer_ = 0;
    float angle_ = 0.0f;
    float tilt_ = 0.5f;
    float value_ = 0.5f;
    float brush_ = 2.0f;
    bool dragging_ = false;
    bool erasing_ = false;
    int hover_px_ = 0;
    int hover_py_ = 0;
    bool hover_valid_ = false;
};

constexpr float kPanelWidth = 320.0f;
constexpr float kDockHeight = 260.0f;
constexpr float kLabelWidth = 88.0f;
constexpr float kMoveScreenSpeed = 430.0f;
constexpr int kLightsTexWidth = 64;

glm::vec2 logical_viewport(const Application& app)
{
    const auto extent = app.window().get_extent();
    return app.display_scale().framebuffer_to_logical(
        {static_cast<float>(extent.width), static_cast<float>(extent.height)});
}

bool file_exists(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

std::filesystem::path find_asset_dir()
{
    std::vector<std::filesystem::path> candidates;
    if (const char* env = std::getenv("COSINE_STARDEW_DIR")) {
        if (env[0] != '\0') {
            candidates.emplace_back(env);
            candidates.emplace_back(std::filesystem::path(env) / "pixel_light_studio/stardew");
        }
    }
    candidates.emplace_back("build/pixel_light_studio/stardew");
    candidates.emplace_back("pixel_light_studio/stardew");
    candidates.emplace_back("../pixel_light_studio/stardew");
    candidates.emplace_back("../../build/pixel_light_studio/stardew");
    for (const auto& dir : candidates) {
        if (file_exists(dir / "pixel_light_world_albedo.png") && file_exists(dir / "pixel_light_world_masks.png")) {
            return dir;
        }
    }
    return {};
}

bool load_rgba(const std::filesystem::path& path, int& width, int& height,
               std::vector<unsigned char>& pixels, std::string& error)
{
    int channels = 0;
    stbi_uc* raw = stbi_load(path.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (raw == nullptr || width <= 0 || height <= 0) {
        error = "cannot decode " + path.string();
        if (raw != nullptr) stbi_image_free(raw);
        return false;
    }
    pixels.assign(raw, raw + static_cast<std::size_t>(width) * height * 4);
    stbi_image_free(raw);
    return true;
}

std::vector<xstudio::SceneLight> load_lights_file(const std::filesystem::path& path)
{
    std::vector<xstudio::SceneLight> lights;
    std::ifstream in(path);
    if (!in) return lights;
    int count = 0;
    in >> count;
    for (int i = 0; i < count && i < kLightsTexWidth / 2; ++i) {
        xstudio::SceneLight l;
        in >> l.x >> l.y >> l.radius >> l.intensity;
        if (!(in >> l.warm)) l.warm = 190.0f / 255.0f;
        if (!in) break;
        lights.push_back(l);
    }
    return lights;
}

std::vector<unsigned char> encode_lights(const std::vector<xstudio::SceneLight>& lights)
{
    std::vector<unsigned char> pixels(kLightsTexWidth * 4, 0);
    const int count = std::min<int>(static_cast<int>(lights.size()), kLightsTexWidth / 2);
    for (int i = 0; i < count; ++i) {
        const auto& l = lights[static_cast<std::size_t>(i)];
        const int px = std::clamp(static_cast<int>(std::lround(l.x)), 0, 65535);
        const int py = std::clamp(static_cast<int>(std::lround(l.y)), 0, 65535);
        const int rad = std::clamp(static_cast<int>(std::lround(l.radius)), 4, 255);
        const int amp = std::clamp(static_cast<int>(std::lround(l.intensity * 255.0f)), 0, 255);
        const int warm = std::clamp(static_cast<int>(std::lround(l.warm * 255.0f)), 0, 255);
        unsigned char* t0 = &pixels[(i * 2) * 4];
        unsigned char* t1 = &pixels[(i * 2 + 1) * 4];
        t0[0] = static_cast<unsigned char>(px >> 8);
        t0[1] = static_cast<unsigned char>(px & 255);
        t0[2] = static_cast<unsigned char>(py >> 8);
        t0[3] = static_cast<unsigned char>(py & 255);
        t1[0] = static_cast<unsigned char>(rad);
        t1[1] = static_cast<unsigned char>(amp);
        t1[2] = static_cast<unsigned char>(warm);
        t1[3] = 0;
    }
    return pixels;
}

int parse_preset_env(const char* value)
{
    if (value == nullptr || value[0] == '\0') return 0;
    const std::string s(value);
    if (s == "dawn") return 0;
    if (s == "noon") return 1;
    if (s == "dusk") return 2;
    if (s == "night") return 3;
    return std::clamp(std::atoi(value), 0, xstudio::kPresetCount - 1);
}
} // namespace

int main()
{
    Application::Options options;
    options.width = 1180;
    options.height = 760;
    options.title = "pixel light studio";

    const std::filesystem::path asset_dir = find_asset_dir();
    if (asset_dir.empty()) {
        std::fprintf(stderr,
                     "pixel light studio: missing world textures\n"
                     "hint: run build/tools/stardew_import.exe build/pixel_light_studio/stardew/unpacked "
                     "build/pixel_light_studio/stardew or set COSINE_STARDEW_DIR\n");
        return 1;
    }

    Application app{options};
    auto& renderer = app.renderer();

    // 主题覆盖
    xel::ui::Theme base_theme = xel::ui::Theme::dark();
    base_theme = base_theme.with_rounding(false)
        .with_radius_scale(0.0f)
        .with_focus_policy(xel::ui::FocusPolicy::Keyboard)
        .with_transition_ms(60.0f);
    base_theme.scroll_mode = xel::ui::ScrollMode::Smooth;
    app.ui().root().set_theme(base_theme);
    app.set_ui_scale(2.0f);

    int albedo_w = 0, albedo_h = 0, masks_w = 0, masks_h = 0, normals_w = 0,
        normals_h = 0;
    std::vector<unsigned char> albedo_pixels;
    std::vector<unsigned char> masks_pixels;
    std::vector<unsigned char> normal_pixels;
    std::string load_error;
    if (!load_rgba(asset_dir / "pixel_light_world_albedo.png", albedo_w, albedo_h, albedo_pixels, load_error) ||
        !load_rgba(asset_dir / "pixel_light_world_masks.png", masks_w, masks_h, masks_pixels, load_error) ||
        !load_rgba(asset_dir / "pixel_light_world_normals.png", normals_w, normals_h, normal_pixels,
                   load_error)) {
        std::fprintf(stderr, "pixel light studio: %s\n", load_error.c_str());
        return 1;
    }
    if (albedo_w != masks_w || albedo_h != masks_h || albedo_w != normals_w ||
        albedo_h != normals_h) {
        std::fprintf(stderr, "pixel light studio: albedo/mask/normal size mismatch\n");
        return 1;
    }

    xstudio::ResourceAtlas resources;
    if (!xstudio::load_resources(asset_dir, resources, load_error)) {
        std::fprintf(stderr, "pixel light studio: %s\n", load_error.c_str());
        return 1;
    }

    const gfx::TextureHandle albedo_tex =
        renderer.create_texture(static_cast<std::uint32_t>(albedo_w),
                                static_cast<std::uint32_t>(albedo_h), albedo_pixels.data(),
                                gfx::TextureFormat::Srgb, gfx::TextureWrap::Clamp);
    const gfx::TextureHandle masks_tex =
        renderer.create_texture(static_cast<std::uint32_t>(masks_w),
                                static_cast<std::uint32_t>(masks_h), masks_pixels.data(),
                                gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
    const gfx::TextureHandle map_normal_tex =
        renderer.create_texture(static_cast<std::uint32_t>(normals_w),
                                static_cast<std::uint32_t>(normals_h), normal_pixels.data(),
                                gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
    std::vector<gfx::TextureHandle> sheet_textures(resources.sheets.size(),
                                                  gfx::kNoTexture);
    bool icons_ok = true;
    for (std::size_t si = 0; si < resources.sheets.size(); ++si) {
        const auto& sheet = resources.sheets[si];
        sheet_textures[si] = renderer.create_texture(
            static_cast<std::uint32_t>(sheet.atlas_w),
            static_cast<std::uint32_t>(sheet.atlas_h), sheet.atlas.data(),
            gfx::TextureFormat::Srgb, gfx::TextureWrap::Clamp,
            gfx::texture_filter_for(gfx::TextureUsage::PixelArt));
        if (sheet_textures[si] == gfx::kNoTexture) {
            icons_ok = false;
            break;
        }
        renderer.set_texture_name(sheet_textures[si],
                                  "pixel light sheet " + sheet.name);
    }
    if (albedo_tex == gfx::kNoTexture || masks_tex == gfx::kNoTexture ||
        map_normal_tex == gfx::kNoTexture || !icons_ok) {
        std::fprintf(stderr, "pixel light studio: texture slot allocation failed\n");
        return 1;
    }
    renderer.set_texture_name(albedo_tex, "stardew pixel light albedo");
    renderer.set_texture_name(masks_tex, "stardew pixel light masks");
    renderer.set_texture_name(map_normal_tex, "stardew pixel light normals");

    const std::vector<xstudio::SceneLight> map_lights = load_lights_file(asset_dir / "pixel_light_lights.txt");
    const std::vector<unsigned char> map_lights_pixels = encode_lights(map_lights);
    const gfx::TextureHandle map_lights_tex = renderer.create_texture(
        static_cast<std::uint32_t>(kLightsTexWidth), 1, map_lights_pixels.data(),
        gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
    if (map_lights_tex == gfx::kNoTexture) {
        std::fprintf(stderr, "pixel light studio: lights texture allocation failed\n");
        return 1;
    }
    renderer.set_texture_name(map_lights_tex, "stardew pixel light lights");

    const gfx::Mesh quad = gfx::make_noise_quad();
    const std::uint32_t quad_mesh = renderer.create_mesh(quad);

    xstudio::MapScene scene;
    scene.set_font_atlas(&app.gfx().font_atlas());
    scene.set_assets(quad_mesh, gfx::texture_handle_slot(albedo_tex),
                     gfx::texture_handle_slot(masks_tex), albedo_w, albedo_h);
    scene.set_lights(gfx::texture_handle_slot(map_lights_tex),
                     static_cast<int>(map_lights.size()));
    scene.set_normal_slot(gfx::texture_handle_slot(map_normal_tex));
    scene.set_viewport(logical_viewport(app), kPanelWidth);

    xstudio::WorldBoard board;
    board.init(resources.board_width, resources.board_height, &resources);

    xstudio::StudioScene studio;
    studio.set_font_atlas(&app.gfx().font_atlas());

    auto shadow_desc = [](const xstudio::LightingConfig& c) {
        xstudio::SunShadowDesc d;
        d.dir = xstudio::sun_direction(c);
        d.tan_elevation = xstudio::sun_tan_elevation(c);
        d.softness = c.softness;
        return d;
    };
    xstudio::ShadowBaker map_baker;
    xstudio::ShadowBaker studio_baker;
    gfx::TextureHandle map_shadow_tex = gfx::kNoTexture;
    gfx::TextureHandle studio_shadow_tex = gfx::kNoTexture;
    const std::vector<xstudio::BillboardInstance> no_billboards;
    auto upload_shadow_texture = [&](gfx::TextureHandle& handle, const xstudio::ShadowBaker& baker,
                                     const char* name) -> bool {
        const auto tex = renderer.create_texture(
            static_cast<std::uint32_t>(baker.width()),
            static_cast<std::uint32_t>(baker.height()), baker.pixels().data(),
            gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
        if (tex == gfx::kNoTexture) return false;
        if (handle != gfx::kNoTexture) renderer.destroy_texture(handle);
        handle = tex;
        renderer.set_texture_name(handle, name);
        return true;
    };
    auto bake_map_shadow = [&]() {
        map_baker.bake(albedo_w, albedo_h, masks_pixels, nullptr, no_billboards,
                       shadow_desc(scene.config()));
        if (upload_shadow_texture(map_shadow_tex, map_baker, "pixel light sun shadow")) {
            scene.set_shadow_slot(gfx::texture_handle_slot(map_shadow_tex));
        }
    };
    auto bake_preview_shadow = [&]() {
        studio_baker.bake(board.width(), board.height(), board.masks(), &resources,
                         board.billboards(), shadow_desc(studio.config()));
        if (upload_shadow_texture(studio_shadow_tex, studio_baker, "pixel light sun shadow")) {
            studio.set_shadow_slot(gfx::texture_handle_slot(studio_shadow_tex));
        }
    };
    bake_map_shadow();

    gfx::TextureHandle studio_albedo_tex = gfx::kNoTexture;
    gfx::TextureHandle studio_masks_tex = gfx::kNoTexture;
    gfx::TextureHandle studio_nowater_tex = gfx::kNoTexture;
    gfx::TextureHandle studio_lights_tex = gfx::kNoTexture;
    gfx::TextureHandle studio_normal_tex = gfx::kNoTexture;
    auto upload_studio_normal = [&]() {
        const auto new_normal = renderer.create_texture(
            static_cast<std::uint32_t>(board.width()),
            static_cast<std::uint32_t>(board.height()), board.normals().data(),
            gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
        if (new_normal == gfx::kNoTexture) return;
        if (studio_normal_tex != gfx::kNoTexture) renderer.destroy_texture(studio_normal_tex);
        studio_normal_tex = new_normal;
        renderer.set_texture_name(studio_normal_tex, "pixel light board normals");
        studio.set_normal_slot(gfx::texture_handle_slot(studio_normal_tex));
    };
    auto upload_studio_textures = [&]() {
        const auto new_albedo = renderer.create_texture(
            static_cast<std::uint32_t>(board.width()),
            static_cast<std::uint32_t>(board.height()), board.albedo().data(),
            gfx::TextureFormat::Srgb, gfx::TextureWrap::Clamp);
        const auto new_masks = renderer.create_texture(
            static_cast<std::uint32_t>(board.width()),
            static_cast<std::uint32_t>(board.height()), board.masks().data(),
            gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
        std::vector<unsigned char> nowater = board.masks();
        for (std::size_t i = 0; i < nowater.size(); i += 4) nowater[i + 2] = 0;
        const auto new_nowater = renderer.create_texture(
            static_cast<std::uint32_t>(board.width()),
            static_cast<std::uint32_t>(board.height()), nowater.data(),
            gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
        const std::vector<unsigned char> light_pixels = encode_lights(board.lights());
        const auto new_lights = renderer.create_texture(
            static_cast<std::uint32_t>(kLightsTexWidth), 1, light_pixels.data(),
            gfx::TextureFormat::Unorm, gfx::TextureWrap::Clamp);
        if (new_albedo == gfx::kNoTexture || new_masks == gfx::kNoTexture ||
            new_nowater == gfx::kNoTexture || new_lights == gfx::kNoTexture) {
            return;
        }
        if (studio_albedo_tex != gfx::kNoTexture) renderer.destroy_texture(studio_albedo_tex);
        if (studio_masks_tex != gfx::kNoTexture) renderer.destroy_texture(studio_masks_tex);
        if (studio_nowater_tex != gfx::kNoTexture) renderer.destroy_texture(studio_nowater_tex);
        if (studio_lights_tex != gfx::kNoTexture) renderer.destroy_texture(studio_lights_tex);
        studio_albedo_tex = new_albedo;
        studio_masks_tex = new_masks;
        studio_nowater_tex = new_nowater;
        studio_lights_tex = new_lights;
        renderer.set_texture_name(studio_albedo_tex, "pixel light board albedo");
        renderer.set_texture_name(studio_masks_tex, "pixel light board masks");
        renderer.set_texture_name(studio_nowater_tex, "pixel light board masks nowater");
        renderer.set_texture_name(studio_lights_tex, "pixel light board lights");
        studio.set_assets(quad_mesh, gfx::texture_handle_slot(studio_albedo_tex),
                         gfx::texture_handle_slot(studio_masks_tex),
                         gfx::texture_handle_slot(studio_nowater_tex),
                         gfx::texture_handle_slot(studio_lights_tex),
                         static_cast<int>(board.lights().size()), board.width(),
                         board.height());
    };
    upload_studio_textures();
    upload_studio_normal();
    bake_preview_shadow();
    studio.set_view({kPanelWidth, 0.0f},
                   {logical_viewport(app).x - kPanelWidth, logical_viewport(app).y - kDockHeight},
                   logical_viewport(app));

    std::uint32_t uploaded_content = board.content_version();
    std::uint32_t uploaded_lights = board.lights_version();
    std::uint32_t uploaded_normals = board.normals_version();
    float map_shadow_az = scene.config().sun_azimuth;
    float map_shadow_el = scene.config().sun_elevation;
    float map_shadow_soft = scene.config().softness;
    float studio_shadow_az = studio.config().sun_azimuth;
    float studio_shadow_el = studio.config().sun_elevation;
    float studio_shadow_soft = studio.config().softness;
    std::uint32_t studio_shadow_content = board.content_version();
    bool lock_fps = false;

    // 两个场景各自一套根布局 互相独立显示
    auto map_panel_owned = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Panel* map_panel = map_panel_owned.get();
    map_panel->set_padding(12.0f);
    map_panel->set_spacing(6.0f);
    map_panel->set_cross_align(ui::Align::h_stretch());
    auto map_spacer = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    map_spacer->set_flex_grow(1.0f);
    auto map_root_owned =
        std::make_unique<ui::Splitter>(0.0f, 0.0f, ui::Splitter::Orientation::Horizontal);
    ui::Splitter* map_root = map_root_owned.get();
    map_root->set_fixed_second(kPanelWidth);
    map_root->set_panes(std::move(map_spacer), std::move(map_panel_owned));
    map_root->set_fill(true, true);

    auto left_col_owned = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Vbox* left_col = left_col_owned.get();
    left_col->set_padding(0.0f);
    left_col->set_spacing(0.0f);
    left_col->set_cross_align(ui::Align::h_stretch());
    left_col->set_min_size({kPanelWidth, 0.0f});
    left_col->set_max_size({kPanelWidth, ui::kUnbounded});
    left_col->set_flex_grow(0.0f);
    left_col->set_fill(false, true);
    auto studio_tab_bar = std::make_unique<ui::TabBar>();
    ui::TabBar* studio_tab_bar_ptr = studio_tab_bar.get();
    studio_tab_bar->set_tabs({"光照", "底板", "地形", "像素", "手绘"});
    studio_tab_bar->set_fill(true, false);
    left_col->add(std::move(studio_tab_bar));
    auto page_host_owned = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Vbox* page_host = page_host_owned.get();
    page_host->set_padding(0.0f);
    page_host->set_spacing(0.0f);
    page_host->set_cross_align(ui::Align::h_stretch());
    page_host->set_fill(true, true);
    page_host->set_flex_grow(1.0f);
    std::vector<ui::ScrollPanel*> studio_pages;
    studio_pages.reserve(5);
    for (int i = 0; i < 5; ++i) {
        auto page = std::make_unique<ui::ScrollPanel>(0.0f, 0.0f, kPanelWidth, 0.0f);
        page->set_padding(10.0f);
        page->set_spacing(5.0f);
        page->set_cross_align(ui::Align::h_stretch());
        page->set_fill(true, true);
        page->set_flex_grow(1.0f);
        page->set_visible(i == 0);
        studio_pages.push_back(page.get());
        page_host->add(std::move(page));
    }

    ui::ScrollPanel* studio_left = studio_pages[0];
    studio_tab_bar_ptr->set_on_change([&](int index) {
        for (int i = 0; i < static_cast<int>(studio_pages.size()); ++i) {
            studio_pages[static_cast<std::size_t>(i)]->set_visible(i == index);
        }
    });

    auto studio_root_owned = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Hbox* studio_root = studio_root_owned.get();
    studio_root->set_padding(0.0f);
    studio_root->set_spacing(0.0f);
    studio_root->set_cross_align(ui::Align::v_stretch());
    studio_root->set_fill(true, true);

    auto right_col_owned = std::make_unique<ui::Vbox>(0.0f, 0.0f, 0.0f, 0.0f);
    ui::Vbox* right_col = right_col_owned.get();
    right_col->set_padding(0.0f);
    right_col->set_spacing(0.0f);
    right_col->set_cross_align(ui::Align::h_stretch());
    right_col->set_flex_grow(1.0f);
    right_col->set_fill(false, true);

    auto canvas_spacer = std::make_unique<ui::Spacer>(0.0f, 0.0f);
    canvas_spacer->set_flex_grow(1.0f);
    canvas_spacer->set_fill(true, true);

    auto dock_owned = std::make_unique<ui::Panel>(0.0f, 0.0f, 0.0f, kDockHeight);
    ui::Panel* dock = dock_owned.get();
    dock->set_padding(8.0f);
    dock->set_spacing(4.0f);
    dock->set_cross_align(ui::Align::h_stretch());
    dock->set_min_size({0.0f, kDockHeight});
    dock->set_max_size({ui::kUnbounded, kDockHeight});
    dock->set_preferred_size({0.0f, kDockHeight});
    dock->set_fill(true, false);

    auto palette_view = std::make_unique<MaterialSheetView>();
    MaterialSheetView* palette_view_ptr = palette_view.get();
    palette_view->set_fill(true, true);
    palette_view->set_flex_grow(1.0f);

    auto make_row = [&](ui::Node* container, const char* label,
                        std::unique_ptr<ui::Node> control) {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto text = std::make_unique<ui::Label>(label, 14.0f);
        text->set_min_size({kLabelWidth, 0.0f});
        row->add(std::move(text));
        control->set_fill(true, false);
        row->add(std::move(control));
        container->add(std::move(row));
    };

    std::function<void()> sync_map_widgets;
    std::function<void()> sync_studio_widgets;
    std::function<void()> apply_scene_visibility;
    std::function<void(int)> select_resource;
    std::function<void()> save_resource_defaults;
    std::function<void()> reset_resource_defaults;
    std::function<void()> import_map_fn;
    std::function<void()> reset_test_board_fn;
    std::function<void()> sync_layers_ui;
    std::function<void()> sync_selection_ui;
    std::function<void()> apply_selection_ui;
    std::function<void()> delete_selection_ui;
    std::function<void()> undo_ui;
    std::function<void()> redo_ui;
    std::function<void()> save_world_ui;
    std::function<void()> load_world_ui;
    ui::Dropdown* map_scene_dd = nullptr;
    ui::Dropdown* studio_scene_dd = nullptr;
    (void)studio_scene_dd;
    ui::Dropdown* map_preset_dd = nullptr;
    ui::Dropdown* map_display_dd = nullptr;
    ui::Checkbox* map_fog_check = nullptr;
    ui::Checkbox* map_shadow_check = nullptr;
    ui::Checkbox* map_fps_check = nullptr;
    ui::Checkbox* studio_fps_check = nullptr;
    ui::Dropdown* studio_preset_dd = nullptr;
    ui::Dropdown* studio_display_dd = nullptr;
    ui::Dropdown* base_mode_dd = nullptr;
    std::vector<std::pair<ui::Slider*, float xstudio::LightingConfig::*>> map_sliders;
    std::vector<std::pair<ui::Slider*, float xstudio::LightingConfig::*>> studio_sliders;
    std::vector<std::pair<ui::Slider*, float xstudio::BoardBase::*>> base_sliders;
    struct ToggleRef
    {
        bool xstudio::ElementToggles::* field;
        ui::Checkbox* widget;
    };
    std::vector<ToggleRef> toggle_refs;
    ui::Slider* stamp_height_slider = nullptr;
    std::vector<ui::Checkbox*> stamp_toggle_refs;
    ui::Checkbox* override_mask_check = nullptr;
    ui::Slider* light_radius_slider = nullptr;
    ui::Slider* light_intensity_slider = nullptr;
    ui::Slider* light_warm_slider = nullptr;
    ui::Slider* res_height_slider = nullptr;
    ui::Slider* res_normal_strength_slider = nullptr;
    ui::Checkbox* res_occ_check = nullptr;
    ui::Checkbox* res_veg_check = nullptr;
    ui::Checkbox* normal_brush_check = nullptr;
    ui::Checkbox* hand_mode_check = nullptr;
    ui::Dropdown* hand_tool_dd = nullptr;
    ui::Label* global_sel_label = nullptr;
    ui::Slider* pixel_angle_slider = nullptr;
    ui::Slider* pixel_tilt_slider = nullptr;
    ui::Slider* normal_angle_slider = nullptr;
    ui::Slider* normal_tilt_slider = nullptr;
    ui::Slider* normal_radius_slider = nullptr;
    ResourceEditCanvas* res_canvas = nullptr;
    ui::Dropdown* edit_layer_dd = nullptr;
    ui::Slider* edit_value_slider = nullptr;
    ui::Slider* edit_brush_slider = nullptr;
    bool normal_brush_active = false;
    bool handdraw_active = false;
    ui::Checkbox* edit_mode_check = nullptr;
    ui::Dropdown* edit_tool_dd = nullptr;
    ui::Dropdown* layer_dd = nullptr;
    ui::Slider* sel_height_slider = nullptr;
    ui::Checkbox* sel_occ_check = nullptr;
    ui::Checkbox* sel_water_check = nullptr;
    ui::Checkbox* sel_veg_check = nullptr;
    ui::Label* sel_label = nullptr;
    bool edit_mode_active = false;
    int sel_layer = -1;
    int sel_cx = -1;
    int sel_cy = -1;
    int sel_res = -1;
    ui::Label* selected_label = nullptr;
    ui::Dropdown* sheet_dd = nullptr;
    ui::Dropdown* place_mode_dd = nullptr;
    ui::Label* box_info_label = nullptr;
    ui::Checkbox* snap16_check = nullptr;
    ui::Label* map_stats_label = nullptr;
    ui::Label* studio_stats_label = nullptr;
    int selected_resource = 0;
    bool studio_active = false;
    (void)studio_active;

    // 跨模式共享的选中信息条
    {
        auto strip = std::make_unique<ui::Panel>(0.0f, 0.0f, kPanelWidth, 0.0f);
        strip->set_padding(8.0f);
        strip->set_spacing(4.0f);
        strip->set_cross_align(ui::Align::h_stretch());
        strip->set_fill(true, false);
        auto label = std::make_unique<ui::Label>("未选中地块", 12.0f);
        global_sel_label = label.get();
        label->set_wrap(true);
        label->set_text_color(ui::srgb_hex(0xC8D2E0));
        strip->add(std::move(label));
        strip->add(std::make_unique<ui::Button>("编辑此资源像素", [&]() {
            if (sel_res < 0 || sel_res >= static_cast<int>(resources.items.size())) return;
            if (select_resource) select_resource(sel_res);
            if (studio_tab_bar_ptr) studio_tab_bar_ptr->set_selected(3);
        }));
        left_col->add(std::move(strip));
    }
    left_col->add(std::move(page_host_owned));

    // 正式地图右侧面板
    map_panel->add(std::make_unique<ui::Label>("星露谷 2D 光追", 18.0f));
    {
        auto subtitle = std::make_unique<ui::Label>("2.5D 光场与薄雾", 12.0f);
        subtitle->set_text_color(ui::srgb_hex(0x98A3B3));
        map_panel->add(std::move(subtitle));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"正式地图", "元素测试"}, 0);
        map_scene_dd = widget.get();
        make_row(map_panel, "场景", std::move(widget));
    }
    {
        std::vector<std::string> names;
        for (int i = 0; i < xstudio::kPresetCount; ++i) names.emplace_back(xstudio::preset_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        map_preset_dd = widget.get();
        widget->set_on_change([&](int index) {
            xstudio::apply_preset(index, scene.config());
            if (sync_map_widgets) sync_map_widgets();
        });
        make_row(map_panel, "预设", std::move(widget));
    }
    {
        std::vector<std::string> names;
        for (int i = 0; i < xstudio::kDisplayCount; ++i) names.emplace_back(xstudio::display_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        map_display_dd = widget.get();
        widget->set_on_change([&](int index) {
            scene.config().display = index;
            if (sync_map_widgets) sync_map_widgets();
        });
        make_row(map_panel, "显示", std::move(widget));
    }
    auto add_map_float = [&](const char* label, float xstudio::LightingConfig::* field, float lo,
                             float hi, float step, const char* format) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(lo, hi);
        widget->set_step(step);
        widget->set_format(format);
        widget->set_value(scene.config().*field);
        map_sliders.emplace_back(widget.get(), field);
        widget->set_on_change([&scene, field](float value) { scene.config().*field = value; });
        make_row(map_panel, label, std::move(widget));
    };
    add_map_float("太阳方位", &xstudio::LightingConfig::sun_azimuth, -180.0f, 180.0f, 1.0f, "{:.0f}");
    add_map_float("太阳高度", &xstudio::LightingConfig::sun_elevation, 3.0f, 85.0f, 1.0f, "{:.0f}");
    add_map_float("太阳强度", &xstudio::LightingConfig::sun_intensity, 0.05f, 4.5f, 0.05f, "{:.2f}");
    add_map_float("环境光", &xstudio::LightingConfig::ambient_intensity, 0.02f, 1.4f, 0.02f, "{:.2f}");
    add_map_float("薄雾浓度", &xstudio::LightingConfig::fog_density, 0.0f, 1.8f, 0.02f, "{:.2f}");
    add_map_float("雾纹理尺度", &xstudio::LightingConfig::fog_scale, 0.003f, 0.05f, 0.001f, "{:.3f}");
    add_map_float("阴影柔和", &xstudio::LightingConfig::softness, 0.0f, 1.0f, 0.02f, "{:.2f}");
    add_map_float("风速", &xstudio::LightingConfig::wind_speed, 0.0f, 40.0f, 1.0f, "{:.0f}");
    add_map_float("植被摆动", &xstudio::LightingConfig::veg_sway, 0.0f, 3.0f, 0.05f, "{:.2f}");
    add_map_float("灯火强度", &xstudio::LightingConfig::light_intensity, 0.0f, 3.0f, 0.05f, "{:.2f}");
    add_map_float("曝光", &xstudio::LightingConfig::exposure, 0.4f, 3.5f, 0.05f, "{:.2f}");
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(18.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto fog = std::make_unique<ui::Checkbox>("薄雾", scene.config().fog, [&](bool checked) {
            scene.config().fog = checked;
        });
        map_fog_check = fog.get();
        row->add(std::move(fog));
        auto shadow =
            std::make_unique<ui::Checkbox>("阴影", scene.config().shadows, [&](bool checked) {
                scene.config().shadows = checked;
            });
        map_shadow_check = shadow.get();
        row->add(std::move(shadow));
        auto fps = std::make_unique<ui::Checkbox>("锁帧 60", false, [&](bool checked) {
            lock_fps = checked;
            if (sync_map_widgets) sync_map_widgets();
            if (sync_studio_widgets) sync_studio_widgets();
        });
        map_fps_check = fps.get();
        row->add(std::move(fps));
        map_panel->add(std::move(row));
    }
    map_panel->add(std::make_unique<ui::Button>("重置 R", [&]() {
        xstudio::apply_preset(0, scene.config());
        xstudio::clamp_config(scene.config());
        scene.reset_view();
        if (sync_map_widgets) sync_map_widgets();
    }));
    {
        auto stats = std::make_unique<ui::Label>("fps --   素材已加载", 12.0f);
        map_stats_label = stats.get();
        stats->set_text_color(ui::srgb_hex(0x98A3B3));
        map_panel->add(std::move(stats));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "1-4 昼夜 Tab 预设 D 显示 F 薄雾 S 阴影 H HUD R 重置", 12.0f);
        hint->set_wrap(true);
        hint->set_text_color(ui::srgb_hex(0x6B7585));
        map_panel->add(std::move(hint));
    }

    // 元素测试场左侧面板
    studio_left->add(std::make_unique<ui::Label>("地图元素测试场", 18.0f));
    {
        auto subtitle = std::make_unique<ui::Label>("星露谷资源 / 自由组合地块", 12.0f);
        subtitle->set_text_color(ui::srgb_hex(0x98A3B3));
        studio_left->add(std::move(subtitle));
    }
    studio_left = studio_pages[1];
    studio_left->add(std::make_unique<ui::Label>("底板与布局", 14.0f));
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("导入正式地图", [&]() {
            if (import_map_fn) import_map_fn();
        }));
        row->add(std::make_unique<ui::Button>("测试底板", [&]() {
            if (reset_test_board_fn) reset_test_board_fn();
        }));
        studio_left->add(std::move(row));
    }
    studio_left = studio_pages[0];
    studio_left->add(std::make_unique<ui::Label>("光照与环境", 14.0f));
    {
        std::vector<std::string> names;
        for (int i = 0; i < xstudio::kPresetCount; ++i) names.emplace_back(xstudio::preset_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        studio_preset_dd = widget.get();
        widget->set_on_change([&](int index) {
            xstudio::apply_preset(index, studio.config());
            if (sync_studio_widgets) sync_studio_widgets();
        });
        make_row(studio_left, "预设", std::move(widget));
    }
    {
        std::vector<std::string> names;
        for (int i = 0; i < xstudio::kDisplayCount; ++i) names.emplace_back(xstudio::display_name(i));
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        studio_display_dd = widget.get();
        widget->set_on_change([&](int index) {
            studio.config().display = index;
            if (sync_studio_widgets) sync_studio_widgets();
        });
        make_row(studio_left, "显示", std::move(widget));
    }
    auto add_studio_float = [&](const char* label, float xstudio::LightingConfig::* field, float lo,
                               float hi, float step, const char* format) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(lo, hi);
        widget->set_step(step);
        widget->set_format(format);
        widget->set_value(studio.config().*field);
        studio_sliders.emplace_back(widget.get(), field);
        widget->set_on_change([&studio, field](float value) { studio.config().*field = value; });
        make_row(studio_left, label, std::move(widget));
    };
    add_studio_float("太阳方位", &xstudio::LightingConfig::sun_azimuth, -180.0f, 180.0f, 1.0f,
                    "{:.0f}");
    add_studio_float("太阳高度", &xstudio::LightingConfig::sun_elevation, 3.0f, 85.0f, 1.0f,
                    "{:.0f}");
    add_studio_float("太阳强度", &xstudio::LightingConfig::sun_intensity, 0.0f, 4.5f, 0.05f,
                    "{:.2f}");
    add_studio_float("环境光", &xstudio::LightingConfig::ambient_intensity, 0.0f, 1.4f, 0.02f,
                    "{:.2f}");
    add_studio_float("薄雾浓度", &xstudio::LightingConfig::fog_density, 0.0f, 1.8f, 0.02f, "{:.2f}");
    add_studio_float("雾纹理尺度", &xstudio::LightingConfig::fog_scale, 0.003f, 0.05f, 0.001f,
                    "{:.3f}");
    add_studio_float("阴影柔和", &xstudio::LightingConfig::softness, 0.0f, 1.0f, 0.02f, "{:.2f}");
    add_studio_float("风速", &xstudio::LightingConfig::wind_speed, 0.0f, 40.0f, 1.0f, "{:.0f}");
    add_studio_float("植被摆动", &xstudio::LightingConfig::veg_sway, 0.0f, 3.0f, 0.05f, "{:.2f}");
    add_studio_float("灯火强度", &xstudio::LightingConfig::light_intensity, 0.0f, 3.0f, 0.05f,
                    "{:.2f}");
    add_studio_float("曝光", &xstudio::LightingConfig::exposure, 0.4f, 3.5f, 0.05f, "{:.2f}");
    auto add_toggle = [&](const char* label, bool xstudio::ElementToggles::* field) {
        auto box = std::make_unique<ui::Checkbox>(label, studio.toggles().*field,
                                                  [&studio, field](bool checked) {
                                                      studio.toggles().*field = checked;
                                                  });
        toggle_refs.push_back({field, box.get()});
        return box;
    };
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(add_toggle("太阳", &xstudio::ElementToggles::sun));
        row->add(add_toggle("阴影", &xstudio::ElementToggles::shadows));
        row->add(add_toggle("环境光", &xstudio::ElementToggles::ambient));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(add_toggle("水面", &xstudio::ElementToggles::water));
        row->add(add_toggle("灯火", &xstudio::ElementToggles::lights));
        row->add(add_toggle("薄雾", &xstudio::ElementToggles::fog));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(add_toggle("植被", &xstudio::ElementToggles::veg));
        row->add(add_toggle("萤火", &xstudio::ElementToggles::fireflies));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto fps = std::make_unique<ui::Checkbox>("锁帧 60", false, [&](bool checked) {
            lock_fps = checked;
            if (sync_map_widgets) sync_map_widgets();
            if (sync_studio_widgets) sync_studio_widgets();
        });
        studio_fps_check = fps.get();
        row->add(std::move(fps));
        studio_left->add(std::move(row));
    }

    studio_left = studio_pages[1];
    studio_left->add(std::make_unique<ui::Label>("底板", 14.0f));
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"单色", "棋盘网格"}, board.base().mode);
        base_mode_dd = widget.get();
        widget->set_on_change([&](int index) {
            xstudio::BoardBase b = board.base();
            b.mode = index;
            board.set_base(b);
        });
        make_row(studio_left, "底板模式", std::move(widget));
    }
    auto add_base_float = [&](const char* label, float xstudio::BoardBase::* field, float lo,
                              float hi, float step) {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(lo, hi);
        widget->set_step(step);
        widget->set_format("{:.2f}");
        widget->set_value(board.base().*field);
        base_sliders.emplace_back(widget.get(), field);
        widget->set_on_change([&board, field](float value) {
            xstudio::BoardBase b = board.base();
            b.*field = value;
            board.set_base(b);
        });
        make_row(studio_left, label, std::move(widget));
    };
    add_base_float("底色 R", &xstudio::BoardBase::r, 0.0f, 1.0f, 0.01f);
    add_base_float("底色 G", &xstudio::BoardBase::g, 0.0f, 1.0f, 0.01f);
    add_base_float("底色 B", &xstudio::BoardBase::b, 0.0f, 1.0f, 0.01f);
    add_base_float("棋盘 R", &xstudio::BoardBase::r2, 0.0f, 1.0f, 0.01f);
    add_base_float("棋盘 G", &xstudio::BoardBase::g2, 0.0f, 1.0f, 0.01f);
    add_base_float("棋盘 B", &xstudio::BoardBase::b2, 0.0f, 1.0f, 0.01f);
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(8.0f, 128.0f);
        widget->set_step(4.0f);
        widget->set_format("{:.0f}");
        widget->set_value(static_cast<float>(board.base().checker));
        widget->set_on_change([&board](float value) {
            xstudio::BoardBase b = board.base();
            b.checker = static_cast<int>(std::lround(value));
            board.set_base(b);
        });
        make_row(studio_left, "格子大小", std::move(widget));
    }

    studio_left = studio_pages[2];
    studio_left->add(std::make_unique<ui::Label>("地形编辑模式", 14.0f));
    {
        auto box = std::make_unique<ui::Checkbox>("启用地形编辑", false, [&](bool checked) {
            edit_mode_active = checked;
            if (checked && handdraw_active) {
                handdraw_active = false;
                if (hand_mode_check) hand_mode_check->set_checked(false);
            }
            if (dock) dock->set_visible(edit_mode_active);
        });
        edit_mode_check = box.get();
        studio_left->add(std::move(box));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"选择", "放置", "删除"}, 0);
        edit_tool_dd = widget.get();
        widget->set_on_change([&](int) {
            if (sync_selection_ui) sync_selection_ui();
        });
        make_row(studio_left, "编辑工具", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"资源", "灯火", "橡皮"}, 0);
        place_mode_dd = widget.get();
        make_row(studio_left, "放置类型", std::move(widget));
    }
    {
        std::vector<std::string> names;
        for (int i = 0; i < board.layer_count(); ++i) names.push_back(board.layer_name(i));
        if (names.empty()) names.push_back("Objects");
        auto widget = std::make_unique<ui::Dropdown>(std::move(names), 0);
        layer_dd = widget.get();
        widget->set_on_change([&](int index) {
            board.set_active_layer(index);
        });
        make_row(studio_left, "当前图层", std::move(widget));
    }
    {
        auto label = std::make_unique<ui::Label>("选中 --", 12.0f);
        sel_label = label.get();
        sel_label->set_wrap(true);
        sel_label->set_text_color(ui::srgb_hex(0x98A3B3));
        studio_left->add(std::move(label));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.01f);
        widget->set_format("{:.2f}");
        sel_height_slider = widget.get();
        make_row(studio_left, "选中高度", std::move(widget));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto occ = std::make_unique<ui::Checkbox>("选中遮挡", false);
        auto water = std::make_unique<ui::Checkbox>("选水面", false);
        auto veg = std::make_unique<ui::Checkbox>("选中植被", false);
        sel_occ_check = occ.get();
        sel_water_check = water.get();
        sel_veg_check = veg.get();
        row->add(std::move(occ));
        row->add(std::move(water));
        row->add(std::move(veg));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("撤销 Z", [&]() {
            if (undo_ui) undo_ui();
        }));
        row->add(std::make_unique<ui::Button>("重做 Y", [&]() {
            if (redo_ui) redo_ui();
        }));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("保存世界", [&]() {
            if (save_world_ui) save_world_ui();
        }));
        row->add(std::make_unique<ui::Button>("读取世界", [&]() {
            if (load_world_ui) load_world_ui();
        }));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("应用选中属性", [&]() {
            if (apply_selection_ui) apply_selection_ui();
        }));
        row->add(std::make_unique<ui::Button>("删除选中", [&]() {
            if (delete_selection_ui) delete_selection_ui();
        }));
        studio_left->add(std::move(row));
    }

    studio_left->add(std::make_unique<ui::Label>("放置属性", 14.0f));
    {
        auto override_box = std::make_unique<ui::Checkbox>("覆盖默认遮罩", false);
        override_mask_check = override_box.get();
        studio_left->add(std::move(override_box));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.01f);
        widget->set_format("{:.2f}");
        stamp_height_slider = widget.get();
        make_row(studio_left, "放置高度", std::move(widget));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto occ = std::make_unique<ui::Checkbox>("遮挡", false);
        auto water = std::make_unique<ui::Checkbox>("水面", false);
        auto veg = std::make_unique<ui::Checkbox>("植被", false);
        stamp_toggle_refs = {occ.get(), water.get(), veg.get()};
        row->add(std::move(occ));
        row->add(std::move(water));
        row->add(std::move(veg));
        studio_left->add(std::move(row));
    }

    studio_left->add(std::make_unique<ui::Label>("灯火", 14.0f));
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(40.0f, 180.0f);
        widget->set_step(2.0f);
        widget->set_format("{:.0f}");
        widget->set_value(110.0f);
        light_radius_slider = widget.get();
        make_row(studio_left, "灯光半径", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 2.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(1.0f);
        light_intensity_slider = widget.get();
        make_row(studio_left, "灯光强度", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(0.75f);
        light_warm_slider = widget.get();
        make_row(studio_left, "灯光色温", std::move(widget));
    }

    studio_left->add(std::make_unique<ui::Label>("元素默认属性", 14.0f));
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.01f);
        widget->set_format("{:.2f}");
        res_height_slider = widget.get();
        make_row(studio_left, "资源高度", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 2.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(1.0f);
        res_normal_strength_slider = widget.get();
        make_row(studio_left, "法线强度", std::move(widget));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(14.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        auto occ = std::make_unique<ui::Checkbox>("默认遮挡", false);
        auto veg = std::make_unique<ui::Checkbox>("默认植被", false);
        res_occ_check = occ.get();
        res_veg_check = veg.get();
        row->add(std::move(occ));
        row->add(std::move(veg));
        studio_left->add(std::move(row));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("保存默认", [&]() {
            if (save_resource_defaults) save_resource_defaults();
        }));
        row->add(std::make_unique<ui::Button>("重置默认", [&]() {
            if (reset_resource_defaults) reset_resource_defaults();
        }));
        studio_left->add(std::move(row));
    }
    studio_left = studio_pages[4];
    studio_left->add(std::make_unique<ui::Label>("世界手绘模式", 14.0f));
    {
        auto box = std::make_unique<ui::Checkbox>("启用手绘模式", false, [&](bool checked) {
            handdraw_active = checked;
            normal_brush_active = checked;
            if (checked && edit_mode_active) {
                edit_mode_active = false;
                if (edit_mode_check) edit_mode_check->set_checked(false);
                if (dock) dock->set_visible(false);
            }
        });
        hand_mode_check = box.get();
        normal_brush_check = box.get();
        studio_left->add(std::move(box));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"选取地块", "法线笔刷"}, 0);
        hand_tool_dd = widget.get();
        make_row(studio_left, "手绘工具", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(-180.0f, 180.0f);
        widget->set_step(5.0f);
        widget->set_format("{:.0f}");
        widget->set_value(-45.0f);
        normal_angle_slider = widget.get();
        make_row(studio_left, "法线角度", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(0.5f);
        normal_tilt_slider = widget.get();
        make_row(studio_left, "法线倾斜", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(1.0f, 16.0f);
        widget->set_step(1.0f);
        widget->set_format("{:.0f}");
        widget->set_value(6.0f);
        normal_radius_slider = widget.get();
        make_row(studio_left, "笔刷大小", std::move(widget));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "左键绘制 右键恢复 / 选取工具单击地块 / 笔刷时 Alt+左键临时选取", 12.0f);
        hint->set_wrap(true);
        hint->set_text_color(ui::srgb_hex(0x6B7585));
        studio_left->add(std::move(hint));
    }

    studio_left = studio_pages[3];
    studio_left->add(std::make_unique<ui::Label>("资源像素编辑", 14.0f));
    {
        auto label = std::make_unique<ui::Label>("当前资源 --", 12.0f);
        selected_label = label.get();
        selected_label->set_text_color(ui::srgb_hex(0x98A3B3));
        studio_left->add(std::move(label));
    }
    {
        auto widget = std::make_unique<ResourceEditCanvas>();
        res_canvas = widget.get();
        res_canvas->setup(&resources, [&]() { board.set_base(board.base()); });
        widget->set_min_size({0.0f, 200.0f});
        widget->set_fill(true, false);
        studio_left->add(std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Dropdown>(
            std::vector<std::string>{"法线", "水面", "高度", "遮挡", "植被"}, 0);
        edit_layer_dd = widget.get();
        make_row(studio_left, "编辑图层", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(-180.0f, 180.0f);
        widget->set_step(5.0f);
        widget->set_format("{:.0f}");
        widget->set_value(-45.0f);
        pixel_angle_slider = widget.get();
        make_row(studio_left, "法线角度", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(0.5f);
        pixel_tilt_slider = widget.get();
        make_row(studio_left, "法线倾斜", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(0.0f, 1.0f);
        widget->set_step(0.05f);
        widget->set_format("{:.2f}");
        widget->set_value(0.5f);
        edit_value_slider = widget.get();
        make_row(studio_left, "图层值", std::move(widget));
    }
    {
        auto widget = std::make_unique<ui::Slider>(160.0f);
        widget->set_range(1.0f, 8.0f);
        widget->set_step(1.0f);
        widget->set_format("{:.0f}");
        widget->set_value(2.0f);
        edit_brush_slider = widget.get();
        make_row(studio_left, "像素笔刷", std::move(widget));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "左/右画布都可绘制 右键恢复默认 / 棋盘格为透明像素 / 保存图集写入 override", 12.0f);
        hint->set_wrap(true);
        hint->set_text_color(ui::srgb_hex(0x6B7585));
        studio_left->add(std::move(hint));
    }
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("保存图集", [&]() {
            xstudio::save_resource_atlas_overrides(asset_dir, resources);
            if (selected_label) selected_label->set_text("已保存资源像素图集");
        }));
        row->add(std::make_unique<ui::Button>("重置像素", [&]() {
            const int index = selected_resource;
            if (index < 0 || index >= static_cast<int>(resources.items.size())) return;
            const auto& item = resources.items[static_cast<std::size_t>(index)];
            if (item.sheet < 0 || item.sheet >= static_cast<int>(resources.sheets.size())) return;
            auto& sheet = resources.sheets[static_cast<std::size_t>(item.sheet)];
            for (int py = 0; py < item.h; ++py) {
                for (int px = 0; px < item.w; ++px) {
                    const int sx = item.ax + px;
                    const int sy = item.ay + py;
                    if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) {
                        continue;
                    }
                    const std::size_t i =
                        (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                    for (int c = 0; c < 4; ++c) {
                        sheet.mask_atlas[i + c] = sheet.base_mask_atlas[i + c];
                        sheet.normal_atlas[i + c] = sheet.base_normal_atlas[i + c];
                    }
                }
            }
            board.set_base(board.base());
            if (res_canvas) res_canvas->mark_layout_dirty();
            if (selected_label) selected_label->set_text("已重置资源像素");
        }));
        studio_left->add(std::move(row));
    }

    auto find_resource = [&](const char* prefix) -> int {
        for (std::size_t i = 0; i < resources.items.size(); ++i) {
            if (resources.items[i].name.rfind(prefix, 0) == 0) return static_cast<int>(i);
        }
        return -1;
    };
    auto example_layout = [&]() {
        board.clear_stamps();
        board.clear_lights();
        const int grass = find_resource("草地");
        const int path = find_resource("石板");
        const int water = find_resource("水面");
        const int house = find_resource("农舍");
        const int tree = find_resource("树");
        const int torch = find_resource("火把");
        const xstudio::StampOptions opts{};
        if (grass >= 0) {
            for (int y = 7; y <= 10; ++y) {
                for (int x = 20; x <= 25; ++x) board.stamp(grass, x, y, opts);
            }
        }
        if (path >= 0) {
            for (int x = 8; x <= 52; ++x) board.stamp(path, x, 26, opts);
            for (int y = 8; y <= 38; ++y) board.stamp(path, 30, y, opts);
        }
        if (water >= 0) {
            for (int y = 32; y <= 37; ++y) {
                for (int x = 6; x <= 14; ++x) board.stamp(water, x, y, opts);
            }
        }
        if (house >= 0) board.stamp(house, 28, 12, opts);
        if (tree >= 0) {
            board.stamp(tree, 16, 12, opts);
            board.stamp(tree, 42, 14, opts);
            board.stamp(tree, 22, 34, opts);
        }
        if (torch >= 0) {
            board.stamp(torch, 25, 12, opts);
            board.stamp(torch, 31, 12, opts);
        }
        board.place_light(25 * 16 + 8, 12 * 16 + 4, 110.0f, 1.0f, 0.55f);
        board.place_light(31 * 16 + 8, 12 * 16 + 4, 110.0f, 1.0f, 0.8f);
        board.place_light(28 * 16 + 8 - 34, 12 * 16 - 80, 90.0f, 0.9f, 0.75f);
        board.place_light(28 * 16 + 8 + 34, 12 * 16 - 80, 90.0f, 0.9f, 0.75f);
    };

    studio_left = studio_pages[1];
    studio_left->add(std::make_unique<ui::Button>("示例布局", [&]() { example_layout(); }));
    {
        auto row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        row->set_padding(0.0f);
        row->set_spacing(8.0f);
        row->set_cross_align(ui::Align::center_left());
        row->set_fill(true, false);
        row->add(std::make_unique<ui::Button>("清空地块", [&]() { board.clear_stamps(); }));
        row->add(std::make_unique<ui::Button>("清空灯火", [&]() { board.clear_lights(); }));
        studio_left->add(std::move(row));
    }
    studio_left->add(std::make_unique<ui::Button>("重置视角 R", [&]() { studio.reset_view(); }));
    studio_left = studio_pages[2];
    {
        auto stats = std::make_unique<ui::Label>("fps --   可编辑底板", 12.0f);
        studio_stats_label = stats.get();
        stats->set_text_color(ui::srgb_hex(0x98A3B3));
        studio_left->add(std::move(stats));
    }
    {
        auto hint = std::make_unique<ui::Label>(
            "底部材质图左键框选 中键平移 滚轮缩放 / 地形编辑选 放 删 右键删除 中键平移",
            12.0f);
        hint->set_wrap(true);
        hint->set_text_color(ui::srgb_hex(0x6B7585));
        studio_left->add(std::move(hint));
    }

    // 交互栏：材质图选择 + 原始材质图矩形框选
    {
        auto title_row = std::make_unique<ui::Hbox>(0.0f, 0.0f, 0.0f, 0.0f);
        title_row->set_padding(0.0f);
        title_row->set_spacing(8.0f);
        title_row->set_cross_align(ui::Align::center_left());
        title_row->set_fill(true, false);
        title_row->add(std::make_unique<ui::Label>("材质图", 13.0f));
        std::vector<std::string> sheet_names;
        sheet_names.reserve(resources.sheets.size());
        for (const auto& sheet : resources.sheets) sheet_names.push_back(sheet.name);
        auto sheet_sel = std::make_unique<ui::Dropdown>(std::move(sheet_names), 0);
        sheet_dd = sheet_sel.get();
        sheet_sel->set_fill(true, false);
        sheet_sel->set_on_change([&](int index) {
            if (palette_view_ptr) palette_view_ptr->set_sheet(index);
            if (box_info_label) box_info_label->set_text("未框选");
        });
        title_row->add(std::move(sheet_sel));
        auto snap = std::make_unique<ui::Checkbox>("吸附 16px 网格", true, [&](bool checked) {
            if (palette_view_ptr) palette_view_ptr->set_snap16(checked);
        });
        snap16_check = snap.get();
        title_row->add(std::move(snap));
        auto info = std::make_unique<ui::Label>("未框选", 12.0f);
        box_info_label = info.get();
        info->set_text_color(ui::srgb_hex(0x98A3B3));
        title_row->add(std::move(info));
        dock->add(std::move(title_row));
    }
    select_resource = [&](int index) {
        if (index < 0 || index >= static_cast<int>(resources.items.size())) return;
        selected_resource = index;
        const auto& res = resources.items[index];
        if (selected_label) {
            selected_label->set_text("当前资源 " + res.name);
        }
        if (sheet_dd && res.sheet >= 0 && res.sheet < static_cast<int>(resources.sheets.size())) {
            sheet_dd->set_selected(res.sheet, false);
            palette_view_ptr->set_sheet(res.sheet);
            palette_view_ptr->set_rect(res.sheet, res.ax, res.ay, res.w, res.h);
            if (box_info_label) {
                char buf[160];
                std::snprintf(buf, sizeof(buf), "%s  [%d,%d %dx%d]", res.name.c_str(), res.ax,
                              res.ay, res.w, res.h);
                box_info_label->set_text(buf);
            }
        }
        if (res.kind == 0) {
            if (stamp_height_slider) stamp_height_slider->set_value(res.height / 255.0f);
            if (stamp_toggle_refs.size() == 3) {
                stamp_toggle_refs[0]->set_checked(res.occ != 0);
                stamp_toggle_refs[1]->set_checked(res.water != 0);
                stamp_toggle_refs[2]->set_checked(res.veg != 0);
            }
        }
        if (res_height_slider) res_height_slider->set_value(res.height / 255.0f);
        if (res_normal_strength_slider) {
            res_normal_strength_slider->set_value(res.normal_strength);
        }
        if (res_occ_check) res_occ_check->set_checked(res.occ != 0);
        if (res_veg_check) res_veg_check->set_checked(res.veg != 0);
        if (res_canvas) res_canvas->set_selected(index);
    };
    palette_view->set_content(&resources, &sheet_textures);
    palette_view->set_snap16(true);
    palette_view->set_on_select_rect([&](int sheet, int sx, int sy, int w, int h) {
        const int index = xstudio::find_or_add_resource_rect(resources, sheet, sx, sy, w, h);
        if (index >= resources.default_item_count) {
            xstudio::save_custom_resources(asset_dir, resources);
        }
        if (select_resource) select_resource(index);
    });


    auto update_resource_mask_atlas = [&](int index) {
        auto& item = resources.items[static_cast<std::size_t>(index)];
        if (item.sheet < 0 || item.sheet >= static_cast<int>(resources.sheets.size())) return;
        auto& sheet = resources.sheets[static_cast<std::size_t>(item.sheet)];
        for (int py = 0; py < item.h; ++py) {
            for (int px = 0; px < item.w; ++px) {
                const int sx = item.ax + px;
                const int sy = item.ay + py;
                if (sx < 0 || sy < 0 || sx >= sheet.atlas_w || sy >= sheet.atlas_h) continue;
                const std::size_t i = (static_cast<std::size_t>(sy) * sheet.atlas_w + sx) * 4;
                if (sheet.atlas[i + 3] == 0) continue;
                const bool water = sheet.mask_atlas[i + 2] >= 128;
                sheet.mask_atlas[i + 0] = static_cast<std::uint8_t>(item.height);
                sheet.mask_atlas[i + 1] = water ? 0 : static_cast<std::uint8_t>(item.occ);
                if (!water) sheet.mask_atlas[i + 2] = 0;
                sheet.mask_atlas[i + 3] = water ? 0 : static_cast<std::uint8_t>(item.veg);
            }
        }
    };
    save_resource_defaults = [&]() {
        const int index = selected_resource;
        if (index < 0 || index >= static_cast<int>(resources.items.size())) return;
        auto& item = resources.items[static_cast<std::size_t>(index)];
        if (res_height_slider) {
            item.height = static_cast<int>(std::lround(res_height_slider->value() * 255.0f));
        }
        item.occ = (res_occ_check && res_occ_check->checked()) ? 255 : 0;
        item.veg = (res_veg_check && res_veg_check->checked()) ? 255 : 0;
        if (res_normal_strength_slider) {
            item.normal_strength = res_normal_strength_slider->value();
        }
        update_resource_mask_atlas(index);
        xstudio::save_resource_override(asset_dir, item.name, item.height, item.occ, item.veg,
                                      item.normal_strength);
        board.set_base(board.base());
        if (select_resource) select_resource(index);
    };
    reset_resource_defaults = [&]() {
        const int index = selected_resource;
        if (index < 0 || index >= static_cast<int>(resources.items.size())) return;
        auto& item = resources.items[static_cast<std::size_t>(index)];
        item.height = item.default_height;
        item.occ = item.default_occ;
        item.veg = item.default_veg;
        item.normal_strength = 1.0f;
        update_resource_mask_atlas(index);
        xstudio::reset_resource_override(asset_dir, item.name);
        board.set_base(board.base());
        if (select_resource) select_resource(index);
    };
    dock->add(std::move(palette_view));
    dock->set_visible(false);
    right_col->add(std::move(canvas_spacer));
    right_col->add(std::move(dock_owned));
    studio_root->add(std::move(left_col_owned));
    studio_root->add(std::move(right_col_owned));

    app.ui().root().add(std::move(studio_root_owned));
    studio_active = true;
    if (res_canvas) {
        res_canvas->set_tool(0, -45.0f, 0.5f, 0.5f, 2.0f);
        res_canvas->set_selected(0);
    }
    select_resource(0);

    sync_map_widgets = [&]() {
        const auto& c = scene.config();
        if (map_preset_dd) map_preset_dd->set_selected(c.preset, false);
        if (map_display_dd) map_display_dd->set_selected(c.display, false);
        if (map_scene_dd) map_scene_dd->set_selected(studio_active ? 1 : 0, false);
        for (auto& [widget, field] : map_sliders) widget->set_value(c.*field);
        if (map_fog_check) map_fog_check->set_checked(c.fog);
        if (map_shadow_check) map_shadow_check->set_checked(c.shadows);
        if (map_fps_check) map_fps_check->set_checked(lock_fps);
    };
    sync_studio_widgets = [&]() {
        const auto& c = studio.config();
        if (studio_preset_dd) studio_preset_dd->set_selected(c.preset, false);
        if (studio_display_dd) studio_display_dd->set_selected(c.display, false);
        if (studio_scene_dd) studio_scene_dd->set_selected(studio_active ? 1 : 0, false);
        for (auto& [widget, field] : studio_sliders) widget->set_value(c.*field);
        for (const auto& ref : toggle_refs) {
            if (ref.widget) ref.widget->set_checked(studio.toggles().*ref.field);
        }
        const auto& b = board.base();
        if (base_mode_dd) base_mode_dd->set_selected(b.mode, false);
        for (auto& [widget, field] : base_sliders) widget->set_value(b.*field);
        if (studio_fps_check) studio_fps_check->set_checked(lock_fps);
    };

    apply_scene_visibility = [&]() {
        if (map_root) map_root->set_visible(!studio_active);
        if (studio_root) studio_root->set_visible(studio_active);
        if (map_scene_dd) map_scene_dd->set_selected(studio_active ? 1 : 0, false);
        if (studio_scene_dd) studio_scene_dd->set_selected(studio_active ? 1 : 0, false);
        if (sync_map_widgets) sync_map_widgets();
        if (sync_studio_widgets) sync_studio_widgets();
    };
    auto set_scene_callback = [&](int index) {
        (void)index;
        studio_active = true;
        apply_scene_visibility();
    };
    if (map_scene_dd) map_scene_dd->set_on_change(set_scene_callback);

    const int studio_preset = parse_preset_env(std::getenv("COSINE_PIXEL_LIGHT_PRESET"));
    xstudio::apply_preset(studio_preset, studio.config());
    if (const char* raw = std::getenv("COSINE_PIXEL_LIGHT_DISPLAY")) {
        studio.config().display = std::atoi(raw);
    }
    xstudio::clamp_config(studio.config());
    studio_active = true;
    sync_layers_ui = [&]() {
        if (!layer_dd) return;
        std::vector<std::string> names;
        for (int i = 0; i < board.layer_count(); ++i) names.push_back(board.layer_name(i));
        if (names.empty()) names.push_back("Objects");
        layer_dd->set_options(names);
        layer_dd->set_selected(board.active_layer(), false);
    };
    sync_selection_ui = [&]() {
        BoardPlacement p = board.placement_at(sel_layer, sel_cx, sel_cy);
        if (p.resource < 0 || sel_res < 0 ||
            sel_res >= static_cast<int>(resources.items.size())) {
            sel_layer = -1;
            sel_res = -1;
            if (sel_label) sel_label->set_text("选中 --");
            if (global_sel_label) global_sel_label->set_text("未选中地块");
            studio.set_selection_world({0.0f, 0.0f}, {0.0f, 0.0f}, false);
            return;
        }
        const AtlasResource& res = resources.items[static_cast<std::size_t>(p.resource)];
        if (sel_label) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "选中 %s 格(%d,%d) 资源 %s",
                          board.layer_name(sel_layer).c_str(), sel_cx, sel_cy,
                          res.name.c_str());
            sel_label->set_text(buf);
        }
        if (global_sel_label) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "选中 %s 格(%d,%d) 资源 %s",
                          board.layer_name(sel_layer).c_str(), sel_cx, sel_cy,
                          res.name.c_str());
            global_sel_label->set_text(buf);
        }
        if (sel_height_slider) {
            sel_height_slider->set_value(p.options.override_attrs ? p.options.height
                                                                 : res.height / 255.0f);
        }
        if (sel_occ_check) {
            sel_occ_check->set_checked(p.options.override_attrs ? p.options.occ : res.occ != 0);
        }
        if (sel_water_check) {
            sel_water_check->set_checked(p.options.override_attrs ? p.options.water
                                                                  : res.water != 0);
        }
        if (sel_veg_check) {
            sel_veg_check->set_checked(p.options.override_attrs ? p.options.veg : res.veg != 0);
        }
        if (res.shape == 1) {
            const float x0 = sel_cx * 16.0f + 8.0f - res.w * 0.5f;
            const float y0 = sel_cy * 16.0f + 16.0f - res.h;
            studio.set_selection_world({x0, y0}, {static_cast<float>(res.w), static_cast<float>(res.h)},
                                      true);
        } else {
            studio.set_selection_world({sel_cx * 16.0f, sel_cy * 16.0f}, {16.0f, 16.0f}, true);
        }
    };
    apply_selection_ui = [&]() {
        BoardPlacement p = board.placement_at(sel_layer, sel_cx, sel_cy);
        if (p.resource < 0) return;
        StampOptions opts;
        opts.override_attrs = true;
        opts.height = sel_height_slider ? sel_height_slider->value() : 0.0f;
        opts.occ = sel_occ_check && sel_occ_check->checked();
        opts.water = sel_water_check && sel_water_check->checked();
        opts.veg = sel_veg_check && sel_veg_check->checked();
        board.set_placement_options(sel_layer, sel_cx, sel_cy, opts);
        sync_selection_ui();
    };
    delete_selection_ui = [&]() {
        if (sel_layer < 0 || sel_res < 0) return;
        board.remove_at(sel_layer, sel_cx, sel_cy);
        sel_layer = -1;
        sel_res = -1;
        sync_selection_ui();
    };
    auto refresh_after_map_change = [&]() {
        upload_studio_textures();
        upload_studio_normal();
        bake_preview_shadow();
        uploaded_content = board.content_version();
        uploaded_lights = board.lights_version();
        uploaded_normals = board.normals_version();
        studio_shadow_content = board.content_version();
        studio.reset_view();
        sel_layer = -1;
        sel_res = -1;
        sync_selection_ui();
        sync_layers_ui();
    };
    import_map_fn = [&]() {
        xstudio::StudioMapData map_data;
        std::string map_error;
        if (!xstudio::load_map_file(asset_dir, map_data, map_error)) {
            if (selected_label) selected_label->set_text(map_error);
            return;
        }
        board.set_active_layer(0);
        board.load_layers(map_data.width, map_data.height, map_data.layers);
        board.set_lights(map_lights);
        refresh_after_map_change();
    };
    reset_test_board_fn = [&]() {
        board.set_active_layer(0);
        board.reset_test_board();
        refresh_after_map_change();
    };
    undo_ui = [&]() {
        if (!board.undo()) return;
        sync_layers_ui();
        sync_selection_ui();
    };
    redo_ui = [&]() {
        if (!board.redo()) return;
        sync_layers_ui();
        sync_selection_ui();
    };
    save_world_ui = [&]() {
        xstudio::save_custom_resources(asset_dir, resources);
        const std::string path = (asset_dir / "pixel_light_edited_world.txt").string();
        if (board.save_document(path)) {
            if (selected_label) selected_label->set_text("已保存世界 pixel_light_edited_world.txt");
        } else if (selected_label) {
            selected_label->set_text("保存世界失败");
        }
    };
    load_world_ui = [&]() {
        const std::string path = (asset_dir / "pixel_light_edited_world.txt").string();
        std::string error;
        if (!board.load_document(path, error)) {
            if (selected_label) selected_label->set_text(error);
            return;
        }
        refresh_after_map_change();
        if (selected_label) selected_label->set_text("已读取 pixel_light_edited_world.txt");
    };
    sync_layers_ui();
    if (std::getenv("COSINE_PIXEL_LIGHT_EXAMPLE") != nullptr) example_layout();
    if (std::getenv("COSINE_PIXEL_LIGHT_IMPORT_MAP") != nullptr && import_map_fn) {
        import_map_fn();
    }
    apply_scene_visibility();

    std::string export_path;
    if (const char* png = std::getenv("COSINE_EXPORT_PNG")) export_path = png;
    float export_delay = 0.7f;
    if (const char* raw = std::getenv("COSINE_EXPORT_DELAY")) {
        export_delay = std::max(0.0f, static_cast<float>(std::atof(raw)));
    }
    float time = 0.0f;
    if (const char* time_env = std::getenv("COSINE_PIXEL_LIGHT_TIME")) {
        time = std::max(0.0f, static_cast<float>(std::atof(time_env)));
    }

    app.set_overlay(&scene);
    bool exported = false;
    float elapsed = 0.0f;
    float stats_timer = 0.0f;

    bool painting = false;
    bool erasing = false;
    bool panning = false;
    bool painting_normal = false;
    bool normal_erase = false;
    glm::vec2 last_mouse{0.0f, 0.0f};
    bool has_mouse = false;
    bool dragging_cell = false;
    int drag_layer = -1;
    int drag_from_x = -1;
    int drag_from_y = -1;
    BoardPlacement drag_place;
    int last_world_w = board.width();
    int last_world_h = board.height();
    int last_cell_x = -999;
    int last_cell_y = -999;
    std::chrono::steady_clock::time_point last_frame_start{};
    bool has_frame_start = false;

    app.run([&](float dt) {
        using event::InputEvent;
        using event::KeyCode;
        if (lock_fps) {
            const auto now = std::chrono::steady_clock::now();
            if (has_frame_start) {
                const auto target = last_frame_start + std::chrono::microseconds(16667);
                if (target > now) std::this_thread::sleep_until(target);
            }
            last_frame_start = std::chrono::steady_clock::now();
            has_frame_start = true;
        } else {
            has_frame_start = false;
        }

        const glm::vec2 viewport = logical_viewport(app);
        if (viewport != scene.viewport()) scene.set_viewport(viewport, kPanelWidth);
        if (dock) dock->set_visible(edit_mode_active);
        const float dock_h = edit_mode_active ? kDockHeight : 0.0f;
        const glm::vec2 canvas_origin{kPanelWidth, 0.0f};
        const glm::vec2 canvas_size{std::max(viewport.x - kPanelWidth, 1.0f),
                                    std::max(viewport.y - dock_h, 1.0f)};
        studio.set_view(canvas_origin, canvas_size, viewport);
        if (res_canvas) {
            res_canvas->set_tool(edit_layer_dd ? edit_layer_dd->selected() : 0,
                                 pixel_angle_slider ? pixel_angle_slider->value() : -45.0f,
                                 pixel_tilt_slider ? pixel_tilt_slider->value() : 0.5f,
                                 edit_value_slider ? edit_value_slider->value() : 0.5f,
                                 edit_brush_slider ? edit_brush_slider->value() : 2.0f);
        }

        auto in_canvas = [&](glm::vec2 pos) {
            return pos.x >= canvas_origin.x && pos.y >= canvas_origin.y &&
                   pos.x < canvas_origin.x + canvas_size.x &&
                   pos.y < canvas_origin.y + canvas_size.y;
        };
        auto current_stamp_options = [&]() {
            xstudio::StampOptions opts;
            opts.override_attrs = override_mask_check && override_mask_check->checked();
            opts.height = stamp_height_slider ? stamp_height_slider->value() : 0.0f;
            if (stamp_toggle_refs.size() == 3) {
                opts.occ = stamp_toggle_refs[0]->checked();
                opts.water = stamp_toggle_refs[1]->checked();
                opts.veg = stamp_toggle_refs[2]->checked();
            }
            return opts;
        };
        auto stamp_at = [&](glm::vec2 screen_pos) {
            if (selected_resource < 0 ||
                selected_resource >= static_cast<int>(resources.items.size())) {
                return;
            }
            const glm::vec2 world = studio.screen_to_world(screen_pos);
            const int cx = static_cast<int>(std::floor(world.x / 16.0f));
            const int cy = static_cast<int>(std::floor(world.y / 16.0f));
            const auto& res = resources.items[static_cast<std::size_t>(selected_resource)];
            if (res.kind == 0) {
                board.stamp(selected_resource, cx, cy, current_stamp_options());
            } else if (res.kind == 2) {
                board.erase_cell(cx, cy);
            }
        };

        auto paint_normal_at = [&](glm::vec2 screen_pos, bool erase) {
            if (!in_canvas(screen_pos)) return;
            const glm::vec2 world = studio.screen_to_world(screen_pos);
            const float radius = normal_radius_slider ? normal_radius_slider->value() : 6.0f;
            if (erase) {
                board.erase_normal(world.x, world.y, radius);
            } else {
                const float angle =
                    (normal_angle_slider ? normal_angle_slider->value() : -45.0f) *
                    0.01745329251994f;
                const float tilt = normal_tilt_slider ? normal_tilt_slider->value() : 0.5f;
                board.paint_normal(world.x, world.y, radius, std::cos(angle) * tilt,
                                   std::sin(angle) * tilt);
            }
        };

        auto select_pick_at = [&](glm::vec2 screen_pos, bool start_drag) {
            if (!in_canvas(screen_pos)) return;
            const glm::vec2 world = studio.screen_to_world(screen_pos);
            const MapPick pick = board.pick(world.x, world.y);
            sel_layer = pick.layer;
            sel_cx = pick.cell_x;
            sel_cy = pick.cell_y;
            sel_res = pick.resource;
            if (start_drag && pick.layer >= 0 && pick.resource >= 0) {
                dragging_cell = true;
                drag_layer = pick.layer;
                drag_from_x = pick.cell_x;
                drag_from_y = pick.cell_y;
                drag_place = board.placement_at(pick.layer, pick.cell_x, pick.cell_y);
            }
            if (sync_selection_ui) sync_selection_ui();
            if (pick.layer >= 0 && pick.resource >= 0 &&
                pick.resource < static_cast<int>(resources.items.size()) &&
                pick.resource != selected_resource && select_resource) {
                select_resource(pick.resource);
            }
        };

        xstudio::LightingConfig& cfg = studio_active ? studio.config() : scene.config();

        for (const auto& input_event : app.window().events()) {
            if (input_event.type == InputEvent::Type::MouseMove) {
                last_mouse = input_event.mouse_pos;
                has_mouse = true;
            }
            if (input_event.type == InputEvent::Type::KeyDown) {
                switch (input_event.key) {
                    case KeyCode::Digit1:
                    case KeyCode::Digit2:
                    case KeyCode::Digit3:
                    case KeyCode::Digit4: {
                        const int index = static_cast<int>(input_event.key) -
                                          static_cast<int>(KeyCode::Digit1);
                        xstudio::apply_preset(index, cfg);
                        if (studio_active) {
                            if (sync_studio_widgets) sync_studio_widgets();
                        } else {
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    }
                    case KeyCode::Tab: {
                        const int next = (cfg.preset + 1) % xstudio::kPresetCount;
                        xstudio::apply_preset(next, cfg);
                        if (studio_active) {
                            if (sync_studio_widgets) sync_studio_widgets();
                        } else {
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    }
                    case KeyCode::D:
                        cfg.display = (cfg.display + 1) % xstudio::kDisplayCount;
                        if (studio_active) {
                            if (sync_studio_widgets) sync_studio_widgets();
                        } else {
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    case KeyCode::F:
                        if (studio_active) {
                            studio.toggles().fog = !studio.toggles().fog;
                            if (sync_studio_widgets) sync_studio_widgets();
                        } else {
                            scene.config().fog = !scene.config().fog;
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    case KeyCode::S:
                        if (studio_active) {
                            studio.toggles().shadows = !studio.toggles().shadows;
                            if (sync_studio_widgets) sync_studio_widgets();
                        } else {
                            scene.config().shadows = !scene.config().shadows;
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    case KeyCode::G:
                        studio_active = true;
                        break;
                    case KeyCode::Delete:
                    case KeyCode::Backspace:
                        if (edit_mode_active && delete_selection_ui) delete_selection_ui();
                        break;
                    case KeyCode::Z:
                        if (undo_ui) undo_ui();
                        break;
                    case KeyCode::Y:
                        if (redo_ui) redo_ui();
                        break;
                    case KeyCode::H:
                        cfg.hud = !cfg.hud;
                        break;
                    case KeyCode::R:
                        if (studio_active) {
                            studio.reset_view();
                        } else {
                            xstudio::apply_preset(0, cfg);
                            xstudio::clamp_config(scene.config());
                            scene.reset_view();
                            if (sync_map_widgets) sync_map_widgets();
                        }
                        break;
                    case KeyCode::Escape:
                        app.request_quit();
                        break;
                    default:
                        break;
                }
            } else if (input_event.type == InputEvent::Type::MouseButtonDown) {
                if (studio_active) {
                    if (in_canvas(input_event.mouse_pos)) {
                        const glm::vec2 world = studio.screen_to_world(input_event.mouse_pos);
                        const int cx = static_cast<int>(std::floor(world.x / 16.0f));
                        const int cy = static_cast<int>(std::floor(world.y / 16.0f));
                        const bool alt =
                            event::has_modifier(input_event.mods, event::Modifier::Alt);
                        const bool pixel_page = studio_tab_bar_ptr &&
                                                studio_tab_bar_ptr->selected() == 3;
                        if (input_event.mouse_button == 2) {
                            studio.begin_drag(input_event.mouse_pos);
                            panning = true;
                        } else if (pixel_page) {
                            if (input_event.mouse_button == 0) {
                                select_pick_at(input_event.mouse_pos, false);
                            }
                        } else if (handdraw_active) {
                            const int htool = hand_tool_dd ? hand_tool_dd->selected() : 0;
                            if (input_event.mouse_button == 0) {
                                if (htool == 0 || alt) {
                                    select_pick_at(input_event.mouse_pos, false);
                                } else {
                                    paint_normal_at(input_event.mouse_pos, false);
                                    painting_normal = true;
                                    normal_erase = false;
                                }
                            } else if (input_event.mouse_button == 1 && htool == 1 && !alt) {
                                paint_normal_at(input_event.mouse_pos, true);
                                painting_normal = true;
                                normal_erase = true;
                            }
                        } else if (edit_mode_active) {
                            const int tool = edit_tool_dd ? edit_tool_dd->selected() : 0;
                            if (input_event.mouse_button == 0) {
                                if (alt) {
                                    select_pick_at(input_event.mouse_pos, false);
                                } else if (tool == 0) {
                                    select_pick_at(input_event.mouse_pos, true);
                                } else if (tool == 1) {
                                    const int place_mode =
                                        place_mode_dd ? place_mode_dd->selected() : 0;
                                    if (place_mode == 1) {
                                        board.place_light(
                                            world.x, world.y,
                                            light_radius_slider
                                                ? light_radius_slider->value()
                                                : 110.0f,
                                            light_intensity_slider
                                                ? light_intensity_slider->value()
                                                : 1.0f,
                                            light_warm_slider ? light_warm_slider->value()
                                                              : 0.75f);
                                    } else if (place_mode == 2) {
                                        board.erase_cell(cx, cy);
                                    } else if (selected_resource >= 0 &&
                                               selected_resource <
                                                   static_cast<int>(resources.items.size())) {
                                        board.place_at(board.active_layer(), cx, cy,
                                                       selected_resource,
                                                       current_stamp_options());
                                        sel_layer = board.active_layer();
                                        sel_cx = cx;
                                        sel_cy = cy;
                                        sel_res = selected_resource;
                                        if (sync_selection_ui) sync_selection_ui();
                                    }
                                } else {
                                    const MapPick pick = board.pick(world.x, world.y);
                                    if (pick.layer >= 0 && pick.resource >= 0) {
                                        board.remove_at(pick.layer, pick.cell_x, pick.cell_y);
                                        if (sel_layer == pick.layer && sel_cx == pick.cell_x &&
                                            sel_cy == pick.cell_y) {
                                            sel_layer = -1;
                                            sel_res = -1;
                                        }
                                        if (sync_selection_ui) sync_selection_ui();
                                    }
                                }
                            } else if (input_event.mouse_button == 1) {
                                const MapPick pick = board.pick(world.x, world.y);
                                if (pick.layer >= 0 && pick.resource >= 0) {
                                    board.remove_at(pick.layer, pick.cell_x, pick.cell_y);
                                    if (sel_layer == pick.layer && sel_cx == pick.cell_x &&
                                        sel_cy == pick.cell_y) {
                                        sel_layer = -1;
                                        sel_res = -1;
                                    }
                                    if (sync_selection_ui) sync_selection_ui();
                                }
                            }
                        } else if (input_event.mouse_button == 0) {
                            select_pick_at(input_event.mouse_pos, false);
                        }
                    }
                } else if (input_event.mouse_button == 0 &&
                           input_event.mouse_pos.x < viewport.x - kPanelWidth) {
                    scene.begin_drag(input_event.mouse_pos);
                }
            } else if (input_event.type == InputEvent::Type::MouseButtonUp) {
                if (studio_active) {
                    if (dragging_cell && input_event.mouse_button == 0) {
                        const glm::vec2 world = studio.screen_to_world(input_event.mouse_pos);
                        const int max_cx = std::max(board.tile_width(), 1) - 1;
                        const int max_cy = std::max(board.tile_height(), 1) - 1;
                        const int cx = std::clamp(static_cast<int>(std::floor(world.x / 16.0f)), 0,
                                                  max_cx);
                        const int cy = std::clamp(static_cast<int>(std::floor(world.y / 16.0f)), 0,
                                                  max_cy);
                        if (cx != drag_from_x || cy != drag_from_y) {
                            board.move_placement(drag_layer, drag_from_x, drag_from_y, cx, cy);
                            sel_layer = drag_layer;
                            sel_cx = cx;
                            sel_cy = cy;
                            sel_res = drag_place.resource;
                        }
                        dragging_cell = false;
                        if (sync_selection_ui) sync_selection_ui();
                    }
                    if (input_event.mouse_button == 2) {
                        studio.end_drag();
                        panning = false;
                    }
                    if (input_event.mouse_button == 0 || input_event.mouse_button == 1) {
                        painting = false;
                        erasing = false;
                        painting_normal = false;
                        last_cell_x = -999;
                        last_cell_y = -999;
                    }
                } else if (input_event.mouse_button == 0) {
                    scene.end_drag();
                }
            } else if (input_event.type == InputEvent::Type::MouseMove) {
                if (studio_active) {
                    if (panning) {
                        studio.drag_to(input_event.mouse_pos);
                    } else if (dragging_cell && in_canvas(input_event.mouse_pos)) {
                        const glm::vec2 world = studio.screen_to_world(input_event.mouse_pos);
                        const int max_cx = std::max(board.tile_width(), 1) - 1;
                        const int max_cy = std::max(board.tile_height(), 1) - 1;
                        sel_layer = drag_layer;
                        sel_cx = std::clamp(static_cast<int>(std::floor(world.x / 16.0f)), 0,
                                            max_cx);
                        sel_cy = std::clamp(static_cast<int>(std::floor(world.y / 16.0f)), 0,
                                            max_cy);
                        sel_res = drag_place.resource;
                        if (drag_place.resource >= 0 &&
                            drag_place.resource < static_cast<int>(resources.items.size())) {
                            const AtlasResource& res =
                                resources.items[static_cast<std::size_t>(drag_place.resource)];
                            if (res.shape == 1) {
                                const float x0 = sel_cx * 16.0f + 8.0f - res.w * 0.5f;
                                const float y0 = sel_cy * 16.0f + 16.0f - res.h;
                                studio.set_selection_world(
                                    {x0, y0}, {static_cast<float>(res.w), static_cast<float>(res.h)},
                                    true);
                            } else {
                                studio.set_selection_world({sel_cx * 16.0f, sel_cy * 16.0f},
                                                          {16.0f, 16.0f}, true);
                            }
                        }
                    } else if (painting_normal && in_canvas(input_event.mouse_pos)) {
                        paint_normal_at(input_event.mouse_pos, normal_erase);
                    } else if ((painting || erasing) && in_canvas(input_event.mouse_pos)) {
                        const glm::vec2 world = studio.screen_to_world(input_event.mouse_pos);
                        const int cx = static_cast<int>(std::floor(world.x / 16.0f));
                        const int cy = static_cast<int>(std::floor(world.y / 16.0f));
                        if (cx != last_cell_x || cy != last_cell_y) {
                            if (erasing) {
                                board.erase_cell(cx, cy);
                            } else {
                                stamp_at(input_event.mouse_pos);
                            }
                            last_cell_x = cx;
                            last_cell_y = cy;
                        }
                    }
                } else {
                    scene.drag_to(input_event.mouse_pos);
                }
            } else if (input_event.type == InputEvent::Type::MouseScroll) {
                if (studio_active) {
                    if (in_canvas(input_event.mouse_pos)) {
                        studio.zoom_at(input_event.mouse_pos, input_event.scroll_delta);
                    }
                } else if (input_event.mouse_pos.x < viewport.x - kPanelWidth) {
                    scene.zoom_at(input_event.mouse_pos, input_event.scroll_delta);
                }
            }
        }

        glm::vec2 move{0.0f, 0.0f};
        if (app.window().key_down(KeyCode::Left)) move.x -= 1.0f;
        if (app.window().key_down(KeyCode::Right)) move.x += 1.0f;
        if (app.window().key_down(KeyCode::Up)) move.y -= 1.0f;
        if (app.window().key_down(KeyCode::Down)) move.y += 1.0f;
        if (glm::length(move) > 0.0f) {
            const glm::vec2 delta = glm::normalize(move) * (kMoveScreenSpeed * dt);
            if (studio_active) {
                studio.pan_screen(delta);
            } else {
                scene.pan_screen(delta);
            }
        }

        if (board.content_version() != uploaded_content ||
            board.lights_version() != uploaded_lights) {
            upload_studio_textures();
            uploaded_content = board.content_version();
            uploaded_lights = board.lights_version();
        }
        if (board.width() != last_world_w || board.height() != last_world_h) {
            last_world_w = board.width();
            last_world_h = board.height();
            studio.reset_view();
            if (sync_layers_ui) sync_layers_ui();
        }
        if (board.normals_version() != uploaded_normals) {
            upload_studio_normal();
            uploaded_normals = board.normals_version();
        }
        if (scene.config().sun_azimuth != map_shadow_az ||
            scene.config().sun_elevation != map_shadow_el ||
            scene.config().softness != map_shadow_soft) {
            bake_map_shadow();
            map_shadow_az = scene.config().sun_azimuth;
            map_shadow_el = scene.config().sun_elevation;
            map_shadow_soft = scene.config().softness;
        }
        if (studio.config().sun_azimuth != studio_shadow_az ||
            studio.config().sun_elevation != studio_shadow_el ||
            studio.config().softness != studio_shadow_soft ||
            board.content_version() != studio_shadow_content) {
            bake_preview_shadow();
            studio_shadow_az = studio.config().sun_azimuth;
            studio_shadow_el = studio.config().sun_elevation;
            studio_shadow_soft = studio.config().softness;
            studio_shadow_content = board.content_version();
        }

        time += dt;
        scene.set_time(time);
        studio.set_time(time);
        scene.set_fps(static_cast<float>(app.gfx().stats().fps));
        studio.set_fps(static_cast<float>(app.gfx().stats().fps));
        {
            const std::string tool_name =
                selected_resource >= 0 &&
                        selected_resource < static_cast<int>(resources.items.size())
                    ? resources.items[static_cast<std::size_t>(selected_resource)].name
                    : "?";
            const char* mode_name =
                handdraw_active ? "世界手绘" : (edit_mode_active ? "地形编辑" : "观察");
            char status[160];
            std::snprintf(status, sizeof(status), "模式 %s  工具 %s  灯火 %zu", mode_name,
                          tool_name.c_str(), board.lights().size());
            studio.set_status(status);
        }
        if (studio_active) {
            const bool show_brush =
                handdraw_active && hand_tool_dd && hand_tool_dd->selected() == 1 &&
                has_mouse && in_canvas(last_mouse);
            if (show_brush) {
                const glm::vec2 world = studio.screen_to_world(last_mouse);
                const int size = std::max(
                    1, static_cast<int>(std::lround(
                           normal_radius_slider ? normal_radius_slider->value() : 1.0f)));
                const int start = -((size - 1) / 2);
                const glm::vec2 top_left{
                    static_cast<float>(static_cast<int>(std::floor(world.x)) + start),
                    static_cast<float>(static_cast<int>(std::floor(world.y)) + start)};
                studio.set_brush_world(top_left, {static_cast<float>(size), static_cast<float>(size)},
                                      true);
            } else {
                studio.set_brush_world({0.0f, 0.0f}, {0.0f, 0.0f}, false);
            }
            app.set_overlay(&studio);
            app.set_scene3d(studio.build_scene3d());
        } else {
            app.set_overlay(&scene);
            app.set_scene3d(scene.build_scene3d());
        }

        stats_timer += dt;
        if (stats_timer >= 0.25f) {
            stats_timer = 0.0f;
            char buffer[160];
            if (studio_active) {
                std::snprintf(buffer, sizeof(buffer), "%.0f fps   底板 %dx%d   缩放 %.2f",
                              static_cast<double>(app.gfx().stats().fps), board.width(),
                              board.height(), static_cast<double>(studio.zoom()));
                if (studio_stats_label) studio_stats_label->set_text(buffer);
            } else {
                std::snprintf(buffer, sizeof(buffer), "%.0f fps   世界 %dx%d   缩放 %.2f",
                              static_cast<double>(app.gfx().stats().fps), albedo_w, albedo_h,
                              static_cast<double>(scene.zoom()));
                if (map_stats_label) map_stats_label->set_text(buffer);
            }
        }

        elapsed += dt;
        if (!export_path.empty() && !exported && elapsed >= export_delay) {
            exported = true;
            const auto width = static_cast<std::uint32_t>(viewport.x);
            const auto height = static_cast<std::uint32_t>(viewport.y);
            const gfx::Drawable* overlay = studio_active
                                               ? static_cast<const gfx::Drawable*>(&studio)
                                               : static_cast<const gfx::Drawable*>(&scene);
            StackedDrawable stacked{overlay, &app.ui().root()};
            const auto pixels = renderer.capture_scene3d(
                studio_active ? studio.build_scene3d() : scene.build_scene3d(), stacked, width,
                height);
            if (backend::write_png(export_path, width, height, pixels)) {
                std::printf("exported %s (%ux%u)\n", export_path.c_str(), width, height);
            } else {
                std::printf("export failed: %s\n", export_path.c_str());
            }
            app.request_quit();
        }
    });

    renderer.destroy_texture(albedo_tex);
    renderer.destroy_texture(masks_tex);
    renderer.destroy_texture(map_normal_tex);
    renderer.destroy_texture(map_lights_tex);
    for (const auto handle : sheet_textures) {
        if (handle != gfx::kNoTexture) renderer.destroy_texture(handle);
    }
    if (studio_albedo_tex != gfx::kNoTexture) renderer.destroy_texture(studio_albedo_tex);
    if (studio_masks_tex != gfx::kNoTexture) renderer.destroy_texture(studio_masks_tex);
    if (studio_nowater_tex != gfx::kNoTexture) renderer.destroy_texture(studio_nowater_tex);
    if (studio_lights_tex != gfx::kNoTexture) renderer.destroy_texture(studio_lights_tex);
    if (studio_normal_tex != gfx::kNoTexture) renderer.destroy_texture(studio_normal_tex);
    if (map_shadow_tex != gfx::kNoTexture) renderer.destroy_texture(map_shadow_tex);
    if (studio_shadow_tex != gfx::kNoTexture) renderer.destroy_texture(studio_shadow_tex);
    renderer.destroy_mesh(quad_mesh);
    return 0;
}
