#pragma once

#include "raytrace_config.hpp"

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>

namespace xray
{
class RaytraceScene final : public xel::graphics::Drawable
{
public:
    void set_assets(std::uint32_t quad_mesh) { quad_mesh_ = quad_mesh; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size, float panel_width);
    glm::vec2 viewport() const { return viewport_; }
    float panel_width() const { return panel_width_; }
    void set_fps(float fps) { fps_ = fps; }

    RaytraceConfig& config() { return config_; }
    const RaytraceConfig& config() const { return config_; }

    void begin_drag(glm::vec2 pos, bool pan);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    void zoom(float steps);
    void reset();

    glm::vec3 eye() const;
    xel::graphics::Camera camera() const;
    xel::graphics::Scene3D build_scene3d() const;

    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureHandle texture() const override
    {
        return xel::graphics::kWhiteTexture;
    }

private:
    void draw_hud(xel::graphics::DrawList& list) const;

    std::uint32_t quad_mesh_ = xel::graphics::kInvalidMesh;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};
    float panel_width_ = 0.0f;
    RaytraceConfig config_;

    float azimuth_ = 0.35f;
    float elevation_ = 0.30f;
    float distance_ = 6.4f;
    glm::vec3 target_{0.0f, 0.85f, 0.0f};
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f, 0.0f, 0.0f};
    bool dragging_ = false;
    bool panning_ = false;
};
} // namespace xray
