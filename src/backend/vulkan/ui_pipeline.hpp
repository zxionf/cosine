#pragma once

#include "pipeline_desc.hpp"

#include <glm/glm.hpp>

namespace xel::backend::vulkan
{
// 与 src/shaders/ui.slang 的 PushConstants 逐字段对齐
struct PushConstant
{
    glm::vec2 scale;
    glm::vec2 translate;
    float time;
    // 1 / pixel_scale：物理像素 → 逻辑像素 只用于 fwidth 退化时的 AA 兜底宽度
    float inv_pixel_scale;
    // 纹理槽序号（不是句柄）：着色器用它索引 textures[] 数组
    uint32_t texture_index;
};

// ui.slang 的管线规格：着色器路径 / 入口、顶点布局、UBO + 采样器绑定、推送常量、预乘混合
// 换一套着色器就再写一份这样的描述 缓存本身不需要改
PipelineDesc ui_pipeline_desc();
} // namespace xel::backend::vulkan
