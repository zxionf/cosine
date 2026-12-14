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

    desc.bindings = camera_and_texture_bindings();
    // 与 3D 实体面、无限网格共用同一份描述符集布局
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(PushConstant);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();
    return desc;
}
} // namespace xel::backend::vulkan
