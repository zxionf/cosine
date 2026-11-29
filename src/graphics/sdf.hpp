#pragma once

#include "drawable.hpp"

#include <algorithm>

namespace xel::graphics
{
// ── 解析 SDF 图元（一个 quad，fragment 里算距离）────────────────────
//
// 提交约定（与 ui.slang 的 fragMain 一一对应）：
//   uv    局部坐标 = 顶点相对矩形中心的偏移（单位：逻辑像素）
//   half  未含圆角的外半尺寸
//   extra (radius, thickness)
//   kind  VertexKind::Rect / VertexKind::Ring
//
// 顶点只写 4 个，抗锯齿在 fragment 里按 fwidth 收成 1 物理像素，
// 因此不需要 fringe、不需要按 DPI 重新细分，也不需要纹理。
inline void append_sdf_rect(DrawList& list, glm::vec4 rect_in, float radius, glm::vec4 color)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;
    // 四条边先对齐物理像素网格：否则边缘像素覆盖率不足 1，
    // 下层内容会从这一列漏出来（叠加面板上的亮边）。
    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    list.set_texture(TextureSlot::White); // 纯色：不采样纹理，与 Rectangle 同槽以合批

    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Rect);
    const glm::vec2 corners[4] = {
        {-half.x, -half.y},
        { half.x, -half.y},
        { half.x,  half.y},
        {-half.x,  half.y},
    };
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(center + corner, color, corner, half, {r, 0.0f}, kind);
    }
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}

// 圆角环：外框 rect + 外圆角 radius，厚度 thickness 向内收。
inline void append_sdf_ring(DrawList& list, glm::vec4 rect_in, float radius, float thickness,
                            glm::vec4 color)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;
    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    const float t = std::clamp(thickness, 0.0f, std::min(half.x, half.y));
    if (t <= 0.0f) return;
    list.set_texture(TextureSlot::White); // 同 append_sdf_rect：纯色，走白纹理槽

    const glm::vec2 center{rect.x + half.x, rect.y + half.y};
    const float r = std::clamp(radius, 0.0f, std::min(half.x, half.y));

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Ring);
    const glm::vec2 corners[4] = {
        {-half.x, -half.y},
        { half.x, -half.y},
        { half.x,  half.y},
        {-half.x,  half.y},
    };
    for (const glm::vec2& corner : corners) {
        batch.add_vertex(center + corner, color, corner, half, {r, t}, kind);
    }
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}
// ── MTSDF 图集图标 ────────────────────────────────────────────────
//
// uv 来自 SdfAtlas::icon_uv（整张图集里的一个 cell），slot 是图片槽下标
// （0 基，后端把它映射成纹理槽 2+index）。
//
// fragment 里用 median(RGB) 重建填充距离、A 通道（真 SDF）做外扩：
//   outline_px = 0 → 只画图标本体；
//   outline_px > 0 → 形状向外扩 N 像素（做描边/加粗）。
// 双色描边就调两次：先描边色 + outline_px，再填充色 + 0。
//
// 建议 SDF 图集占最后一个图片槽（kMaxImageSlots-1），避免与业务图片抢号。
inline void append_sdf_icon(DrawList& list, int image_slot_index, glm::vec4 uv, glm::vec4 rect_in,
                            glm::vec4 color, float px_range = 0.0f, float outline_px = 0.0f)
{
    if (rect_in.z <= 0.0f || rect_in.w <= 0.0f || color.a <= 0.0f) return;
    if (image_slot_index < 0 || image_slot_index >= static_cast<int>(kMaxImageSlots)) return;
    const glm::vec4 rect = list.snap_rect(rect_in);
    if (rect.z <= 0.0f || rect.w <= 0.0f) return;
    list.set_texture_slot(image_slot(static_cast<uint32_t>(image_slot_index)));

    auto& batch = list.batch();
    const auto base = static_cast<uint32_t>(batch.vertices.size());
    const auto kind = static_cast<uint32_t>(VertexKind::Atlas);
    const glm::vec2 half{rect.z * 0.5f, rect.w * 0.5f};
    // extra = (px_range, outline_px)：shader 用前者把 A 通道换成像素距离。
    const glm::vec2 sdf_extra{px_range, std::max(outline_px, 0.0f)};

    // uv 四角与屏幕四角一一对应（左上、右上、右下、左下）。
    batch.add_vertex({rect.x, rect.y}, color, {uv.x, uv.y}, half, sdf_extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y}, color, {uv.z, uv.y}, half, sdf_extra, kind);
    batch.add_vertex({rect.x + rect.z, rect.y + rect.w}, color, {uv.z, uv.w}, half, sdf_extra, kind);
    batch.add_vertex({rect.x, rect.y + rect.w}, color, {uv.x, uv.w}, half, sdf_extra, kind);
    batch.indices.insert(batch.indices.end(), {
        base, base + 1, base + 2,
        base + 2, base + 3, base
    });
}
} // namespace xel::graphics
