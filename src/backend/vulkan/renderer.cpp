#include "renderer.hpp"
#include "../asset_path.hpp"
#include "../../graphics/triangle.hpp"
#include "../../graphics/font_atlas_builder.hpp"
#include "../../graphics/rectangle.hpp"

#include <fstream>
#include <chrono>
#include <iostream>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>


namespace xel::backend::vulkan
{
Renderer::Renderer(VulkanContext& context, VulkanResources& resources, FontAtlasOwner& fonts)
: context_{context}, resources_{resources}, fonts_{fonts}
{
    create_descriptor_set_layout();
    create_command_pool();
    create_white_texture();
    create_placeholder_texture();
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

void Renderer::create_descriptor_set_layout()
{
    std::array<vk::DescriptorSetLayoutBinding, 2> ubo_layout_bindings{{
        {
            .binding = 0,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .descriptorCount = 1,
            .stageFlags = vk::ShaderStageFlagBits::eVertex
        },{
            .binding = 1,
            .descriptorType = vk::DescriptorType::eCombinedImageSampler,
            .descriptorCount = 1,
            .stageFlags = vk::ShaderStageFlagBits::eFragment
        }
    }};
    vk::DescriptorSetLayoutCreateInfo layout_info{
        .bindingCount = static_cast<uint32_t>(ubo_layout_bindings.size()),
        .pBindings = ubo_layout_bindings.data()
    };
    descriptor_set_layout_ = vk::raii::DescriptorSetLayout{context_.device(), layout_info};
}

const vk::raii::Pipeline& Renderer::pipeline_for(vk::Format color_format)
{
    const auto it = pipelines_.find(color_format);
    if (it != pipelines_.end()) return it->second;
    auto [inserted, ok] = pipelines_.emplace(color_format, create_pipeline_for(color_format));
    (void)ok;
    return inserted->second;
}

vk::raii::Pipeline Renderer::create_pipeline_for(vk::Format color_format)
{
    // 作色器
    vk::raii::ShaderModule shader_module = create_shader_module(read_file(require_asset("shaders/ui.slang.spv").string()));

    vk::PipelineShaderStageCreateInfo vertex_shader_info{
        .stage = vk::ShaderStageFlagBits::eVertex,
        .module = shader_module,
        .pName = "vertMain"
    };

    vk::PipelineShaderStageCreateInfo fragment_shader_info{
        .stage = vk::ShaderStageFlagBits::eFragment,
        .module = shader_module,
        .pName = "fragMain"
    };

    vk::PipelineShaderStageCreateInfo shader_stages[] = {
        vertex_shader_info,
        fragment_shader_info
    };

    // 推送常量
    vk::PushConstantRange push_constant_range{vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, sizeof(PushConstant)};

    // 动态状态
    std::vector<vk::DynamicState> dynamic_states = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor
    };

    vk::PipelineDynamicStateCreateInfo dynamic_state_info{
        .dynamicStateCount = static_cast<uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data()
    };

    // 顶点输入
    auto vertex_binding = vertex_binding_description();
    auto vertex_attributes = vertex_attribute_descriptions();
    vk::PipelineVertexInputStateCreateInfo vertex_input_info{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertex_binding,
        .vertexAttributeDescriptionCount = static_cast<uint32_t>(vertex_attributes.size()),
        .pVertexAttributeDescriptions = vertex_attributes.data()
    };
    vk::PipelineInputAssemblyStateCreateInfo input_assembly_info{
        .topology = vk::PrimitiveTopology::eTriangleList
    };

    // 视口与裁剪：viewerport/scissor 都是 dynamic state，每帧由命令缓冲覆盖，
    // 这里的初值只是为了满足 pipeline 创建时的校验。
    vk::Viewport viewport{
        .x = 0.0f,
        .y = 0.0f,
        .width = 1.0f,
        .height = 1.0f,
        .minDepth = 0.0f,
        .maxDepth = 1.0f
    };

    vk::Rect2D scissor{
        .offset = vk::Offset2D{0, 0},
        .extent = vk::Extent2D{1, 1}
    };

    vk::PipelineViewportStateCreateInfo viewport_state{
        .viewportCount = 1,
        .pViewports = &viewport,
        .scissorCount = 1,
        .pScissors = &scissor
    };

    // 光栅化
    vk::PipelineRasterizationStateCreateInfo rasterizer{
        .depthClampEnable        = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode             = vk::PolygonMode::eFill,
        .cullMode                = vk::CullModeFlagBits::eNone,
        .frontFace               = vk::FrontFace::eCounterClockwise,
        .depthBiasEnable         = vk::False,
        .lineWidth               = 1.0f
    };

    // 多重采样
    vk::PipelineMultisampleStateCreateInfo multisampling{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = vk::False
    };

    // 颜色混合
    vk::PipelineColorBlendAttachmentState color_blend_attachment{
        .blendEnable    = vk::True,
        .srcColorBlendFactor = vk::BlendFactor::eOne,
        .dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .colorBlendOp        = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eOne,
        // .dstAlphaBlendFactor = vk::BlendFactor::eZero,
        .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha,
        .alphaBlendOp        = vk::BlendOp::eAdd,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG | vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
    };

    vk::PipelineColorBlendStateCreateInfo color_blending{
        .logicOpEnable = vk::False,
        .logicOp = vk::LogicOp::eCopy,
        .attachmentCount = 1,
        .pAttachments = &color_blend_attachment
    };

    // 管线布局
    vk::PipelineLayoutCreateInfo pipeline_layout_info{
        .setLayoutCount = 1,
        .pSetLayouts = &*descriptor_set_layout_,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push_constant_range
    };

    pipeline_layout_ = vk::raii::PipelineLayout{context_.device(), pipeline_layout_info};

    // 图形管线
    vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo> pipeline_create_info_chain = {
        {.stageCount          = 2,
        .pStages             = shader_stages,
        .pVertexInputState   = &vertex_input_info,
        .pInputAssemblyState = &input_assembly_info,
        .pViewportState      = &viewport_state,
        .pRasterizationState = &rasterizer,
        .pMultisampleState   = &multisampling,
        .pColorBlendState    = &color_blending,
        .pDynamicState       = &dynamic_state_info,
        .layout              = pipeline_layout_,
        .renderPass          = nullptr},
        // pipeline rendering：输出格式来自调用方
        {.colorAttachmentCount = 1, .pColorAttachmentFormats = &color_format}
    };

    return vk::raii::Pipeline{context_.device(), nullptr, pipeline_create_info_chain.get<vk::GraphicsPipelineCreateInfo>()};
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

void Renderer::create_placeholder_texture()
{
    // 8×8 棋盘格：未加载的图片槽显示它，与「纯白纯色」区分开
    constexpr uint32_t kSize = 8;
    std::array<uint8_t, kSize * kSize * 4> pixels{};
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            const bool light = ((x / 2) + (y / 2)) % 2 == 0;
            const uint8_t value = light ? 90 : 60;
            const std::size_t i = (static_cast<std::size_t>(y) * kSize + x) * 4;
            pixels[i + 0] = value;
            pixels[i + 1] = value;
            pixels[i + 2] = value;
            pixels[i + 3] = 255;
        }
    }

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(pixels.size());
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    memcpy(data, pixels.data(), static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    std::tie(placeholder_image_, placeholder_memory_) = resources_.create_image(
        kSize, kSize, vk::Format::eR8G8B8A8Srgb, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    vk::raii::CommandBuffer cmd = resources_.begin_single_time_commands();
    resources_.transition_image_layout(cmd, placeholder_image_, vk::ImageLayout::eUndefined,
                            vk::ImageLayout::eTransferDstOptimal);
    resources_.copy_buffer_to_image(cmd, staging_buffer, placeholder_image_, kSize, kSize);
    resources_.transition_image_layout(cmd, placeholder_image_, vk::ImageLayout::eTransferDstOptimal,
                            vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(cmd));

    placeholder_view_ = resources_.create_image_view(*placeholder_image_, vk::Format::eR8G8B8A8Srgb);
}

bool Renderer::upload_texture(uint32_t image_index, uint32_t width, uint32_t height,
                              const unsigned char* rgba)
{
    if (image_index >= graphics::kMaxImageSlots || width == 0 || height == 0 || rgba == nullptr) {
        return false;
    }
    if (image_slots_.size() < graphics::kMaxImageSlots) {
        image_slots_.resize(graphics::kMaxImageSlots);
    }

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    memcpy(data, rgba, static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    ImageSlot& slot = image_slots_[image_index];
    // 尺寸可变：先丢掉旧的 view/image 再重建 Vulkan不支持原地改尺寸
    slot.view.clear();
    slot.image.clear();
    slot.memory.clear();

    std::tie(slot.image, slot.memory) = resources_.create_image(
        width, height, vk::Format::eR8G8B8A8Srgb, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    vk::raii::CommandBuffer cmd = resources_.begin_single_time_commands();
    resources_.transition_image_layout(cmd, slot.image, vk::ImageLayout::eUndefined,
                            vk::ImageLayout::eTransferDstOptimal);
    resources_.copy_buffer_to_image(cmd, staging_buffer, slot.image, width, height);
    resources_.transition_image_layout(cmd, slot.image, vk::ImageLayout::eTransferDstOptimal,
                            vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(cmd));

    slot.view = resources_.create_image_view(*slot.image, vk::Format::eR8G8B8A8Srgb);
    slot.width = width;
    slot.height = height;
    slot.valid = true;
    update_image_slot_descriptors(image_index);
    return true;
}

void Renderer::clear_texture(uint32_t image_index)
{
    if (image_index >= graphics::kMaxImageSlots || image_slots_.size() <= image_index) return;
    ImageSlot& slot = image_slots_[image_index];
    slot.view.clear();
    slot.image.clear();
    slot.memory.clear();
    slot.width = 0;
    slot.height = 0;
    slot.valid = false;
    update_image_slot_descriptors(image_index);
}

void Renderer::set_image_name(uint32_t image_index, std::string name)
{
    if (image_index >= graphics::kMaxImageSlots) return;
    if (image_slots_.size() < graphics::kMaxImageSlots) {
        image_slots_.resize(graphics::kMaxImageSlots);
    }
    image_slots_[image_index].name = std::move(name);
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
        const bool uploaded = i < image_slots_.size() && image_slots_[i].valid;
        graphics::TextureResource resource;
        resource.slot = graphics::image_slot(i);
        resource.detail = "image_index " + std::to_string(i);
        if (uploaded) {
            const ImageSlot& slot = image_slots_[i];
            resource.name = slot.name.empty() ? "image " + std::to_string(i) : slot.name;
            resource.width = slot.width;
            resource.height = slot.height;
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
    if (image_slots_.size() <= image_index) return;

    const uint32_t slot = graphics::image_slot(image_index);
    const ImageSlot& entry = image_slots_[image_index];

    vk::DescriptorImageInfo image_info{
        .sampler = fonts_.sampler(),
        .imageView = entry.valid ? *entry.view : *placeholder_view_,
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
    std::vector<vk::DescriptorSetLayout> layouts(MAX_FRAMES_IN_FLIGHT * slots, *descriptor_set_layout_);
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
            if (slot == static_cast<uint32_t>(graphics::TextureSlot::Texture)) {
                view = fonts_.view();
            } else if (slot >= graphics::kFirstImageSlot) {
                view = *placeholder_view_;
            }

            vk::DescriptorImageInfo image_info{
                .sampler = fonts_.sampler(),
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
    // 逻辑坐标 → NDC；viewport 仍是物理像素，因此整体被放大 pixel_scale_ 倍
    const float logical_w = static_cast<float>(extent.width) / pixel_scale_;
    const float logical_h = static_cast<float>(extent.height) / pixel_scale_;
    PushConstant push_constant{
        .scale      = glm::vec2(2.0f / logical_w, 2.0f / logical_h),
        .translate  = glm::vec2(-1.0f,                -1.0f),
        .time = static_cast<float>(glfwGetTime()),
        .inv_pixel_scale = 1.0f / pixel_scale_
    };
    command_buffers_[frame_index].pushConstants<PushConstant>(pipeline_layout_, vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0, push_constant);
}

void Renderer::update_uniform_buffer(uint32_t frame_index, vk::Extent2D extent)
{
    static auto start_time = std::chrono::high_resolution_clock::now();

    auto current_time = std::chrono::high_resolution_clock::now();
    float time = std::chrono::duration<float, std::chrono::seconds::period>(current_time - start_time).count();

    time /= 3.0f;

    UniformBufferObject ubo;
    ubo.model = glm::rotate(glm::mat4(1.0f), time * glm::radians(90.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    ubo.view = glm::lookAt(glm::vec3(1.0f, 1.0f, 1.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    ubo.proj = glm::perspective(glm::radians(45.0f), static_cast<float>(extent.width) / static_cast<float>(extent.height), 0.1f, 10.0f);
    memcpy(uniform_buffers_mapped_[frame_index], &ubo, sizeof(ubo));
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
    vk::RenderingInfo rendering_info = {
        .renderArea           = {.offset = {0, 0}, .extent = target.extent},
        .layerCount           = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments    = &attachment_info};

    command_buffer.beginRendering(rendering_info);
    command_buffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *pipeline_for(target.format));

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
    if (width == 0 || height == 0) return {};
    if (!(pixel_scale > 0.0f)) pixel_scale = 1.0f;

    context_.graphics_queue().waitIdle();

    // 只在导出时同步一次，且必须在 append_to 之后：
    // append_to 会按需加载新字号字形（revision 变化），提前同步会用到旧纹理
    draw_list_.clear();
    // 离屏不能用 reset_scissor()：它读 active_target_，而离屏帧还没开始
    // 直接按目标尺寸铺满裁剪区域 坐标是逻辑像素与 pixel_scale 无关
    draw_list_.set_full_clip({0.0f, 0.0f,
                              static_cast<float>(width) / pixel_scale,
                              static_cast<float>(height) / pixel_scale});
    draw_list_.set_texture(drawable.texture_slot());
    draw_list_.set_pixel_scale(pixel_scale);
    drawable.append_to(draw_list_);

    fonts_.sync_texture();

    // 离屏目标用自己的输出格式（RGBA），与交换链（BGRA）无关：
    // pipeline 按 format 缓存，不再需要为了复用管线而被迫用 BGRA 再逐像素交换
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

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferDst,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    // 离屏是单次命令缓冲，且前面已 waitIdle：固定用第 0 组缓冲
    upload_vertex_data(command_buffer, 0);

    const float logical_w = static_cast<float>(width) / pixel_scale;
    const float logical_h = static_cast<float>(height) / pixel_scale;
    const PushConstant push_constant{
        .scale = glm::vec2(2.0f / logical_w, 2.0f / logical_h),
        .translate = glm::vec2(-1.0f, -1.0f),
        .time = static_cast<float>(glfwGetTime()),
        .inv_pixel_scale = 1.0f / pixel_scale};
    command_buffer.pushConstants<PushConstant>(
        pipeline_layout_, vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment, 0,
        push_constant);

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
    return pixels;
}

void Renderer::record_batches(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                              uint32_t frame_index, float scale)
{
    for (const auto& batch : draw_list_.batches()) {
        if (batch.indices.empty()) continue;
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

        command_buffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, pipeline_layout_, 0,
            *descriptor_sets_[frame_index * graphics::kMaxTextureSlots + batch.texture_slot], nullptr);
        vk::Rect2D scissor{
            .offset = {x0, y0},
            .extent = {scissor_w, scissor_h}
        };
        command_buffer.setScissor(0, scissor);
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
    }
    if (total_vertex_bytes == 0 || total_index_bytes == 0) return;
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

vk::raii::ShaderModule Renderer::create_shader_module(const std::vector<char>& code) const {
    vk::ShaderModuleCreateInfo create_info{
        .codeSize = code.size() * sizeof(char),
        .pCode = reinterpret_cast<const uint32_t*>(code.data())
    };

    vk::raii::ShaderModule shader_module{context_.device(), create_info};

    return shader_module;
}

std::vector<char> Renderer::read_file(const std::string& filename)
{
    std::ifstream file(filename, std::ios::ate | std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("[File] failed to open: " + filename + "\nhint: ensure the shader was built into assets/shaders.");
    }
    std::vector<char> buffer(file.tellg());
    file.seekg(0, std::ios::beg);
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    file.close();
    return buffer;
}
} // namespace xel::backend::vulkan
