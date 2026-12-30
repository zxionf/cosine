// pixel_light_studio.slang
#pragma once

#include "lighting_config.hpp"

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace xstudio
{
struct ElementToggles
{
    bool sun = true;
    bool shadows = true;
    bool ambient = true;
    bool water = true;
    bool lights = true;
    bool fog = true;
    bool veg = true;
    bool fireflies = true;
};

class StudioScene final : public xel::graphics::Drawable
{
public:
    void set_assets(std::uint32_t quad_mesh, std::uint32_t albedo_slot,
                    std::uint32_t masks_slot, std::uint32_t masks_nowater_slot,
                    std::uint32_t lights_slot, int light_count, int world_width,
                    int world_height);
    void set_shadow_slot(std::uint32_t shadow_slot) { shadow_slot_ = shadow_slot; }
    void set_normal_slot(std::uint32_t normal_slot) { normal_slot_ = normal_slot; }
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_view(glm::vec2 origin, glm::vec2 size, glm::vec2 logical_viewport);
    glm::vec2 view_origin() const { return view_origin_; }
    glm::vec2 view_size() const { return view_size_; }
    glm::vec2 set_logical_viewport() const { return viewport_; }
    void set_time(float time) { time_ = time; }
    void set_fps(float fps) { fps_ = fps; }
    void set_status(std::string status) { status_ = std::move(status); }
    void set_selection_world(glm::vec2 pos, glm::vec2 size, bool visible)
    {
        selection_pos_ = pos;
        selection_size_ = size;
        selection_visible_ = visible;
    }
    void set_brush_world(glm::vec2 top_left, glm::vec2 size, bool visible)
    {
        brush_pos_ = top_left;
        brush_size_ = size;
        brush_visible_ = visible;
    }

    LightingConfig& config() { return config_; }
    const LightingConfig& config() const { return config_; }
    ElementToggles& toggles() { return toggles_; }
    const ElementToggles& toggles() const { return toggles_; }

    glm::vec2 screen_to_world(glm::vec2 screen) const;
    glm::vec2 world_to_screen(glm::vec2 world) const;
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
    std::uint32_t masks_nowater_slot_ = 0;
    std::uint32_t lights_slot_ = 0;
    std::uint32_t shadow_slot_ = 0;
    std::uint32_t normal_slot_ = 0;
    int light_count_ = 0;
    int world_width_ = 960;
    int world_height_ = 720;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 view_origin_{0.0f, 0.0f};
    glm::vec2 view_size_{0.0f, 0.0f};
    glm::vec2 viewport_{0.0f, 0.0f};
    float time_ = 0.0f;
    float fps_ = 0.0f;
    std::string status_;
    glm::vec2 selection_pos_{0.0f, 0.0f};
    glm::vec2 selection_size_{16.0f, 16.0f};
    bool selection_visible_ = false;
    glm::vec2 brush_pos_{0.0f, 0.0f};
    glm::vec2 brush_size_{1.0f, 1.0f};
    bool brush_visible_ = false;

    LightingConfig config_;
    ElementToggles toggles_;
    glm::vec2 center_{480.0f, 360.0f};
    float zoom_ = 0.72f;
    bool dragging_ = false;
    glm::vec2 drag_start_{0.0f, 0.0f};
    glm::vec2 drag_center_{0.0f, 0.0f};
};
} // namespace xstudio
