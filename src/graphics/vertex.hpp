#pragma once

// #define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>

namespace xel::graphics
{
// 预乘 alpha：管线按 One / OneMinusSrcAlpha 混合 顶点色必须先乘 alpha
inline glm::vec4 premultiply_color(glm::vec4 color)
{
    return {color.r * color.a, color.g * color.a, color.b * color.a, color.a};
}
enum class VertexKind : std::uint32_t
{
    Sprite = 0,
    Rect = 1,
    Ring = 2,
    Atlas = 3,
    Capsule = 4,
    Ellipse = 5,
    Arc = 6,
    Triangle = 7,
};

// 高位标记：同一几何类型走 Crisp 二值覆盖而非 Smooth SDF AA
inline constexpr std::uint32_t kVertexKindCrispBit = 0x100u;
inline constexpr std::uint32_t crisp_kind(VertexKind base)
{
    return static_cast<std::uint32_t>(base) | kVertexKindCrispBit;
}

struct Vertex
{
    glm::vec2 pos;
    glm::vec4 color;
    glm::vec2 uv;
    // 解析形状参数：half = 未含圆角的外半尺寸；extra = (radius, thickness)
    // kind == Sprite/Atlas 时全 0 (Atlas 用 extra.x 传 px_range)
    glm::vec2 half{0.0f, 0.0f};
    glm::vec2 extra{0.0f, 0.0f};
    std::uint32_t kind = 0;
};

static_assert(sizeof(Vertex) == 52, "Vertex layout is part of the GPU contract");
static_assert(offsetof(Vertex, color) == 8, "color offset must match shader location 1");
static_assert(offsetof(Vertex, uv) == 24, "uv offset must match shader location 2");
static_assert(offsetof(Vertex, half) == 32, "half offset must match shader location 3");
static_assert(offsetof(Vertex, extra) == 40, "extra offset must match shader location 4");
static_assert(offsetof(Vertex, kind) == 48, "kind offset must match shader location 5");
} // namespace xel::graphics
