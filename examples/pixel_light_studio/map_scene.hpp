#pragma once

#include "lighting_config.hpp"

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>

namespace xstudio
{
class MapScene final : public xel::graphics::Drawable
{
public:
    void set_assets(std::uint32_t quad_mesh, std::uint32_t albedo_slot,
                    std::uint32_t masks_slot, int world_width, int world_height);
    void set_lights(std::uint32_t lights_slot, int light_count)
    {
        lights_slot_ = lights_slot;
        light_count_ = light_count;
    }
    void set_shadow_slot(std::uint32_t shadow_slot) { shadow_slot_ = shadow_slot; }
    void set_normal_slot(std::uint32_t normal_slot) { normal_slot_ = normal_slot; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size, float panel_width);
    glm::vec2 viewport() const { return viewport_; }
    float panel_width() const { return panel_width_; }
    void set_time(float time) { time_ = time; }
    void set_fps(float fps) { fps_ = fps; }

    LightingConfig& config() { return config_; }
    const LightingConfig& config() const { return config_; }

    glm::vec2 camera_center() const { return center_; }
    float zoom() const { return zoom_; }

    void begin_drag(glm::vec2 pos);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    void pan_screen(glm::vec2 delta);
    void zoom_at(glm::vec2 pos, float steps);
    void reset_view();
    void clamp_view();

    xel::graphics::Scene3D build_scene3d() const;
    void append_to(xel::graphics::DrawList& list) const override;
    xel::graphics::TextureHandle texture() const override
    {
        return xel::graphics::kWhiteTexture;
    }

private:
    void draw_hud(xel::graphics::DrawList& list) const;

    std::uint32_t quad_mesh_ = xel::graphics::kInvalidMesh;
    std::uint32_t albedo_slot_ = 0;
    std::uint32_t masks_slot_ = 0;
    std::uint32_t lights_slot_ = 0;
    std::uint32_t shadow_slot_ = 0;
    std::uint32_t normal_slot_ = 0;
    int light_count_ = 0;
    int world_width_ = 1280;
    int world_height_ = 1040;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};
    float panel_width_ = 0.0f;
    float time_ = 0.0f;
    float fps_ = 0.0f;

    LightingConfig config_;
    glm::vec2 center_{640.0f, 500.0f};
    float zoom_ = 0.92f;
    bool dragging_ = false;
    glm::vec2 drag_start_{0.0f, 0.0f};
    glm::vec2 drag_center_{0.0f, 0.0f};
};
} // namespace xstudio
