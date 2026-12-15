#pragma once

#include "graphics/color.hpp"
#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>

namespace xcity
{
// 等距体素小城的视图状态：正交（等距）与透视可切换
class CityScene final : public xel::graphics::Drawable
{
public:
    struct Meshes
    {
        std::uint32_t city = xel::graphics::kInvalidMesh;
        std::uint32_t plane = xel::graphics::kInvalidMesh;
    };

    void set_meshes(const Meshes& meshes) { meshes_ = meshes; }
    const Meshes& meshes() const { return meshes_; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size) { viewport_ = size; }
    glm::vec2 viewport() const { return viewport_; }
    void set_fps(float fps) { fps_ = fps; }

    void advance(float dt);

    void begin_drag(glm::vec2 pos, bool pan);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    bool dragging() const { return dragging_; }
    void zoom(float steps);

    void toggle_projection() { orthographic_ = !orthographic_; }
    void toggle_grid() { show_grid_ = !show_grid_; }
    void toggle_sun() { sun_spin_ = !sun_spin_; }
    void toggle_hud() { show_hud_ = !show_hud_; }
    void reset();

    bool orthographic() const { return orthographic_; }
    bool show_grid() const { return show_grid_; }
    bool show_hud() const { return show_hud_; }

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

    // 默认是标准等距角：方位 45° 俯角 atan(1/sqrt2) ≈ 35.26°
    float azimuth_ = 0.7853982f;
    float elevation_ = 0.6154797f;
    float zoom_ = 1.0f;
    glm::vec3 target_{0.0f, 1.5f, 0.0f};

    glm::vec3 sun_direction_{0.45f, 0.78f, 0.42f};
    float sun_azimuth_ = 0.9f;
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f};

    bool dragging_ = false;
    bool panning_ = false;
    bool orthographic_ = true;
    bool show_grid_ = true;
    bool sun_spin_ = true;
    bool show_hud_ = true;
};
} // namespace xcity
