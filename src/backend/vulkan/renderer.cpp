#include "renderer.hpp"
#include "../../graphics/shapes/triangle.hpp"
#include "../../graphics/text/font_atlas_builder.hpp"
#include "../../graphics/shapes/rectangle.hpp"

#include <chrono>
#include <cstring>
#include <iostream>
#include <cmath>
#include <stdexcept>
#include <tuple>

#include <glm/gtc/matrix_transform.hpp>


namespace xel::backend::vulkan
{
Renderer::Renderer(VulkanContext& context, VulkanResources& resources, FontAtlasOwner& fonts,
                   PipelineCache& pipelines)
: context_{context}, resources_{resources}, fonts_{fonts}, pipelines_{pipelines}
{
    // 同 key 重复注册返回同一个 id：多窗口下只是再一次取回共享的规格
    ui_pipeline_ = pipelines_.add("ui", ui_pipeline_desc());
    scene3d_pipeline_ = pipelines_.add("scene3d", scene3d_pipeline_desc());
    scene3d_line_pipeline_ = pipelines_.add(
        "scene3d_lines", scene3d_line_pipeline_desc(context_.wide_lines() ? 2.0f : 1.0f));
    grid_pipeline_ = pipelines_.add("grid", grid_pipeline_desc());
    dynamic_sizes_ = fonts_.atlas().dynamic_sizes();

    create_command_pool();
    create_white_texture();
    create_dynamic_buffers();
    create_uniform_buffers();
    create_descriptor_pool();
    create_descriptor_sets();
    create_command_buffers();
}
Renderer::~Renderer()
{
    context_.graphics_queue().waitIdle();
}

void Renderer::create_command_pool()
{
    vk::CommandPoolCreateInfo poolInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        .queueFamilyIndex = context_.queue_index()
    };

    command_pool_ = vk::raii::CommandPool{context_.device(), poolInfo};
}

