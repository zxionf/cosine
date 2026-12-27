#include "ui/debug/pixel_inspector.hpp"

#include "graphics/shapes.hpp"
#include "ui/style/theme.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <string_view>

namespace xel::ui::debug
{
namespace
{
using xel::graphics::DrawList;
using xel::graphics::ShapeStyle;
using xel::graphics::StrokeAlign;

constexpr float kContentW = 320.0f;
constexpr float kContentH = 176.0f;
constexpr float kPanelW = 336.0f;
constexpr float kPanelH = 258.0f;
constexpr float kPad = 8.0f;
constexpr float kTitleH = 24.0f;
constexpr float kHeaderBottom = 28.0f;
constexpr float kContentTop = 28.0f;
constexpr float kContentBottom = 204.0f;
constexpr float kControlsTop = 210.0f;
constexpr float kControlsH = 20.0f;
constexpr float kInfoTop = 234.0f;
constexpr float kInfoH = 16.0f;
constexpr float kButtonGap = 4.0f;

struct Colors
{
    glm::vec4 panel = srgb_hex(0x14171D);
    glm::vec4 header = srgb_hex(0x1D222B);
    glm::vec4 border = srgb_hex(0x3A4452);
    glm::vec4 text = srgb_hex(0xD7DAE0);
    glm::vec4 muted = srgb_hex(0x8993A4);
    glm::vec4 accent = srgb_hex(0xD98B32);
    glm::vec4 button = srgb_hex(0x252C37);
    glm::vec4 button_hover = srgb_hex(0x2F3846);
    glm::vec4 button_on = srgb_hex(0x4A3821);
    glm::vec4 grid = srgb_hex(0xFFFFFF, 0.16f);
};

Colors colors()
{
    return Colors{};
}

void fill_phys(DrawList& list, float pixel_scale, float x, float y, float w, float h,
               glm::vec4 color)
{
    if (w <= 0.0f || h <= 0.0f) return;
    xel::graphics::draw_rect(list, {x / pixel_scale, y / pixel_scale, w / pixel_scale,
                                    h / pixel_scale},
                             color);
}

void frame_phys(DrawList& list, float pixel_scale, float x, float y, float w, float h,
                glm::vec4 color)
{
    if (w <= 0.0f || h <= 0.0f) return;
    ShapeStyle style = xel::graphics::pixel_style();
    style.fill = {0.0f, 0.0f, 0.0f, 0.0f};
    style.stroke = color;
    style.stroke_width = 1.0f / pixel_scale;
    style.stroke_align = StrokeAlign::Inside;
    xel::graphics::draw_frame(list, {x / pixel_scale, y / pixel_scale, w / pixel_scale,
                                    h / pixel_scale},
                              0.0f, style);
}
} // namespace

PixelInspector::PixelInspector() = default;

void PixelInspector::set_zoom(std::uint32_t zoom)
{
    if (zoom != 2 && zoom != 4 && zoom != 8 && zoom != 16) return;
    zoom_ = zoom;
    refresh_sample();
}

void PixelInspector::set_locked_mode(bool locked)
{
    locked_ = locked;
    refresh_sample();
}

void PixelInspector::toggle_active()
{
    set_active(!active_);
}

void PixelInspector::set_active(bool active)
{
    active_ = active;
    if (active_) {
        if (!pointer_known_) center_physical_ = framebuffer_size_ * 0.5f;
        else center_physical_ = pointer_physical_;
    } else {
        panel_dragging_ = false;
        selecting_ = false;
    }
    refresh_sample();
}

void PixelInspector::update_surface(glm::vec2 framebuffer_size, float pixel_scale)
{
    framebuffer_size_.x = std::max(1.0f, framebuffer_size.x);
    framebuffer_size_.y = std::max(1.0f, framebuffer_size.y);
    pixel_scale_ = pixel_scale > 0.0f ? pixel_scale : 1.0f;
    if (!panel_initialized_) {
        panel_pos_ = {framebuffer_size_.x - kPanelW - 12.0f, 12.0f};
        panel_initialized_ = true;
    }
    clamp_panel();
    if (!pointer_known_) {
        pointer_physical_ = framebuffer_size_ * 0.5f;
        center_physical_ = pointer_physical_;
    }
    refresh_sample();
}

PixelInspector::PhysRect PixelInspector::panel_rect() const
{
    return {panel_pos_.x, panel_pos_.y, kPanelW, kPanelH};
}

PixelInspector::PhysRect PixelInspector::content_rect() const
{
    return {panel_pos_.x + kPad, panel_pos_.y + kContentTop, kContentW, kContentH};
}

PixelInspector::PhysRect PixelInspector::title_rect() const
{
    return {panel_pos_.x, panel_pos_.y, kPanelW, kTitleH};
}

PixelInspector::PhysRect PixelInspector::mode_button() const
{
    return {panel_pos_.x + kPad, panel_pos_.y + kControlsTop, 56.0f, kControlsH};
}

PixelInspector::PhysRect PixelInspector::grid_button() const
{
    const PhysRect mode = mode_button();
    return {mode.x + mode.w + kButtonGap, mode.y, 44.0f, kControlsH};
}

PixelInspector::PhysRect PixelInspector::freeze_button() const
{
    const PhysRect grid = grid_button();
    return {grid.x + grid.w + kButtonGap, grid.y, 54.0f, kControlsH};
}

PixelInspector::PhysRect PixelInspector::zoom_button(std::size_t index) const
{
    const PhysRect freeze = freeze_button();
    const float first_x = freeze.x + freeze.w + kButtonGap;
    return {first_x + static_cast<float>(index) * (32.0f + kButtonGap),
            freeze.y, 32.0f, kControlsH};
}

PixelInspector::PhysRect PixelInspector::info_rect() const
{
    return {panel_pos_.x + kPad, panel_pos_.y + kInfoTop, kContentW, kInfoH};
}

void PixelInspector::clamp_panel()
{
    const float max_x = std::max(0.0f, framebuffer_size_.x - kPanelW);
    const float max_y = std::max(0.0f, framebuffer_size_.y - kPanelH);
    panel_pos_.x = std::clamp(panel_pos_.x, 0.0f, max_x);
    panel_pos_.y = std::clamp(panel_pos_.y, 0.0f, max_y);
}

void PixelInspector::refresh_sample()
{
    sample_valid_ = false;
    if (!active_ || framebuffer_size_.x < 4.0f || framebuffer_size_.y < 4.0f) return;
    const std::uint32_t sw = std::max(1u, static_cast<std::uint32_t>(kContentW) / zoom_);
    const std::uint32_t sh = std::max(1u, static_cast<std::uint32_t>(kContentH) / zoom_);
    const std::uint32_t fb_w = static_cast<std::uint32_t>(framebuffer_size_.x);
    const std::uint32_t fb_h = static_cast<std::uint32_t>(framebuffer_size_.y);
    if (fb_w < sw || fb_h < sh) return;

    const float cx = std::clamp(center_physical_.x, 0.0f, framebuffer_size_.x);
    const float cy = std::clamp(center_physical_.y, 0.0f, framebuffer_size_.y);
    const int center_x = static_cast<int>(std::lround(cx));
    const int center_y = static_cast<int>(std::lround(cy));
    const int max_x = static_cast<int>(fb_w - sw);
    const int max_y = static_cast<int>(fb_h - sh);
    sample_x_ = std::clamp(center_x - static_cast<int>(sw / 2u), 0, max_x);
    sample_y_ = std::clamp(center_y - static_cast<int>(sh / 2u), 0, max_y);
    sample_w_ = sw;
    sample_h_ = sh;
    sample_valid_ = true;
}

bool PixelInspector::handle_event(const event::InputEvent& event)
{
    const bool mouse_move = event.type == event::InputEvent::Type::MouseMove;
    const bool mouse_down = event.type == event::InputEvent::Type::MouseButtonDown;
    const bool mouse_up = event.type == event::InputEvent::Type::MouseButtonUp;
    if (mouse_move || mouse_down || mouse_up) {
        pointer_physical_ = event.mouse_pos * pixel_scale_;
        pointer_known_ = true;
    }

    if (event.type == event::InputEvent::Type::KeyDown) {
        if (event.key == event::KeyCode::F8) {
            toggle_active();
            return true;
        }
        if (!active_) return false;
        if (event.key == event::KeyCode::F9) {
            freeze_ = !freeze_;
            return true;
        }
        if (event.key == event::KeyCode::Escape && (locked_ || selecting_)) {
            locked_ = false;
            selecting_ = false;
            return true;
        }
        return false;
    }
    if (!active_) return false;

    const PhysRect panel = panel_rect();
    if (mouse_move) {
        if (panel_dragging_) {
            panel_pos_ = pointer_physical_ - drag_offset_;
            clamp_panel();
            refresh_sample();
            return true;
        }
        if (panel.contains(pointer_physical_)) return true;
        if (locked_ && selecting_) {
            center_physical_ = pointer_physical_;
            refresh_sample();
            return true;
        }
        if (!locked_) {
            center_physical_ = pointer_physical_;
            refresh_sample();
            return false;
        }
        return false;
    }
    if (mouse_down && event.mouse_button == 0) {
        if (panel.contains(pointer_physical_)) {
            if (mode_button().contains(pointer_physical_)) {
                locked_ = !locked_;
                refresh_sample();
                return true;
            }
            if (grid_button().contains(pointer_physical_)) {
                grid_ = !grid_;
                return true;
            }
            if (freeze_button().contains(pointer_physical_)) {
                freeze_ = !freeze_;
                return true;
            }
            static constexpr std::uint32_t kZooms[4] = {2, 4, 8, 16};
            for (std::size_t i = 0; i < 4; ++i) {
                if (zoom_button(i).contains(pointer_physical_)) {
                    set_zoom(kZooms[i]);
                    return true;
                }
            }
            if (title_rect().contains(pointer_physical_)) {
                panel_dragging_ = true;
                drag_offset_ = pointer_physical_ - panel_pos_;
                return true;
            }
            return true;
        }
        if (locked_) {
            center_physical_ = pointer_physical_;
            selecting_ = true;
            refresh_sample();
            return true;
        }
        return false;
    }
    if (mouse_up && event.mouse_button == 0) {
        if (panel_dragging_) {
            panel_dragging_ = false;
            return true;
        }
        if (selecting_) {
            selecting_ = false;
            return true;
        }
        return panel.contains(pointer_physical_);
    }
    if (event.type == event::InputEvent::Type::MouseScroll) {
        if (!panel.contains(pointer_physical_)) return false;
        static constexpr std::uint32_t kZooms[4] = {2, 4, 8, 16};
        int index = 0;
        for (int i = 0; i < 4; ++i) {
            if (kZooms[i] == zoom_) index = i;
        }
        if (event.scroll_delta > 0.0f) index = std::min(index + 1, 3);
        else index = std::max(index - 1, 0);
        set_zoom(kZooms[index]);
        return true;
    }
    return false;
}

InspectorVisual PixelInspector::visual_for_render() const
{
    InspectorVisual visual;
    visual.active = active_;
    visual.freeze = freeze_;
    visual.grid = grid_;
    visual.zoom = zoom_;
    if (!active_ || !sample_valid_) return visual;
    const PhysRect content = content_rect();
    visual.source_x = sample_x_;
    visual.source_y = sample_y_;
    visual.source_width = sample_w_;
    visual.source_height = sample_h_;
    visual.dest_x = static_cast<std::int32_t>(std::lround(content.x));
    visual.dest_y = static_cast<std::int32_t>(std::lround(content.y));
    visual.dest_width = static_cast<std::uint32_t>(std::lround(content.w));
    visual.dest_height = static_cast<std::uint32_t>(std::lround(content.h));
    return visual;
}

glm::vec2 PixelInspector::to_logical(glm::vec2 physical) const
{
    return physical / pixel_scale_;
}

float PixelInspector::px(float physical) const
{
    return physical / pixel_scale_;
}

void PixelInspector::draw_text(DrawList& list, float physical_x, float physical_y,
                               float physical_size, std::string_view text, glm::vec4 color) const
{
    if (atlas_ == nullptr || text.empty()) return;
    const xel::graphics::TextClip clip{0.0f, 0.0f,
                                       framebuffer_size_.x / pixel_scale_,
                                       framebuffer_size_.y / pixel_scale_};
    atlas_->append_text(list, px(physical_x), px(physical_y), px(physical_size), text, color,
                        clip);
}

void PixelInspector::draw_button(DrawList& list, PhysRect rect, std::string_view label,
                                 bool selected) const
{
    const Colors c = colors();
    fill_phys(list, pixel_scale_, rect.x, rect.y, rect.w, rect.h,
              selected ? c.button_on : c.button);
    frame_phys(list, pixel_scale_, rect.x, rect.y, rect.w, rect.h,
               selected ? c.accent : c.border);
    if (atlas_ != nullptr && !label.empty()) {
        const float size = 10.0f;
        const glm::vec2 measured = atlas_->measure(label, px(size));
        const float text_x = rect.x + (rect.w - measured.x * pixel_scale_) * 0.5f;
        const float text_y = rect.y + (rect.h - size * 1.35f) * 0.5f;
        draw_text(list, text_x, text_y, size, label, selected ? c.accent : c.text);
    }
}

void PixelInspector::draw(DrawList& list) const
{
    if (!active_) return;
    const Colors c = colors();
    const PhysRect panel = panel_rect();
    const PhysRect content = content_rect();

    // 源采样区域在主画面上的边框与中心十字
    if (sample_valid_) {
        frame_phys(list, pixel_scale_, static_cast<float>(sample_x_),
                   static_cast<float>(sample_y_), static_cast<float>(sample_w_),
                   static_cast<float>(sample_h_), c.accent);
        const float cx = static_cast<float>(sample_x_) + static_cast<float>(sample_w_) * 0.5f;
        const float cy = static_cast<float>(sample_y_) + static_cast<float>(sample_h_) * 0.5f;
        fill_phys(list, pixel_scale_, cx - 6.0f, cy, 12.0f, 1.0f, c.accent);
        fill_phys(list, pixel_scale_, cx, cy - 6.0f, 1.0f, 12.0f, c.accent);
    }

    // 面板背景只铺在放大内容区之外 不覆盖 GPU blit 结果
    fill_phys(list, pixel_scale_, panel.x, panel.y, panel.w, kContentTop, c.header);
    fill_phys(list, pixel_scale_, panel.x, panel.y + kContentBottom, panel.w,
              panel.h - kContentBottom, c.panel);
    fill_phys(list, pixel_scale_, panel.x, panel.y + kHeaderBottom, kPad,
              kContentH, c.panel);
    fill_phys(list, pixel_scale_, content.x + content.w, panel.y + kHeaderBottom,
              panel.x + panel.w - (content.x + content.w), kContentH, c.panel);
    frame_phys(list, pixel_scale_, panel.x, panel.y, panel.w, panel.h, c.border);
    fill_phys(list, pixel_scale_, panel.x, panel.y + kTitleH - 1.0f, panel.w, 1.0f, c.border);

    if (atlas_ != nullptr) {
        draw_text(list, panel.x + kPad, panel.y + 5.0f, 11.0f, "PIXEL INSPECTOR", c.text);
    }

    // 放大区网格：每格对应一个物理源像素
    if (grid_ && sample_valid_) {
        for (float x = content.x; x <= content.x + content.w + 0.1f; x += zoom_) {
            fill_phys(list, pixel_scale_, x, content.y, 1.0f, content.h, c.grid);
        }
        for (float y = content.y; y <= content.y + content.h + 0.1f; y += zoom_) {
            fill_phys(list, pixel_scale_, content.x, y, content.w, 1.0f, c.grid);
        }
    }
    frame_phys(list, pixel_scale_, content.x, content.y, content.w, content.h, c.border);

    // 控制按钮
    draw_button(list, mode_button(), locked_ ? "Lock" : "Follow", locked_);
    draw_button(list, grid_button(), "Grid", grid_);
    draw_button(list, freeze_button(), "Freeze", freeze_);
    static constexpr const char* kZoomLabels[4] = {"2x", "4x", "8x", "16x"};
    static constexpr std::uint32_t kZooms[4] = {2, 4, 8, 16};
    for (std::size_t i = 0; i < 4; ++i) {
        draw_button(list, zoom_button(i), kZoomLabels[i], zoom_ == kZooms[i]);
    }

    if (atlas_ != nullptr && sample_valid_) {
        const std::string info = std::format("({}, {})  {}x{} px", sample_x_, sample_y_,
                                             sample_w_, sample_h_);
        draw_text(list, info_rect().x, info_rect().y + 1.0f, 10.0f, info, c.muted);
        if (freeze_) {
            const std::string label = "FROZEN";
            const float width = atlas_->measure(label, px(10.0f)).x * pixel_scale_;
            draw_text(list, info_rect().x + info_rect().w - width, info_rect().y + 1.0f,
                      10.0f, label, c.accent);
        }
    } else if (atlas_ != nullptr) {
        draw_text(list, info_rect().x, info_rect().y + 1.0f, 10.0f,
                  "no source", c.muted);
    }
}
} // namespace xel::ui::debug
