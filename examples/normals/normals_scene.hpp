#pragma once

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <cstdint>
#include <vector>

namespace xnormal
{
// 演示模式：编号与快捷键 1..4 对应
enum class DemoMode : std::uint32_t
{
    NormalColor = 0,
    NormalVectors = 1,
    NonUniformScale = 2,
    NormalMap = 3,
};

inline constexpr int kModeCount = 4;

inline const char* mode_name(DemoMode mode)
{
    switch (mode) {
        case DemoMode::NormalColor: return "normal color";
        case DemoMode::NormalVectors: return "normal vectors";
        case DemoMode::NonUniformScale: return "non-uniform scale";
        case DemoMode::NormalMap: return "normal map";
    }
    return "?";
}

inline const char* mode_hint(DemoMode mode)
{
    switch (mode) {
        case DemoMode::NormalColor:
            return "world normal as RGB; smooth vs flat side by side";
        case DemoMode::NormalVectors:
            return "vertex normal lines; flat sphere shows face normals";
        case DemoMode::NonUniformScale:
            return "stretched meshes; inverse transpose vs naive mat3";
        case DemoMode::NormalMap:
            return "procedural normal map; tangent basis from derivatives";
    }
    return "";
}

struct NormalsConfig
{
    DemoMode mode = DemoMode::NormalColor;
    float line_length = 0.55f;
    bool normal_map_on = true;
    float normal_map_strength = 1.0f;
    bool wire = false;
    bool grid = true;
    bool naive_matrix = false;
    bool hud = true;
};

class NormalsScene final : public xel::graphics::Drawable
{
public:
    struct Item
    {
        std::uint32_t mesh = xel::graphics::kInvalidMesh;
        std::uint32_t edges = xel::graphics::kInvalidMesh;
        std::uint32_t normals = xel::graphics::kInvalidMesh;
        glm::mat4 model{1.0f};
        std::uint32_t modes = 0;
        bool map_subject = false;
    };

    void set_assets(std::uint32_t grid_mesh, std::uint32_t map_texture, std::vector<Item> items);
    void set_font_atlas(xel::graphics::FontAtlas* atlas) { atlas_ = atlas; }
    void set_viewport(glm::vec2 size, float panel_width);
    glm::vec2 viewport() const { return viewport_; }
    float panel_width() const { return panel_width_; }
    void set_fps(float fps) { fps_ = fps; }

    NormalsConfig& config() { return config_; }
    const NormalsConfig& config() const { return config_; }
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
    std::uint32_t map_texture_ = xel::graphics::kWhiteTexture;
    std::vector<Item> items_;
    xel::graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};
    float panel_width_ = 0.0f;
    NormalsConfig config_;

    float azimuth_ = 0.5f;
    float elevation_ = 0.38f;
    float distance_ = 13.5f;
    glm::vec3 target_{0.0f, 1.0f, 0.0f};
    float fps_ = 0.0f;

    glm::vec2 drag_origin_{0.0f, 0.0f};
    float drag_azimuth_ = 0.0f;
    float drag_elevation_ = 0.0f;
    glm::vec3 drag_target_{0.0f, 0.0f, 0.0f};
    bool dragging_ = false;
    bool panning_ = false;
};
} // namespace xnormal
