#pragma once

#include "geometry.hpp"

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace xscene
{
// 3D 场景示例的视图状态：轨道相机 + 太阳方向 + 一批图元
//
// append_to 只画 HUD 与投影标签 实心几何由 build_scene3d() 交给 3D 管线
class SceneView final : public xel::graphics::Drawable
{
public:
    // 网格由调用方在 Renderer 上创建后传进来（场景不持有 GPU 资源）
    struct Meshes
    {
        std::uint32_t terrain = xel::graphics::kInvalidMesh;
        std::uint32_t sphere = xel::graphics::kInvalidMesh;
        std::uint32_t torus = xel::graphics::kInvalidMesh;
        std::uint32_t capsule = xel::graphics::kInvalidMesh;
        std::uint32_t grid = xel::graphics::kInvalidMesh;
        std::uint32_t sphere_edges = xel::graphics::kInvalidMesh;
        std::uint32_t torus_edges = xel::graphics::kInvalidMesh;
        std::uint32_t capsule_edges = xel::graphics::kInvalidMesh;
    };

    SceneView();

    void set_meshes(const Meshes& meshes) { meshes_ = meshes; }
    const Meshes& meshes() const { return meshes_; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size) { viewport_ = size; }
    glm::vec2 viewport() const { return viewport_; }

    void advance(float dt);
    void set_fps(float fps) { fps_ = fps; }

    // 鼠标拖拽绕目标点转 滚轮推拉
    void begin_drag(glm::vec2 pos);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    void zoom(float steps);
    bool dragging() const { return dragging_; }

    void toggle_wireframe() { wireframe_ = !wireframe_; }
    void toggle_grid() { show_grid_ = !show_grid_; }
    void toggle_labels() { show_labels_ = !show_labels_; }
    void toggle_sun_spin() { sun_spin_ = !sun_spin_; }
    void toggle_hud() { show_hud_ = !show_hud_; }

    bool wireframe() const { return wireframe_; }
    bool show_grid() const { return show_grid_; }
    bool show_labels() const { return show_labels_; }
    bool sun_spin() const { return sun_spin_; }
    bool show_hud() const { return show_hud_; }

    glm::vec3 sun_direction() const { return sun_direction_; }
    void set_sun_azimuth(float radians) { sun_azimuth_ = radians; }

    // 相机：轨道参数 → Camera
    xel::graphics::Camera camera() const;
    glm::vec3 eye() const;
    glm::vec3 target() const { return target_; }

    xel::graphics::Scene3D build_scene3d() const;

    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureSlot texture_slot() const override
    {
        return xel::graphics::TextureSlot::White;
    }

    // 世界坐标 → 屏幕像素；点在相机背后或超出边距时返回 false
    bool project(glm::vec3 world, glm::vec2& screen) const;

private:
    struct Anchor
    {
        std::uint32_t mesh = xel::graphics::kInvalidMesh;
        glm::vec3 center{0.0f};
        float lift = 1.0f; // 中心到「顶部」的世界距离 标签钉在这里
        std::string label;
    };

    void draw_hud(xel::graphics::DrawList& list) const;
    void draw_labels(xel::graphics::DrawList& list) const;

    Meshes meshes_{};
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};

    float azimuth_ = 0.62f;
    float elevation_ = 0.46f;
    float distance_ = 26.0f;
    glm::vec3 target_{0.0f, 3.2f, 0.0f};

    glm::vec3 sun_direction_{0.45f, 0.72f, 0.52f};
    float sun_azimuth_ = 0.9f;
    float spin_angle_ = 0.0f;
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;

    bool dragging_ = false;
    bool wireframe_ = false;
    bool show_grid_ = true;
    bool show_labels_ = true;
    bool sun_spin_ = true;
    bool show_hud_ = true;

    std::vector<Anchor> anchors_;
};
} // namespace xscene
