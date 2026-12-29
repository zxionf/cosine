#pragma once

#include "events/event.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>

#include <glm/glm.hpp>
#include <cstddef>
#include <string_view>

namespace xel::graphics
{
class DrawList;
}

namespace xel::ui::debug
{
struct InspectorVisual
{
    bool active = false;
    bool freeze = false;
    bool grid = true;
    std::uint32_t zoom = 8;
    std::int32_t source_x = 0;
    std::int32_t source_y = 0;
    std::uint32_t source_width = 0;
    std::uint32_t source_height = 0;
    std::int32_t dest_x = 0;
    std::int32_t dest_y = 0;
    std::uint32_t dest_width = 0;
    std::uint32_t dest_height = 0;
};

// 内嵌像素检查器：采样最终物理帧像素并绘制调试面板
// 逻辑坐标只用于事件/绘制 采样区域与面板布局都在物理像素空间
class PixelInspector
{
public:
    PixelInspector();

    void set_font_atlas(graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_zoom(std::uint32_t zoom);
    void set_locked_mode(bool locked);

    bool active() const { return active_; }
    bool frozen() const { return freeze_; }
    void toggle_active();
    void set_active(bool active);

    // 每帧或事件前更新当前 framebuffer 尺寸与 UI 物理缩放
    void update_surface(glm::vec2 framebuffer_size, float pixel_scale);

    // 路由平台输入事件；返回 true 表示检查器消费该事件
    bool handle_event(const event::InputEvent& event);

    InspectorVisual visual_for_render() const;

    void draw(graphics::DrawList& list) const;

private:
    struct PhysRect
    {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;

        bool contains(glm::vec2 pos) const
        {
            return pos.x >= x && pos.x <= x + w && pos.y >= y && pos.y <= y + h;
        }
    };

    PhysRect panel_rect() const;
    PhysRect content_rect() const;
    PhysRect title_rect() const;
    PhysRect mode_button() const;
    PhysRect grid_button() const;
    PhysRect freeze_button() const;
    PhysRect zoom_button(std::size_t index) const;
    PhysRect info_rect() const;

    void clamp_panel();
    void refresh_sample();
    glm::vec2 to_logical(glm::vec2 physical) const;
    float px(float physical) const;
    void draw_text(graphics::DrawList& list, float physical_x, float physical_y,
                   float physical_size, std::string_view text, glm::vec4 color) const;
    void draw_button(graphics::DrawList& list, PhysRect rect, std::string_view label,
                     bool selected) const;

    graphics::FontAtlas* atlas_ = nullptr;

    bool active_ = false;
    bool freeze_ = false;
    bool grid_ = true;
    bool locked_ = false;
    bool pointer_known_ = false;
    bool panel_initialized_ = false;
    bool panel_dragging_ = false;
    bool selecting_ = false;

    std::uint32_t zoom_ = 8;

    glm::vec2 framebuffer_size_{1280.0f, 720.0f};
    float pixel_scale_ = 1.0f;
    glm::vec2 panel_pos_{0.0f, 0.0f};
    glm::vec2 pointer_physical_{0.0f, 0.0f};
    glm::vec2 center_physical_{0.0f, 0.0f};
    glm::vec2 drag_offset_{0.0f, 0.0f};

    bool sample_valid_ = false;
    std::int32_t sample_x_ = 0;
    std::int32_t sample_y_ = 0;
    std::uint32_t sample_w_ = 0;
    std::uint32_t sample_h_ = 0;
};
} // namespace xel::ui::debug
