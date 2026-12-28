#pragma once

#include "graphics/frame_buffer.hpp"

#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace xel::exporting
{
enum class ColorMatrix
{
    Bt601,
    Bt709,
    Bt2020,
};

enum class ColorRange
{
    Limited,
    Full,
};

enum class ColorPrimaries
{
    Auto,
    Bt709,
    Bt2020,
    DisplayP3,
};

enum class ColorTransfer
{
    Auto,
    Srgb,
    Bt709,
    Linear,
    Pq,
    Hlg,
};

enum class AlphaMode
{
    Preserve,
    Composite,
    Opaque,
};

struct ColorConfig
{
    ColorMatrix matrix = ColorMatrix::Bt709;
    ColorRange range = ColorRange::Limited;
    ColorPrimaries primaries = ColorPrimaries::Bt709;
    ColorTransfer transfer = ColorTransfer::Bt709;
    AlphaMode alpha = AlphaMode::Preserve;
    // sRGB 0..1 背景色 用于合成预乘 alpha / 输出无 alpha 的视频
    glm::vec4 background{0.0f, 0.0f, 0.0f, 1.0f};
};

bool valid_color_config(const ColorConfig& config, std::string* error = nullptr);
bool is_hdr_color(const ColorConfig& config);

const char* color_matrix_ffmpeg_name(ColorMatrix matrix);
const char* color_range_ffmpeg_name(ColorRange range);
const char* color_primaries_ffmpeg_name(ColorPrimaries primaries);
const char* color_transfer_ffmpeg_name(ColorTransfer transfer);

// 按 alpha 约定处理帧：Composite 或非 alpha Sink 的 Preserve 会合成到背景
void apply_alpha_mode(graphics::FrameBuffer& frame, const ColorConfig& config,
                      bool sink_supports_alpha);

// RGBA8Srgb 预乘 alpha -> NV12 (BT.601/709/2020, limited/full)
bool rgba_to_nv12(const graphics::FrameBuffer& frame, const ColorConfig& config,
                  std::vector<std::uint8_t>& out, std::string& error);

// RGBA8Srgb 预乘 alpha -> BGR24 顶行优先
bool rgba_to_bgr24(const graphics::FrameBuffer& frame, const ColorConfig& config,
                   std::vector<std::uint8_t>& out, std::string& error);
} // namespace xel::exporting
