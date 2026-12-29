#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>
#include <cmath>

namespace xel::graphics
{
// 3D 网格顶点：与 2D 的 Vertex 完全独立
//
// 2D 的 Vertex 是 52 字节的 SDF 图元顶点（half/extra/kind 是解析形状参数）
// 3D 需要的是位置 + 法线 + 纹理坐标 混用会污染 2D 的 GPU 契约
struct MeshVertex
{
    glm::vec3 pos;
    glm::vec3 normal;
    glm::vec4 color;
    glm::vec2 uv;
};

static_assert(sizeof(MeshVertex) == 48, "MeshVertex layout is part of the GPU contract");
static_assert(offsetof(MeshVertex, normal) == 12, "normal offset must match shader location 1");
static_assert(offsetof(MeshVertex, color) == 24, "color offset must match shader location 2");
static_assert(offsetof(MeshVertex, uv) == 40, "uv offset must match shader location 3");

// 网格句柄的无效值（由后端分配）
constexpr std::uint32_t kInvalidMesh = ~0u;

struct Mesh
{
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    bool empty() const { return vertices.empty() || indices.empty(); }
    std::uint32_t triangle_count() const
    {
        return static_cast<std::uint32_t>(indices.size() / 3);
    }

    // 索引越界在 GPU 上是未定义行为 在 CPU 上必须是硬错误
    // 索引越界在 GPU 上是未定义行为 在 CPU 上必须是硬错误
    // 拓扑（三角形 / 线段）由管线决定 所以这里不校验索引个数
    bool valid() const
    {
        if (empty()) return false;
        for (const std::uint32_t index : indices) {
            if (index >= vertices.size()) return false;
        }
        return true;
    }

    // 轴对齐包围盒；空网格返回零向量
    void bounds(glm::vec3& min, glm::vec3& max) const
    {
        if (vertices.empty()) {
            min = glm::vec3(0.0f);
            max = glm::vec3(0.0f);
            return;
        }
        min = glm::vec3(std::numeric_limits<float>::max());
        max = glm::vec3(-std::numeric_limits<float>::max());
        for (const auto& vertex : vertices) {
            min = glm::min(min, vertex.pos);
            max = glm::max(max, vertex.pos);
        }
    }
};

// 轴对齐长方体：每面独立顶点（24 顶点 / 36 索引）因而法线是硬边
//
// 绕序约定：从外侧看是逆时针（CCW）。Camera 的投影翻了 Y
// （GLM 的 NDC 是 Y 向上 Vulkan 是 Y 向下）翻转会反转屏幕上的绕序
// 所以 3D 管线要配 front_face = eCounterClockwise
inline Mesh make_box(glm::vec3 half_extents)
{
    const glm::vec3 h = glm::abs(half_extents);

    struct Face
    {
        glm::vec3 normal;
        glm::vec3 corner; // 从外侧看逆时针的第一个角 单位立方体坐标
        glm::vec3 tangent;
        glm::vec3 bitangent;
    };

    // 顶点 = corner + tangent * (2u) + bitangent * (2t)，u/t 取 0 或 1
    // 单位立方体的 corner 在 ±1 上 所以一条棱长为 2 不是 1
    // tangent × bitangent 指向法线外侧 才能保证 CCW
    const Face faces[6] = {
        {{0, 0, 1}, {-1, -1, 1}, {1, 0, 0}, {0, 1, 0}},   // +Z
        {{0, 0, -1}, {1, -1, -1}, {-1, 0, 0}, {0, 1, 0}}, // -Z
        {{1, 0, 0}, {1, -1, 1}, {0, 0, -1}, {0, 1, 0}},   // +X
        {{-1, 0, 0}, {-1, -1, -1}, {0, 0, 1}, {0, 1, 0}}, // -X
        {{0, 1, 0}, {-1, 1, 1}, {1, 0, 0}, {0, 0, -1}},   // +Y
        {{0, -1, 0}, {-1, -1, -1}, {1, 0, 0}, {0, 0, 1}}, // -Y
    };

    Mesh mesh;
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);

