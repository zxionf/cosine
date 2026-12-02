#pragma once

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
};

// 预乘 alpha：源色已乘 alpha，rgb 与 a 都按 One / OneMinusSrcAlpha 混合。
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

// 一份管线规格：着色器（路径 + 入口）、顶点布局、描述符绑定、推送常量、固定功能状态。
// PipelineCache 只认这些字段，不认识 UI / 图元 / 字体；换着色器只换这份描述。
struct PipelineDesc
{
    std::string shader; // 相对 assets 的 SPIR-V 路径
    std::string vertex_entry = "vertMain";
    std::string fragment_entry = "fragMain";
    VertexLayout vertices;
    std::vector<DescriptorBinding> bindings;
    vk::ShaderStageFlags push_stages{};
    uint32_t push_size = 0;
    vk::PrimitiveTopology topology = vk::PrimitiveTopology::eTriangleList;
    vk::PipelineColorBlendAttachmentState blend = premultiplied_alpha_blend();
};
} // namespace xel::backend::vulkan
