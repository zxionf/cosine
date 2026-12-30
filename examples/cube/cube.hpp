#pragma once

#include "graphics/drawable.hpp"
#include "graphics/scene3d.hpp"
#include "graphics/text/font_atlas.hpp"

#include <array>
#include <cstddef>
#include <vector>

#include <glm/glm.hpp>
#include <cstdint>

namespace xcube
{
namespace graphics = xel::graphics;

// 三维旋转立方体：CPU 做顶点变换与投影 再交给现有 2D 批管线绘制
//
// 为什么不需要深度缓冲：后端只有一条 2D 管线（顶点 vec2、cullMode=None、无深度附件）。
// 立方体是凸体——背面剔除后剩下的面在屏幕上不会互相遮挡，
// 所以「剔除 + 按深度排序」是精确解而不是近似，与深度测试的结果像素级一致。
//
// 这条路径也说明：3D 内容不需要后端支持 3D，投影后的三角形就是普通 2D 图元。

// 立方体的 8 个角点（半边长 1 原点居中）
const std::array<glm::vec3, 8>& cube_corners();

// 6 个面：角点索引按「从外侧看逆时针」排列 法线朝外
struct CubeFace
{
    std::array<int, 4> corner{};
    glm::vec3 normal{0.0f, 0.0f, 1.0f};
    glm::vec4 color{1.0f}; // 已转成线性空间
};
const std::array<CubeFace, 6>& cube_faces();

// 投影到屏幕空间的一个可见面
struct ProjectedFace
{
    std::array<glm::vec2, 4> point{}; // 逻辑像素坐标
    float depth = 0.0f;               // 视图空间 z 的平均值（越负越远）
    glm::vec4 color{1.0f};            // 已按 Lambert 着色
};

// 三轴旋转 + 透视投影 + 背面剔除 + 由远到近排序
// angles 为绕 X/Y/Z 的弧度；distance 为相机到原点的距离
std::vector<ProjectedFace> project_cube(glm::vec3 angles, glm::vec2 viewport,
                                        float distance = 5.0f);

// 立方体的 12 条棱（角点索引对）
const std::array<std::array<int, 2>, 12>& cube_edges();

// sRGB 直觉值 → 线性（顶点色按线性参与混合 与主题同一口径）
glm::vec4 srgb_linear(glm::vec4 color);

// 交互状态与绘制：既能在窗口里画 也能被离屏 capture 导出
class CubeScene final : public graphics::Drawable
{
public:
    CubeScene();

    void set_viewport(glm::vec2 size) { viewport_ = size; }
    glm::vec2 viewport() const { return viewport_; }

    void set_font_atlas(graphics::FontAtlas* atlas) { atlas_ = atlas; }

    // 每帧推进自转；paused 时不动
    void advance(float dt);

    glm::vec3 angles() const { return angles_; }
    void set_angles(glm::vec3 angles) { angles_ = angles; }
    glm::vec3 spin() const { return spin_; }
    // 相机到原点的距离（默认 5 窄屏上想留白可以拉远）
    float distance() const { return distance_; }
    void set_distance(float distance) { distance_ = distance > 0.1f ? distance : 0.1f; }
    void set_spin(glm::vec3 radians_per_second) { spin_ = radians_per_second; }

    bool paused() const { return paused_; }
    void set_paused(bool paused) { paused_ = paused; }
    void toggle_paused() { paused_ = !paused_; }

    bool wireframe() const { return wireframe_; }
    void set_wireframe(bool enabled) { wireframe_ = enabled; }
    void toggle_wireframe() { wireframe_ = !wireframe_; }

    bool show_hud() const { return show_hud_; }
    void set_show_hud(bool enabled) { show_hud_ = enabled; }
    void toggle_hud() { show_hud_ = !show_hud_; }

    void set_fps(float fps) { fps_ = fps; }

    // 鼠标拖动改角度：按下时记忆角度 拖动按像素换算
    void begin_drag(glm::vec2 pos);
    void drag_to(glm::vec2 pos);
    void end_drag() { dragging_ = false; }
    bool dragging() const { return dragging_; }

    void reset();

    // 当前可见面（供测试与 HUD 用） 已排序
    std::vector<ProjectedFace> visible_faces() const;

    std::size_t face_count() const { return cube_faces().size(); }

    // GPU 路径：网格由调用方在 Renderer 上创建后传入（场景本身不持有 GPU 资源）
    // gpu 为 true 时 append_to 只画线框与 HUD 实心面交给 3D 管线
    void set_mesh(std::uint32_t mesh) { mesh_ = mesh; }
    std::uint32_t mesh() const { return mesh_; }
    // 线框单独的网格（line-list） 与实心面共用同一个 model 矩阵
    void set_edges(std::uint32_t edges) { edges_ = edges; }
    std::uint32_t edges() const { return edges_; }
    void set_gpu(bool enabled) { gpu_ = enabled; }
    bool gpu() const { return gpu_; }

    // 相机 + 立方体实例；mesh 未设置时 draws 为空
    graphics::Scene3D build_scene3d() const;

    void append_to(graphics::DrawList& list) const override;
    graphics::TextureHandle texture() const override { return graphics::kWhiteTexture; }

private:
    void draw_wireframe(graphics::DrawList& list, const std::vector<ProjectedFace>& faces) const;
    void draw_hud(graphics::DrawList& list) const;

    graphics::FontAtlas* atlas_ = nullptr;
    glm::vec2 viewport_{0.0f, 0.0f};
    glm::vec3 angles_{0.55f, 0.75f, 0.2f};
    glm::vec3 spin_{0.9f, 1.25f, 0.55f};
    glm::vec2 drag_angles_{0.0f, 0.0f};
    glm::vec2 drag_origin_{0.0f, 0.0f};
    float distance_ = 5.0f;
    float fps_ = 0.0f;
    std::uint32_t mesh_ = graphics::kInvalidMesh;
    std::uint32_t edges_ = graphics::kInvalidMesh;
    bool gpu_ = false;
    bool dragging_ = false;
    bool paused_ = false;
    bool wireframe_ = true;
    bool show_hud_ = true;
};
} // namespace xcube
