#pragma once

#include "graphics/mesh.hpp"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <cstddef>
#include <utility>

// 程序化几何：示例自己造网格 不污染 graphics/
//
// 后端没有网格文件加载 所以所有形状都靠闭式公式生成。
// 绕序统一为「从外侧看逆时针」——3D 管线配的是 front_face = eCounterClockwise。
namespace xscene
{
namespace gfx = xel::graphics;

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

// sRGB 直觉值 → 线性（顶点色按线性参与混合 与 2D 主题同一口径）
inline glm::vec4 srgb_linear(glm::vec4 color)
{
    const auto to_linear = [](float channel) {
        return channel <= 0.04045f ? channel / 12.92f
                                   : std::pow((channel + 0.055f) / 1.055f, 2.4f);
    };
    return {to_linear(color.r), to_linear(color.g), to_linear(color.b), color.a};
}

namespace detail
{
struct ProfilePoint
{
    float radial = 0.0f;        // 到 Y 轴的距离
    float y = 0.0f;
    float normal_radial = 0.0f;
    float normal_y = 1.0f;
};

inline std::uint32_t push_vertex(gfx::Mesh& mesh, glm::vec3 pos, glm::vec3 normal, glm::vec4 color,
                                 glm::vec2 uv)
{
    mesh.vertices.push_back(gfx::MeshVertex{
        .pos = pos, .normal = normal, .color = color, .uv = uv});
    return static_cast<std::uint32_t>(mesh.vertices.size() - 1);
}

// 绕 Y 轴回转：profile 从「上到下」排列 段数决定圆周平滑度
inline gfx::Mesh revolve(const std::vector<ProfilePoint>& profile, int segments, glm::vec4 color)
{
    gfx::Mesh mesh;
    const int rows = static_cast<int>(profile.size());
    const int cols = segments + 1;
    mesh.vertices.reserve(static_cast<std::size_t>(rows) * cols);

    for (int i = 0; i < rows; ++i) {
        const ProfilePoint& point = profile[static_cast<std::size_t>(i)];
        const float v = static_cast<float>(i) / static_cast<float>(std::max(1, rows - 1));
        for (int j = 0; j < cols; ++j) {
            const float u = static_cast<float>(j) / static_cast<float>(segments);
            const float lon = u * kTwoPi;
            const glm::vec3 radial{std::cos(lon), 0.0f, std::sin(lon)};
            const glm::vec3 pos = radial * point.radial + glm::vec3(0.0f, point.y, 0.0f);
            const glm::vec3 normal =
                radial * point.normal_radial + glm::vec3(0.0f, point.normal_y, 0.0f);
            push_vertex(mesh, pos, glm::normalize(normal), color, {u, v});
        }
    }

    for (int i = 0; i + 1 < rows; ++i) {
        // 列方向用 cols 做上界：最后一列是经线缝的重复顶点 必须用上才能闭合
        for (int j = 0; j + 1 < cols; ++j) {
            const std::uint32_t a = static_cast<std::uint32_t>(i * cols + j);
            const std::uint32_t b = static_cast<std::uint32_t>((i + 1) * cols + j);
            mesh.indices.insert(mesh.indices.end(),
                                {a, a + 1, b + 1, a, b + 1, b});
        }
    }
    return mesh;
}

// p0..p3 从外侧看逆时针
inline void add_quad(gfx::Mesh& mesh, glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3,
                     glm::vec3 normal, glm::vec4 color)
{
    const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
    push_vertex(mesh, p0, normal, color, {0.0f, 0.0f});
    push_vertex(mesh, p1, normal, color, {1.0f, 0.0f});
    push_vertex(mesh, p2, normal, color, {1.0f, 1.0f});
    push_vertex(mesh, p3, normal, color, {0.0f, 1.0f});
    mesh.indices.insert(mesh.indices.end(),
                        {base, base + 1, base + 2, base, base + 2, base + 3});
}
} // namespace detail

// UV 球：经线 segments 段 纬线 rings 段
inline gfx::Mesh make_sphere(float radius, int segments, int rings, glm::vec4 color)
{
    std::vector<detail::ProfilePoint> profile;
    profile.reserve(static_cast<std::size_t>(rings) + 1);
    for (int i = 0; i <= rings; ++i) {
        const float lat = kPi * static_cast<float>(i) / static_cast<float>(rings);
        profile.push_back({radius * std::sin(lat), radius * std::cos(lat), std::sin(lat),
                           std::cos(lat)});
    }
    return detail::revolve(profile, segments, color);
}

// 环面：major_radius 是环心半径 minor_radius 是管半径
inline gfx::Mesh make_torus(float major_radius, float minor_radius, int major_segments,
                            int minor_segments, glm::vec4 color)
{
    gfx::Mesh mesh;
    const int rows = minor_segments + 1;
    const int cols = major_segments + 1;
    for (int i = 0; i < rows; ++i) {
        const float v = static_cast<float>(i) / static_cast<float>(minor_segments);
        const float minor = v * kTwoPi;
        const float cos_minor = std::cos(minor);
        const float sin_minor = std::sin(minor);
        for (int j = 0; j < cols; ++j) {
            const float u = static_cast<float>(j) / static_cast<float>(major_segments);
            const float major = u * kTwoPi;
            const float cos_major = std::cos(major);
            const float sin_major = std::sin(major);
            const float ring = major_radius + minor_radius * cos_minor;
            const glm::vec3 pos{ring * cos_major, minor_radius * sin_minor, ring * sin_major};
            const glm::vec3 normal{cos_minor * cos_major, sin_minor, cos_minor * sin_major};
            detail::push_vertex(mesh, pos, normal, color, {u, v});
        }
    }
    for (int i = 0; i < minor_segments; ++i) {
        for (int j = 0; j < major_segments; ++j) {
            const std::uint32_t a = static_cast<std::uint32_t>(i * cols + j);
            const std::uint32_t b = static_cast<std::uint32_t>((i + 1) * cols + j);
            // 环面的「行列」方向与回转体相反 绕序要反过来才是从外侧看逆时针
            mesh.indices.insert(mesh.indices.end(), {a, b + 1, a + 1, a, b, b + 1});
        }
    }
    return mesh;
}

// 胶囊：中间圆柱 + 两个半球 总高 = height + 2 * radius
inline gfx::Mesh make_capsule(float radius, float height, int segments, int rings, glm::vec4 color)
{
    const int cap = std::max(2, rings);
    const float half = height * 0.5f;
    std::vector<detail::ProfilePoint> profile;
    profile.reserve(static_cast<std::size_t>(cap) * 2 + 2);

    // 上半球：t 从 0（北极）到 pi/2（赤道）
    for (int i = 0; i <= cap; ++i) {
        const float t = (kPi * 0.5f) * static_cast<float>(i) / static_cast<float>(cap);
        profile.push_back({radius * std::sin(t), half + radius * std::cos(t), std::sin(t),
                           std::cos(t)});
    }
    // 下半球：t 从 pi/2（赤道）到 0（南极）中间那段就是圆柱壁
    for (int i = 0; i <= cap; ++i) {
        const float t = (kPi * 0.5f) * static_cast<float>(cap - i) / static_cast<float>(cap);
        profile.push_back({radius * std::sin(t), -half - radius * std::cos(t), std::sin(t),
                           -std::cos(t)});
    }
    return detail::revolve(profile, segments, color);
}

// 地面网格线：y = 0 平面 中心在原点
inline gfx::Mesh make_grid_lines(float extent, float step, glm::vec4 color)
{
    gfx::Mesh mesh;
    const int half = std::max(1, static_cast<int>(std::lround(extent / step)));
    const float size = static_cast<float>(half) * step;
    const glm::vec3 normal{0.0f, 1.0f, 0.0f};
    for (int i = -half; i <= half; ++i) {
        const float offset = static_cast<float>(i) * step;
        const bool axis = (i == 0);
        const glm::vec4 tint = axis ? color : color * glm::vec4(1.0f, 1.0f, 1.0f, 0.55f);
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        detail::push_vertex(mesh, {-size, 0.0f, offset}, normal, tint, {0.0f, 0.0f});
        detail::push_vertex(mesh, {size, 0.0f, offset}, normal, tint, {1.0f, 0.0f});
        detail::push_vertex(mesh, {offset, 0.0f, -size}, normal, tint, {0.0f, 0.0f});
        detail::push_vertex(mesh, {offset, 0.0f, size}, normal, tint, {1.0f, 0.0f});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base + 3});
    }
    return mesh;
}

