#include "normals_scene.hpp"

#include "graphics/color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xnormal
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;
constexpr float kFovDegrees = 45.0f;
constexpr float kPanSpeed = 0.0016f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   "
    "1..4 mode   W wire   M map   X naive matrix   H hud   R reset";
} // namespace

void NormalsScene::set_assets(std::uint32_t grid_mesh, std::uint32_t map_texture,
                              std::vector<Item> items)
{
    grid_mesh_ = grid_mesh;
    map_texture_ = map_texture;
    items_ = std::move(items);
}

void NormalsScene::set_viewport(glm::vec2 size, float panel_width)
{
    viewport_ = size;
    panel_width_ = panel_width;
}

void NormalsScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void NormalsScene::drag_to(glm::vec2 pos)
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

void NormalsScene::zoom(float steps)
{
    
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 3.0f, 60.0f);
}

void NormalsScene::reset()
{
    azimuth_ = 0.5f;
    elevation_ = 0.38f;
    distance_ = 13.5f;
    target_ = {0.0f, 1.0f, 0.0f};
    dragging_ = false;
    panning_ = false;
}

glm::vec3 NormalsScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    const glm::vec3 direction{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                              cos_elevation * std::cos(azimuth_)};
    return target_ + direction * distance_;
}

xel::graphics::Camera NormalsScene::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    xel::graphics::Camera view =
        xel::graphics::Camera::perspective(kFovDegrees, aspect, 0.1f, 400.0f);
    glm::vec3 eye_pos = eye();
    glm::vec3 target = target_;
    // 右侧是面板：沿相机右方向平移 物体中心落在左侧可视区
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

xel::graphics::Scene3D NormalsScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    scene.camera = camera();
    const bool normal_view = config_.mode == DemoMode::NormalColor
                          || config_.mode == DemoMode::NonUniformScale;
    scene.shading = normal_view ? graphics::ShadeMode::Normal : graphics::ShadeMode::Lambert;
    scene.normal_map_strength = config_.normal_map_strength;
    scene.naive_normal_matrix = config_.naive_matrix;
    scene.light_direction = glm::normalize(glm::vec3(0.55f, 0.78f, 0.85f));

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

    const std::uint32_t mode_bit = 1u << static_cast<std::uint32_t>(config_.mode);
    for (const Item& item : items_) {
        if ((item.modes & mode_bit) == 0) continue;
        if (item.mesh == graphics::kInvalidMesh) continue;
        graphics::MeshDraw draw;
        draw.mesh = item.mesh;
        draw.model = item.model;
        draw.tint = glm::vec4(1.0f);
        if (config_.mode == DemoMode::NormalMap && item.map_subject
            && config_.normal_map_on) {
            draw.normal_texture = map_texture_;
        }
        scene.draws.push_back(draw);
        if (config_.wire && item.edges != graphics::kInvalidMesh) {
            scene.lines.push_back(graphics::MeshDraw{
                .mesh = item.edges, .model = item.model, .tint = glm::vec4(1.0f)});
        }
        if (config_.mode == DemoMode::NormalVectors) {
            if (item.normals != graphics::kInvalidMesh) {
                scene.lines.push_back(graphics::MeshDraw{
                    .mesh = item.normals, .model = item.model, .tint = glm::vec4(1.0f)});
            }
        }
    }
    return scene;
}

void NormalsScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_to_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   mode: %s   %s", static_cast<double>(fps_),
                  mode_name(config_.mode), mode_hint(config_.mode));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);
    std::snprintf(buffer, sizeof(buffer), "line %.2f   map %s %.2f   wire %s   grid %s   naive %s",
                  static_cast<double>(config_.line_length),
                  config_.normal_map_on ? "on" : "off",
                  static_cast<double>(config_.normal_map_strength),
                  config_.wire ? "on" : "off",
                  config_.grid ? "on" : "off",
                  config_.naive_matrix ? "on" : "off");
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void NormalsScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (config_.hud) draw_hud(list);
}
} // namespace xnormal
