#pragma once

// ── 顶点：CPU 侧与 GPU 之间的纯数据契约 ───────────────────────────
//
// 这个头**故意不包含任何图形 API**。它在 UI 布局 / 绘制指令 / 排版链的最底层
// （`ui/node/node.hpp → graphics/drawable.hpp → vertex.hpp`），一旦这里 include
// `vulkan.hpp`，全部 UI 编译单元都要解析一份 1MB 的 GPU 头，而它们只是要
// `sizeof(Vertex)` 和一个 `uint32_t`。
//
// GPU 侧的 `vk::VertexInput*Description` 在 `backend/vulkan/vertex_layout.hpp`，
// 只被 renderer 使用。两边靠下面的 `static_assert(offsetof(...))` 对齐：
// 这里改字段顺序会在编译期失败，改 format 则由 `test_graphics_sdf` 兜住。

#define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>

namespace xel::graphics
{
// ── 图元种类 ──────────────────────────────────────────────────────
//
// kind 决定 fragment 怎么解释这个顶点（一个 pipeline 内分支，不切批）：
//   Sprite  普通纹理/色块/文字：color * texture(uv)
//   Rect    解析圆角矩形：uv 是局部坐标，half/radius 来自顶点
//   Ring    解析圆角环：额外用 thickness 与外框求交
//   Atlas   MTSDF 图集图标：uv 采样图集，extra = (px_range, outline_px)
enum class VertexKind : std::uint32_t
{
    Sprite = 0,
    Rect = 1,
    Ring = 2,
    Atlas = 3,
};

struct Vertex
{
    glm::vec2 pos;
    glm::vec4 color;
    glm::vec2 uv;
    // 解析形状参数：half = 未含圆角的外半尺寸；extra = (radius, thickness)。
    // kind == Sprite/Atlas 时全 0（Atlas 用 extra.x 传 px_range）。
    glm::vec2 half{0.0f, 0.0f};
    glm::vec2 extra{0.0f, 0.0f};
    std::uint32_t kind = 0;
};

// 顶点布局是 GPU 契约的一部分：52 字节 / align 4（glm 的 vec4 在未定义
// GLM_FORCE_ALIGNED_GENTYPES 时不强制 16 字节对齐，所以没有尾部 padding）。
// 对应的 attribute 描述见 backend/vulkan/vertex_layout.hpp。
static_assert(sizeof(Vertex) == 52, "Vertex layout is part of the GPU contract");
static_assert(offsetof(Vertex, color) == 8, "color offset must match shader location 1");
static_assert(offsetof(Vertex, uv) == 24, "uv offset must match shader location 2");
static_assert(offsetof(Vertex, half) == 32, "half offset must match shader location 3");
static_assert(offsetof(Vertex, extra) == 40, "extra offset must match shader location 4");
static_assert(offsetof(Vertex, kind) == 48, "kind offset must match shader location 5");
} // namespace xel::graphics
