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

    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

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

PipelineDesc grid_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/grid.slang.spv";
    desc.vertex_entry = "vertMain";
    desc.fragment_entry = "fragMain";

    // 复用 MeshVertex 布局（只用到 pos）
    desc.vertices.stride = sizeof(graphics::MeshVertex);
    for (const auto& attribute : mesh_vertex_attribute_descriptions()) {
        desc.vertices.attributes.push_back({
            .location = attribute.location,
            .offset = attribute.offset,
            .format = attribute.format
        });
    }

    // 读相机 UBO 的 viewProj；与 UI/实体面共用描述符集布局
    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::GridPush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    // 相机可能在地面下方 所以不剔面；写深度的目的是让实体面正确遮挡网格
    desc.cull_mode = vk::CullModeFlagBits::eNone;
    desc.depth_test = true;
    desc.depth_write = true;
    desc.depth_compare = vk::CompareOp::eLessOrEqual;
    return desc;
}
PipelineDesc noise_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/noise.slang.spv";
    desc.vertex_entry = "vertMain";
    desc.fragment_entry = "fragMain";

    // 复用 MeshVertex 布局（只用到 pos）
    desc.vertices.stride = sizeof(graphics::MeshVertex);
    for (const auto& attribute : mesh_vertex_attribute_descriptions()) {
        desc.vertices.attributes.push_back({
            .location = attribute.location,
            .offset = attribute.offset,
            .format = attribute.format
        });
    }

    // 不用相机 UBO 但布局还是共用一份（ui.slang 也不读 camera）
    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::NoisePush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    desc.cull_mode = vk::CullModeFlagBits::eNone;
    // 2D 覆盖：不测深度也不写深度（屏幕空间 quad 没有有意义的深度）
    desc.depth_test = false;
    desc.depth_write = false;
    return desc;
}

PipelineDesc raytrace_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/raytrace.slang.spv";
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

    // 读相机 UBO 的 lightDir（方向光源）；与 UI 共用描述符布局
    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::RaytracePush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    desc.cull_mode = vk::CullModeFlagBits::eNone;
    desc.depth_test = false;
    desc.depth_write = false;
    return desc;
}

PipelineDesc raytrace_composite_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/raytrace_composite.slang.spv";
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

    // 采样 binding 2 的累积纹理
    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::RaytracePush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    desc.cull_mode = vk::CullModeFlagBits::eNone;
    desc.depth_test = false;
    desc.depth_write = false;
    return desc;
}

PipelineDesc light2d_pipeline_desc()
{
    PipelineDesc desc;
    desc.shader = "shaders/light2d.slang.spv";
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

    desc.bindings = camera_and_texture_bindings();
    desc.set_layout_key = "camera_texture";

    desc.push_stages = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;
    desc.push_size = sizeof(graphics::Light2DPush);
    desc.topology = vk::PrimitiveTopology::eTriangleList;
    desc.blend = premultiplied_alpha_blend();

    desc.cull_mode = vk::CullModeFlagBits::eNone;
    desc.depth_test = false;
    desc.depth_write = false;
    return desc;
}
} // namespace xel::backend::vulkan
