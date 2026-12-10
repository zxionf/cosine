#pragma once

#include "graphics/vertex.hpp"
#include "graphics/mesh.hpp"

#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan.hpp>

#include <array>

namespace xel::backend::vulkan
{
inline vk::VertexInputBindingDescription vertex_binding_description()
{
    return {
        .binding = 0,
        .stride = sizeof(graphics::Vertex),
        .inputRate = vk::VertexInputRate::eVertex
    };
}

// attribute location 的顺序必须与 `src/shaders/ui.slang` 的 `VSInput` 字段一致：
//   0 pos   1 color   2 uv   3 half   4 extra   5 kind
inline std::array<vk::VertexInputAttributeDescription, 6> vertex_attribute_descriptions()
{
    using V = graphics::Vertex;
    return {{
        {.location = 0, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(V, pos)},
        {.location = 1, .binding = 0, .format = vk::Format::eR32G32B32A32Sfloat, .offset = offsetof(V, color)},
        {.location = 2, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(V, uv)},
        {.location = 3, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(V, half)},
        {.location = 4, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(V, extra)},
        {.location = 5, .binding = 0, .format = vk::Format::eR32Uint, .offset = offsetof(V, kind)}
    }};
}

// 3D 网格顶点：位置 / 法线 / 颜色 / uv
// attribute location 的顺序必须与 `src/shaders/scene3d.slang` 的 `VSInput` 字段一致
inline std::array<vk::VertexInputAttributeDescription, 4> mesh_vertex_attribute_descriptions()
{
    using V = graphics::MeshVertex;
    return {{
        {.location = 0, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(V, pos)},
        {.location = 1, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(V, normal)},
        {.location = 2, .binding = 0, .format = vk::Format::eR32G32B32A32Sfloat, .offset = offsetof(V, color)},
        {.location = 3, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(V, uv)}
    }};
}
} // namespace xel::backend::vulkan
