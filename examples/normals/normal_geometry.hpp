// 法线演示用的几何工具：硬边（面法线）副本 / 法线线段 / 贴图面板
#pragma once

#include "graphics/mesh.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>
#include <cstddef>

namespace xnormal
{
namespace gfx = xel::graphics;

// 同一位置的顶点按三角形拆开 法线取面法线（几何硬边） 用于对比平滑法线
inline gfx::Mesh make_flat_normals(const gfx::Mesh& mesh)
{
    gfx::Mesh flat;
    const std::size_t triangles = mesh.indices.size() / 3;
    if (triangles == 0) return flat;
    flat.vertices.reserve(triangles * 3);
    flat.indices.reserve(triangles * 3);

    for (std::size_t t = 0; t < triangles; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3 + 0];
        const std::uint32_t i1 = mesh.indices[t * 3 + 1];
        const std::uint32_t i2 = mesh.indices[t * 3 + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size()
            || i2 >= mesh.vertices.size()) {
            continue;
        }
        const gfx::MeshVertex& v0 = mesh.vertices[i0];
        const gfx::MeshVertex& v1 = mesh.vertices[i1];
        const gfx::MeshVertex& v2 = mesh.vertices[i2];
        glm::vec3 normal = glm::cross(v1.pos - v0.pos, v2.pos - v0.pos);
        const float length = glm::length(normal);
        normal = length > 1.0e-8f ? normal / length : glm::vec3(0.0f, 1.0f, 0.0f);

        const std::uint32_t base = static_cast<std::uint32_t>(flat.vertices.size());
        flat.vertices.push_back(gfx::MeshVertex{v0.pos, normal, v0.color, v0.uv});
        flat.vertices.push_back(gfx::MeshVertex{v1.pos, normal, v1.color, v1.uv});
        flat.vertices.push_back(gfx::MeshVertex{v2.pos, normal, v2.color, v2.uv});
        flat.indices.push_back(base);
        flat.indices.push_back(base + 1);
        flat.indices.push_back(base + 2);
    }
    return flat;
}

// 每个顶点的法线画成一条线段（line-list 网格）
inline gfx::Mesh make_normal_lines(const gfx::Mesh& mesh, float length, glm::vec4 color)
{
    gfx::Mesh lines;
    if (length <= 0.0f) return lines;
    lines.vertices.reserve(mesh.vertices.size() * 2);
    lines.indices.reserve(mesh.vertices.size() * 2);

    for (const gfx::MeshVertex& vertex : mesh.vertices) {
        const float len = glm::length(vertex.normal);
        const glm::vec3 normal =
            len > 1.0e-8f ? vertex.normal / len : glm::vec3(0.0f, 1.0f, 0.0f);
        const std::uint32_t base = static_cast<std::uint32_t>(lines.vertices.size());
        lines.vertices.push_back(gfx::MeshVertex{vertex.pos, normal, color, glm::vec2{0.0f, 0.0f}});
        lines.vertices.push_back(gfx::MeshVertex{vertex.pos + normal * length, normal, color,
                                                 glm::vec2{0.0f, 0.0f}});
        lines.indices.push_back(base);
        lines.indices.push_back(base + 1);
    }
    return lines;
}

// 每个三角形的面法线（从三角形重心出发）画成线段
inline gfx::Mesh make_face_normal_lines(const gfx::Mesh& mesh, float length, glm::vec4 color)
{
    gfx::Mesh lines;
    if (length <= 0.0f) return lines;
    const std::size_t triangles = mesh.indices.size() / 3;
    lines.vertices.reserve(triangles * 2);
    lines.indices.reserve(triangles * 2);

   
    for (std::size_t t = 0; t < triangles; ++t) {
        const std::uint32_t i0 = mesh.indices[t * 3 + 0];
        const std::uint32_t i1 = mesh.indices[t * 3 + 1];
        const std::uint32_t i2 = mesh.indices[t * 3 + 2];
        if (i0 >= mesh.vertices.size() || i1 >= mesh.vertices.size()
            || i2 >= mesh.vertices.size()) {
            continue;
        }
        const glm::vec3 p0 = mesh.vertices[i0].pos;
        const glm::vec3 p1 = mesh.vertices[i1].pos;
        const glm::vec3 p2 = mesh.vertices[i2].pos;
        const glm::vec3 center = (p0 + p1 + p2) / 3.0f;
        glm::vec3 normal = glm::cross(p1 - p0, p2 - p0);
        const float len = glm::length(normal);
        normal = len > 1.0e-8f ? normal / len : glm::vec3(0.0f, 1.0f, 0.0f);
        const std::uint32_t base = static_cast<std::uint32_t>(lines.vertices.size());
        lines.vertices.push_back(gfx::MeshVertex{center, normal, color, glm::vec2{0.0f, 0.0f}});
        lines.vertices.push_back(gfx::MeshVertex{center + normal * length, normal, color,
                                                 glm::vec2{0.0f, 0.0f}});
        lines.indices.push_back(base);
        lines.indices.push_back(base + 1);
    }
    return lines;
}

// 面向 +Z 的矩形面板（法线 (0,0,1)） uv 按 tiles 平铺 给法线贴图用
inline gfx::Mesh make_uv_panel(glm::vec2 half_size, glm::vec2 tiles)
{
    gfx::Mesh mesh;
    const glm::vec3 normal{0.0f, 0.0f, 1.0f};
    const glm::vec4 white{1.0f, 1.0f, 1.0f, 1.0f};
    const float hx = half_size.x;
    const float hy = half_size.y;
    const float ux = tiles.x;
    const float uy = tiles.y;
    mesh.vertices = {
        gfx::MeshVertex{{-hx, -hy, 0.0f}, normal, white, {0.0f, uy}},
        gfx::MeshVertex{{hx, -hy, 0.0f}, normal, white, {ux, uy}},
        gfx::MeshVertex{{hx, hy, 0.0f}, normal, white, {ux, 0.0f}},
        gfx::MeshVertex{{-hx, hy, 0.0f}, normal, white, {0.0f, 0.0f}},
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}
} // namespace xnormal
