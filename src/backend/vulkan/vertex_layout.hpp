#pragma once

// ── 顶点布局的 GPU 侧描述 ─────────────────────────────────────────
//
// `graphics::Vertex` 是纯 CPU 侧契约（`src/graphics/vertex.hpp`）：只有字段和
// `offsetof` 断言，不包含任何图形 API 头。这样 UI / 布局 / 排版这些纯 CPU 代码
// 不必为了 `sizeof(Vertex)` 去解析一份 1MB 的 `vulkan.hpp`。
//
// GPU 需要的 `vk::VertexInput*Description` 放在这里，只被 renderer 使用。
// 两边的对应关系由 `graphics::Vertex` 里的 `static_assert(offsetof(...))` 保证：
// 改字段顺序会让那边编译失败，改 format 会让 `test_graphics_sdf` 的布局断言失败。

#include "graphics/vertex.hpp"

#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan.hpp>

#include <array>

namespace xel::backend::vulkan
{
// 单一 binding（binding = 0）、逐顶点输入。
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
} // namespace xel::backend::vulkan
