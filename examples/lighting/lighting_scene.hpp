#pragma once

#include "lighting_config.hpp"

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <vector>

namespace xlight
{
class LightingScene final : public xel::graphics::Drawable
{
public:
    struct Item
    {
        std::uint32_t mesh = xel::graphics::kInvalidMesh;
        std::uint32_t edges = xel::graphics::kInvalidMesh;
        glm::mat4 model{1.0f};
    };

    void set_assets(std::uint32_t grid_mesh, std::vector<Item> items);
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size, float panel_width);
    glm::vec2 viewport() const { return viewport_; }
    float panel_width() const { return panel_width_; }
    void set_fps(float fps) { fps_ = fps; }

    LightingConfig& config() { return config_; }
    const LightingConfig& config() const { return config_; }
    std::vector<Item>& items() { return items_; }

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

    std::uint32_t grid_mesh_ = xel::graphics::kInvalidMesh;
    std::vector<Item> items_;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};
    float panel_width_ = 0.0f;
    LightingConfig config_;

    float azimuth_ = 0.5f;
    float elevation_ = 0.38f;
    float distance_ = 14.5f;
    glm::vec3 target_{0.0f, 1.0f, 0.0f};
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f, 0.0f, 0.0f};
    bool dragging_ = false;
    bool panning_ = false;
};
} // namespace xlight
