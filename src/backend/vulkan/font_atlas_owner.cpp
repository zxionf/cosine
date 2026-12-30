#include "font_atlas_owner.hpp"

#include "platform/asset_path.hpp"
#include "../../graphics/text/font_atlas_builder.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace xel::backend::vulkan
{
FontAtlasOwner::FontAtlasOwner(VulkanContext& context, VulkanResources& resources)
: context_{context}, resources_{resources}
{
    create_atlas();
    create_texture();
    create_sampler();
}

void FontAtlasOwner::create_atlas()
{
    font_warning_.clear();
    font_status_.clear();
    loaded_font_paths_.clear();
    cjk_font_loaded_ = false;

    if (const char* env = std::getenv("COSINE_CJK_FONT"); env && *env) {
        std::error_code ec;
        if (!std::filesystem::exists(env, ec)) {
            font_warning_ = std::string("COSINE_CJK_FONT not found: ") + env;
        }
    }
    std::string face_override_note;
    if (const char* env = std::getenv("COSINE_CJK_FONT_FACE"); env && *env) {
        // 独立生效：即使没有设置 COSINE_CJK_FONT 也用于覆盖候选 face
        const int face = std::max(0, std::atoi(env));
        if (face != 0) face_override_note = " (face override " + std::to_string(face) + ")";
    }

    const auto candidates = graphics::find_font_candidates();
    const auto coverage = find_asset("fonts/gb2312_level1.txt");
    if (!coverage.found) {
        std::cerr << format_asset_error(coverage)
                  << "\nwarning: continuing CJK atlas with ASCII + punctuation only\n";
    }

    graphics::FontCandidate chosen;
    std::string build_errors;
    for (const auto& candidate : candidates) {
        graphics::FontAtlasBuildOptions options;
        options.font_path = candidate.path;
        options.face_index = candidate.face_index;
        options.pixel_size = 16;
        options.atlas_size = 2048;
        options.coverage_file = coverage.path.string();

        std::string font_error;
        if (graphics::build_font_atlas(options, atlas_, &font_error)) {
            chosen = candidate;
            break;
        }
        if (!build_errors.empty()) build_errors += "; ";
        build_errors += candidate.path + " (face " + std::to_string(candidate.face_index) + "): "
                        + font_error;
    }

    if (!atlas_.valid()) {
        font_warning_ += (font_warning_.empty() ? "" : "; ")
            + std::string("no usable CJK font found, falling back to default8.png");
        if (!build_errors.empty()) font_warning_ += "; tried: " + build_errors;
        font_status_ = "default8 fallback (ASCII only)";
        std::cerr << "[Font] " << font_warning_ << "\n";

        // 走资源字节读取接口（安卓从 APK 的 assets 读 桌面走文件系统）
        std::vector<char> bytes;
        if (!read_asset("fonts/default8.png", bytes)) {
            throw std::runtime_error(format_asset_error(find_asset("fonts/default8.png")));
        }

        int tex_width = 0;
        int tex_height = 0;
        int tex_channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()),
                                                static_cast<int>(bytes.size()), &tex_width, &tex_height,
                                                &tex_channels, STBI_rgb_alpha);
        if (!pixels) {
            throw std::runtime_error("[Font] failed to decode fallback atlas: fonts/default8.png");
        }
        atlas_.load(tex_width, tex_height, pixels);
        stbi_image_free(pixels);
        return;
    }

    // 动态字形加载：主字体 + 回退字体链 按 codepoint 逐个尝试
    std::string chain_status = "CJK font: " + chosen.family + " (" + chosen.path
        + ", face " + std::to_string(chosen.face_index) + ")" + face_override_note;
    auto load_face = [&](const graphics::FontCandidate& candidate, bool primary) {
        auto face = std::make_unique<graphics::FontFace>();
        if (!face->load(candidate.path, candidate.face_index, 16)) {
            if (font_warning_.empty()) font_warning_ = "dynamic glyph face failed: " + candidate.path;
            return;
        }
        graphics::FontFace* raw = face.get();
        faces_.push_back(std::move(face));
        loaded_font_paths_.push_back(candidate.path);
        atlas_.add_glyph_loader([raw](graphics::FontAtlas& target, char32_t codepoint,
                                      int pixel_size) {
            return raw->add_glyph(target, codepoint, pixel_size);
        });
        if (!primary) chain_status += "; fallback " + candidate.family;
        cjk_font_loaded_ = true;
    };

    // 构建阶段自带的 loader 指向 builder 局部对象 先清空再安装真正的链
    atlas_.set_glyph_loader({});
    load_face(chosen, true);
    int fallback_count = 0;
    for (const auto& candidate : candidates) {
        if (candidate.path == chosen.path && candidate.face_index == chosen.face_index) continue;
        if (fallback_count >= 3) break;
        const auto before = loaded_font_paths_.size();
        load_face(candidate, false);
        if (loaded_font_paths_.size() != before) ++fallback_count;
    }
    if (!cjk_font_loaded_) {
        font_warning_ += (font_warning_.empty() ? "" : "; ")
            + std::string("dynamic glyph loading disabled");
    }
    font_status_ = chain_status;
    if (!font_warning_.empty()) std::cerr << "[Font] " << font_warning_ << "\n";
}

