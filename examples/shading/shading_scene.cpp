#include "shading_scene.hpp"

#include "graphics/color.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace xshade
{
namespace
{
constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   1 lambert  2 unlit  3 normal  4 depth  5 uv   "
    "W wire   - = depth range   G grid   R reset";
} // namespace

const char* ShadingScene::mode_name(xel::graphics::ShadeMode mode)
{
    using xel::graphics::ShadeMode;
    switch (mode) {
        case ShadeMode::Lambert: return "lambert";
        case ShadeMode::Unlit: return "unlit";
        case ShadeMode::Normal: return "normal";
        case ShadeMode::Depth: return "depth";
        case ShadeMode::Uv: return "uv";
    }
    return "?";
}

const char* ShadingScene::mode_hint(xel::graphics::ShadeMode mode)
{
    using xel::graphics::ShadeMode;
    switch (mode) {
        case ShadeMode::Lambert: return "directional lambert: color * (0.38 + 0.72 * max(dot(n, l), 0))";
        case ShadeMode::Unlit: return "vertex color * tint, no lighting";
        case ShadeMode::Normal: return "world normal as RGB: n * 0.5 + 0.5 (flipped normals are obvious)";
        case ShadeMode::Depth: return "linear view distance -> heat ramp (not the raw z buffer)";
        case ShadeMode::Uv: return "checker 8 cells per uv unit, magenta = uv integer border";
    }
    return "";
}

void ShadingScene::set_meshes(std::uint32_t plane, std::vector<Item> items)
{
    plane_ = plane;
    items_ = std::move(items);
}

void ShadingScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void ShadingScene::drag_to(glm::vec2 pos)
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
    const float speed = distance_ * 0.0016f;
    target_ = drag_target_ - right * (delta.x * speed) + ground_forward * (delta.y * speed);
}

void ShadingScene::zoom(float steps)
{
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 3.0f, 60.0f);
}

void ShadingScene::adjust_depth_range(float scale)
{
    depth_window_ = std::clamp(depth_window_ * scale, 0.5f, 200.0f);
}

void ShadingScene::reset()
{
    azimuth_ = 0.62f;
    elevation_ = 0.44f;
    distance_ = 15.0f;
    target_ = {0.0f, 1.2f, -0.5f};
    depth_window_ = 6.5f;
    mode_ = xel::graphics::ShadeMode::Lambert;
    show_wire_ = false;
    dragging_ = false;
    panning_ = false;
}

glm::vec3 ShadingScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    const glm::vec3 direction{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                              cos_elevation * std::cos(azimuth_)};
    return target_ + direction * distance_;
}

xel::graphics::Camera ShadingScene::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    xel::graphics::Camera view = xel::graphics::Camera::perspective(45.0f, aspect, 0.1f, 400.0f);
    view.look_at(eye(), target_, {0.0f, 1.0f, 0.0f});
    return view;
}

xel::graphics::Scene3D ShadingScene::build_scene3d() const
{
    using namespace xel;
    graphics::Scene3D scene;
    scene.camera = camera();
    scene.shading = mode_;
    // 窗口以相机到注视点的距离为中心 → 缩放时色带依旧铺满整个画面
    scene.debug_depth_near = std::max(0.0f, distance_ - depth_window_);
    scene.debug_depth_far = distance_ + depth_window_;

    if (show_grid_ && plane_ != graphics::kInvalidMesh) {
        scene.grid.mesh = plane_;
        graphics::GridPush push;
        push.camera_pos = glm::vec4(eye(), 1.0f);
        push.minor_color = graphics::srgb_to_linear({0.30f, 0.34f, 0.40f, 0.55f});
        push.major_color = graphics::srgb_to_linear({0.46f, 0.52f, 0.60f, 0.85f});
        push.axis_color = graphics::srgb_to_linear({0.42f, 0.72f, 1.00f, 1.00f});
        push.cell = 1.0f;
        push.fade_distance = 26.0f;
        push.major_every = 5.0f;
        push.thickness = 1.0f;
        scene.grid.push = push;
    }

    for (const Item& item : items_) {
        if (item.mesh == graphics::kInvalidMesh) continue;
        scene.draws.push_back(graphics::MeshDraw{
            .mesh = item.mesh, .model = item.model, .tint = glm::vec4(1.0f)});
        if (show_wire_ && item.edges != graphics::kInvalidMesh) {
            scene.lines.push_back(graphics::MeshDraw{
                .mesh = item.edges, .model = item.model, .tint = glm::vec4(1.0f)});
        }
    }
    return scene;
}

void ShadingScene::draw_hud(xel::graphics::DrawList& list) const
{
    using xel::graphics::srgb_to_linear;
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_to_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_to_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   mode: %s   %s", static_cast<double>(fps_),
                  mode_name(mode_), mode_hint(mode_));
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);

    std::snprintf(buffer, sizeof(buffer), "depth window %.1f..%.1f   zoom %.1f   wire %s   grid %s",
                  static_cast<double>(std::max(0.0f, distance_ - depth_window_)),
                  static_cast<double>(distance_ + depth_window_),
                  static_cast<double>(distance_), show_wire_ ? "on" : "off",
                  show_grid_ ? "on" : "off");
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void ShadingScene::append_to(xel::graphics::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (show_hud_) draw_hud(list);
}
} // namespace xshade
