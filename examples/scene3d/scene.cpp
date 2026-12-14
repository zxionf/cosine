#include "scene.hpp"

#include "graphics/shapes/rectangle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include <glm/gtc/matrix_transform.hpp>

namespace xscene
{
namespace
{
namespace gfx = xel::graphics;

constexpr int kTerrainCells = 27;
constexpr float kTerrainCell = 1.0f;
constexpr int kTerrainMaxHeight = 6;

constexpr float kHudSize = 14.0f;
constexpr float kLabelSize = 13.0f;
constexpr float kHudMargin = 16.0f;

const char* kHelp = "drag orbit   wheel zoom   W wireframe   G grid   L sun   T labels   H hud";

glm::vec3 normalize3(glm::vec3 v)
{
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len2 < 1e-12f) return {0.0f, 1.0f, 0.0f};
    return v * (1.0f / std::sqrt(len2));
}

std::string to_fixed(float value, int decimals = 1)
{
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, static_cast<double>(value));
    return buffer;
}
} // namespace

SceneView::SceneView()
{
    // 三件图元摆在浮岛上方 标签会跟着投影走
    anchors_ = {
        {.center = {6.0f, 8.2f, 0.0f}, .lift = 2.6f, .label = "sphere"},
        {.center = {0.0f, 7.6f, 6.0f}, .lift = 1.1f, .label = "torus"},
        {.center = {-6.5f, 8.0f, -3.5f}, .lift = 2.0f, .label = "capsule"},
    };
    // 供 HUD 判断网格是否就绪；实际 id 由 set_meshes 覆盖
    anchors_[0].mesh = meshes_.sphere;
    anchors_[1].mesh = meshes_.torus;
    anchors_[2].mesh = meshes_.capsule;
}

void SceneView::advance(float dt)
{
    if (dt <= 0.0f) return;
    spin_angle_ += dt;
    if (sun_spin_) sun_azimuth_ += dt * 0.35f;
    sun_direction_ = normalize3({std::cos(sun_azimuth_), 0.72f, std::sin(sun_azimuth_)});
}

void SceneView::begin_drag(glm::vec2 pos)
{
    dragging_ = true;
    drag_origin_ = pos;
    drag_azimuth_ = azimuth_;
    drag_elevation_ = elevation_;
}

void SceneView::drag_to(glm::vec2 pos)
{
    if (!dragging_) return;
    const glm::vec2 delta = pos - drag_origin_;
    // 拖右 → 绕 Y 反向转（转台约定）；拖下 → 抬高视角
    azimuth_ = drag_azimuth_ - delta.x * 0.008f;
    elevation_ = std::clamp(drag_elevation_ + delta.y * 0.006f, -0.15f, 1.35f);
}

void SceneView::zoom(float steps)
{
    distance_ = std::clamp(distance_ * (1.0f - steps * 0.12f), 6.0f, 90.0f);
}

glm::vec3 SceneView::eye() const
{
    const float cos_elevation = std::cos(elevation_);
    return target_ + distance_ * glm::vec3{cos_elevation * std::sin(azimuth_), std::sin(elevation_),
                                           cos_elevation * std::cos(azimuth_)};
}

gfx::Camera SceneView::camera() const
{
    const float aspect = viewport_.y > 1.0f ? viewport_.x / viewport_.y : 1.0f;
    gfx::Camera view = gfx::Camera::perspective(45.0f, aspect, 0.5f, 200.0f);
    view.look_at(eye(), target_, {0.0f, 1.0f, 0.0f});
    return view;
}

gfx::Scene3D SceneView::build_scene3d() const
{
    gfx::Scene3D scene;
    scene.camera = camera();
    scene.light_direction = sun_direction_;

    const glm::vec4 white{1.0f, 1.0f, 1.0f, 1.0f};

    if (meshes_.terrain != gfx::kInvalidMesh) {
        scene.draws.push_back(gfx::MeshDraw{.mesh = meshes_.terrain, .model = glm::mat4(1.0f),
                                            .tint = white});
    }

    // 三件图元各自绕一个轴转 用旋转展示逐物体 model 矩阵
    struct Spin
    {
        std::uint32_t mesh;
        glm::vec3 center;
        glm::vec3 axis;
        float speed;
        float scale;
    };
    const Spin spins[3] = {
        {meshes_.sphere, {6.0f, 8.2f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.9f, 1.6f},
        {meshes_.torus, {0.0f, 7.6f, 6.0f}, {1.0f, 0.0f, 0.0f}, 0.7f, 1.0f},
        {meshes_.capsule, {-6.5f, 8.0f, -3.5f}, {0.0f, 0.0f, 1.0f}, 0.55f, 1.0f},
    };
    for (const Spin& spin : spins) {
        if (spin.mesh == gfx::kInvalidMesh) continue;
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), spin.center) *
                                glm::rotate(glm::mat4(1.0f), spin_angle_ * spin.speed, spin.axis) *
                                glm::scale(glm::mat4(1.0f), glm::vec3(spin.scale));
        scene.draws.push_back(gfx::MeshDraw{.mesh = spin.mesh, .model = model, .tint = white});
    }

    // 地面网格：line-list，轻微下移避免与地形顶面打架
    if (show_grid_ && meshes_.grid != gfx::kInvalidMesh) {
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -0.02f, 0.0f));
        scene.lines.push_back(gfx::MeshDraw{.mesh = meshes_.grid, .model = model, .tint = white});
    }

    // 线框：只画图元的棱 地形太大不适合
    if (wireframe_) {
        const std::uint32_t edge_meshes[3] = {meshes_.sphere_edges, meshes_.torus_edges,
                                              meshes_.capsule_edges};
        for (int i = 0; i < 3; ++i) {
            if (edge_meshes[i] == gfx::kInvalidMesh) continue;
            const glm::mat4 model =
                glm::translate(glm::mat4(1.0f), spins[i].center) *
                glm::rotate(glm::mat4(1.0f), spin_angle_ * spins[i].speed, spins[i].axis) *
                glm::scale(glm::mat4(1.0f), glm::vec3(spins[i].scale));
            scene.lines.push_back(
                gfx::MeshDraw{.mesh = edge_meshes[i], .model = model, .tint = white});
        }
    }

    return scene;
}