void Renderer::create_white_texture()
{
    uint8_t white_pixel[4] = {255, 255, 255, 255};
    vk::DeviceSize image_size = 4;

    auto [staging_buffer, staging_memory] = resources_.create_buffer(image_size, vk::BufferUsageFlagBits::eTransferSrc, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    memcpy(data, white_pixel, (size_t)image_size);
    staging_memory.unmapMemory();
    std::tie(white_image_, white_image_memory_) = resources_.create_image(1, 1, vk::Format::eR8G8B8A8Unorm, vk::ImageTiling::eOptimal, vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled, vk::MemoryPropertyFlagBits::eDeviceLocal);
    // upload
    vk::raii::CommandBuffer cmd = resources_.begin_single_time_commands();
    resources_.transition_image_layout(cmd, white_image_, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal);
    resources_.copy_buffer_to_image(cmd, staging_buffer, white_image_, 1, 1);
    resources_.transition_image_layout(cmd, white_image_, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(cmd));
    white_image_view_ = resources_.create_image_view(*white_image_, vk::Format::eR8G8B8A8Unorm);
}

bool Renderer::upload_texture(uint32_t image_index, uint32_t width, uint32_t height,
                              const unsigned char* rgba)
{
    if (!image_slots_.upload(image_index, width, height, rgba)) return false;
    update_image_slot_descriptors(image_index);
    return true;
}

void Renderer::clear_texture(uint32_t image_index)
{
    image_slots_.clear(image_index);
    update_image_slot_descriptors(image_index);
}

void Renderer::set_image_name(uint32_t image_index, std::string name)
{
    image_slots_.set_name(image_index, std::move(name));
}

Renderer::MeshId Renderer::create_mesh(const graphics::Mesh& mesh)
{
    if (!mesh.valid()) {
        throw std::invalid_argument("[Renderer] create_mesh needs a non-empty mesh with in-range indices");
    }

    const vk::DeviceSize vertex_bytes =
        static_cast<vk::DeviceSize>(mesh.vertices.size() * sizeof(graphics::MeshVertex));
    const vk::DeviceSize index_bytes =
        static_cast<vk::DeviceSize>(mesh.indices.size() * sizeof(std::uint32_t));

    // staging：映射 → memcpy → 上传
    auto [vertex_staging, vertex_staging_memory] = resources_.create_buffer(
        vertex_bytes, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    auto [index_staging, index_staging_memory] = resources_.create_buffer(
        index_bytes, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

    void* vertex_mapped = vertex_staging_memory.mapMemory(0, vertex_bytes);
    std::memcpy(vertex_mapped, mesh.vertices.data(), vertex_bytes);
    vertex_staging_memory.unmapMemory();
    void* index_mapped = index_staging_memory.mapMemory(0, index_bytes);
    std::memcpy(index_mapped, mesh.indices.data(), index_bytes);
    index_staging_memory.unmapMemory();

    MeshBuffers buffers;
    std::tie(buffers.vertex_buffer, buffers.vertex_memory) = resources_.create_buffer(
        vertex_bytes, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst,
        vk::MemoryPropertyFlagBits::eDeviceLocal);
    std::tie(buffers.index_buffer, buffers.index_memory) = resources_.create_buffer(
        index_bytes, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    command_buffer.copyBuffer(*vertex_staging, *buffers.vertex_buffer,
                              vk::BufferCopy{.size = vertex_bytes});
    command_buffer.copyBuffer(*index_staging, *buffers.index_buffer,
                              vk::BufferCopy{.size = index_bytes});
    resources_.end_single_time_commands(std::move(command_buffer));

    buffers.index_count = static_cast<std::uint32_t>(mesh.indices.size());

    const MeshId id = next_mesh_id_++;
    meshes_.emplace(id, std::move(buffers));
    return id;
}

void Renderer::destroy_mesh(MeshId id)
{
    if (meshes_.empty()) return;
    // 释放前必须确保 GPU 不再引用 否则可能正在被已提交的帧读取
    context_.graphics_queue().waitIdle();
    meshes_.erase(id);
}

std::vector<graphics::TextureResource> Renderer::texture_resources() const
{
    std::vector<graphics::TextureResource> out;
    out.reserve(graphics::kMaxTextureSlots);

    const auto& atlas = fonts_.atlas();
    out.push_back(graphics::TextureResource{
        .slot = 0,
        .name = "1×1 白",
        .width = 1,
        .height = 1,
        .resident = true,
        .detail = "纯色图元 / HUD 底板（UNORM）",
    });
    out.push_back(graphics::TextureResource{
        .slot = 1,
        .name = "字体图集",
        .width = static_cast<uint32_t>(std::max(atlas.width(), 0)),
        .height = static_cast<uint32_t>(std::max(atlas.height(), 0)),
        .resident = atlas.valid(),
        .detail = "基准字号 " + std::to_string(atlas.base_pixel_size()) + "px · 用量 " +
                  std::to_string(static_cast<int>(atlas.used_ratio() * 100.0f + 0.5f)) + "%",
    });

    for (uint32_t i = 0; i < graphics::kMaxImageSlots; ++i) {
        graphics::TextureResource resource;
        resource.slot = graphics::image_slot(i);
        resource.detail = "image_index " + std::to_string(i);
        if (image_slots_.valid(i)) {
            const std::string& name = image_slots_.name(i);
            resource.name = name.empty() ? "image " + std::to_string(i) : name;
            resource.width = image_slots_.width(i);
            resource.height = image_slots_.height(i);
            resource.resident = true;
        } else {
            resource.name = "空图片槽";
            resource.width = 8;
            resource.height = 8;
            resource.detail += " · 采样 8×8 棋盘占位";
        }
        out.push_back(std::move(resource));
    }
    return out;
}

void Renderer::update_image_slot_descriptors(uint32_t image_index)
{
    if (image_index >= graphics::kMaxImageSlots) return;

    const uint32_t slot = graphics::image_slot(image_index);
    const vk::DescriptorImageInfo image_info{
        .sampler = fonts_.sampler(),
        .imageView = image_slots_.view(image_index),
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
    };

    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(MAX_FRAMES_IN_FLIGHT);
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        writes.push_back({
            .dstSet          = descriptor_sets_[i * graphics::kMaxTextureSlots + slot],
            .dstBinding      = 1,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo      = &image_info
        });
    }
    context_.device().updateDescriptorSets(writes, {});
}

// 字体槽 1 只换采样器（图像不变）：动态字号开关切换时调用
void Renderer::update_font_sampler_descriptors()
{
    const uint32_t slot = static_cast<uint32_t>(graphics::TextureSlot::Texture);
    const vk::DescriptorImageInfo image_info{
        .sampler = font_sampler(),
        .imageView = fonts_.view(),
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
    };

    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(MAX_FRAMES_IN_FLIGHT);
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        writes.push_back({
            .dstSet          = descriptor_sets_[i * graphics::kMaxTextureSlots + slot],
            .dstBinding      = 1,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType  = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo      = &image_info
        });
    }
    context_.device().updateDescriptorSets(writes, {});
}

void Renderer::create_uniform_buffers()
{
    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        vk::DeviceSize buffer_size = sizeof(UniformBufferObject);
        auto [buffer, buffer_memory] = resources_.create_buffer(
            buffer_size, vk::BufferUsageFlagBits::eUniformBuffer,
            vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
        uniform_buffers_.emplace_back(std::move(buffer));
        uniform_buffers_memory_.emplace_back(std::move(buffer_memory));
        uniform_buffers_mapped_.emplace_back(uniform_buffers_memory_.back().mapMemory(0, buffer_size));
    }
}

void Renderer::create_descriptor_pool()
{
    std::array<vk::DescriptorPoolSize, 2> pool_size{{
        {
            .type = vk::DescriptorType::eUniformBuffer,
            .descriptorCount = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT) * graphics::kMaxTextureSlots
        },{
            .type = vk::DescriptorType::eCombinedImageSampler,
            .descriptorCount = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT) * graphics::kMaxTextureSlots
        }
    }};
    vk::DescriptorPoolCreateInfo pool_info{
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT) * graphics::kMaxTextureSlots,
        .poolSizeCount = static_cast<uint32_t>(pool_size.size()),
        .pPoolSizes = pool_size.data()
    };
    descriptor_pool_ = vk::raii::DescriptorPool(context_.device(), pool_info);
}

