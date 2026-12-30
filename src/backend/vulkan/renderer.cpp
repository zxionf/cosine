#include "renderer.hpp"

#include "scene3d_pipeline.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <tuple>

// #include <glm/gtc/matrix_transform.hpp>

namespace
{
// 着色器用到的秒级时间（进程启动为原点） 不依赖窗口库时钟
float now_seconds()
{
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    return std::chrono::duration<float>(clock::now() - start).count();
}
} // namespace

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
    noise_pipeline_ = pipelines_.add("noise", noise_pipeline_desc());
    raytrace_pipeline_ = pipelines_.add("raytrace", raytrace_pipeline_desc());
    raytrace_composite_pipeline_ =
        pipelines_.add("raytrace_composite", raytrace_composite_pipeline_desc());
    light2d_pipeline_ = pipelines_.add("light2d", light2d_pipeline_desc());
    dynamic_sizes_ = fonts_.atlas().dynamic_sizes();

    create_command_pool();
    create_white_texture();
    create_raytrace_accum_sampler();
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

void Renderer::create_raytrace_accum_sampler()
{
    const vk::SamplerCreateInfo info{
        .magFilter = vk::Filter::eNearest,
        .minFilter = vk::Filter::eNearest,
        .mipmapMode = vk::SamplerMipmapMode::eNearest,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        .mipLodBias = 0.0f,
        .anisotropyEnable = vk::False,
        .maxAnisotropy = 1.0f,
        .compareEnable = vk::False,
        .compareOp = vk::CompareOp::eAlways,
        .minLod = 0.0f,
        .maxLod = 0.0f,
    };
    raytrace_accum_sampler_ = vk::raii::Sampler{context_.device(), info};
}

void Renderer::update_raytrace_accum_descriptor()
{
    if (!*raytrace_accum_view_) return;
    const vk::DescriptorImageInfo image_info{
        .sampler = *raytrace_accum_sampler_,
        .imageView = *raytrace_accum_view_,
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };
    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(MAX_FRAMES_IN_FLIGHT);
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        writes.push_back({
            .dstSet = descriptor_sets_[i],
            .dstBinding = 2,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .pImageInfo = &image_info
        });
    }
    context_.device().updateDescriptorSets(writes, {});
}

bool Renderer::ensure_raytrace_accum(vk::Extent2D extent)
{
    if (extent.width == 0 || extent.height == 0) return false;
    if (*raytrace_accum_view_ && extent == raytrace_accum_extent_) return true;

    // 旧图可能还在上一帧的命令缓冲里采样 重建前等设备静止
    context_.graphics_queue().waitIdle();
    std::tie(raytrace_accum_image_, raytrace_accum_memory_) = resources_.create_image(
        extent.width, extent.height, vk::Format::eR16G16B16A16Sfloat, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);
    raytrace_accum_view_ =
        resources_.create_image_view(*raytrace_accum_image_, vk::Format::eR16G16B16A16Sfloat);
    raytrace_accum_extent_ = extent;
    raytrace_accum_alloc_reset_ = true;
    raytrace_have_push_ = false;
    raytrace_accum_frames_ = 0;
    update_raytrace_accum_descriptor();
    return true;
}

void Renderer::prepare_raytrace_accumulation(const RenderTarget& target)
{
    if (!raytrace_accum_requested_) {
        raytrace_accum_active_ = false;
        raytrace_have_push_ = false;
        return;
    }
    if (!ensure_raytrace_accum(target.extent)) {
        raytrace_accum_active_ = false;
        return;
    }

    graphics::RaytracePush pending = raytrace_pending_push_;
    graphics::RaytracePush stored = raytrace_stored_push_;
    pending.viewport.z = 0.0f;
    pending.viewport.w = 0.0f;
    stored.viewport.z = 0.0f;
    stored.viewport.w = 0.0f;
    const bool same =
        raytrace_have_push_ && std::memcmp(&pending, &stored, sizeof(pending)) == 0;
    const bool reset = raytrace_accum_alloc_reset_ || !same;
    raytrace_accum_alloc_reset_ = false;
    raytrace_accum_reset_ = reset;
    if (reset) raytrace_accum_frames_ = 0;
    raytrace_accum_frames_ += 1;
    raytrace_accum_weight_ = 1.0f / static_cast<float>(raytrace_accum_frames_);
    raytrace_stored_push_ = raytrace_pending_push_;
    raytrace_have_push_ = true;
    raytrace_accum_active_ = true;
}

