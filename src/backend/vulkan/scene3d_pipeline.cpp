#include "scene3d_pipeline.hpp"

#include "vertex_layout.hpp"

#include "graphics/mesh.hpp"
#include "graphics/scene3d.hpp"

namespace xel::backend::vulkan
{
PipelineDesc scene3d_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/scene3d.slang.spv";
    desc.vertex_entry = "vertMain";
    desc.fragment_entry = "fragMain";

    desc.vertices.stride = sizeof(graphics::MeshVertex);
    for (const auto& attribute : mesh_vertex_attribute_descriptions()) {
        desc.vertices.attributes.push_back({
            .location = attribute.location,
            .offset = attribute.offset,
            .format = attribute.format
        });
    }

    desc.bindings = {
        {.binding = 0, .type = vk::DescriptorType::eUniformBuffer,
         .stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment},
        {.binding = 1, .type = vk::DescriptorType::eCombinedImageSampler,
         .stages = vk::ShaderStageFlagBits::eFragment},
    };

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::ScenePush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    desc.cull_mode = vk::CullModeFlagBits::eBack;
    // Camera 的投影矩阵翻了 Y（Vulkan NDC 是 Y 向下）翻转会反转屏幕绕序
    desc.front_face = vk::FrontFace::eCounterClockwise;

    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = vk::CompareOp::eLessOrEqual;
    return desc;
}

PipelineDesc scene3d_line_pipeline_desc(float line_width)
{
    PipelineDesc desc = scene3d_pipeline_desc();
    desc.topology = vk::PrimitiveTopology::eLineList;
    desc.line_width = line_width;
    desc.cull_mode = vk::CullModeFlagBits::eNone;
    desc.depth_test = true;
    desc.depth_write = false;
    // 棱与面共面 抬一个深度偏移避免 z-fighting
    desc.depth_bias_enable = true;
    desc.depth_bias_constant = -1.0f;
    desc.depth_bias_slope = -1.0f;
    return desc;
}
} // namespace xel::backend::vulkan