void Renderer::create_descriptor_sets()
{
    const uint32_t slots = graphics::kMaxTextureSlots;
    std::vector<vk::DescriptorSetLayout> layouts(MAX_FRAMES_IN_FLIGHT * slots, descriptor_set_layout());
    vk::DescriptorSetAllocateInfo alloc_info{
        .descriptorPool = descriptor_pool_,
        .descriptorSetCount = static_cast<uint32_t>(layouts.size()),
        .pSetLayouts = layouts.data()
    };
    descriptor_sets_ = context_.device().allocateDescriptorSets(alloc_info);

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        vk::DescriptorBufferInfo buffer_info{
            .buffer = uniform_buffers_[i],
            .offset = 0,
            .range = sizeof(UniformBufferObject)
        };

        for (uint32_t slot = 0; slot < slots; ++slot) {
            vk::ImageView view = *white_image_view_;
            vk::Sampler sampler = fonts_.sampler();
            if (slot == static_cast<uint32_t>(graphics::TextureSlot::Texture)) {
                view = fonts_.view();
                sampler = font_sampler();
            } else if (slot >= graphics::kFirstImageSlot) {
                view = image_slots_.view(slot - graphics::kFirstImageSlot);
            }

            vk::DescriptorImageInfo image_info{
                .sampler = sampler,
                .imageView = view,
                .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
            };

            auto& set = descriptor_sets_[i * slots + slot];
            std::array<vk::WriteDescriptorSet, 2> descriptor_write{{
                {
                    .dstSet          = set,
                    .dstBinding      = 0,
                    .dstArrayElement = 0,
                    .descriptorCount = 1,
                    .descriptorType  = vk::DescriptorType::eUniformBuffer,
                    .pBufferInfo     = &buffer_info
                },{
                    .dstSet          = set,
                    .dstBinding      = 1,
                    .dstArrayElement = 0,
                    .descriptorCount = 1,
                    .descriptorType  = vk::DescriptorType::eCombinedImageSampler,
                    .pImageInfo      = &image_info
                }
            }};
            context_.device().updateDescriptorSets(descriptor_write, {});
        }
    }
}

void Renderer::create_command_buffers()
{
    vk::CommandBufferAllocateInfo alloc_info{
        .commandPool = command_pool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = MAX_FRAMES_IN_FLIGHT
    };
    command_buffers_ = vk::raii::CommandBuffers(context_.device(), alloc_info);
}

void Renderer::update_push_constants(uint32_t frame_index, const RenderTarget& target)
{
    const vk::Extent2D extent = target.extent;
    // 逻辑坐标 → NDC；viewport 仍是物理像素 因此整体被放大 pixel_scale_ 倍
    const float logical_w = static_cast<float>(extent.width) / pixel_scale_;
    const float logical_h = static_cast<float>(extent.height) / pixel_scale_;
    frame_push_ = PushConstant{
        .scale      = glm::vec2(2.0f / logical_w, 2.0f / logical_h),
        .translate  = glm::vec2(-1.0f,                -1.0f),
        .time = static_cast<float>(glfwGetTime()),
        .inv_pixel_scale = 1.0f / pixel_scale_
    };
    command_buffers_[frame_index].pushConstants<PushConstant>(*pipeline_layout(), vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, frame_push_);
}

void Renderer::update_uniform_buffer(uint32_t frame_index, vk::Extent2D extent)
{
    (void)extent;
    UniformBufferObject ubo{};
    if (scene_camera_valid_) {
        ubo.view_proj = scene_camera_.view_proj();
        ubo.camera_pos = glm::vec4(scene_camera_.position(), 1.0f);
        ubo.light_dir = glm::vec4(glm::normalize(scene_light_), 0.0f);
    } else {
        ubo.view_proj = glm::mat4(1.0f);
    }
    std::memcpy(uniform_buffers_mapped_[frame_index], &ubo, sizeof(ubo));
}

void Renderer::draw(const graphics::Drawable& d)
{
    draw_list_.set_texture(d.texture_slot());
    draw_list_.set_pixel_scale(pixel_scale_);
    d.append_to(draw_list_);
}

void Renderer::set_scissor(float x, float y, float w, float h)
{
    draw_list_.set_clip({x, y, w, h});
}

void Renderer::reset_scissor()
{
    const vk::Extent2D extent = active_target_.extent;
    draw_list_.set_full_clip({0.0f, 0.0f,
                              static_cast<float>(extent.width),
                              static_cast<float>(extent.height)});
}