void Renderer::draw_raytrace_accum_prepass(vk::raii::CommandBuffer& command_buffer,
                                           const RenderTarget& target, uint32_t frame_index)
{
    if (!raytrace_accum_active_ || raytrace_accum_extent_ != target.extent) return;

    RenderTarget accum;
    accum.image = *raytrace_accum_image_;
    accum.view = *raytrace_accum_view_;
    accum.extent = target.extent;
    accum.format = vk::Format::eR16G16B16A16Sfloat;
    accum.initial_layout = raytrace_accum_reset_ ? vk::ImageLayout::eUndefined
                                                 : vk::ImageLayout::eShaderReadOnlyOptimal;
    accum.final_layout = vk::ImageLayout::eShaderReadOnlyOptimal;
    accum.is_swapchain = false;

    const bool fresh = raytrace_accum_reset_;
    transition_image_layout(
        command_buffer, accum, accum.initial_layout, vk::ImageLayout::eColorAttachmentOptimal,
        fresh ? vk::AccessFlags2{} : vk::AccessFlags2{vk::AccessFlagBits2::eShaderRead},
        vk::AccessFlags2{vk::AccessFlagBits2::eColorAttachmentWrite},
        fresh ? vk::PipelineStageFlags2{vk::PipelineStageFlagBits2::eTopOfPipe}
              : vk::PipelineStageFlags2{vk::PipelineStageFlagBits2::eFragmentShader},
        vk::PipelineStageFlags2{vk::PipelineStageFlagBits2::eColorAttachmentOutput});

    vk::ClearValue clear_value = vk::ClearColorValue(0.0f, 0.0f, 0.0f, 0.0f);
    vk::RenderingAttachmentInfo attachment_info{
        .imageView = accum.view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = fresh ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = clear_value,
    };
    vk::RenderingInfo rendering_info{
        .renderArea = {.offset = {0, 0}, .extent = accum.extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment_info,
    };
    command_buffer.beginRendering(rendering_info);
    command_buffer.setViewport(0, vk::Viewport(0, 0, static_cast<float>(accum.extent.width),
                                               static_cast<float>(accum.extent.height), 0.0f,
                                               1.0f));
    command_buffer.setScissor(
        0, vk::Rect2D(vk::Offset2D(0, 0), accum.extent));

    command_buffer.bindPipeline(
        vk::PipelineBindPoint::eGraphics,
        *pipelines_.pipeline(raytrace_pipeline_, accum.format, vk::Format::eUndefined));

    bool descriptor_bound = false;
    for (const auto& batch : draw_list_.batches()) {
        if (batch.pipeline != raytrace_pipeline_) continue;
        if (batch.mesh == graphics::kInvalidMesh) continue;
        if (batch.push.size < sizeof(graphics::RaytracePush)) continue;
        const auto mesh = meshes_.find(batch.mesh);
        if (mesh == meshes_.end()) continue;

        graphics::RaytracePush push{};
        std::memcpy(&push, batch.push.bytes.data(), sizeof(push));
        push.viewport.z = raytrace_accum_weight_;
        push.viewport.w = static_cast<float>(raytrace_accum_frames_);
        command_buffer.pushConstants<graphics::RaytracePush>(
            *pipelines_.layout(raytrace_pipeline_),
            vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, push);
        if (!descriptor_bound) {
            command_buffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                              *pipelines_.layout(raytrace_pipeline_), 0,
                                              *descriptor_sets_[frame_index], nullptr);
            descriptor_bound = true;
        }
        command_buffer.bindVertexBuffers(0, *mesh->second.vertex_buffer, {0});
        command_buffer.bindIndexBuffer(*mesh->second.index_buffer, 0, vk::IndexType::eUint32);
        command_buffer.drawIndexed(mesh->second.index_count, 1, 0, 0, 0);
    }
    command_buffer.endRendering();

    transition_image_layout(command_buffer, accum, vk::ImageLayout::eColorAttachmentOptimal,
                            vk::ImageLayout::eShaderReadOnlyOptimal,
                            vk::AccessFlags2{vk::AccessFlagBits2::eColorAttachmentWrite},
                            vk::AccessFlags2{vk::AccessFlagBits2::eShaderRead},
                            vk::PipelineStageFlags2{
                                vk::PipelineStageFlagBits2::eColorAttachmentOutput},
                            vk::PipelineStageFlags2{vk::PipelineStageFlagBits2::eFragmentShader});
}

graphics::TextureHandle Renderer::create_texture(uint32_t width, uint32_t height,
                                                 const unsigned char* rgba,
                                                 graphics::TextureFormat format,
                                                 graphics::TextureWrap wrap,
                                                 graphics::TextureFilter filter)
{
    context_.graphics_queue().waitIdle();
    const graphics::TextureHandle handle =
        image_slots_.create(width, height, rgba, format, wrap, filter);
    if (handle == graphics::kNoTexture) return handle;
    update_texture_descriptor(graphics::texture_handle_slot(handle));
    return handle;
}

bool Renderer::destroy_texture(graphics::TextureHandle handle)
{
    // 先等 GPU 静止再销毁图像：上一帧的命令缓冲可能还在采样它
    context_.graphics_queue().waitIdle();
    if (!image_slots_.destroy(handle)) return false;
    // 槽回到占位棋盘：旧句柄的世代已不匹配 不会再索引到这里
    update_texture_descriptor(graphics::texture_handle_slot(handle));
    return true;
}

void Renderer::set_texture_name(graphics::TextureHandle handle, std::string name)
{
    image_slots_.set_name(handle, std::move(name));
}

uint32_t Renderer::resolve_texture_index(graphics::TextureHandle handle) const
{
    if (!graphics::is_valid_texture_handle(handle)) return graphics::kPlaceholderSlot;
    const uint32_t slot = graphics::texture_handle_slot(handle);
    if (slot < graphics::kFirstImageSlot) {
        // 系统槽世代恒为 0 不参与失效判定
        return graphics::texture_handle_generation(handle) == 0 ? slot : graphics::kPlaceholderSlot;
    }
    return image_slots_.resolve(handle) < graphics::kMaxImageSlots
               ? slot
               : graphics::kPlaceholderSlot;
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
    // 只列「当前真的有东西」的槽：系统槽 + 已上传的图片槽
    // 253 个空槽列出来没意义 还会把调试页撑爆
    std::vector<graphics::TextureResource> out;
    out.reserve(graphics::kFirstImageSlot + image_slots_.live_count());

    const auto& atlas = fonts_.atlas();
    out.push_back(graphics::TextureResource{
        .slot = graphics::kWhiteSlot,
        .handle = graphics::kWhiteTexture,
        .name = "1×1 白",
        .width = 1,
        .height = 1,
        .resident = true,
        .detail = "纯色图元 / HUD 底板（UNORM）",
    });
    out.push_back(graphics::TextureResource{
        .slot = graphics::kFontSlot,
        .handle = graphics::kFontTexture,
        .name = "字体图集",
        .width = static_cast<uint32_t>(std::max(atlas.width(), 0)),
        .height = static_cast<uint32_t>(std::max(atlas.height(), 0)),
        .resident = atlas.valid(),
        .detail = "基准字号 " + std::to_string(atlas.base_pixel_size()) + "px · 用量 " +
                  std::to_string(static_cast<int>(atlas.used_ratio() * 100.0f + 0.5f)) + "%",
    });
    out.push_back(graphics::TextureResource{
        .slot = graphics::kPlaceholderSlot,
        .handle = graphics::kPlaceholderTexture,
        .name = "占位棋盘",
        .width = 8,
        .height = 8,
        .resident = true,
        .detail = "空槽 / 失效句柄采样它",
    });

    for (uint32_t i = 0; i < graphics::kMaxImageSlots; ++i) {
        if (!image_slots_.valid(i)) continue;
        graphics::TextureResource resource;
        resource.slot = graphics::kFirstImageSlot + i;
        resource.handle = image_slots_.handle(i);
        const std::string& name = image_slots_.name(i);
        resource.name = name.empty() ? "image " + std::to_string(i) : name;
        resource.width = image_slots_.width(i);
        resource.height = image_slots_.height(i);
        resource.resident = true;
        resource.detail = "image_index " + std::to_string(i) + " · 世代 " +
                          std::to_string(graphics::texture_handle_generation(resource.handle));
        out.push_back(std::move(resource));
    }
    return out;
}

