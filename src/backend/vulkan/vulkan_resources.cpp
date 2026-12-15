#include "vulkan_resources.hpp"

#include <stdexcept>

namespace xel::backend::vulkan
{
VulkanResources::VulkanResources(VulkanContext& context)
: context_{context}
{
    vk::CommandPoolCreateInfo pool_info{
        .flags = vk::CommandPoolCreateFlagBits::eTransient,
        .queueFamilyIndex = context_.queue_index()
    };
    upload_pool_ = vk::raii::CommandPool{context_.device(), pool_info};
}

vk::raii::CommandBuffer VulkanResources::begin_single_time_commands()
{
    vk::CommandBufferAllocateInfo alloc_info{
        .commandPool = upload_pool_,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = 1
    };
    vk::raii::CommandBuffer command_buffer =
        std::move(vk::raii::CommandBuffers(context_.device(), alloc_info).front());

    vk::CommandBufferBeginInfo begin_info{
        .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit
    };
    command_buffer.begin(begin_info);
    return command_buffer;
}

void VulkanResources::end_single_time_commands(vk::raii::CommandBuffer&& command_buffer)
{
    command_buffer.end();

    vk::SubmitInfo submit_info{
        .commandBufferCount = 1,
        .pCommandBuffers = &*command_buffer
    };
    context_.graphics_queue().submit(submit_info, nullptr);
    context_.graphics_queue().waitIdle();
}

std::pair<vk::raii::Image, vk::raii::DeviceMemory> VulkanResources::create_image(
    uint32_t width, uint32_t height, vk::Format format, vk::ImageTiling tiling,
    vk::ImageUsageFlags usage, vk::MemoryPropertyFlags properties, uint32_t mip_levels)
{
    vk::ImageCreateInfo image_info{
        .imageType   = vk::ImageType::e2D,
        .format      = format,
        .extent      = vk::Extent3D{width, height, 1},
        .mipLevels   = mip_levels,
        .arrayLayers = 1,
        .tiling      = tiling,
        .usage       = usage,
        .sharingMode = vk::SharingMode::eExclusive
    };
    vk::raii::Image image{context_.device(), image_info};

    vk::MemoryRequirements mem_requirements = image.getMemoryRequirements();
    vk::MemoryAllocateInfo alloc_info{
        .allocationSize = mem_requirements.size,
        .memoryTypeIndex = find_memory_type(mem_requirements.memoryTypeBits, properties)
    };
    vk::raii::DeviceMemory image_memory{context_.device(), alloc_info};
    image.bindMemory(image_memory, 0);
    return {std::move(image), std::move(image_memory)};
}

vk::raii::ImageView VulkanResources::create_image_view(const vk::Image& image, vk::Format format,
                                                      vk::ImageAspectFlags aspect,
                                                      uint32_t mip_levels)
{
    vk::ImageViewCreateInfo view_info{
        .image   = image,
        .viewType = vk::ImageViewType::e2D,
        .format   = format,
        .subresourceRange = {.aspectMask = aspect, .baseMipLevel = 0,
                             .levelCount = mip_levels, .baseArrayLayer = 0, .layerCount = 1}
    };
    return vk::raii::ImageView{context_.device(), view_info};
}

void VulkanResources::copy_buffer_to_image(vk::raii::CommandBuffer& command_buffer,
                                           const vk::raii::Buffer& buffer, vk::raii::Image& image,
                                           uint32_t width, uint32_t height,
                                           vk::ImageAspectFlags aspect)
{
    vk::BufferImageCopy region{
        .bufferOffset      = 0,
        .bufferRowLength   = 0,
        .bufferImageHeight = 0,
        .imageSubresource  = {.aspectMask = aspect, .mipLevel = 0,
                              .baseArrayLayer = 0, .layerCount = 1},
        .imageOffset       = vk::Offset3D{0, 0, 0},
        .imageExtent       = vk::Extent3D{width, height, 1}
    };
    command_buffer.copyBufferToImage(buffer, image, vk::ImageLayout::eTransferDstOptimal, region);
}

void VulkanResources::transition_image_layout(vk::raii::CommandBuffer& command_buffer,
                                              const vk::raii::Image& image,
                                              vk::ImageLayout old_layout, vk::ImageLayout new_layout,
                                              vk::ImageAspectFlags aspect)
{
    vk::ImageMemoryBarrier barrier{
        .oldLayout = old_layout,
        .newLayout = new_layout,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image,
        .subresourceRange = {.aspectMask = aspect, .levelCount = 1, .layerCount = 1}
    };
    vk::PipelineStageFlags source_stage;
    vk::PipelineStageFlags destination_stage;

    if (old_layout == vk::ImageLayout::eUndefined &&
        new_layout == vk::ImageLayout::eDepthStencilAttachmentOptimal) {
        barrier.srcAccessMask = {};
        barrier.dstAccessMask = vk::AccessFlagBits::eDepthStencilAttachmentRead |
                                vk::AccessFlagBits::eDepthStencilAttachmentWrite;
        source_stage      = vk::PipelineStageFlagBits::eTopOfPipe;
        destination_stage = vk::PipelineStageFlagBits::eEarlyFragmentTests;
    } else if (old_layout == vk::ImageLayout::eUndefined &&
        new_layout == vk::ImageLayout::eTransferDstOptimal) {
        barrier.srcAccessMask = {};
        barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;
        source_stage      = vk::PipelineStageFlagBits::eTopOfPipe;
        destination_stage = vk::PipelineStageFlagBits::eTransfer;
    } else if (old_layout == vk::ImageLayout::eShaderReadOnlyOptimal &&
               new_layout == vk::ImageLayout::eTransferDstOptimal) {
        barrier.srcAccessMask = vk::AccessFlagBits::eShaderRead;
        barrier.dstAccessMask = vk::AccessFlagBits::eTransferWrite;
        source_stage      = vk::PipelineStageFlagBits::eFragmentShader;
        destination_stage = vk::PipelineStageFlagBits::eTransfer;
    } else if (old_layout == vk::ImageLayout::eTransferDstOptimal &&
               new_layout == vk::ImageLayout::eShaderReadOnlyOptimal) {
        barrier.srcAccessMask = vk::AccessFlagBits::eTransferWrite;
        barrier.dstAccessMask = vk::AccessFlagBits::eShaderRead;
        source_stage      = vk::PipelineStageFlagBits::eTransfer;
        destination_stage = vk::PipelineStageFlagBits::eFragmentShader;
    } else {
        throw std::invalid_argument("[Vulkan] unsupported image layout transition");
    }
    command_buffer.pipelineBarrier(source_stage, destination_stage, {}, {}, nullptr, barrier);
}

std::pair<vk::raii::Buffer, vk::raii::DeviceMemory> VulkanResources::create_buffer(
    vk::DeviceSize size, vk::BufferUsageFlags usage, vk::MemoryPropertyFlags properties)
{
    vk::BufferCreateInfo buffer_info{
        .size = size,
        .usage = usage,
        .sharingMode = vk::SharingMode::eExclusive
    };
    vk::raii::Buffer buffer{context_.device(), buffer_info};
    vk::MemoryRequirements mem_requirements = buffer.getMemoryRequirements();
    vk::MemoryAllocateInfo alloc_info{
        .allocationSize = mem_requirements.size,
        .memoryTypeIndex = find_memory_type(mem_requirements.memoryTypeBits, properties)
    };
    vk::raii::DeviceMemory buffer_memory{context_.device(), alloc_info};
    buffer.bindMemory(*buffer_memory, 0);
    return {std::move(buffer), std::move(buffer_memory)};
}

void VulkanResources::copy_buffer(vk::raii::Buffer& src, vk::raii::Buffer& dst, vk::DeviceSize size)
{
    vk::raii::CommandBuffer command_buffer = begin_single_time_commands();
    command_buffer.copyBuffer(*src, *dst, vk::BufferCopy{.size = size});
    end_single_time_commands(std::move(command_buffer));
}

vk::Format VulkanResources::find_depth_format()
{
    // 只考虑纯深度格式：不需要模板 避免 aspect 变成 Depth|Stencil
    for (const vk::Format candidate : {vk::Format::eD32Sfloat, vk::Format::eD16Unorm}) {
        const vk::FormatProperties props = context_.physical_device().getFormatProperties(candidate);
        if (props.optimalTilingFeatures & vk::FormatFeatureFlagBits::eDepthStencilAttachment) {
            return candidate;
        }
    }
    throw std::runtime_error("[Vulkan] no supported depth attachment format");
}

uint32_t VulkanResources::find_memory_type(uint32_t type_filter, vk::MemoryPropertyFlags properties)
{
    vk::PhysicalDeviceMemoryProperties mem_properties = context_.physical_device().getMemoryProperties();
    for (uint32_t i = 0; i < mem_properties.memoryTypeCount; i++) {
        if ((type_filter & (1 << i)) &&
            (mem_properties.memoryTypes[i].propertyFlags & properties) == properties) {
            return i;
        }
    }
    throw std::runtime_error("[Vulkan] failed to find a suitable memory type");
}
} // namespace xel::backend::vulkan