void FontAtlasOwner::create_texture()
{
    const uint32_t width = static_cast<uint32_t>(atlas_.width());
    const uint32_t height = static_cast<uint32_t>(atlas_.height());
    const vk::DeviceSize image_size = static_cast<vk::DeviceSize>(width) * height * 4;

    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
    void* data = staging_memory.mapMemory(0, image_size);
    memcpy(data, atlas_.pixels().data(), static_cast<std::size_t>(image_size));
    staging_memory.unmapMemory();

    std::tie(image_, image_memory_) = resources_.create_image(
        width, height, vk::Format::eR8G8B8A8Srgb, vk::ImageTiling::eOptimal,
        vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
        vk::MemoryPropertyFlagBits::eDeviceLocal);

    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    resources_.transition_image_layout(command_buffer, image_, vk::ImageLayout::eUndefined,
                                       vk::ImageLayout::eTransferDstOptimal);
    resources_.copy_buffer_to_image(command_buffer, staging_buffer, image_, width, height);
    resources_.transition_image_layout(command_buffer, image_, vk::ImageLayout::eTransferDstOptimal,
                                       vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(command_buffer));

    view_ = resources_.create_image_view(*image_, vk::Format::eR8G8B8A8Srgb);
    revision_ = atlas_.revision();
}

void FontAtlasOwner::create_sampler()
{
    vk::PhysicalDeviceProperties properties = context_.physical_device().getProperties();
    const auto make = [&](vk::Filter filter) {
        vk::SamplerCreateInfo sampler_info{
            .magFilter = filter,
            .minFilter = filter,
            .mipmapMode = vk::SamplerMipmapMode::eNearest,
            .addressModeU = vk::SamplerAddressMode::eClampToEdge,
            .addressModeV = vk::SamplerAddressMode::eClampToEdge,
            .addressModeW = vk::SamplerAddressMode::eClampToEdge,
            .mipLodBias = 0.0f,
            .anisotropyEnable = properties.limits.maxSamplerAnisotropy > 1.0f ? vk::True : vk::False,
            .maxAnisotropy = properties.limits.maxSamplerAnisotropy,
            .compareEnable = vk::False,
            .compareOp = vk::CompareOp::eAlways,
            .minLod = 0.0f,
            .maxLod = 0.0f
        };
        return vk::raii::Sampler{context_.device(), sampler_info};
    };

    sampler_ = make(atlas_.smooth() ? vk::Filter::eLinear : vk::Filter::eNearest);
    nearest_sampler_ = make(vk::Filter::eNearest);
}

void FontAtlasOwner::sync_texture()
{
    if (revision_ == atlas_.revision()) return;
    revision_ = atlas_.revision();

    // 只上传自上次同步以来变化的矩形 新增字形只改局部区域 不再整张重传
    int dx = 0;
    int dy = 0;
    int dw = 0;
    int dh = 0;
    if (!atlas_.take_dirty_rect(dx, dy, dw, dh)) return; // 只新增了无像素字形

    const auto width = static_cast<uint32_t>(atlas_.width());
    const auto row_bytes = static_cast<vk::DeviceSize>(dw) * 4;
    const vk::DeviceSize image_size = row_bytes * static_cast<vk::DeviceSize>(dh);

    auto [staging_buffer, staging_memory] = resources_.create_buffer(
        image_size, vk::BufferUsageFlagBits::eTransferSrc,
        vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);

    auto* data = static_cast<unsigned char*>(staging_memory.mapMemory(0, image_size));
    const auto& pixels = atlas_.pixels();
    for (int row = 0; row < dh; ++row) {
        const auto offset =
            (static_cast<std::size_t>(dy + row) * width + static_cast<std::size_t>(dx)) * 4;
        memcpy(data + static_cast<std::size_t>(row) * static_cast<std::size_t>(row_bytes),
               pixels.data() + offset, static_cast<std::size_t>(row_bytes));
    }
    staging_memory.unmapMemory();

    vk::raii::CommandBuffer command_buffer = resources_.begin_single_time_commands();
    resources_.transition_image_layout(command_buffer, image_, vk::ImageLayout::eShaderReadOnlyOptimal,
                                       vk::ImageLayout::eTransferDstOptimal);

    const vk::BufferImageCopy region{
        .bufferOffset = 0,
        .bufferRowLength = 0,
        .bufferImageHeight = 0,
        .imageSubresource = {vk::ImageAspectFlagBits::eColor, 0, 0, 1},
        .imageOffset = {dx, dy, 0},
        .imageExtent = {static_cast<uint32_t>(dw), static_cast<uint32_t>(dh), 1},
    };
    command_buffer.copyBufferToImage(staging_buffer, image_, vk::ImageLayout::eTransferDstOptimal,
                                     region);

    resources_.transition_image_layout(command_buffer, image_, vk::ImageLayout::eTransferDstOptimal,
                                       vk::ImageLayout::eShaderReadOnlyOptimal);
    resources_.end_single_time_commands(std::move(command_buffer));
}
} // namespace xel::backend::vulkan