void Renderer::render(const FrameContext& frame, const graphics::Drawable& drawable,
                      glm::vec4 clear_color)
{
    begin_frame(frame, clear_color);
    draw(drawable);
    end_frame(frame);
}

void Renderer::begin_frame(const FrameContext& frame, glm::vec4 clear_color)
{
    current_frame_ = frame;
    active_target_ = frame.target;
    clear_color_ = clear_color;
    frame_open_ = frame.valid();

    if (!frame_open_) return;

    const auto now = std::chrono::steady_clock::now();
    if (has_last_frame_) {
        const double frame_ms = std::chrono::duration<double, std::milli>(now - last_frame_time_).count();
        frame_stats_.frame_time_ms = frame_ms;
        frame_stats_.fps = frame_ms > 0.0 ? 1000.0 / frame_ms : 0.0;
    }
    last_frame_time_ = now;
    has_last_frame_ = true;

    draw_list_.clear();
    reset_scissor();
    scene_camera_valid_ = false;

    // 动态字号开关会影响字形采样器（放大基准字形用就近） 换档时重写字体槽描述符
    if (fonts_.atlas().dynamic_sizes() != dynamic_sizes_) {
        dynamic_sizes_ = fonts_.atlas().dynamic_sizes();
        update_font_sampler_descriptors();
    }
}

void Renderer::append_scene3d(const graphics::Scene3D& scene, glm::vec2 clip)
{
    if (scene.draws.empty() && scene.lines.empty() &&
        scene.grid.mesh == graphics::kInvalidMesh) {
        return;
    }

    // 3D 铺满整个目标；深度在 begin_rendering 已清，后续 UI 批的深度测试是关的
    draw_list_.set_clip({0.0f, 0.0f, clip.x, clip.y});

    // 无限网格先画：它会写深度 后续实体面靠深度测试正确遮挡
    if (scene.grid.mesh != graphics::kInvalidMesh && has_mesh(scene.grid.mesh)) {
        draw_list_.set_pipeline(grid_pipeline_);
        draw_list_.set_texture(graphics::TextureSlot::White);
        draw_list_.set_mesh(scene.grid.mesh);
        draw_list_.batch().push.set(scene.grid.push);
    }

    draw_list_.set_pipeline(scene3d_pipeline_);
    draw_list_.set_texture(graphics::TextureSlot::White);
    // 调试着色模式对所有实体面生效 线框始终 unlit
    const glm::vec4 debug{static_cast<float>(scene.shading), scene.debug_depth_near,
                          scene.debug_depth_far, 0.0f};
    for (const auto& item : scene.draws) {
        if (!has_mesh(item.mesh)) continue;
        draw_list_.set_mesh(item.mesh);
        draw_list_.batch().push.set(
            graphics::ScenePush{.model = item.model, .tint = item.tint, .debug = debug});
    }

    // 线框：在实体面之后画 深度测试开、深度写关
    if (!scene.lines.empty()) {
        draw_list_.set_pipeline(scene3d_line_pipeline_);
        const glm::vec4 line_debug{static_cast<float>(graphics::ShadeMode::Unlit),
                                   scene.debug_depth_near, scene.debug_depth_far, 0.0f};
        for (const auto& item : scene.lines) {
            if (!has_mesh(item.mesh)) continue;
            draw_list_.set_mesh(item.mesh);
            draw_list_.batch().push.set(
                graphics::ScenePush{.model = item.model, .tint = item.tint, .debug = line_debug});
        }
    }

    // 恢复默认状态 避免后续 UI 批继承 3D 管线 / 网格
    draw_list_.set_pipeline(graphics::kDefaultPipeline);
    draw_list_.set_mesh(graphics::kInvalidMesh);
    draw_list_.set_texture(graphics::TextureSlot::White);
}

void Renderer::draw_scene3d(const graphics::Scene3D& scene)
{
    if (!frame_open_) return;

    // 相机供 end_frame 写 UBO：即使没有可见网格也要记下 否则会沿用上一帧的相机
    scene_camera_ = scene.camera;
    scene_light_ = scene.light_direction;
    scene_camera_valid_ = true;

    append_scene3d(scene, {static_cast<float>(active_target_.extent.width),
                           static_cast<float>(active_target_.extent.height)});
    reset_scissor();
}