void Renderer::update_texture_descriptor(uint32_t slot)
{
    if (slot < graphics::kFirstImageSlot || slot >= graphics::kMaxTextureSlots) return;

    const uint32_t index = slot - graphics::kFirstImageSlot;
    const vk::DescriptorImageInfo image_info{
        .sampler = image_slots_.sampler(index),
        .imageView = image_slots_.view(index),
        .imageLayout = image_slots_.layout()
    };

    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(MAX_FRAMES_IN_FLIGHT);
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        writes.push_back({
            .dstSet          = descriptor_sets_[i],
            .dstBinding      = 1,
            .dstArrayElement = slot,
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
    const uint32_t slot = graphics::kFontSlot;
    const vk::DescriptorImageInfo image_info{
        .sampler = font_sampler(),
        .imageView = fonts_.view(),
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal
    };

    std::vector<vk::WriteDescriptorSet> writes;
    writes.reserve(MAX_FRAMES_IN_FLIGHT);
    for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        writes.push_back({
            .dstSet          = descriptor_sets_[i],
            .dstBinding      = 1,
            .dstArrayElement = slot,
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
    // 每帧一个描述符集：binding 0 相机 UBO，binding 1 是 kMaxTextureSlots 个元素的采样器数组
    const uint32_t frames = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT);
    std::array<vk::DescriptorPoolSize, 2> pool_size{{
        {
            .type = vk::DescriptorType::eUniformBuffer,
            .descriptorCount = frames
        },{
            .type = vk::DescriptorType::eCombinedImageSampler,
            .descriptorCount = frames * (graphics::kMaxTextureSlots + 1)
        }
    }};
    vk::DescriptorPoolCreateInfo pool_info{
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = frames,
        .poolSizeCount = static_cast<uint32_t>(pool_size.size()),
        .pPoolSizes = pool_size.data()
    };
    descriptor_pool_ = vk::raii::DescriptorPool(context_.device(), pool_info);
}

void Renderer::create_descriptor_sets()
{
    const uint32_t frames = static_cast<uint32_t>(MAX_FRAMES_IN_FLIGHT);
    std::vector<vk::DescriptorSetLayout> layouts(frames, descriptor_set_layout());
    vk::DescriptorSetAllocateInfo alloc_info{
        .descriptorPool = descriptor_pool_,
        .descriptorSetCount = frames,
        .pSetLayouts = layouts.data()
    };
    descriptor_sets_ = context_.device().allocateDescriptorSets(alloc_info);

    // 初始化时把整个数组写一遍：
    //   0 白  1 字体图集  2 占位棋盘  3.. 未上传槽（先指向占位棋盘）
    std::vector<vk::DescriptorImageInfo> infos(graphics::kMaxTextureSlots);
    const auto view_at = [&](uint32_t slot) {
        if (slot == graphics::kWhiteSlot) return *white_image_view_;
        if (slot == graphics::kFontSlot) return fonts_.view();
        if (slot == graphics::kPlaceholderSlot) return image_slots_.placeholder_view();
        return image_slots_.view(slot - graphics::kFirstImageSlot);
    };
    const auto sampler_at = [&](uint32_t slot) {
        if (slot == graphics::kWhiteSlot || slot == graphics::kPlaceholderSlot) {
            return fonts_.nearest_sampler();
        }
        if (slot == graphics::kFontSlot) return font_sampler();
        return image_slots_.sampler(slot - graphics::kFirstImageSlot);
    };
    for (uint32_t slot = 0; slot < graphics::kMaxTextureSlots; ++slot) {
        infos[slot] = vk::DescriptorImageInfo{
            .sampler = sampler_at(slot),
            .imageView = view_at(slot),
            .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
        };
    }

    // binding 2 先指向占位棋盘 第一次光追累积时再换成真实历史纹理
    const vk::DescriptorImageInfo accum_info{
        .sampler = *raytrace_accum_sampler_,
        .imageView = image_slots_.placeholder_view(),
        .imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
    };

    for (uint32_t i = 0; i < frames; ++i) {
        const vk::DescriptorBufferInfo buffer_info{
            .buffer = uniform_buffers_[i],
            .offset = 0,
            .range = sizeof(UniformBufferObject),
        };
        std::array<vk::WriteDescriptorSet, 3> descriptor_write{{
            {
                .dstSet          = descriptor_sets_[i],
                .dstBinding      = 0,
                .dstArrayElement = 0,
                .descriptorCount = 1,
                .descriptorType  = vk::DescriptorType::eUniformBuffer,
                .pBufferInfo     = &buffer_info
            },{
                .dstSet          = descriptor_sets_[i],
                .dstBinding      = 1,
                .dstArrayElement = 0,
                .descriptorCount = graphics::kMaxTextureSlots,
                .descriptorType  = vk::DescriptorType::eCombinedImageSampler,
                .pImageInfo      = infos.data()
            },{
                .dstSet          = descriptor_sets_[i],
                .dstBinding      = 2,
                .dstArrayElement = 0,
                .descriptorCount = 1,
                .descriptorType  = vk::DescriptorType::eCombinedImageSampler,
                .pImageInfo      = &accum_info
            }
        }};
        context_.device().updateDescriptorSets(descriptor_write, {});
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

    // 离屏捕获单独持有 2 条命令缓冲与 2 个 fence 避免和窗口帧互相覆盖
    vk::CommandBufferAllocateInfo offscreen_info{
        .commandPool = command_pool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 2
    };
    vk::raii::CommandBuffers offscreen =
        vk::raii::CommandBuffers(context_.device(), offscreen_info);
    offscreen_command_buffers_.reserve(2);
    for (auto& command : offscreen) {
        offscreen_command_buffers_.push_back(std::move(command));
    }
    offscreen_stats_.command_allocations = offscreen_command_buffers_.size();

    offscreen_fences_.reserve(2);
    for (uint32_t i = 0; i < 2; ++i) {
        offscreen_fences_.emplace_back(
            context_.device(),
            vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled});
    }
    readback_slots_.resize(2);
}

float Renderer::current_time_seconds() const
{
    return explicit_time_seconds_.value_or(now_seconds());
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
        .time = current_time_seconds(),
        .inv_pixel_scale = 1.0f / pixel_scale_,
        // 纹理槽序号是每批的（record_batches 重推） 帧级常量用白色占位
        .texture_index = graphics::kWhiteSlot,
        .clip_count = 0,
        .clip_rects = {},
        .clip_radii = {}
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
    draw_list_.set_texture(d.texture());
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
    ++frame_stats_.frame_count;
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
    raytrace_accum_requested_ = false;

    // 动态字号开关会影响字形采样器（放大基准字形用就近） 换档时重写字体槽描述符
    if (fonts_.atlas().dynamic_sizes() != dynamic_sizes_) {
        dynamic_sizes_ = fonts_.atlas().dynamic_sizes();
        update_font_sampler_descriptors();
    }
}

void Renderer::append_scene3d(const graphics::Scene3D& scene, glm::vec2 clip)
{
    if (scene.draws.empty() && scene.lines.empty() &&
        scene.grid.mesh == graphics::kInvalidMesh && scene.noises.empty()
        && scene.raytracers.empty() && scene.light2ds.empty()) {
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
                          scene.debug_depth_far, scene.specular_strength};
    const glm::vec4 shading{scene.normal_map_strength, scene.naive_normal_matrix ? 1.0f : 0.0f,
                            static_cast<float>(scene.light_model), scene.shininess};
    for (const auto& item : scene.draws) {
        if (!has_mesh(item.mesh)) continue;
        draw_list_.set_mesh(item.mesh);
        draw_list_.batch().push.set(graphics::ScenePush{
            .model = item.model,
            .tint = item.tint,
            .debug = debug,
            .texture = glm::vec4(static_cast<float>(resolve_texture_index(item.texture)),
                                 static_cast<float>(resolve_texture_index(item.normal_texture)),
                                 scene.light_ambient, scene.light_intensity),
            .shading = shading,
        });
    }

    // 线框：在实体面之后画 深度测试开、深度写关
    if (!scene.lines.empty()) {
        draw_list_.set_pipeline(scene3d_line_pipeline_);
        const glm::vec4 line_debug{static_cast<float>(graphics::ShadeMode::Unlit),
                                   scene.debug_depth_near, scene.debug_depth_far, 0.0f};
        for (const auto& item : scene.lines) {
            if (!has_mesh(item.mesh)) continue;
            draw_list_.set_mesh(item.mesh);
            draw_list_.batch().push.set(graphics::ScenePush{
                .model = item.model,
                .tint = item.tint,
                .debug = line_debug,
                .texture = glm::vec4(static_cast<float>(graphics::kWhiteSlot), 0.0f,
                                     scene.light_ambient, scene.light_intensity),
            });
        }
    }

    // 光线追踪画面：屏幕空间 quad 不测深度 画在实体/线框之后 噪声之前
    if (!scene.raytracers.empty()) {
        // 单条光追批走时间累积 pre-pass；多条时保持直接绘制
        raytrace_accum_requested_ = scene.raytracers.size() == 1 &&
                                    has_mesh(scene.raytracers[0].mesh);
        if (raytrace_accum_requested_) raytrace_pending_push_ = scene.raytracers[0].push;
        draw_list_.set_pipeline(raytrace_pipeline_);
        draw_list_.set_texture(graphics::TextureSlot::White);
        for (const auto& item : scene.raytracers) {
            if (!has_mesh(item.mesh)) continue;
            draw_list_.set_mesh(item.mesh);
            draw_list_.batch().push.set(item.push);
        }
    }

    // 2D 物理光照：屏幕空间 quad 画在 raytrace 之后 噪声之前
    if (!scene.light2ds.empty()) {
        draw_list_.set_pipeline(light2d_pipeline_);
        draw_list_.set_texture(graphics::TextureSlot::White);
        for (const auto& item : scene.light2ds) {
            if (!has_mesh(item.mesh)) continue;
            draw_list_.set_mesh(item.mesh);
            draw_list_.batch().push.set(item.push);
        }
    }

    // 噪声矩形：屏幕空间 不测深度 盖在 3D 上面
    if (!scene.noises.empty()) {
        draw_list_.set_pipeline(noise_pipeline_);
        draw_list_.set_texture(graphics::TextureSlot::White);
        for (const auto& item : scene.noises) {
            if (!has_mesh(item.mesh)) continue;
            draw_list_.set_mesh(item.mesh);
            draw_list_.batch().push.set(item.push);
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

void Renderer::begin_rendering_load(vk::raii::CommandBuffer& command_buffer,
                                    const RenderTarget& target)
{
    vk::RenderingAttachmentInfo color_attachment{
        .imageView = target.view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    const vk::RenderingInfo rendering_info{
        .renderArea = {.offset = {0, 0}, .extent = target.extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color_attachment,
    };
    command_buffer.beginRendering(rendering_info);
    command_buffer.setViewport(0, vk::Viewport(0, 0, static_cast<float>(target.extent.width),
                                               static_cast<float>(target.extent.height), 0.0f,
                                               1.0f));
    command_buffer.setScissor(0, vk::Rect2D(vk::Offset2D(0, 0), target.extent));
}

void Renderer::ensure_inspector_source(vk::Extent2D extent, vk::Format format)
{
    if (extent.width == 0 || extent.height == 0) return;
    if (inspector_source_.valid && inspector_source_.extent == extent &&
        inspector_source_.format == format) {
        return;
    }
    if (inspector_source_.valid) context_.graphics_queue().waitIdle();
    inspector_source_.image = nullptr;
    inspector_source_.memory = nullptr;
    inspector_source_.valid = false;
    auto [image, memory] = resources_.create_image(
        extent.width, extent.height, format, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eDeviceLocal);
    inspector_source_.image = std::move(image);
    inspector_source_.memory = std::move(memory);
    inspector_source_.extent = extent;
    inspector_source_.format = format;
    inspector_source_.layout = vk::ImageLayout::eUndefined;
    inspector_source_.valid = true;
}

void Renderer::end_frame(const FrameContext& frame)
{
    if (!frame_open_) return;
    frame_open_ = false;

    const RenderTarget& target = active_target_;
    const uint32_t index = frame.frame_index;

    const std::size_t main_batch_end = draw_list_.batches().size();
    if (inspector_frame_.enabled && inspector_frame_.overlay != nullptr) {
        reset_scissor();
        draw_list_.set_texture(inspector_frame_.overlay->texture());
        draw_list_.set_pixel_scale(pixel_scale_);
        inspector_frame_.overlay->append_to(draw_list_);
    }
    const std::size_t total_batches = draw_list_.batches().size();
    frame_stats_.draw = graphics::collect_draw_stats(
        draw_list_,
        static_cast<float>(target.extent.width),
        static_cast<float>(target.extent.height));

    fonts_.sync_texture();
    update_uniform_buffer(index, target.extent);
    if (raytrace_accum_submitted_) {
        context_.device().waitForFences(raytrace_accum_fence_, vk::True, UINT64_MAX);
        raytrace_accum_submitted_ = false;
    }
    prepare_raytrace_accumulation(target);
    if (inspector_frame_.enabled) {
        ensure_inspector_source(target.extent, target.format);
    }

    auto& command_buffer = command_buffers_[index];
    command_buffer.reset();
    command_buffer.begin({});
    update_push_constants(index, target);
    upload_vertex_data(command_buffer, index);
    draw_raytrace_accum_prepass(command_buffer, target, index);
    begin_rendering(command_buffer, target, clear_color_);
    record_batches(command_buffer, target, index, pixel_scale_, 0, main_batch_end);
    if (!inspector_frame_.enabled) {
        end_rendering(command_buffer, target);
        inspector_frame_ = {};
    } else {
        command_buffer.endRendering();
        const InspectorFrame& ins = inspector_frame_;
        const bool has_source = inspector_source_.valid && ins.source_width > 0 &&
                                ins.source_height > 0 && ins.dest_width > 0 &&
                                ins.dest_height > 0;
        if (has_source) {
            RenderTarget source_target;
            source_target.image = *inspector_source_.image;
            source_target.extent = inspector_source_.extent;
            source_target.format = inspector_source_.format;
            const auto transition_source = [&](vk::ImageLayout old_layout,
                                               vk::ImageLayout new_layout,
                                               vk::AccessFlags2 src_access,
                                               vk::AccessFlags2 dst_access,
                                               vk::PipelineStageFlags2 src_stage,
                                               vk::PipelineStageFlags2 dst_stage) {
                transition_image_layout(command_buffer, source_target, old_layout, new_layout,
                                        src_access, dst_access, src_stage, dst_stage);
            };
            const bool copy_source = !ins.freeze ||
                                     inspector_source_.layout == vk::ImageLayout::eUndefined;
            if (copy_source) {
                transition_image_layout(
                    command_buffer, target, vk::ImageLayout::eColorAttachmentOptimal,
                    vk::ImageLayout::eTransferSrcOptimal,
                    vk::AccessFlagBits2::eColorAttachmentWrite,
                    vk::AccessFlagBits2::eTransferRead,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::PipelineStageFlagBits2::eTransfer);
                vk::AccessFlags2 src_access{};
                vk::PipelineStageFlags2 src_stage = vk::PipelineStageFlagBits2::eTopOfPipe;
                if (inspector_source_.layout == vk::ImageLayout::eTransferSrcOptimal) {
                    src_access = vk::AccessFlagBits2::eTransferRead;
                    src_stage = vk::PipelineStageFlagBits2::eTransfer;
                }
                transition_source(inspector_source_.layout,
                                  vk::ImageLayout::eTransferDstOptimal, src_access,
                                  vk::AccessFlagBits2::eTransferWrite, src_stage,
                                  vk::PipelineStageFlagBits2::eTransfer);
                const vk::ImageCopy copy{
                    .srcSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                    .srcOffset = {0, 0, 0},
                    .dstSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
                    .dstOffset = {0, 0, 0},
                    .extent = {target.extent.width, target.extent.height, 1},
                };
                command_buffer.copyImage(target.image,
                                         vk::ImageLayout::eTransferSrcOptimal,
                                         *inspector_source_.image,
                                         vk::ImageLayout::eTransferDstOptimal, copy);
                transition_source(vk::ImageLayout::eTransferDstOptimal,
                                  vk::ImageLayout::eTransferSrcOptimal,
                                  vk::AccessFlagBits2::eTransferWrite,
                                  vk::AccessFlagBits2::eTransferRead,
                                  vk::PipelineStageFlagBits2::eTransfer,
                                  vk::PipelineStageFlagBits2::eTransfer);
                inspector_source_.layout = vk::ImageLayout::eTransferSrcOptimal;
                transition_image_layout(
                    command_buffer, target, vk::ImageLayout::eTransferSrcOptimal,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::AccessFlagBits2::eTransferRead,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::PipelineStageFlagBits2::eTransfer);
            } else if (inspector_source_.layout == vk::ImageLayout::eTransferSrcOptimal) {
                transition_image_layout(
                    command_buffer, target, vk::ImageLayout::eColorAttachmentOptimal,
                    vk::ImageLayout::eTransferDstOptimal,
                    vk::AccessFlagBits2::eColorAttachmentWrite,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::PipelineStageFlagBits2::eTransfer);
            }

            if (inspector_source_.layout == vk::ImageLayout::eTransferSrcOptimal) {
                const auto& source_extent = inspector_source_.extent;
                std::int32_t sx = std::clamp(ins.source_x, 0, static_cast<std::int32_t>(source_extent.width));
                std::int32_t sy = std::clamp(ins.source_y, 0, static_cast<std::int32_t>(source_extent.height));
                std::uint32_t sw = std::min(ins.source_width, source_extent.width - static_cast<std::uint32_t>(sx));
                std::uint32_t sh = std::min(ins.source_height, source_extent.height - static_cast<std::uint32_t>(sy));
                std::int32_t dx = std::clamp(ins.dest_x, 0, static_cast<std::int32_t>(target.extent.width));
                std::int32_t dy = std::clamp(ins.dest_y, 0, static_cast<std::int32_t>(target.extent.height));
                std::uint32_t dw = std::min(ins.dest_width, target.extent.width - static_cast<std::uint32_t>(dx));
                std::uint32_t dh = std::min(ins.dest_height, target.extent.height - static_cast<std::uint32_t>(dy));
                if (sw > 0 && sh > 0 && dw > 0 && dh > 0) {
                    vk::ImageBlit blit{};
                    blit.srcSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1};
                    blit.srcOffsets[0] = vk::Offset3D{sx, sy, 0};
                    blit.srcOffsets[1] = vk::Offset3D{sx + static_cast<std::int32_t>(sw),
                                                      sy + static_cast<std::int32_t>(sh), 0};
                    blit.dstSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1};
                    blit.dstOffsets[0] = vk::Offset3D{dx, dy, 0};
                    blit.dstOffsets[1] = vk::Offset3D{dx + static_cast<std::int32_t>(dw),
                                                      dy + static_cast<std::int32_t>(dh), 0};
                    command_buffer.blitImage(*inspector_source_.image,
                                             vk::ImageLayout::eTransferSrcOptimal,
                                             target.image,
                                             vk::ImageLayout::eTransferDstOptimal, blit,
                                             vk::Filter::eNearest);
                }
                transition_image_layout(
                    command_buffer, target, vk::ImageLayout::eTransferDstOptimal,
                    vk::ImageLayout::eColorAttachmentOptimal,
                    vk::AccessFlagBits2::eTransferWrite,
                    vk::AccessFlagBits2::eColorAttachmentWrite,
                    vk::PipelineStageFlagBits2::eTransfer,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput);
            }
        }
        begin_rendering_load(command_buffer, target);
        if (total_batches > main_batch_end) {
            record_batches(command_buffer, target, index, pixel_scale_, main_batch_end,
                           total_batches);
        }
        end_rendering(command_buffer, target);
        inspector_frame_ = {};
    }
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
    if (raytrace_accum_active_) {
        raytrace_accum_submitted_ = true;
        raytrace_accum_fence_ = frame.in_flight_fence;
    }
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
    if (target.initial_layout != vk::ImageLayout::eColorAttachmentOptimal) {
        vk::AccessFlags2 src_access{};
        vk::PipelineStageFlags2 src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        if (target.initial_layout == vk::ImageLayout::eTransferSrcOptimal) {
            src_access = vk::AccessFlagBits2::eTransferRead;
            src_stage = vk::PipelineStageFlagBits2::eTransfer;
        } else if (target.initial_layout == vk::ImageLayout::eShaderReadOnlyOptimal) {
            src_access = vk::AccessFlagBits2::eShaderRead;
            src_stage = vk::PipelineStageFlagBits2::eFragmentShader;
        } else if (target.initial_layout != vk::ImageLayout::eUndefined) {
            src_access = vk::AccessFlagBits2::eColorAttachmentWrite;
            src_stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
        }
        transition_image_layout(command_buffer, target, target.initial_layout,
                                vk::ImageLayout::eColorAttachmentOptimal, src_access,
                                vk::AccessFlagBits2::eColorAttachmentWrite, src_stage,
                                vk::PipelineStageFlagBits2::eColorAttachmentOutput);
    }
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
    CaptureOptions options;
    options.width = width;
    options.height = height;
    options.pixel_scale = pixel_scale;
    options.clear_color = clear_color_;
    graphics::FrameBuffer frame = capture_frame(&drawable, nullptr, options);
    return frame.valid() ? std::move(frame.pixels) : std::vector<unsigned char>{};
}

std::vector<unsigned char> Renderer::capture_scene3d(const graphics::Scene3D& scene,
                                                     uint32_t width, uint32_t height,
                                                     float pixel_scale)
{
    CaptureOptions options;
    options.width = width;
    options.height = height;
    options.pixel_scale = pixel_scale;
    options.clear_color = clear_color_;
    graphics::FrameBuffer frame = capture_frame(nullptr, &scene, options);
    return frame.valid() ? std::move(frame.pixels) : std::vector<unsigned char>{};
}

std::vector<unsigned char> Renderer::capture_scene3d(const graphics::Scene3D& scene,
                                                     const graphics::Drawable& overlay,
                                                     uint32_t width, uint32_t height,
                                                     float pixel_scale)
{
    CaptureOptions options;
    options.width = width;
    options.height = height;
    options.pixel_scale = pixel_scale;
    options.clear_color = clear_color_;
    graphics::FrameBuffer frame = capture_frame(&overlay, &scene, options);
    return frame.valid() ? std::move(frame.pixels) : std::vector<unsigned char>{};
}

graphics::FrameBuffer Renderer::capture_frame(const graphics::Drawable& drawable,
                                              const CaptureOptions& options)
{
    return capture_frame(&drawable, nullptr, options);
}

graphics::FrameBuffer Renderer::capture_frame(const graphics::Drawable* drawable,
                                              const graphics::Scene3D* scene,
                                              const CaptureOptions& options)
{
    CaptureTicket ticket = begin_capture_frame(drawable, scene, options);
    if (!ticket.valid()) return {};
    graphics::FrameBuffer out;
    if (!finish_capture_frame(ticket, out)) return {};
    return out;
}

void Renderer::ensure_readback(std::uint32_t slot, vk::DeviceSize bytes)
{
    if (slot >= readback_slots_.size()) readback_slots_.resize(slot + 1);
    ReadbackSlot& readback = readback_slots_[slot];
    if (readback.buffer != nullptr && readback.size == bytes && readback.mapped != nullptr) return;

    readback.mapped = nullptr;
    readback.buffer = nullptr;
    readback.memory = nullptr;
    readback.size = 0;
    auto [buffer, memory] = resources_.create_buffer(
        bytes, vk::BufferUsageFlagBits::eTransferDst,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    readback.buffer = std::move(buffer);
    readback.memory = std::move(memory);
    readback.size = bytes;
    readback.mapped = readback.memory.mapMemory(0, bytes);
    ++offscreen_stats_.readback_allocations;
}

void Renderer::finalize_capture_slot(std::uint32_t slot)
{
    if (slot >= capture_slots_.size() || !capture_slots_[slot].active) return;
    CaptureSlotState& state = capture_slots_[slot];
    const std::uint32_t ticket = state.ticket;
    const vk::Result waited =
        context_.device().waitForFences(*offscreen_fences_[slot], vk::True, UINT64_MAX);
    if (waited != vk::Result::eSuccess) {
        throw std::runtime_error("[Renderer] offscreen capture fence wait failed");
    }

    auto pending = pending_captures_.find(ticket);
    if (pending != pending_captures_.end() && !pending->second.ready) {
        PendingCapture& info = pending->second;
        ReadbackSlot& readback = readback_slots_[slot];
        graphics::FrameBuffer& frame = info.frame;
        frame.width = info.width;
        frame.height = info.height;
        frame.row_stride = info.width * 4u;
        frame.format = graphics::FrameFormat::RGBA8Srgb;
        frame.premultiplied_alpha = true;
        frame.top_left_origin = true;
        frame.pixels.resize(frame.byte_size());
        if (readback.mapped != nullptr) {
            std::memcpy(frame.pixels.data(), readback.mapped, frame.pixels.size());
        }
        info.ready = true;
    }
    state.active = false;
    state.ticket = 0;
}

Renderer::CaptureTicket Renderer::begin_capture_frame(const graphics::Drawable* drawable,
                                                      const graphics::Scene3D* scene,
                                                      const CaptureOptions& options)
{
    if (options.width == 0 || options.height == 0) return {};
    if (offscreen_command_buffers_.size() < 2 || offscreen_fences_.size() < 2) return {};

    const std::uint32_t slot = next_capture_slot_ % 2u;
    next_capture_slot_ = (slot + 1u) % 2u;
    if (capture_slots_[slot].active) {
        // 槽位资源要被覆盖 先把旧 ticket 的结果搬到 pending 缓存 不丢像素
        finalize_capture_slot(slot);
    }
    const vk::Result slot_wait =
        context_.device().waitForFences(*offscreen_fences_[slot], vk::True, UINT64_MAX);
    if (slot_wait != vk::Result::eSuccess) {
        throw std::runtime_error("[Renderer] offscreen slot fence wait failed");
    }

    RenderTargetSpec spec;
    spec.width = options.width;
    spec.height = options.height;
    spec.color_format = vk::Format::eR8G8B8A8Srgb;
    spec.with_depth = true;
    const bool allocated = offscreen_target_.ensure(context_, resources_, spec);
    if (allocated) ++offscreen_stats_.target_allocations;
    else ++offscreen_stats_.target_reuses;
    const RenderTarget target = offscreen_target_.render_target();

    const vk::DeviceSize bytes = static_cast<vk::DeviceSize>(options.width) * options.height * 4u;
    ensure_readback(slot, bytes);

    auto& command_buffer = offscreen_command_buffers_[slot];
    command_buffer.reset();
    command_buffer.begin({});
    record_offscreen_capture(slot, drawable, scene, options, target);
    command_buffer.end();
    offscreen_target_.set_color_layout(vk::ImageLayout::eTransferSrcOptimal);

    const std::uint32_t ticket_id = next_capture_ticket_++;
    PendingCapture pending;
    pending.slot = slot;
    pending.width = options.width;
    pending.height = options.height;
    pending_captures_.emplace(ticket_id, std::move(pending));
    capture_slots_[slot].active = true;
    capture_slots_[slot].ticket = ticket_id;

    context_.device().resetFences(*offscreen_fences_[slot]);
    vk::CommandBuffer raw_command = *command_buffer;
    const vk::SubmitInfo submit_info{
        .commandBufferCount = 1,
        .pCommandBuffers = &raw_command,
    };
    context_.graphics_queue().submit(submit_info, *offscreen_fences_[slot]);
    ++offscreen_stats_.captures;
    return {ticket_id};
}

bool Renderer::poll_capture_frame(CaptureTicket ticket)
{
    if (!ticket.valid()) return false;
    auto it = pending_captures_.find(ticket.id);
    if (it == pending_captures_.end()) return false;
    if (it->second.ready) return true;
    const std::uint32_t slot = it->second.slot;
    if ((*context_.device()).getFenceStatus(*offscreen_fences_[slot]) != vk::Result::eSuccess) {
        return false;
    }
    finalize_capture_slot(slot);
    auto updated = pending_captures_.find(ticket.id);
    return updated != pending_captures_.end() && updated->second.ready;
}

bool Renderer::finish_capture_frame(CaptureTicket ticket, graphics::FrameBuffer& out)
{
    if (!ticket.valid()) return false;
    auto it = pending_captures_.find(ticket.id);
    if (it == pending_captures_.end()) return false;
    if (!it->second.ready) {
        const std::uint32_t slot = it->second.slot;
        if (capture_slots_[slot].active && capture_slots_[slot].ticket == ticket.id) {
            finalize_capture_slot(slot);
        }
        it = pending_captures_.find(ticket.id);
        if (it == pending_captures_.end() || !it->second.ready) return false;
    }
    out = std::move(it->second.frame);
    pending_captures_.erase(it);
    return true;
}

void Renderer::record_offscreen_capture(std::uint32_t slot, const graphics::Drawable* drawable,
                                       const graphics::Scene3D* scene,
                                       const CaptureOptions& options,
                                       const RenderTarget& target)
{
    const float pixel_scale = options.pixel_scale > 0.0f ? options.pixel_scale : 1.0f;
    const std::uint32_t width = target.extent.width;
    const std::uint32_t height = target.extent.height;
    const std::optional<float> saved_time = explicit_time_seconds_;
    if (options.time_seconds.has_value()) explicit_time_seconds_ = options.time_seconds;
    last_capture_time_seconds_ = current_time_seconds();

    draw_list_.clear();
    draw_list_.set_full_clip({0.0f, 0.0f,
                              static_cast<float>(width) / pixel_scale,
                              static_cast<float>(height) / pixel_scale});
    draw_list_.set_pixel_scale(pixel_scale);

    scene_camera_valid_ = scene != nullptr;
    if (scene != nullptr) {
        scene_camera_ = scene->camera;
        scene_light_ = scene->light_direction;
        append_scene3d(*scene, {static_cast<float>(width), static_cast<float>(height)});
    }
    if (drawable != nullptr) {
        draw_list_.set_texture(drawable->texture());
        drawable->append_to(draw_list_);
    }
    fonts_.sync_texture();

    prepare_raytrace_accumulation(target);

    auto& command_buffer = offscreen_command_buffers_[slot];
    upload_vertex_data(command_buffer, slot);
    draw_raytrace_accum_prepass(command_buffer, target, slot);

    const float logical_w = static_cast<float>(width) / pixel_scale;
    const float logical_h = static_cast<float>(height) / pixel_scale;
    frame_push_ = PushConstant{
        .scale = glm::vec2(2.0f / logical_w, 2.0f / logical_h),
        .translate = glm::vec2(-1.0f, -1.0f),
        .time = current_time_seconds(),
        .inv_pixel_scale = 1.0f / pixel_scale,
        .texture_index = graphics::kWhiteSlot,
        .clip_count = 0,
        .clip_rects = {},
        .clip_radii = {}
    };
    command_buffer.pushConstants<PushConstant>(
        *pipeline_layout(), vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0,
        frame_push_);

    update_uniform_buffer(slot, target.extent);
    begin_rendering(command_buffer, target, options.clear_color);
    record_batches(command_buffer, target, slot, pixel_scale);
    end_rendering(command_buffer, target);

    const vk::BufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
        .imageOffset = {0, 0, 0},
        .imageExtent = {width, height, 1},
    };
    command_buffer.copyImageToBuffer(offscreen_target_.image(),
                                     vk::ImageLayout::eTransferSrcOptimal,
                                     *readback_slots_[slot].buffer, region);

    draw_list_.clear();
    scene_camera_valid_ = false;
    if (options.time_seconds.has_value()) explicit_time_seconds_ = saved_time;
}

void Renderer::record_batches(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                              uint32_t frame_index, float scale, std::size_t begin_batch,
                              std::size_t end_batch)
{
    // bound_id 用“尚未绑定”哨兵值：kDefaultPipeline 本身是合法值 不能当哨兵
    PipelineId bound_id = PipelineCache::kInvalid;
    const auto& all_batches = draw_list_.batches();
    if (begin_batch > all_batches.size()) return;
    if (end_batch > all_batches.size()) end_batch = all_batches.size();
    for (std::size_t batch_index = begin_batch; batch_index < end_batch; ++batch_index) {
        const auto& batch = all_batches[batch_index];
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

        PipelineId pipeline_id =
            batch.pipeline == graphics::kDefaultPipeline ? ui_pipeline_ : batch.pipeline;
        // 累积模式下 主目标只画合成结果 真正的光追在 pre-pass 已写入历史纹理
        if (raytrace_accum_active_ && pipeline_id == raytrace_pipeline_) {
            pipeline_id = raytrace_composite_pipeline_;
        }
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
            // 纹理槽序号是每批的：先拷贝帧级常量再改纹理槽
            PushConstant push = frame_push_;
            push.texture_index = resolve_texture_index(batch.texture);
            push.clip_count = batch.clip_count;
            for (uint32_t ci = 0; ci < 4; ++ci) {
                push.clip_rects[ci] = batch.clip_rects[ci];
                push.clip_radii[ci] = batch.clip_radii[ci];
            }
            command_buffer.pushConstants<PushConstant>(
                *pipelines_.layout(ui_pipeline_),
                vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, push);
        } else if (batch.push.size > 0) {
            command_buffer.pushConstants(*pipelines_.layout(pipeline_id),
                                         vk::ShaderStageFlagBits::eVertex |
                                             vk::ShaderStageFlagBits::eFragment,
                                         0, batch.push.size, batch.push.bytes.data());
        }

        // 描述符集每帧只有一个（binding 1 是纹理数组）
        command_buffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics,
                                          *pipelines_.layout(pipeline_id), 0,
            *descriptor_sets_[frame_index], nullptr);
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
