#include "grid_scene.hpp"

#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

namespace xgrid
{
namespace
{
namespace gfx = xel::graphics;

constexpr float kHudSize = 14.0f;
constexpr float kHudMargin = 16.0f;
constexpr float kMinCell = 0.1f;
constexpr float kMaxCell = 10.0f;
constexpr float kMinFade = 20.0f;
constexpr float kMaxFade = 400.0f;

const char* kHelp =
    "drag orbit   shift+drag pan   wheel zoom   [ ] cell   - = fade   W wire   G grid   R reset";

glm::vec4 srgb_linear(glm::vec4 color)
{
    const auto to_linear = [](float channel) {
        return channel <= 0.04045f ? channel / 12.92f
                                   : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    };
    return {to_linear(color.r), to_linear(color.g), to_linear(color.b), color.a};
}

std::string to_fixed(float value, int decimals = 1)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, static_cast<double>(value));
    return buffer;
}
} // namespace

void GridScene::begin_drag(glm::vec2 pos, bool pan)
{
    dragging_ = true;
    panning_ = pan;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
    drag_target_ = target_;
}

void GridScene::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    const glm::vec2 delta = pos - drag_origin_;

    if (!panning_) {
        // 转台约定：拖右 → 绕 Y 反向转；拖下 → 抬高视角
        azimuth_ = drag_azimuth_ - delta.x * 0.008f;
        elevation_ = std::clamp(drag_elevation_ + delta.y * 0.006f, 0.02f, 1.45f);
        return;
    }

    // 平移：沿相机的「右」与「水平前向」移动目标点
    const glm::vec3 forward = glm::normalize(target_ - eye());
    const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    const glm::vec3 ground_forward = glm::normalize(glm::cross(right, glm::vec3(0.0f, 1.0f, 0.0f)));
    const float speed = distance_ * 0.0022f;
    target_ = drag_target_ - right * (delta.x * speed) + ground_forward * (delta.y * speed);
}

void GridScene::zoom(float steps)
{
    if (steps == 0.0f) return;
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 1.5f, 300.0f);
}

void GridScene::adjust_cell(int steps)
{
    // 按倍率调而不是按步长：格距从 0.1 到 10 都得好用
    cell_ = std::clamp(cell_ * std::pow(1.25f, static_cast<float>(steps)), kMinCell, kMaxCell);
}

void GridScene::adjust_fade(int steps)
{
    fade_distance_ =
        std::clamp(fade_distance_ * std::pow(1.3f, static_cast<float>(steps)), kMinFade, kMaxFade);
}

void GridScene::reset()
{
    azimuth_ = 0.72f;
    elevation_ = 0.34f;
    distance_ = 22.0f;
    target_ = {0.0f, 1.0f, 0.0f};
    cell_ = 1.0f;
    fade_distance_ = 90.0f;
    dragging_ = false;
    panning_ = false;
}

glm::vec3 GridScene::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    return target_ + distance_ * glm::vec3{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                                           cos_elevation * std::cos(azimuth_)};
}

gfx::Camera GridScene::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    // 远平面给得足够大 否则网格会被裁在远处；实际可见范围由渐隐距离决定
    gfx::Camera view = gfx::Camera::perspective(45.0f, aspect, 0.1f, 700.0f);
    view.look_at(eye(), target_, {0.0f, 1.0f, 0.0f});
    return view;
}

gfx::GridPush GridScene::grid_push() const
{
    gfx::GridPush push;
    push.camera_pos = glm::vec4(eye(), 1.0f);
    push.minor_color = srgb_linear({0.30f, 0.34f, 0.40f, 0.55f});
    push.major_color = srgb_linear({0.46f, 0.52f, 0.60f, 0.85f});
    push.axis_color = srgb_linear({0.42f, 0.72f, 1.00f, 1.00f});
    push.cell = cell_;
    push.fade_distance = fade_distance_;
    push.major_every = 10.0f;
    push.thickness = 1.0f;
    return push;
}

gfx::Scene3D GridScene::build_scene3d() const
{
    gfx::Scene3D scene;
    scene.camera = camera();
    scene.light_direction = glm::normalize(glm::vec3{0.42f, 0.78f, 0.46f});

    if (show_grid_ && meshes_.plane != gfx::kInvalidMesh) {
        scene.grid.mesh = meshes_.plane;
        scene.grid.push = grid_push();
    }

    const glm::vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    // 参照物：三个不同高度的立方体 + 一个球，用来验证网格与实体的深度遮挡
    struct Box
    {
        glm::vec3 center;
        float scale;
        glm::vec4 color;
    };
    const Box boxes[3] = {
        {{0.0f, 0.5f, 0.0f}, 1.0f, srgb_linear({0.36f, 0.62f, 0.98f, 1.0f})},
        {{4.0f, 1.25f, -3.0f}, 2.5f, srgb_linear({0.94f, 0.52f, 0.32f, 1.0f})},
        {{-5.0f, 0.4f, 4.0f}, 0.8f, srgb_linear({0.52f, 0.88f, 0.58f, 1.0f})},
    };
    for (const Box& box : boxes) {
        if (meshes_.cube == gfx::kInvalidMesh) break;
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), box.center) *
                                glm::scale(glm::mat4(1.0f), glm::vec3(box.scale));
        scene.draws.push_back(gfx::MeshDraw{.mesh = meshes_.cube, .model = model, .tint = box.color});
        if (wireframe_ && meshes_.cube_edges != gfx::kInvalidMesh) {
            scene.lines.push_back(
                gfx::MeshDraw{.mesh = meshes_.cube_edges, .model = model, .tint = white});
        }
    }

    if (meshes_.sphere != gfx::kInvalidMesh) {
        // 球悬在半空：网格在它后面必须被正确遮住
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3{0.0f, 5.0f, -8.0f});
        scene.draws.push_back(gfx::MeshDraw{
            .mesh = meshes_.sphere, .model = model,
            .tint = srgb_linear({0.78f, 0.56f, 0.94f, 1.0f})});
    }

    return scene;
}

void GridScene::draw_hud(gfx::DrawList& list) const
{
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);
    const glm::vec3 eye_pos = eye();

    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   eye (%s, %s, %s)   dist %s",
                  static_cast<double>(fps_), to_fixed(eye_pos.x).c_str(),
                  to_fixed(eye_pos.y).c_str(), to_fixed(eye_pos.z).c_str(),
                  to_fixed(distance_).c_str());
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);

    std::snprintf(buffer, sizeof(buffer), "target (%s, %s)   cell %s   fade %s   grid %s",
                  to_fixed(target_.x).c_str(), to_fixed(target_.z).c_str(),
                  to_fixed(cell_, 2).c_str(), to_fixed(fade_distance_).c_str(),
                  show_grid_ ? "on" : "off");
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, color);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void GridScene::append_to(gfx::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (show_hud_) draw_hud(list);
}
} // namespace xgrid