// 从任意三角网格抽取线框：按位置去重后收集所有不重复的边
// 球形/环面/胶囊都是闭合体 每条边被两个三角形共用 所以按集合去重即可
inline gfx::Mesh make_edges(const gfx::Mesh& mesh, glm::vec4 color)
{
    gfx::Mesh edges;
    if (mesh.indices.size() < 3) return edges;

    // 位置量化到 1e-4 再哈希 避免浮点误差把同一个顶点拆成两份
    constexpr float kQuantize = 10000.0f;
    struct Key
    {
        long x = 0;
        long y = 0;
        long z = 0;
        bool operator==(const Key& other) const
        {
            return x == other.x && y == other.y && z == other.z;
        }
    };
    struct KeyHash
    {
        std::size_t operator()(const Key& k) const
        {
            std::size_t h = static_cast<std::size_t>(k.x) * 73856093u;
            h ^= static_cast<std::size_t>(k.y) * 19349663u;
            h ^= static_cast<std::size_t>(k.z) * 83492791u;
            return h;
        }
    };

    std::unordered_map<Key, std::uint32_t, KeyHash> by_position;
    std::vector<std::uint32_t> remap(mesh.vertices.size(), gfx::kInvalidMesh);
    std::unordered_set<std::uint64_t> seen;

    const auto vertex_id = [&](std::uint32_t source) -> std::uint32_t {
        if (remap[source] != gfx::kInvalidMesh) return remap[source];
        const glm::vec3& p = mesh.vertices[source].pos;
        const Key key{static_cast<long>(std::lround(p.x * kQuantize)),
                      static_cast<long>(std::lround(p.y * kQuantize)),
                      static_cast<long>(std::lround(p.z * kQuantize))};
        const auto [it, inserted] =
            by_position.try_emplace(key, static_cast<std::uint32_t>(edges.vertices.size()));
        if (inserted) {
            edges.vertices.push_back(gfx::MeshVertex{
                .pos = p, .normal = {0.0f, 1.0f, 0.0f}, .color = color, .uv = glm::vec2(0.0f)});
        }
        remap[source] = it->second;
        return it->second;
    };

    for (std::size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
        const std::uint32_t ids[3] = {vertex_id(mesh.indices[t + 0]),
                                      vertex_id(mesh.indices[t + 1]),
                                      vertex_id(mesh.indices[t + 2])};
        for (int k = 0; k < 3; ++k) {
            std::uint32_t a = ids[k];
            std::uint32_t b = ids[(k + 1) % 3];
            if (a == b) continue;
            if (a > b) std::swap(a, b);
            const std::uint64_t key = (static_cast<std::uint64_t>(a) << 32) | b;
            if (!seen.insert(key).second) continue;
            edges.indices.insert(edges.indices.end(), {a, b});
        }
    }
    return edges;
}

