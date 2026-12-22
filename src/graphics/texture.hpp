#pragma once

#include <cstdint>

namespace xel::graphics
{
// 纹理槽与句柄
//
// 槽号空间（0 .. kMaxTextureSlots-1）：
//   0   1×1 白（纯色图元）
//   1   字体 MTSDF 图集
//   2   8×8 占位棋盘（未上传 / 句柄失效时采样它）
//   3.. 用户图片
//
// 句柄 = (世代 << 9) | (槽号 + 1)，0 = 无纹理。
// 世代由后端在槽被释放时递增 所以「槽回收后指向新图」的旧句柄会被判为失效，
// 渲染时落到占位槽 而不是悄悄画成别人的图。
constexpr std::uint32_t kMaxTextureSlots = 256;
constexpr std::uint32_t kWhiteSlot = 0;
constexpr std::uint32_t kFontSlot = 1;
constexpr std::uint32_t kPlaceholderSlot = 2;
constexpr std::uint32_t kFirstImageSlot = 3;
constexpr std::uint32_t kMaxImageSlots = kMaxTextureSlots - kFirstImageSlot;

using TextureHandle = std::uint32_t;

constexpr TextureHandle kNoTexture = 0;
constexpr std::uint32_t kHandleSlotBits = 9;
constexpr std::uint32_t kHandleSlotMask = (1u << kHandleSlotBits) - 1u;
constexpr std::uint32_t kHandleMaxGeneration = (1u << (32u - kHandleSlotBits)) - 1u;

constexpr TextureHandle make_texture_handle(std::uint32_t slot, std::uint32_t generation)
{
    if (slot >= kMaxTextureSlots) return kNoTexture;
    return ((generation & kHandleMaxGeneration) << kHandleSlotBits) | (slot + 1u);
}

// 槽号；句柄无效时返回 kMaxTextureSlots（越界哨兵）
constexpr std::uint32_t texture_handle_slot(TextureHandle handle)
{
    const std::uint32_t raw = handle & kHandleSlotMask;
    return raw == 0 ? kMaxTextureSlots : raw - 1u;
}

constexpr std::uint32_t texture_handle_generation(TextureHandle handle)
{
    return handle >> kHandleSlotBits;
}

constexpr bool is_valid_texture_handle(TextureHandle handle)
{
    return texture_handle_slot(handle) < kMaxTextureSlots;
}

constexpr bool is_image_handle(TextureHandle handle)
{
    const std::uint32_t slot = texture_handle_slot(handle);
    return slot >= kFirstImageSlot && slot < kMaxTextureSlots;
}

// 系统槽的句柄（世代 0）
inline constexpr TextureHandle kWhiteTexture = make_texture_handle(kWhiteSlot, 0);
inline constexpr TextureHandle kFontTexture = make_texture_handle(kFontSlot, 0);
inline constexpr TextureHandle kPlaceholderTexture = make_texture_handle(kPlaceholderSlot, 0);

// 用户图片槽索引（0 基）→ 该槽的句柄（世代 0 占位 实际上传后会换成带世代的句柄）
constexpr TextureHandle image_handle(std::uint32_t index)
{
    return make_texture_handle(kFirstImageSlot + index, 0);
}

// 上传时的像素格式：颜色图走 sRGB（硬件采样时解码到线性）；
// 数据纹理（高度图 / 遮罩 / 法线）走 UNORM 保持原值
enum class TextureFormat : std::uint32_t
{
    Srgb = 0,
    Unorm = 1,
};

// 寻址方式：UI 图默认 Clamp（uv 贴近 0/1 时不会绕到对边）；
// 需要平铺的（3D 地面等）选 Repeat
enum class TextureWrap : std::uint32_t
{
    Clamp = 0,
    Repeat = 1,
};

// 采样过滤：普通图片用 Linear 像素画/材质图用 Nearest
enum class TextureFilter : std::uint32_t
{
    Linear = 0,
    Nearest = 1,
};

// 纹理用途归属：像素图用 Nearest 普通图片用 Linear
// 过滤在纹理上传到槽时确定 由槽持有 不参与图元几何策略
enum class TextureUsage : std::uint32_t
{
    PixelArt = 0,
    Picture = 1,
};

constexpr TextureFilter texture_filter_for(TextureUsage usage)
{
    return usage == TextureUsage::PixelArt ? TextureFilter::Nearest : TextureFilter::Linear;
}
} // namespace xel::graphics
