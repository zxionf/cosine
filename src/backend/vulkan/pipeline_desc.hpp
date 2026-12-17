#pragma once

#include "../../graphics/texture.hpp"

#define VULKAN_HPP_NO_STRUCT_CONSTRUCTORS
#include <vulkan/vulkan.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace xel::backend::vulkan
{
struct VertexAttribute
{
    uint32_t location = 0;
    uint32_t offset = 0;
    vk::Format format = vk::Format::eUndefined;
};

struct VertexLayout
{
    uint32_t stride = 0;
    std::vector<VertexAttribute> attributes;
};

struct DescriptorBinding
{
    uint32_t binding = 0;
    vk::DescriptorType type = vk::DescriptorType::eUniformBuffer;
    vk::ShaderStageFlags stages{};
    // >1 时是描述符数组（采样器数组）
    uint32_t count = 1;
};

// 相机 UBO（binding 0）+ 纹理槽数组（binding 1）+ 光追时间累积纹理（binding 2）
// 2D UI / 3D 实体面 / 无限网格 / 光追共用同一份布局 所以放在这里统一
// 纹理是数组而不是「一槽一个 set」：槽位数量不再受描述符集数量限制，
// 着色器用 push constant 里的槽序号动态索引
inline std::vector<DescriptorBinding> camera_and_texture_bindings()
{
    return {
        {.binding = 0, .type = vk::DescriptorType::eUniformBuffer,
         .stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment},
        {.binding = 1, .type = vk::DescriptorType::eCombinedImageSampler,
         .stages = vk::ShaderStageFlagBits::eFragment,
         .count = graphics::kMaxTextureSlots},
        {.binding = 2, .type = vk::DescriptorType::eCombinedImageSampler,
         .stages = vk::ShaderStageFlagBits::eFragment},
    };
}

// 预乘 alpha：源色已乘 alpha rgb 与 a 都按 One / OneMinusSrcAlpha 混合
inline vk::PipelineColorBlendAttachmentState premultiplied_alpha_blend()
{
    return {
        .blendEnable         = vk::True,
        .srcColorBlendFactor = vk::BlendFactor::eOne,
        .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .colorBlendOp        = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eOne,
        .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .alphaBlendOp        = vk::BlendOp::eAdd,
        .colorWriteMask      = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
    };
}

// 一份管线规格：着色器（路径 + 入口）、顶点布局、描述符绑定、推送常量、固定功能状态
// PipelineCache 只认这些字段 不认识 UI / 图元 / 字体；换着色器只换这份描述
struct PipelineDesc
{
    std::string shader; // 相对 assets 的 SPIR-V 路径
    std::string vertex_entry = "vertMain";
    std::string fragment_entry = "fragMain";
    // 非空时按该 key 共用 descriptor set layout（多套管线绑同一批描述符集）
    // 共用同一 key 的管线必须声明完全相同的 bindings 否则描述符集不兼容
    std::string set_layout_key;
    VertexLayout vertices;
    std::vector<DescriptorBinding> bindings;
    vk::ShaderStageFlags push_stages{};
    uint32_t push_size = 0;
    vk::PrimitiveTopology topology = vk::PrimitiveTopology::eTriangleList;
    vk::PipelineColorBlendAttachmentState blend = premultiplied_alpha_blend();
    // 线宽 >1 需要 wideLines 特性；不支持时驱动会把值钳到 1.0
    float line_width = 1.0f;

    // 光栅化与深度：2D UI 管线保持默认值（不剔面 不测深度）
    vk::CullModeFlags cull_mode = vk::CullModeFlagBits::eNone;
    vk::FrontFace     front_face = vk::FrontFace::eCounterClockwise;
    bool              depth_bias_enable = false;
    float             depth_bias_constant = 0.0f;
    float             depth_bias_slope = 0.0f;

    // 深度状态：是否需要由 depth_test 决定 但格式永远跟随渲染目标
    bool          depth_test = false;
    bool          depth_write = false;
    vk::CompareOp depth_compare = vk::CompareOp::eLessOrEqual;
};
} // namespace xel::backend::vulkan