// 体素地形的单列高度（整数值 单位是格）
// 哈希值噪声 + 两倍频 结果量化成整数 才能出方块轮廓
inline float hash_grid(int x, int z, std::uint32_t seed)
{
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(z) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
}

inline float value_noise(float x, float z, std::uint32_t seed)
{
    const int x0 = static_cast<int>(std::floor(x));
    const int z0 = static_cast<int>(std::floor(z));
    const float tx = x - static_cast<float>(x0);
    const float tz = z - static_cast<float>(z0);
    const float sx = tx * tx * (3.0f - 2.0f * tx);
    const float sz = tz * tz * (3.0f - 2.0f * tz);
    const float n00 = hash_grid(x0, z0, seed);
    const float n10 = hash_grid(x0 + 1, z0, seed);
    const float n01 = hash_grid(x0, z0 + 1, seed);
    const float n11 = hash_grid(x0 + 1, z0 + 1, seed);
    const float top = n00 + (n10 - n00) * sx;
    const float bottom = n01 + (n11 - n01) * sx;
    return top + (bottom - top) * sz;
}

// 返回 width * depth 个整格高度（下标 = z * width + x）
inline std::vector<float> make_heightmap(int width, int depth, int max_height,
                                        std::uint32_t seed = 1337u)
{
    std::vector<float> heights(static_cast<std::size_t>(width) * depth, 0.0f);
    for (int z = 0; z < depth; ++z) {
        for (int x = 0; x < width; ++x) {
            const float fx = static_cast<float>(x) * 0.12f;
            const float fz = static_cast<float>(z) * 0.12f;
            const float base = value_noise(fx, fz, seed);
            const float detail = value_noise(fx * 2.7f, fz * 2.7f, seed + 17u) * 0.35f;
            const float value = (base + detail) / 1.35f;
            // 边缘压平 让地形看起来是浮岛而不是整片贴死
            const float cx = (static_cast<float>(x) / static_cast<float>(width - 1)) * 2.0f - 1.0f;
            const float cz = (static_cast<float>(z) / static_cast<float>(depth - 1)) * 2.0f - 1.0f;
            const float falloff = std::max(0.0f, 1.0f - std::sqrt(cx * cx + cz * cz) * 1.15f);
            heights[static_cast<std::size_t>(z) * width + x] =
                std::floor(value * falloff * static_cast<float>(max_height));
        }
    }
    return heights;
}

