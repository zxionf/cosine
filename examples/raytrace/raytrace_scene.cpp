#include "raytrace_scene.hpp"

#include "graphics/color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xray
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;
constexpr float kFovDegrees = 45.0f;
constexpr float kPanSpeed = 0.0016f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   "
    "1..3 scene   D display   Tab preset   H hud   R reset";
} // namespace

void RaytraceScene::set_viewport(glm::vec2 size, float panel_width)
{
    viewport_ = size;
    panel_width_ = panel_width;
}

void RaytraceScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void RaytraceScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    const glm::vec2 delta = pos - drag_origin_;
    if (!panning_) {
        azimuth_ = drag_azimuth_ - delta.x * 0.008f;
        elevation_ = std::clamp(drag_elevation_ + delta.y * 0.006f, -0.25f, 1.45f);
        return;
    }
    const glm::vec3 forward = glm::normalize(target_ - eye());
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 ground_forward = glm::normalize(glm::cross(right, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float speed = distance_ * kPanSpeed;
    target_ = drag_target_ - right * (delta.x * speed) + ground_forward * (delta.y * speed);
}

void RaytraceScene::zoom(float steps)
{
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 1.5f, 40.0f);
}

void RaytraceScene::reset()
{
    if (config_.scene == 2) {
        azimuth_ = 0.0f;
        elevation_ = 0.12f;
        distance_ = 7.2f;
        target_ = {0.0f, 1.7f, -0.5f};
    } else if (config_.scene == 1) {
        azimuth_ = 0.35f;
        elevation_ = 0.28f;
        distance_ = 6.3f;
        target_ = {0.0f, 0.90f, 0.0f};
    } else {
        azimuth_ = 0.35f;
        elevation_ = 0.30f;
        distance_ = 6.4f;
        target_ = {0.0f, 0.85f, 0.0f};
    }
    dragging_ = false;
    panning_ = false;
}

glm::vec3 RaytraceScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    const glm::vec3 direction{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                              cos_elevation * std::cos(azimuth_)};
    return target_ + direction * distance_;
}

xel::graphics::Camera RaytraceScene::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    xel::graphics::Camera view =
        xel::graphics::Camera::perspective(kFovDegrees, aspect, 0.05f, 200.0f);
    view.look_at(eye(), target_, {0.0f, 1.0f, 0.0f});
    return view;
}

xel::graphics::Scene3D RaytraceScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    scene.camera = camera();
    scene.light_direction = light_direction(config_);

    const float left_width = std::max(viewport_.x - panel_width_, 1.0f);
    const float height = std::max(viewport_.y, 1.0f);
    const float aspect = left_width / height;

    const glm::vec3 eye_pos = eye();
    const glm::vec3 forward = glm::normalize(target_ - eye_pos);
    const glm::vec3 right_unit = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 up_unit = glm::normalize(glm::cross(right_unit, forward));
    const float tan_half = std::tan(glm::radians(config_.fov) * 0.5f);

    graphics::RaytracePush push;
    push.rect = glm::vec4(0.0f, 0.0f, left_width, height);
    push.viewport = glm::vec4(viewport_.x, viewport_.y, 0.0f, 0.0f);
    push.eye = glm::vec4(eye_pos, 1.0f);
    push.forward = glm::vec4(forward, 0.0f);
    push.right = glm::vec4(right_unit * (tan_half * aspect), 0.0f);
    push.up = glm::vec4(up_unit * tan_half, 0.0f);
    push.params = glm::vec4(static_cast<float>(config_.scene), static_cast<float>(config_.display),
                            static_cast<float>(config_.max_bounces),
                            static_cast<float>(config_.samples));
    push.light = glm::vec4(config_.softness, config_.ambient, config_.exposure, config_.intensity);

    scene.raytracers.push_back(graphics::RaytraceDraw{.mesh = quad_mesh_, .push = push});
    return scene;
}

void RaytraceScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_to_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   scene: %s   %s", static_cast<double>(fps_),
                  scene_name(config_.scene), scene_hint(config_.scene));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);
    std::snprintf(buffer, sizeof(buffer),
                  "view %s   bounces %d   samples %d   az %.0f/el %.0f   soft %.2f   "
                  "amb %.2f   exp %.2f   int %.2f",
                  display_name(config_.display), config_.max_bounces, config_.samples,
                  static_cast<double>(config_.light_azimuth),
                  static_cast<double>(config_.light_elevation),
                  static_cast<double>(config_.softness), static_cast<double>(config_.ambient),
                  static_cast<double>(config_.exposure), static_cast<double>(config_.intensity));
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void RaytraceScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (config_.hud) draw_hud(list);
}
} // namespace xray