bool SceneView::project(glm::vec3 world, glm::vec2& screen) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return false;
    const glm::vec4 clip = camera().view_proj() * glm::vec4(world, 1.0f);
    if (clip.w <= 1e-4f) return false; // 在相机背后
    const glm::vec2 ndc{clip.x / clip.w, clip.y / clip.w};
    if (std::fabs(ndc.x) > 1.05f || std::fabs(ndc.y) > 1.05f) return false;
    // Camera 的投影翻了 Y，Vulkan 视口把 NDC +Y 映到屏幕下方 → 这里 +1 再归一化
    screen = {(ndc.x + 1.0f) * 0.5f * viewport_.x, (ndc.y + 1.0f) * 0.5f * viewport_.y};
    return true;
}

void SceneView::draw_labels(gfx::DrawList& list) const
{
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 text_color = srgb_linear({0.86f, 0.90f, 0.96f, 1.0f});
    const glm::vec4 dot_color = srgb_linear({0.45f, 0.78f, 1.0f, 1.0f});

    for (const Anchor& anchor_data : anchors_) {
        // 标签钉在物体「顶部」而不是中心：中心对球/环面会落在物体内部
        const glm::vec3 top = anchor_data.center + glm::vec3(0.0f, anchor_data.lift, 0.0f);
        glm::vec2 top_screen{};
        if (!project(top, top_screen)) continue;

        const float width = atlas_->measure_width(anchor_data.label, kLabelSize);
        const glm::vec2 text_pos{top_screen.x - width * 0.5f, top_screen.y - 18.0f};

        // 圆点钉在物体顶部 + 一行引线延伸到文字底部
        const float line_height = atlas_->line_height(kLabelSize);
        gfx::Rectangle{top_screen.x - 1.5f, top_screen.y - 1.5f, 3.0f, 3.0f, dot_color}.append_to(
            list);
        gfx::Rectangle{top_screen.x - 0.5f, text_pos.y + line_height, 1.0f,
                       top_screen.y - text_pos.y - line_height, dot_color}
            .append_to(list);
        atlas_->append_text(list, text_pos.x, text_pos.y, kLabelSize, anchor_data.label,
                            text_color);
    }
}

void SceneView::draw_hud(gfx::DrawList& list) const
{
    if (atlas_ == nullptr || !atlas_->valid()) return;

    const glm::vec4 color = srgb_linear({0.82f, 0.87f, 0.94f, 1.0f});
    const glm::vec4 dim = srgb_linear({0.55f, 0.60f, 0.68f, 1.0f});
    const float line = atlas_->line_height(kHudSize);

    const glm::vec3 eye_pos = eye();
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer), "%5.1f fps   orbit az %s  el %s  dist %s",
                  static_cast<double>(fps_), to_fixed(azimuth_ * 57.2958f).c_str(),
                  to_fixed(elevation_ * 57.2958f).c_str(), to_fixed(distance_).c_str());
    atlas_->append_text(list, kHudMargin, kHudMargin, kHudSize, buffer, color);

    std::snprintf(buffer, sizeof(buffer), "eye (%s, %s, %s)   sun (%s, %s, %s)",
                  to_fixed(eye_pos.x).c_str(), to_fixed(eye_pos.y).c_str(),
                  to_fixed(eye_pos.z).c_str(), to_fixed(sun_direction_.x, 2).c_str(),
                  to_fixed(sun_direction_.y, 2).c_str(), to_fixed(sun_direction_.z, 2).c_str());
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 1.5f, kHudSize, buffer, color);

    std::snprintf(buffer, sizeof(buffer), "terrain %d x %d cells  max %d   wireframe %s",
                  kTerrainCells, kTerrainCells, kTerrainMaxHeight,
                  wireframe_ ? "on" : "off");
    atlas_->append_text(list, kHudMargin, kHudMargin + line * 3.0f, kHudSize, buffer, dim);

    atlas_->append_text(list, kHudMargin, viewport_.y - kHudMargin - line, kHudSize, kHelp, dim);
}

void SceneView::append_to(gfx::DrawList& list) const
{
    if (viewport_.x <= 1.0f || viewport_.y <= 1.0f) return;
    if (show_labels_) draw_labels(list);
    if (show_hud_) draw_hud(list);
}
} // namespace xscene