void Renderer::end_frame(const FrameContext& frame)
{
    if (!frame_open_) return;
    frame_open_ = false;

    const RenderTarget& target = active_target_;
    const uint32_t index = frame.frame_index;

    frame_stats_.draw = graphics::collect_draw_stats(
        draw_list_,
        static_cast<float>(target.extent.width),
        static_cast<float>(target.extent.height));

    fonts_.sync_texture();
    update_uniform_buffer(index, target.extent);

    auto& command_buffer = command_buffers_[index];
    command_buffer.reset();
    command_buffer.begin({});
    update_push_constants(index, target);
    upload_vertex_data(command_buffer, index);
    begin_rendering(command_buffer, target, clear_color_);
    record_batches(command_buffer, target, index, pixel_scale_);
    end_rendering(command_buffer, target);
    command_buffer.end();

    vk::PipelineStageFlags wait_stage{vk::PipelineStageFlagBits::eColorAttachmentOutput};
    const vk::SubmitInfo submit_info{
        .waitSemaphoreCount   = 1,
        .pWaitSemaphores      = &frame.image_available,
        .pWaitDstStageMask    = &wait_stage,
        .commandBufferCount   = 1,
        .pCommandBuffers      = &*command_buffer,
        .signalSemaphoreCount = 1,
        .pSignalSemaphores    = &frame.render_finished
    };
    context_.graphics_queue().submit(submit_info, frame.in_flight_fence);
}
void Renderer::end_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target)
{
    command_buffer.endRendering();

    vk::AccessFlags2        dst_access{};
    vk::PipelineStageFlags2 dst_stage = vk::PipelineStageFlagBits2::eBottomOfPipe;
    if (target.final_layout == vk::ImageLayout::eShaderReadOnlyOptimal) {
        dst_access = vk::AccessFlagBits2::eShaderRead;
        dst_stage  = vk::PipelineStageFlagBits2::eFragmentShader;
    } else if (target.final_layout == vk::ImageLayout::eTransferSrcOptimal) {
        dst_access = vk::AccessFlagBits2::eTransferRead;
        dst_stage  = vk::PipelineStageFlagBits2::eTransfer;
    }

    transition_image_layout(
        command_buffer,
        target,
        vk::ImageLayout::eColorAttachmentOptimal,
        target.final_layout,
        vk::AccessFlagBits2::eColorAttachmentWrite,
        dst_access,
        vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        dst_stage
    );
}

void Renderer::begin_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                               glm::vec4 clear_color)
{
    transition_image_layout(
        command_buffer,
        target,
        target.initial_layout,
        vk::ImageLayout::eColorAttachmentOptimal,
        {},                                                        // srcAccessMask (no need to wait for previous operations)
        vk::AccessFlagBits2::eColorAttachmentWrite,                // dstAccessMask
        vk::PipelineStageFlagBits2::eColorAttachmentOutput,        // srcStage
        vk::PipelineStageFlagBits2::eColorAttachmentOutput         // dstStage
    );
    vk::ClearValue clear_value = vk::ClearColorValue(clear_color.r, clear_color.g, clear_color.b, clear_color.a);
    vk::RenderingAttachmentInfo attachment_info = {
        .imageView   = target.view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp      = vk::AttachmentLoadOp::eClear,
        .storeOp     = vk::AttachmentStoreOp::eStore,
        .clearValue  = clear_value};

    // 深度只在渲染时被测试/写入 不回读 → storeOp 用 DontCare 省带宽
    const bool has_depth = target.has_depth();
    vk::RenderingAttachmentInfo depth_attachment{};
    if (has_depth) {
        depth_attachment = {
            .imageView   = target.depth_view,
            .imageLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal,
            .loadOp      = vk::AttachmentLoadOp::eClear,
            .storeOp     = vk::AttachmentStoreOp::eDontCare,
            .clearValue  = vk::ClearDepthStencilValue{1.0f, 0}};
    }

    vk::RenderingInfo rendering_info = {
        .renderArea           = {.offset = {0, 0}, .extent = target.extent},
        .layerCount           = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments    = &attachment_info,
        .pDepthAttachment     = has_depth ? &depth_attachment : nullptr};

    command_buffer.beginRendering(rendering_info);
    // 管线在 record_batches 里按批绑：一帧内可能有多条管线（3D 场景 + UI 叠加）

    const float viewport_w = static_cast<float>(target.extent.width);
    const float viewport_h = static_cast<float>(target.extent.height);
    command_buffer.setViewport(0, vk::Viewport(0, 0, viewport_w, viewport_h, 0.0f, 1.0f));
    command_buffer.setScissor(0, vk::Rect2D(vk::Offset2D(0, 0), target.extent));
}

