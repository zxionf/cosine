#include "city_scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xcity
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;

// 正交下「可见宽度」= kOrthoWidth * zoom；透视下相机距离 = kPerspDistance * zoom
constexpr float kOrthoWidth = 62.0f;
constexpr float kPerspDistance = 58.0f;
// 正交的相机只是摆样子（不产生透视） 但必须落在裁剪范围内
constexpr float kOrthoEyeDistance = 120.0f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   P ortho/persp   N new city   L sun   G grid   R reset";
} // namespace

void CityScene::advance(float dt)
{
    if (dt <= 0.0f) return;
    if (!sun_spin_) return;
    sun_azimuth_ += dt * 0.3f;
    sun_direction_ = glm::normalize(glm::vec3{std::cos(sun_azimuth_), 0.78f, std::sin(sun_azimuth_)});
}

void CityScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void CityScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    const glm::vec2 delta = pos - drag_origin_;

    if (!panning_) {
        azimuth_ = drag_azimuth_ - delta.x * 0.008f;
        elevation_ = std::clamp(drag_elevation_ + delta.y * 0.006f, 0.08f, 1.40f);
        return;
    }

    const glm::vec3 forward = glm::normalize(target_ - eye());
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 ground_forward = glm::normalize(glm::cross(right, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float extent = orthographic_ ? kOrthoWidth * zoom_ : kPerspDistance * zoom_ * 0.45f;
    const float speed = extent * 0.0016f;
    target_ = drag_target_ - right * (delta.x * speed) + ground_forward * (delta.y * speed);
}

void CityScene::zoom(float steps)
{
    if (steps == 0.0f) return;
    zoom_ = std::clamp(zoom_ * (1.0f - steps * 0.12f), 0.25f, 4.0f);
}

void CityScene::reset()
{
    azimuth_ = 0.7853982f;
    elevation_ = 0.6154797f;
    zoom_ = 1.0f;
    target_ = {0.0f, 1.5f, 0.0f};
    orthographic_ = true;
    dragging_ = false;
    panning_ = false;
}

glm::vec3 CityScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    const glm::vec3 direction{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                              cos_elevation * std::cos(azimuth_)};
    const float distance = orthographic_ ? kOrthoEyeDistance : kPerspDistance * zoom_;
    return target_ + direction * distance;
}

xel::graphics::Camera CityScene::camera() const
{
    using xel::graphics::Camera;
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    Camera view = orthographic_ ? Camera::orthographic(kOrthoWidth * zoom_, aspect, 0.1f, 400.0f)
                                : Camera::perspective(45.0f, aspect, 0.5f, 700.0f);
    view.look_at(eye(), target_, {0.0f, 1.0f, 0.0f});
    return view;
}

xel::graphics::Scene3D CityScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    scene.camera = camera();
    scene.light_direction = sun_direction_;

    if (show_grid_ && meshes_.plane != graphics::kInvalidMesh) {
        scene.grid.mesh = meshes_.plane;
        graphics::GridPush push;
        // 渐隐中心：正交下用注视点（相机在 120 单位外 用眼睛位置的话整片都会淡掉）
        push.camera_pos = glm::vec4(orthographic_ ? target_ : eye(), 1.0f);
        push.minor_color = graphics::srgb_to_linear({0.30f, 0.34f, 0.40f, 0.55f});
        push.major_color = graphics::srgb_to_linear({0.46f, 0.52f, 0.60f, 0.85f});
        push.axis_color = graphics::srgb_to_linear({0.42f, 0.72f, 1.00f, 1.00f});
        push.cell = 4.0f; // 与街网间距一致 街道正好落在格线上
        push.fade_distance = orthographic_ ? kOrthoWidth * zoom_ * 1.4f : 62.0f;
        push.major_every = 5.0f;
        push.thickness = 1.0f;
        scene.grid.push = push;
    }

    if (meshes_.city != graphics::kInvalidMesh) {
        scene.draws.push_back(graphics::MeshDraw{
            .mesh = meshes_.city, .model = glm::mat4(1.0f), .tint = glm::vec4(1.0f)});
    }
    return scene;
}

void CityScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_to_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   %s   orbit az %5.1f  el %5.1f   zoom %.2f",
                  static_cast<double>(fps_), orthographic_ ? "orthographic (isometric)" : "perspective",
                  static_cast<double>(azimuth_ * 57.2958f),
                  static_cast<double>(elevation_ * 57.2958f), static_cast<double>(zoom_));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);

    std::snprintf(buffer, sizeof(buffer), "target (%5.1f, %5.1f)   sun (%.2f, %.2f, %.2f)",
                  static_cast<double>(target_.x), static_cast<double>(target_.z),
                  static_cast<double>(sun_direction_.x), static_cast<double>(sun_direction_.y),
                  static_cast<double>(sun_direction_.z));
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void CityScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (show_hud_) draw_hud(list);
}
} // namespace xcity