    for (const Face& face : faces) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        for (int v = 0; v < 4; ++v) {
            const float u = (v == 1 || v == 2) ? 2.0f : 0.0f;
            const float t = (v >= 2) ? 2.0f : 0.0f;
            const glm::vec3 unit = face.corner + face.tangent * u + face.bitangent * t;
            mesh.vertices.push_back(MeshVertex{
                .pos = unit * h,
                .normal = face.normal,
                .color = glm::vec4(1.0f),
                .uv = glm::vec2(u * 0.5f, t * 0.5f),
            });
        }
        mesh.indices.insert(mesh.indices.end(),
                            {base + 0, base + 1, base + 2, base + 0, base + 2, base + 3});
    }
    return mesh;
}

// y = 0 平面上的一个大四边形：无限网格的载体
// 尺寸要远超渐隐距离 否则会看到四边形的边
// 绕序：从 +Y 往下看是逆时针
inline Mesh make_grid_plane(float half_extent)
{
    const float e = std::abs(half_extent);
    const glm::vec3 up{0.0f, 1.0f, 0.0f};
    Mesh mesh;
    mesh.vertices = {
        {.pos = {-e, 0.0f, -e}, .normal = up, .color = glm::vec4(1.0f), .uv = {0.0f, 0.0f}},
        {.pos = {-e, 0.0f, e}, .normal = up, .color = glm::vec4(1.0f), .uv = {0.0f, 1.0f}},
        {.pos = {e, 0.0f, e}, .normal = up, .color = glm::vec4(1.0f), .uv = {1.0f, 1.0f}},
        {.pos = {e, 0.0f, -e}, .normal = up, .color = glm::vec4(1.0f), .uv = {1.0f, 0.0f}},
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

// 屏幕空间单位 quad（xy 在 [-1,1]）：程序化噪声用
inline Mesh make_noise_quad()
{
    Mesh mesh;
    mesh.vertices = {
        {.pos = {-1.0f, -1.0f, 0.0f}, .normal = {0.0f, 0.0f, 1.0f}, .color = glm::vec4(1.0f), .uv = {0.0f, 1.0f}},
        {.pos = {-1.0f, 1.0f, 0.0f}, .normal = {0.0f, 0.0f, 1.0f}, .color = glm::vec4(1.0f), .uv = {0.0f, 0.0f}},
        {.pos = {1.0f, 1.0f, 0.0f}, .normal = {0.0f, 0.0f, 1.0f}, .color = glm::vec4(1.0f), .uv = {1.0f, 0.0f}},
        {.pos = {1.0f, -1.0f, 0.0f}, .normal = {0.0f, 0.0f, 1.0f}, .color = glm::vec4(1.0f), .uv = {1.0f, 1.0f}},
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

// 长方体的 12 条棱：8 个顶点 + 24 个索引，配 line-list 拓扑
inline Mesh make_box_edges(glm::vec3 half_extents)
{
    const glm::vec3 h = glm::abs(half_extents);
    Mesh mesh;
    mesh.vertices.reserve(8);
    for (int i = 0; i < 8; ++i) {
        const glm::vec3 unit{(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f,
                             (i & 4) ? 1.0f : -1.0f};
        mesh.vertices.push_back(MeshVertex{
            .pos = unit * h,
            .normal = {0.0f, 0.0f, 1.0f},
            .color = glm::vec4(1.0f),
            .uv = glm::vec2(0.0f),
        });
    }
    // 只差一个二进制位的两个角相连 → 正好 12 条棱
    for (int i = 0; i < 8; ++i) {
        for (int bit = 1; bit <= 4; bit <<= 1) {
            const int j = i ^ bit;
            if (j > i) {
                mesh.indices.push_back(static_cast<std::uint32_t>(i));
                mesh.indices.push_back(static_cast<std::uint32_t>(j));
            }
        }
    }
    return mesh;
}
} // namespace xel::graphics
