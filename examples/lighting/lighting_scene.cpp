#include "lighting_scene.hpp"

#include "graphics/color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xlight
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;
constexpr float kFovDegrees = 45.0f;
constexpr float kPanSpeed = 0.0016f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   "
    "1..6 model   W wire   G grid   H hud   Tab preset   R reset";
} // namespace

void LightingScene::set_assets(std::uint32_t grid_mesh, std::vector<Item> items)
{
    grid_mesh_ = grid_mesh;
    items_ = std::move(items);
}

void LightingScene::set_viewport(glm::vec2 size, float panel_width)
{
    viewport_ = size;
    panel_width_ = panel_width;
}

void LightingScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void LightingScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    const glm::vec2 delta = pos - drag_origin_;
    if (!panning_) {
        azimuth_ = drag_azimuth_ - delta.x * 0.008f;
        elevation_ = std::clamp(drag_elevation_ + delta.y * 0.006f, 0.05f, 1.45f);
        return;
    }
    const glm::vec3 forward = glm::normalize(target_ - eye());
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 ground_forward = glm::normalize(glm::cross(right, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float speed = distance_ * kPanSpeed;
    target_ = drag_target_ - right * (delta.x * speed) + ground_forward * (delta.y * speed);
}

void LightingScene::zoom(float steps)
{
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 3.0f, 60.0f);
}

void LightingScene::reset()
{
    azimuth_ = 0.5f;
    elevation_ = 0.38f;
    distance_ = 14.5f;
    target_ = {0.0f, 1.0f, 0.0f};
    dragging_ = false;
    panning_ = false;
}

glm::vec3 LightingScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    const glm::vec3 direction{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                              cos_elevation * std::cos(azimuth_)};
    return target_ + direction * distance_;
}

xel::graphics::Camera LightingScene::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    xel::graphics::Camera view =
        xel::graphics::Camera::perspective(kFovDegrees, aspect, 0.1f, 400.0f);
    glm::vec3 eye_pos = eye();
    glm::vec3 target = target_;
    // 右侧面板占位：沿相机右方向平移 物体中心落在左侧可视区
    const glm::vec3 forward = glm::normalize(target - eye_pos);
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float shift = viewport_.x > 1.0f ? panel_width_ / viewport_.x : 0.0f;
    const float world_shift =
        shift * std::tan(glm::radians(kFovDegrees * 0.5f)) * aspect * distance_;
    eye_pos += right * world_shift;
    target += right * world_shift;
    view.look_at(eye_pos, target, {0.0f, 1.0f, 0.0f});
    return view;
}

xel::graphics::Scene3D LightingScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    scene.camera = camera();
    scene.shading = graphics::ShadeMode::Lambert;
    scene.light_model = config_.model;
    scene.light_direction = light_direction(config_);
    scene.light_ambient = config_.ambient;
    scene.light_intensity = config_.intensity;
    scene.specular_strength = config_.specular;
    scene.shininess = config_.shininess;

    if (config_.grid && grid_mesh_ != graphics::kInvalidMesh) {
        scene.grid.mesh = grid_mesh_;
        graphics::GridPush push;
        push.camera_pos = glm::vec4(eye(), 1.0f);
        push.minor_color = graphics::srgb_to_linear({0.30f, 0.34f, 0.40f, 0.55f});
        push.major_color = graphics::srgb_to_linear({0.46f, 0.52f, 0.60f, 0.85f});
        push.axis_color = graphics::srgb_to_linear({0.42f, 0.72f, 1.00f, 1.00f});
        push.cell = 1.0f;
        push.fade_distance = 28.0f;
        push.major_every = 5.0f;
        push.thickness = 1.0f;
        scene.grid.push = push;
    }

    for (const Item& item : items_) {
        if (item.mesh == graphics::kInvalidMesh) continue;
        graphics::MeshDraw draw;
        draw.mesh = item.mesh;
        draw.model = item.model;
        draw.tint = glm::vec4(1.0f);
        scene.draws.push_back(draw);
        if (config_.wire && item.edges != graphics::kInvalidMesh) {
            scene.lines.push_back(graphics::MeshDraw{
                .mesh = item.edges, .model = item.model, .tint = glm::vec4(1.0f)});
        }
    }
    return scene;
}

void LightingScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_to_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   model: %s   %s", static_cast<double>(fps_),
                  model_name(config_.model), model_hint(config_.model));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);
    std::snprintf(buffer, sizeof(buffer),
                  "az %.0f  el %.0f  ambient %.2f  intensity %.2f  specular %.2f  shininess %.0f",
                  static_cast<double>(config_.azimuth), static_cast<double>(config_.elevation),
                  static_cast<double>(config_.ambient), static_cast<double>(config_.intensity),
                  static_cast<double>(config_.specular), static_cast<double>(config_.shininess));
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void LightingScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (config_.hud) draw_hud(list);
}
} // namespace xlight
