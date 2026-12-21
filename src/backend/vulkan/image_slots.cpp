#include "image_slots.hpp"

#include "../../graphics/drawable.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace xel::backend::vulkan
{
namespace
{
uint32_t mip_levels_for(uint32_t width, uint32_t height)
{
    const uint32_t size = std::max(width, height);
    uint32_t levels = 1;
    while ((1u << levels) <= size) ++levels;
    return levels;
}
} // namespace

ImageSlots::ImageSlots(VulkanContext& context, VulkanResources& resources)
: context_{context}, resources_{resources}
{
    slots_.resize(graphics::kMaxImageSlots);
    // 倒序入栈：最小槽号先出 便于调试时认号
    free_slots_.reserve(graphics::kMaxImageSlots);
    for (uint32_t i = graphics::kMaxImageSlots; i > 0; --i) free_slots_.push_back(i - 1);
    create_placeholder();
    create_samplers();
}

void ImageSlots::create_placeholder()
{
    // 8×8 棋盘：未上传 / 失效句柄显示它 和「纯白纯色」区分开
    constexpr uint32_t kSize = 8;
    std::array<uint8_t, kSize * kSize * 4> pixels{};
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            const uint8_t value = ((x / 2) + (y / 2)) % 2 == 0 ? 90 : 60;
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
    std::memcpy(data, pixels.data(), static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    std::tie(placeholder_image_, placeholder_memory_) = resources_.create_image(
        kSize, kSize, vk::Format::eR8G8B8A8Srgb, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    vk::raii::CommandBuffer cmd = resources_.begin_single_time_commands();
    resources_.transition_image_layout(cmd, placeholder_image_, vk::ImageLayout::eUndefined,
                                       vk::ImageLayout::eTransferDstOptimal);
    resources_.copy_buffer_to_image(cmd, staging_buffer, placeholder_image_, kSize, kSize);
    resources_.transition_image_layout(cmd, placeholder_image_,
                                       vk::ImageLayout::eTransferDstOptimal,
                                       vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(cmd));

    placeholder_view_ =
        resources_.create_image_view(*placeholder_image_, vk::Format::eR8G8B8A8Srgb);
}

void ImageSlots::create_samplers()
{
    // 图片槽支持线性（普通图片）与最近邻（像素画材质图）两种过滤
    const auto make = [&](vk::SamplerAddressMode mode, vk::Filter filter, float max_lod) {
        vk::SamplerCreateInfo info{
            .magFilter = filter,
            .minFilter = filter,
            .mipmapMode = filter == vk::Filter::eNearest ? vk::SamplerMipmapMode::eNearest
                                                         : vk::SamplerMipmapMode::eLinear,
            .addressModeU = mode,
            .addressModeV = mode,
            .addressModeW = mode,
            .mipLodBias = 0.0f,
            .anisotropyEnable = vk::False,
            .maxAnisotropy = 1.0f,
            .compareEnable = vk::False,
            .compareOp = vk::CompareOp::eAlways,
            .minLod = 0.0f,
            .maxLod = max_lod,
        };
        return vk::raii::Sampler{context_.device(), info};
    };
    clamp_sampler_ = make(vk::SamplerAddressMode::eClampToEdge, vk::Filter::eLinear, 16.0f);
    repeat_sampler_ = make(vk::SamplerAddressMode::eRepeat, vk::Filter::eLinear, 16.0f);
    nearest_clamp_sampler_ =
        make(vk::SamplerAddressMode::eClampToEdge, vk::Filter::eNearest, 0.0f);
    nearest_repeat_sampler_ =
        make(vk::SamplerAddressMode::eRepeat, vk::Filter::eNearest, 0.0f);
}

// 入口前提：所有 level 已在 TransferDstOptimal level 0 已写入像素
// 出口：所有 level 都在 ShaderReadOnlyOptimal
void ImageSlots::generate_mipmaps(vk::raii::CommandBuffer& command_buffer,
                                 const vk::raii::Image& image, uint32_t width, uint32_t height,
                                 uint32_t mip_levels, vk::ImageAspectFlags aspect)
{
    const auto barrier = [&](uint32_t level, vk::ImageLayout old_layout,
                             vk::ImageLayout new_layout, vk::AccessFlags src_access,
                             vk::AccessFlags dst_access, vk::PipelineStageFlags src_stage,
                             vk::PipelineStageFlags dst_stage) {
        const vk::ImageMemoryBarrier image_barrier{
            .srcAccessMask = src_access,
            .dstAccessMask = dst_access,
            .oldLayout = old_layout,
            .newLayout = new_layout,
            .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
            .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
            .image = *image,
            .subresourceRange = {.aspectMask = aspect,
                                 .baseMipLevel = level,
                                 .levelCount = 1,
                                 .baseArrayLayer = 0,
                                 .layerCount = 1},
        };
        command_buffer.pipelineBarrier(src_stage, dst_stage, {}, {}, {}, image_barrier);
    };

    int32_t mip_width = static_cast<int32_t>(width);
    int32_t mip_height = static_cast<int32_t>(height);
    for (uint32_t level = 1; level < mip_levels; ++level) {
        barrier(level - 1, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eTransferSrcOptimal,
                vk::AccessFlagBits::eTransferWrite, vk::AccessFlagBits::eTransferRead,
                vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eTransfer);

        vk::ImageBlit blit{};
        blit.srcSubresource = {.aspectMask = aspect,
                               .mipLevel = level - 1,
                               .baseArrayLayer = 0,
                               .layerCount = 1};
        blit.srcOffsets[0] = vk::Offset3D{0, 0, 0};
        blit.srcOffsets[1] = vk::Offset3D{mip_width, mip_height, 1};
        blit.dstSubresource = {.aspectMask = aspect,
                               .mipLevel = level,
                               .baseArrayLayer = 0,
                               .layerCount = 1};
        blit.dstOffsets[0] = vk::Offset3D{0, 0, 0};
        blit.dstOffsets[1] =
            vk::Offset3D{std::max(1, mip_width / 2), std::max(1, mip_height / 2), 1};
        command_buffer.blitImage(*image, vk::ImageLayout::eTransferSrcOptimal, *image,
                                 vk::ImageLayout::eTransferDstOptimal, blit, vk::Filter::eLinear);

        mip_width = std::max(1, mip_width / 2);
        mip_height = std::max(1, mip_height / 2);
    }

    // 收尾：除最后一级（从 Dst 直接走）外 其余都在 Src
    for (uint32_t level = 0; level < mip_levels; ++level) {
        const bool from_src = level + 1 < mip_levels;
        barrier(level,
                from_src ? vk::ImageLayout::eTransferSrcOptimal
                         : vk::ImageLayout::eTransferDstOptimal,
                vk::ImageLayout::eShaderReadOnlyOptimal,
                from_src ? vk::AccessFlags{vk::AccessFlagBits::eTransferRead}
                         : vk::AccessFlags{vk::AccessFlagBits::eTransferWrite},
                vk::AccessFlagBits::eShaderRead, vk::PipelineStageFlagBits::eTransfer,
                vk::PipelineStageFlagBits::eFragmentShader);
    }
}

graphics::TextureHandle ImageSlots::create(uint32_t width, uint32_t height,
                                           const unsigned char* rgba,
                                           graphics::TextureFormat format,
                                           graphics::TextureWrap wrap,
                                           graphics::TextureFilter filter)
{
    if (width == 0 || height == 0 || rgba == nullptr || free_slots_.empty()) {
        return graphics::kNoTexture;
    }

    const uint32_t index = free_slots_.back();
    free_slots_.pop_back();

    const vk::Format vk_format = format == graphics::TextureFormat::Unorm
                                     ? vk::Format::eR8G8B8A8Unorm
                                     : vk::Format::eR8G8B8A8Srgb;
    const uint32_t mip_levels = mip_levels_for(width, height);

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    std::memcpy(data, rgba, static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    Slot& slot = slots_[index];
    std::tie(slot.image, slot.memory) = resources_.create_image(
        width, height, vk_format, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferSrc | vk::ImageUsageFlagBits::eTransferDst |
            vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal, mip_levels);

    // 上传 + 逐级 blit 在同一条一次性命令里完成（end 里 waitIdle 所以 GPU 侧已就绪）
    vk::raii::CommandBuffer cmd = resources_.begin_single_time_commands();
    // 所有 level 一起进 TransferDst：后续 blit 的目标级必须已经是这个布局
    const vk::ImageMemoryBarrier to_dst{
        .srcAccessMask = {},
        .dstAccessMask = vk::AccessFlagBits::eTransferWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eTransferDstOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = *slot.image,
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .baseMipLevel = 0,
                             .levelCount = mip_levels,
                             .baseArrayLayer = 0,
                             .layerCount = 1},
    };
    cmd.pipelineBarrier(vk::PipelineStageFlagBits::eTopOfPipe,
                        vk::PipelineStageFlagBits::eTransfer, {}, {}, {}, to_dst);
    resources_.copy_buffer_to_image(cmd, staging_buffer, slot.image, width, height);
    generate_mipmaps(cmd, slot.image, width, height, mip_levels, vk::ImageAspectFlagBits::eColor);
    resources_.end_single_time_commands(std::move(cmd));

    slot.view = resources_.create_image_view(*slot.image, vk_format,
                                             vk::ImageAspectFlagBits::eColor, mip_levels);
    slot.width = width;
    slot.height = height;
    slot.mip_levels = mip_levels;
    slot.wrap = wrap;
    slot.filter = filter;
    slot.valid = true;
    ++live_;
    return graphics::make_texture_handle(graphics::kFirstImageSlot + index, slot.generation);
}

bool ImageSlots::destroy(graphics::TextureHandle handle)
{
    const uint32_t slot_index = graphics::texture_handle_slot(handle);
    if (!graphics::is_image_handle(handle)) return false;
    const uint32_t index = slot_index - graphics::kFirstImageSlot;
    if (!inside(index)) return false;

    Slot& slot = slots_[index];
    if (slot.generation != graphics::texture_handle_generation(handle)) return false;
    if (!slot.valid) return false;

    slot.view.clear();
    slot.image.clear();
    slot.memory.clear();
    slot.valid = false;
    slot.width = 0;
    slot.height = 0;
    slot.mip_levels = 0;
    slot.name.clear();
    slot.filter = graphics::TextureFilter::Linear;
    // 世代 +1：旧句柄从此判为失效（渲染落到占位棋盘 而不是别的图）
    slot.generation = (slot.generation + 1) & graphics::kHandleMaxGeneration;
    free_slots_.push_back(index);
    --live_;
    return true;
}

void ImageSlots::set_name(graphics::TextureHandle handle, std::string name)
{
    const uint32_t index = resolve(handle);
    if (index >= graphics::kMaxImageSlots) return;
    slots_[index].name = std::move(name);
}

uint32_t ImageSlots::resolve(graphics::TextureHandle handle) const
{
    if (!graphics::is_image_handle(handle)) return graphics::kMaxImageSlots;
    const uint32_t index = graphics::texture_handle_slot(handle) - graphics::kFirstImageSlot;
    if (!inside(index)) return graphics::kMaxImageSlots;
    const Slot& slot = slots_[index];
    if (!slot.valid) return graphics::kMaxImageSlots;
    if (slot.generation != graphics::texture_handle_generation(handle)) {
        return graphics::kMaxImageSlots;
    }
    return index;
}

bool ImageSlots::valid(uint32_t index) const
{
    return inside(index) && slots_[index].valid;
}

uint32_t ImageSlots::width(uint32_t index) const
{
    return inside(index) ? slots_[index].width : 0;
}

uint32_t ImageSlots::height(uint32_t index) const
{
    return inside(index) ? slots_[index].height : 0;
}

const std::string& ImageSlots::name(uint32_t index) const
{
    static const std::string kEmpty;
    return inside(index) ? slots_[index].name : kEmpty;
}

vk::ImageView ImageSlots::view(uint32_t index) const
{
    if (!valid(index)) return *placeholder_view_;
    return *slots_[index].view;
}

vk::Sampler ImageSlots::sampler(uint32_t index) const
{
    if (!inside(index)) return *clamp_sampler_;
    const Slot& slot = slots_[index];
    if (slot.filter == graphics::TextureFilter::Nearest) {
        return *(slot.wrap == graphics::TextureWrap::Repeat ? nearest_repeat_sampler_
                                                            : nearest_clamp_sampler_);
    }
    const bool repeat = slot.wrap == graphics::TextureWrap::Repeat;
    return *(repeat ? repeat_sampler_ : clamp_sampler_);
}

graphics::TextureHandle ImageSlots::handle(uint32_t index) const
{
    if (!valid(index)) return graphics::kNoTexture;
    return graphics::make_texture_handle(graphics::kFirstImageSlot + index,
                                         slots_[index].generation);
}
} // namespace xel::backend::vulkan