// 体素地形：只生成暴露的顶面与侧面 顶点色按高度插值
// 合并成一个网格 因此只需要一次 draw call
inline gfx::Mesh make_voxel_terrain(const std::vector<float>& heights, int width, int depth,
                                    float cell, glm::vec4 low_color, glm::vec4 high_color)
{
    gfx::Mesh mesh;
    if (width <= 0 || depth <= 0) return mesh;
    if (heights.size() < static_cast<std::size_t>(width) * depth) return mesh;

    const float half_w = static_cast<float>(width - 1) * cell * 0.5f;
    const float half_d = static_cast<float>(depth - 1) * cell * 0.5f;
    const float half_cell = cell * 0.5f;

    float max_height = 1.0f;
    for (const float h : heights) max_height = std::max(max_height, h);

    const auto height_at = [&](int x, int z) -> float {
        if (x < 0 || z < 0 || x >= width || z >= depth) return 0.0f;
        return heights[static_cast<std::size_t>(z) * width + x];
    };

    for (int z = 0; z < depth; ++z) {
        for (int x = 0; x < width; ++x) {
            const float h = height_at(x, z);
            if (h <= 0.0f) continue;

            const float x0 = static_cast<float>(x) * cell - half_w - half_cell;
            const float x1 = x0 + cell;
            const float z0 = static_cast<float>(z) * cell - half_d - half_cell;
            const float z1 = z0 + cell;
            const float top = h * cell;
            // 平方让颜色往低处压：雪线集中到最高的几层 否则整体发白
            const float tp = h / max_height;
            const glm::vec4 color = glm::mix(low_color, high_color, tp * tp);

            // 顶面（法线 +Y）
            detail::add_quad(mesh, {x0, top, z0}, {x0, top, z1}, {x1, top, z1}, {x1, top, z0},
                             {0.0f, 1.0f, 0.0f}, color);

            // 四个侧面：邻列低多少就露多少
            const float north = height_at(x, z - 1);
            if (north < h) {
                const float yb = north * cell;
                detail::add_quad(mesh, {x1, yb, z0}, {x0, yb, z0}, {x0, top, z0}, {x1, top, z0},
                                 {0.0f, 0.0f, -1.0f}, color);
            }
            const float south = height_at(x, z + 1);
            if (south < h) {
                const float yb = south * cell;
                detail::add_quad(mesh, {x0, yb, z1}, {x1, yb, z1}, {x1, top, z1}, {x0, top, z1},
                                 {0.0f, 0.0f, 1.0f}, color);
            }
            const float west = height_at(x - 1, z);
            if (west < h) {
                const float yb = west * cell;
                detail::add_quad(mesh, {x0, yb, z0}, {x0, yb, z1}, {x0, top, z1}, {x0, top, z0},
                                 {-1.0f, 0.0f, 0.0f}, color);
            }
            const float east = height_at(x + 1, z);
            if (east < h) {
                const float yb = east * cell;
                detail::add_quad(mesh, {x1, yb, z1}, {x1, yb, z0}, {x1, top, z0}, {x1, top, z1},
                                 {1.0f, 0.0f, 0.0f}, color);
            }
        }
    }
    return mesh;
}
} // namespace xscene