void Renderer::create_dynamic_buffers()
{
    vk::DeviceSize vtx_size = sizeof(graphics::Vertex) * MAX_VERTICES_;
    vk::DeviceSize idx_size = sizeof(uint32_t) * MAX_INDICES_;

    for (size_t i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        {
            // vertex staging
            auto [buf, mem] = resources_.create_buffer(vtx_size, vk::BufferUsageFlagBits::eTransferSrc, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
            staging_vertex_buffers_.push_back(std::move(buf));
            staging_vertex_memories_.push_back(std::move(mem));
            staging_vertex_mapped_.push_back(staging_vertex_memories_.back().mapMemory(0, vtx_size));
        }{
            // vertex device-local
            auto [buf, mem] = resources_.create_buffer(vtx_size, vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst, vk::MemoryPropertyFlagBits::eDeviceLocal);
            device_vertex_buffers_.push_back(std::move(buf));
            device_vertex_memories_.push_back(std::move(mem));
        }{
            // index staging
            auto [buf, mem] = resources_.create_buffer(idx_size, vk::BufferUsageFlagBits::eTransferSrc, vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
            staging_index_buffers_.push_back(std::move(buf));
            staging_index_memories_.push_back(std::move(mem));
            staging_index_mapped_.push_back(staging_index_memories_.back().mapMemory(0, idx_size));
        }{
            auto [buf, mem] = resources_.create_buffer(idx_size, vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst, vk::MemoryPropertyFlagBits::eDeviceLocal);
            device_index_buffers_.push_back(std::move(buf));
            device_index_memories_.push_back(std::move(mem));
        }
    }
}

std::vector<unsigned char> Renderer::render_offscreen(const graphics::Drawable& drawable,
                                                      uint32_t width, uint32_t height,
                                                      float pixel_scale)
{
    return render_offscreen_impl(&drawable, nullptr, width, height, pixel_scale);
}

std::vector<unsigned char> Renderer::capture_scene3d(const graphics::Scene3D& scene,
                                                     uint32_t width, uint32_t height,
                                                     float pixel_scale)
{
    return render_offscreen_impl(nullptr, &scene, width, height, pixel_scale);
}

std::vector<unsigned char> Renderer::capture_scene3d(const graphics::Scene3D& scene,
                                                     const graphics::Drawable& overlay,
                                                     uint32_t width, uint32_t height,
                                                     float pixel_scale)
{
    return render_offscreen_impl(&overlay, &scene, width, height, pixel_scale);
}

std::vector<unsigned char> Renderer::render_offscreen_impl(const graphics::Drawable* drawable,
                                                          const graphics::Scene3D* scene,
                                                          uint32_t width, uint32_t height,
                                                          float pixel_scale)
{
    if (width == 0 || height == 0) return {};
    if (!(pixel_scale > 0.0f)) pixel_scale = 1.0f;

    context_.graphics_queue().waitIdle();

    // 只在导出时同步一次 且必须在 append_to 之后：
    // append_to 会按需加载新字号字形（revision 变化） 提前同步会用到旧纹理
    draw_list_.clear();
    // 离屏不能用 reset_scissor()：它读 active_target_ 而离屏帧还没开始
    // 直接按目标尺寸铺满裁剪区域 坐标是逻辑像素与 pixel_scale 无关
    draw_list_.set_full_clip({0.0f, 0.0f,
                              static_cast<float>(width) / pixel_scale,
                              static_cast<float>(height) / pixel_scale});
    draw_list_.set_pixel_scale(pixel_scale);

    // 3D 在前 UI 在后：与窗口路径的批顺序一致
    scene_camera_valid_ = scene != nullptr;
    if (scene != nullptr) {
        scene_camera_ = scene->camera;
        scene_light_ = scene->light_direction;
        append_scene3d(*scene, {static_cast<float>(width), static_cast<float>(height)});
    }

    if (drawable != nullptr) {
        draw_list_.set_texture(drawable->texture_slot());
        drawable->append_to(draw_list_);
    }

    fonts_.sync_texture();

    // 离屏目标用自己的输出格式（RGBA） 与交换链（BGRA）无关：
    // pipeline 按 format 缓存 不再需要为了复用管线而被迫用 BGRA 再逐像素交换
    const vk::Format format = vk::Format::eR8G8B8A8Srgb;
    auto [image, image_memory] = resources_.create_image(
        width, height, format, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eDeviceLocal);
    vk::raii::ImageView view = resources_.create_image_view(*image, format);

    RenderTarget target;
    target.image = *image;
    target.view = *view;
    target.extent = vk::Extent2D{width, height};
    target.format = format;
    target.initial_layout = vk::ImageLayout::eUndefined;
    target.final_layout = vk::ImageLayout::eTransferSrcOptimal;
    target.is_swapchain = false;

    // 离屏也要深度：3D 内容的快照必须与窗口路径逐像素一致
    const vk::Format depth_format = resources_.find_depth_format();
    auto [depth_image, depth_memory] = resources_.create_image(
        width, height, depth_format, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eDepthStencilAttachment, vk::MemoryPropertyFlagBits::eDeviceLocal);
    vk::raii::ImageView depth_view = resources_.create_image_view(
        *depth_image, depth_format, vk::ImageAspectFlagBits::eDepth);
    target.depth_image = *depth_image;
    target.depth_view = *depth_view;
    target.depth_format = depth_format;

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferDst,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    // 离屏是单次命令缓冲 且前面已 waitIdle：固定用第 0 组缓冲
    upload_vertex_data(command_buffer, 0);
    // 创建后只转一次：之后每帧由 beginRendering 直接清写 不再离开该布局
    resources_.transition_image_layout(command_buffer, depth_image, vk::ImageLayout::eUndefined,
                                      vk::ImageLayout::eDepthStencilAttachmentOptimal,
                                      vk::ImageAspectFlagBits::eDepth);

    const float logical_w = static_cast<float>(width) / pixel_scale;
    const float logical_h = static_cast<float>(height) / pixel_scale;
    frame_push_ = PushConstant{
        .scale = glm::vec2(2.0f / logical_w, 2.0f / logical_h),
        .translate = glm::vec2(-1.0f, -1.0f),
        .time = static_cast<float>(glfwGetTime()),
        .inv_pixel_scale = 1.0f / pixel_scale};
    command_buffer.pushConstants<PushConstant>(
        *pipeline_layout(), vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0,
        frame_push_);

    // 离屏也要写相机 UBO，3D 批才能用对视图投影
    update_uniform_buffer(0, target.extent);

    begin_rendering(command_buffer, target, clear_color_);
    record_batches(command_buffer, target, 0, pixel_scale);
    end_rendering(command_buffer, target);

    const vk::BufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
        .imageOffset = {0, 0, 0},
        .imageExtent = {width, height, 1},
    };
    command_buffer.copyImageToBuffer(*image, vk::ImageLayout::eTransferSrcOptimal, *staging_buffer, region);

    resources_.end_single_time_commands(std::move(command_buffer));

    std::vector<unsigned char> pixels(static_cast<std::size_t>(image_size));
    void* mapped = staging_memory.mapMemory(0, image_size);
    memcpy(pixels.data(), mapped, static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    draw_list_.clear();
    scene_camera_valid_ = false;
    return pixels;
}

void Renderer::record_batches(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                              uint32_t frame_index, float scale)
{
    // bound_id 用“尚未绑定”哨兵值：kDefaultPipeline 本身是合法值 不能当哨兵
    PipelineId bound_id = PipelineCache::kInvalid;
    for (const auto& batch : draw_list_.batches()) {
        // 3D 批没有 CPU 侧索引（在网格静态缓冲里） 不能按 indices 过滤
        if (batch.mesh == graphics::kInvalidMesh && batch.indices.empty()) continue;
        const float sx0 = batch.scissor.x;
        const float sy0 = batch.scissor.y;
        const float sx1 = sx0 + std::max(0.0f, batch.scissor.z);
        const float sy1 = sy0 + std::max(0.0f, batch.scissor.w);
        const int x0 = std::max(0, static_cast<int>(std::lround(sx0 * scale)));
        const int y0 = std::max(0, static_cast<int>(std::lround(sy0 * scale)));
        const int x1 = std::min(static_cast<int>(target.extent.width), static_cast<int>(std::lround(sx1 * scale)));
        const int y1 = std::min(static_cast<int>(target.extent.height), static_cast<int>(std::lround(sy1 * scale)));
        const uint32_t scissor_w = static_cast<uint32_t>(std::max(0, x1 - x0));
        const uint32_t scissor_h = static_cast<uint32_t>(std::max(0, y1 - y0));
        if (scissor_w == 0 || scissor_h == 0) continue;

        const PipelineId pipeline_id =
            batch.pipeline == graphics::kDefaultPipeline ? ui_pipeline_ : batch.pipeline;
        const bool switched = pipeline_id != bound_id;
        if (switched) {
            bound_id = pipeline_id;
            command_buffer.bindPipeline(
                vk::PipelineBindPoint::eGraphics,
                *pipelines_.pipeline(pipeline_id, target.format, target.depth_format));
        }
        // 推送常量按 pipeline layout 隔离：切到 UI 管线后必须重新下发帧级常量
        // （绑定不同 push range 的布局会让之前推送的值失效）
        if (pipeline_id == ui_pipeline_) {
            if (switched) {
                command_buffer.pushConstants<PushConstant>(
                    *pipelines_.layout(ui_pipeline_),
                    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0,
                    frame_push_);
            }
        } else if (batch.push.size > 0) {
            command_buffer.pushConstants(*pipelines_.layout(pipeline_id),
                                         vk::ShaderStageFlagBits::eVertex |
                                             vk::ShaderStageFlagBits::eFragment,
                                         0, batch.push.size, batch.push.bytes.data());
        }

        command_buffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                          *pipelines_.layout(pipeline_id), 0,
            *descriptor_sets_[frame_index * graphics::kMaxTextureSlots + batch.texture_slot], nullptr);
        vk::Rect2D scissor{
            .offset = {x0, y0},
            .extent = {scissor_w, scissor_h}
        };
        command_buffer.setScissor(0, scissor);

        if (batch.mesh != graphics::kInvalidMesh) {
            // 3D 批：顶点/索引在网格的静态缓冲里 不经每帧 staging
            const auto mesh = meshes_.find(batch.mesh);
            if (mesh == meshes_.end()) continue;
            command_buffer.bindVertexBuffers(0, *mesh->second.vertex_buffer, {0});
            command_buffer.bindIndexBuffer(*mesh->second.index_buffer, 0, vk::IndexType::eUint32);
            command_buffer.drawIndexed(mesh->second.index_count, 1, 0, 0, 0);
            continue;
        }

        command_buffer.bindVertexBuffers(0, *device_vertex_buffers_[frame_index], {batch.vertex_offset});
        command_buffer.bindIndexBuffer(*device_index_buffers_[frame_index], batch.index_offset, vk::IndexType::eUint32);
        command_buffer.drawIndexed(static_cast<uint32_t>(batch.indices.size()), 1, 0, 0, 0);
    }
}

void Renderer::upload_vertex_data(vk::raii::CommandBuffer& command_buffer, uint32_t frame_index)
{
    if (draw_list_.batches().empty()) return;
    vk::DeviceSize total_vertex_bytes = 0;
    vk::DeviceSize total_index_bytes  = 0;
    for (auto& batch : draw_list_.batches()) {
        batch.vertex_offset = static_cast<uint32_t>(total_vertex_bytes);
        batch.index_offset  = static_cast<uint32_t>(total_index_bytes);
        total_vertex_bytes += batch.vertices.size() * sizeof(graphics::Vertex);
        total_index_bytes  += batch.indices.size()  * sizeof(uint32_t);
    }    if (total_vertex_bytes == 0 || total_index_bytes == 0) return;
    // 越界必须在 memcpy 之前报错：写坏映射内存是难查的堆损坏
    if (total_vertex_bytes > MAX_VERTEX_BYTES_ || total_index_bytes > MAX_INDEX_BYTES_) {
        throw std::runtime_error(
            "[Renderer] per-frame geometry exceeds the dynamic buffer capacity");
    }

    uint8_t* vtx_dst = static_cast<uint8_t*>(staging_vertex_mapped_[frame_index]);
    uint8_t* idx_dst = static_cast<uint8_t*>(staging_index_mapped_[frame_index]);

    for (const auto& batch : draw_list_.batches()) {
        size_t vtx_size = batch.vertices.size() * sizeof(graphics::Vertex);
        size_t idx_size = batch.indices.size()  * sizeof(uint32_t);
        memcpy(vtx_dst + batch.vertex_offset, batch.vertices.data(), vtx_size);
        memcpy(idx_dst + batch.index_offset,  batch.indices.data(),  idx_size);
    }

    command_buffer.copyBuffer(*staging_vertex_buffers_[frame_index], *device_vertex_buffers_[frame_index], vk::BufferCopy{.size = total_vertex_bytes});
    command_buffer.copyBuffer(*staging_index_buffers_[frame_index], *device_index_buffers_[frame_index], vk::BufferCopy{.size = total_index_bytes});

    vk::BufferMemoryBarrier2 barriers[2] = {
        {
            .srcStageMask  = vk::PipelineStageFlagBits2::eTransfer,
            .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask  = vk::PipelineStageFlagBits2::eVertexInput,
            .dstAccessMask = vk::AccessFlagBits2::eVertexAttributeRead,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .buffer = *device_vertex_buffers_[frame_index],
            .offset = 0,
            .size   = total_vertex_bytes
        },
        {
            .srcStageMask  = vk::PipelineStageFlagBits2::eTransfer,
            .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
            .dstStageMask  = vk::PipelineStageFlagBits2::eVertexInput,
            .dstAccessMask = vk::AccessFlagBits2::eIndexRead,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .buffer = *device_index_buffers_[frame_index],
            .offset = 0,
            .size   = total_index_bytes
        }
    };
    vk::DependencyInfo dep_info = {.bufferMemoryBarrierCount = 2, .pBufferMemoryBarriers = barriers};
    command_buffer.pipelineBarrier2(dep_info);
}

void Renderer::transition_image_layout(
        vk::raii::CommandBuffer& command_buffer,
        const RenderTarget&     target,
        vk::ImageLayout         old_layout,
        vk::ImageLayout         new_layout,
        vk::AccessFlags2        src_access_mask,
        vk::AccessFlags2        dst_access_mask,
        vk::PipelineStageFlags2 src_stage_mask,
        vk::PipelineStageFlags2 dst_stage_mask)
{
        vk::ImageMemoryBarrier2 barrier = {
            .srcStageMask        = src_stage_mask,
            .srcAccessMask       = src_access_mask,
            .dstStageMask        = dst_stage_mask,
            .dstAccessMask       = dst_access_mask,
            .oldLayout           = old_layout,
            .newLayout           = new_layout,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image               = target.image,
            .subresourceRange    = {
                .aspectMask     = vk::ImageAspectFlagBits::eColor,
                .baseMipLevel   = 0,
                .levelCount     = 1,
                .baseArrayLayer = 0,
                .layerCount     = 1}};
        vk::DependencyInfo dependency_info = {
            .dependencyFlags         = {},
            .imageMemoryBarrierCount = 1,
            .pImageMemoryBarriers    = &barrier};
    command_buffer.pipelineBarrier2(dependency_info);
}
} // namespace xel::backend::vulkan
