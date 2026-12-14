#pragma once

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <string>

namespace xgrid
{
// 无限网格示例的视图状态：轨道 + 平移相机，地面网格由程序化着色器画
class GridScene final : public xel::graphics::Drawable
{
public:
    struct Meshes
    {
        std::uint32_t plane = xel::graphics::kInvalidMesh;
        std::uint32_t cube = xel::graphics::kInvalidMesh;
        std::uint32_t cube_edges = xel::graphics::kInvalidMesh;
        std::uint32_t sphere = xel::graphics::kInvalidMesh;
    };

    void set_meshes(const Meshes& meshes) { meshes_ = meshes; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size) { viewport_ = size; }
    glm::vec2 viewport() const { return viewport_; }
    void set_fps(float fps) { fps_ = fps; }

    // 拖拽：pan=false 轨道旋转，pan=true 在地面平面上平移
    void begin_drag(glm::vec2 pos, bool pan);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    bool dragging() const { return dragging_; }
    void zoom(float steps);

    void adjust_cell(int steps);
    void adjust_fade(int steps);
    void toggle_grid() { show_grid_ = !show_grid_; }
    void toggle_wireframe() { wireframe_ = !wireframe_; }
    void toggle_hud() { show_hud_ = !show_hud_; }
    void reset();

    bool show_grid() const { return show_grid_; }
    bool show_hud() const { return show_hud_; }
    xel::graphics::GridPush grid_push() const;

    xel::graphics::Camera camera() const;
    glm::vec3 eye() const;
    glm::vec3 target() const { return target_; }

    xel::graphics::Scene3D build_scene3d() const;

    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureSlot texture_slot() const override
    {
        return xel::graphics::TextureSlot::White;
    }

private:
    void draw_hud(xel::graphics::DrawList& list) const;

    Meshes meshes_{};
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};

    float azimuth_ = 0.72f;
    float elevation_ = 0.34f;
    float distance_ = 22.0f;
    glm::vec3 target_{0.0f, 1.0f, 0.0f};

    float cell_ = 1.0f;
    float fade_distance_ = 90.0f;
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f};

    bool dragging_ = false;
    bool panning_ = false;
    bool show_grid_ = true;
    bool wireframe_ = true;
    bool show_hud_ = true;
};
} // namespace xgrid
