#include "ui_pipeline.hpp"

#include "vertex_layout.hpp"

#include <cstddef>

namespace xel::backend::vulkan
{
PipelineDesc ui_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/ui.slang.spv";
    desc.vertex_entry = "vertMain";
    desc.fragment_entry = "fragMain";

    const auto binding = vertex_binding_description();
    desc.vertices.stride = binding.stride;
    for (const auto& attribute : vertex_attribute_descriptions()) {
        desc.vertices.attributes.push_back({
            .location = attribute.location,
            .offset = attribute.offset,
            .format = attribute.format
        });
    }

    desc.bindings = {
        {.binding = 0, .type = vk::DescriptorType::eUniformBuffer,
         .stages = vk::ShaderStageFlagBits::eVertex},
        {.binding = 1, .type = vk::DescriptorType::eCombinedImageSampler,
         .stages = vk::ShaderStageFlagBits::eFragment},
    };

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(PushConstant);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();
    return desc;
}
} // namespace xel::backend::vulkan
