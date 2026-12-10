#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace xel::graphics
{
// 3D 相机：右手系，深度 [0,1]（Vulkan 的 ZO 约定）
//
// GLM 的 projection 给的是 Y 向上的 NDC，而 Vulkan 的视口把 NDC 的 +Y 映到屏幕下方,
// 所以两个工厂函数都翻一次 proj[1][1]。
// 翻转相当于沿水平轴镜像,它会反转屏幕上的三角形绕序：
// 朝外（CCW）的面翻转后在 framebuffer 里是逆时针,
// 所以 3D 管线配 front_face = eCounterClockwise。Mesh 的绕序约定见 mesh.hpp。
class Camera
{
public:
    // fov 为竖直视场角；aspect 为宽/高
    static Camera perspective(float fov_degrees, float aspect, float near_plane, float far_plane)
    {
        Camera camera;
        camera.proj_ = glm::perspectiveRH_ZO(glm::radians(fov_degrees), aspect, near_plane,
                                             far_plane);
        camera.proj_[1][1] *= -1.0f;
        return camera;
    }

    // 2.5D / 编辑器正交视图：width 为横向可见的世界单位数
    static Camera orthographic(float width, float aspect, float near_plane, float far_plane)
    {
        const float half_w = width * 0.5f;
        const float half_h = half_w / (aspect > 0.0f ? aspect : 1.0f);
        Camera camera;
        camera.proj_ = glm::orthoRH_ZO(-half_w, half_w, -half_h, half_h, near_plane, far_plane);
        camera.proj_[1][1] *= -1.0f;
        return camera;
    }

    void look_at(glm::vec3 eye, glm::vec3 target, glm::vec3 up)
    {
        view_ = glm::lookAtRH(eye, target, up);
        position_ = eye;
    }

    glm::mat4 view_proj() const { return proj_ * view_; }
    glm::mat4 view() const { return view_; }
    glm::mat4 projection() const { return proj_; }
    glm::vec3 position() const { return position_; }

private:
    glm::mat4 view_{1.0f};
    glm::mat4 proj_{1.0f};
    glm::vec3 position_{0.0f};
};
} // namespace xel::graphics
