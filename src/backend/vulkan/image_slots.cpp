#include "image_slots.hpp"

#include "../../graphics/drawable.hpp"

#include <array>
#include <cstring>

namespace xel::backend::vulkan
{
ImageSlots::ImageSlots(VulkanContext& context, VulkanResources& resources)
: context_{context}, resources_{resources}
{
    slots_.resize(graphics::kMaxImageSlots);
    create_placeholder();
}

void ImageSlots::create_placeholder()
{
    // 8×8 棋盘：未上传的槽显示它，和「纯白纯色」区分开。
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

bool ImageSlots::upload(uint32_t index, uint32_t width, uint32_t height,
                        const unsigned char* rgba)
{
    if (!inside(index) || width == 0 || height == 0 || rgba == nullptr) return false;

    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;
    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    std::memcpy(data, rgba, static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    Slot& slot = slots_[index];
    // 尺寸可变：Vulkan 不能原地改尺寸，先丢掉旧的 view / image / memory。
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
    return true;
}

void ImageSlots::clear(uint32_t index)
{
    if (!inside(index)) return;
    Slot& slot = slots_[index];
    slot.view.clear();
    slot.image.clear();
    slot.memory.clear();
    slot.width = 0;
    slot.height = 0;
    slot.valid = false;
}

void ImageSlots::set_name(uint32_t index, std::string name)
{
    if (!inside(index)) return;
    slots_[index].name = std::move(name);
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
    return valid(index) ? *slots_[index].view : *placeholder_view_;
}
} // namespace xel::backend::vulkan
