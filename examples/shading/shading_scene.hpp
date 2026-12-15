#pragma once

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <vector>

namespace xshade
{
// 调试着色演示：法线 / 线性深度 / uv 三种可视化 + 正常 Lambert / 线框
class ShadingScene final : public xel::graphics::Drawable
{
public:
    struct Item
    {
        std::uint32_t mesh = xel::graphics::kInvalidMesh;
        std::uint32_t edges = xel::graphics::kInvalidMesh;
        glm::mat4 model{1.0f};
        const char* name = "";
    };

    void set_meshes(std::uint32_t plane, std::vector<Item> items);
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size) { viewport_ = size; }
    glm::vec2 viewport() const { return viewport_; }
    void set_fps(float fps) { fps_ = fps; }

    void begin_drag(glm::vec2 pos, bool pan);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    void zoom(float steps);

    void set_mode(xel::graphics::ShadeMode mode) { mode_ = mode; }
    xel::graphics::ShadeMode mode() const { return mode_; }
    void toggle_wire() { show_wire_ = !show_wire_; }
    void toggle_grid() { show_grid_ = !show_grid_; }
    void toggle_hud() { show_hud_ = !show_hud_; }
    void adjust_depth_range(float scale);
    void reset();

    xel::graphics::Camera camera() const;
    glm::vec3 eye() const;
    xel::graphics::Scene3D build_scene3d() const;

    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureSlot texture_slot() const override
    {
        return xel::graphics::TextureSlot::White;
    }

    static const char* mode_name(xel::graphics::ShadeMode mode);
    static const char* mode_hint(xel::graphics::ShadeMode mode);

private:
    void draw_hud(xel::graphics::DrawList& list) const;

    std::uint32_t plane_ = xel::graphics::kInvalidMesh;
    std::vector<Item> items_;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};

    float azimuth_ = 0.62f;
    float elevation_ = 0.44f;
    float distance_ = 15.0f;
    glm::vec3 target_{0.0f, 1.2f, -0.5f};

    xel::graphics::ShadeMode mode_ = xel::graphics::ShadeMode::Lambert;
    // Depth 模式的距离窗口半宽：窗口自动以相机到注视点的距离为中心
    float depth_window_ = 6.5f;
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f};

    bool dragging_ = false;
    bool panning_ = false;
    bool show_wire_ = false;
    bool show_grid_ = true;
    bool show_hud_ = true;
};
} // namespace xshade
