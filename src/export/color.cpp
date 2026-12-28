#include "export/color.hpp"

#include <algorithm>
#include <cmath>

namespace xel::exporting
{
namespace
{
std::uint8_t clamp_byte(float value)
{
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L));
}

struct RgbSample
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

RgbSample sample_pixel(const graphics::FrameBuffer& frame, std::uint32_t x, std::uint32_t y,
                       const ColorConfig& config)
{
    const std::size_t offset = static_cast<std::size_t>(y) * frame.row_stride + x * 4u;
    const float r = static_cast<float>(frame.pixels[offset + 0]) / 255.0f;
    const float g = static_cast<float>(frame.pixels[offset + 1]) / 255.0f;
    const float b = static_cast<float>(frame.pixels[offset + 2]) / 255.0f;
    const float a = static_cast<float>(frame.pixels[offset + 3]) / 255.0f;
    RgbSample out{r, g, b, a};
    if (config.alpha == AlphaMode::Opaque) {
        out.a = 1.0f;
        return out;
    }
    if (a < 0.9999f) {
        const float inv = 1.0f - a;
        out.r = r + config.background.r * config.background.a * inv;
        out.g = g + config.background.g * config.background.a * inv;
        out.b = b + config.background.b * config.background.a * inv;
        out.a = std::clamp(a + config.background.a * inv, 0.0f, 1.0f);
    }
    return out;
}

void matrix_coefficients(ColorMatrix matrix, float& kr, float& kb)
{
    switch (matrix) {
        case ColorMatrix::Bt601:
            kr = 0.299f;
            kb = 0.114f;
            break;
        case ColorMatrix::Bt2020:
            kr = 0.2627f;
            kb = 0.0593f;
            break;
        case ColorMatrix::Bt709:
        default:
            kr = 0.2126f;
            kb = 0.0722f;
            break;
    }
}

void rgb_to_yuv(float r, float g, float b, const ColorConfig& config, float& y, float& u,
                float& v)
{
    float kr = 0.2126f;
    float kb = 0.0722f;
    matrix_coefficients(config.matrix, kr, kb);
    const float kg = 1.0f - kr - kb;
    const float y_linear = kr * r + kg * g + kb * b;
    const float u_linear = (b - y_linear) / (2.0f * (1.0f - kb));
    const float v_linear = (r - y_linear) / (2.0f * (1.0f - kr));
    if (config.range == ColorRange::Full) {
        y = std::clamp(y_linear, 0.0f, 1.0f) * 255.0f;
        u = 128.0f + std::clamp(u_linear, -0.5f, 0.5f) * 255.0f;
        v = 128.0f + std::clamp(v_linear, -0.5f, 0.5f) * 255.0f;
    } else {
        y = 16.0f + std::clamp(y_linear, 0.0f, 1.0f) * 219.0f;
        u = 128.0f + std::clamp(u_linear, -0.5f, 0.5f) * 224.0f;
        v = 128.0f + std::clamp(v_linear, -0.5f, 0.5f) * 224.0f;
    }
}
} // namespace

bool valid_color_config(const ColorConfig& config, std::string* error)
{
    const auto fail = [&](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (!std::isfinite(config.background.x) || !std::isfinite(config.background.y) ||
        !std::isfinite(config.background.z) || !std::isfinite(config.background.w)) {
        return fail("color background contains non-finite values");
    }
    if (config.background.x < 0.0f || config.background.x > 1.0f ||
        config.background.y < 0.0f || config.background.y > 1.0f ||
        config.background.z < 0.0f || config.background.z > 1.0f ||
        config.background.w < 0.0f || config.background.w > 1.0f) {
        return fail("color background out of range");
    }
    if (is_hdr_color(config) && config.primaries != ColorPrimaries::Bt2020 &&
        config.primaries != ColorPrimaries::Auto) {
        return fail("HDR transfer requires BT.2020 primaries");
    }
    if (error != nullptr) error->clear();
    return true;
}

bool is_hdr_color(const ColorConfig& config)
{
    return config.transfer == ColorTransfer::Pq || config.transfer == ColorTransfer::Hlg;
}

const char* color_matrix_ffmpeg_name(ColorMatrix matrix)
{
    switch (matrix) {
        case ColorMatrix::Bt601: return "smpte170m";
        case ColorMatrix::Bt2020: return "bt2020nc";
        case ColorMatrix::Bt709: default: return "bt709";
    }
}

const char* color_range_ffmpeg_name(ColorRange range)
{
    return range == ColorRange::Full ? "pc" : "tv";
}

const char* color_primaries_ffmpeg_name(ColorPrimaries primaries)
{
    switch (primaries) {
        case ColorPrimaries::Auto: return "bt709";
        case ColorPrimaries::Bt2020: return "bt2020";
        case ColorPrimaries::DisplayP3: return "smpte432";
        case ColorPrimaries::Bt709: default: return "bt709";
    }
}

const char* color_transfer_ffmpeg_name(ColorTransfer transfer)
{
    switch (transfer) {
        case ColorTransfer::Auto:
        case ColorTransfer::Bt709: return "bt709";
        case ColorTransfer::Srgb: return "iec61966-2-1";
        case ColorTransfer::Linear: return "linear";
        case ColorTransfer::Pq: return "smpte2084";
        case ColorTransfer::Hlg: return "arib-std-b67";
    }
    return "bt709";
}

void apply_alpha_mode(graphics::FrameBuffer& frame, const ColorConfig& config,
                      bool sink_supports_alpha)
{
    if (!frame.valid()) return;
    const bool keep_alpha = sink_supports_alpha && config.alpha == AlphaMode::Preserve;
    const bool drop_alpha = config.alpha == AlphaMode::Opaque;
    if (keep_alpha) return;
    const std::size_t pixels = static_cast<std::size_t>(frame.width) * frame.height;
    const float bg_r = config.background.x * config.background.a;
    const float bg_g = config.background.y * config.background.a;
    const float bg_b = config.background.z * config.background.a;
    const float bg_a = config.background.a;
    for (std::size_t i = 0; i < pixels; ++i) {
        const std::size_t offset = i * 4;
        if (drop_alpha) {
            frame.pixels[offset + 3] = 255;
            continue;
        }
        const float a = static_cast<float>(frame.pixels[offset + 3]) / 255.0f;
        if (frame.pixels[offset + 3] == 255) continue;
        const float inv = 1.0f - a;
        const float r = (static_cast<float>(frame.pixels[offset + 0]) / 255.0f + bg_r * inv) *
                        255.0f;
        const float g = (static_cast<float>(frame.pixels[offset + 1]) / 255.0f + bg_g * inv) *
                        255.0f;
        const float b = (static_cast<float>(frame.pixels[offset + 2]) / 255.0f + bg_b * inv) *
                        255.0f;
        const float out_a = std::clamp(a + bg_a * inv, 0.0f, 1.0f);
        frame.pixels[offset + 0] = clamp_byte(r);
        frame.pixels[offset + 1] = clamp_byte(g);
        frame.pixels[offset + 2] = clamp_byte(b);
        frame.pixels[offset + 3] = clamp_byte(out_a * 255.0f);
    }
}

bool rgba_to_nv12(const graphics::FrameBuffer& frame, const ColorConfig& config,
                  std::vector<std::uint8_t>& out, std::string& error)
{
    error.clear();
    if (!frame.valid()) {
        error = "invalid frame buffer for NV12 conversion";
        return false;
    }
    if (!valid_color_config(config, &error)) return false;
    if ((frame.width % 2u) != 0u || (frame.height % 2u) != 0u) {
        error = "NV12 conversion requires even width and height";
        return false;
    }
    const std::uint64_t y_size = static_cast<std::uint64_t>(frame.width) * frame.height;
    const std::uint64_t uv_size =
        static_cast<std::uint64_t>(frame.width / 2u) * (frame.height / 2u) * 2u;
    out.assign(static_cast<std::size_t>(y_size + uv_size), 0);

    std::uint8_t* y_plane = out.data();
    std::uint8_t* uv_plane = out.data() + y_size;
    const std::uint32_t uv_stride = frame.width;
    for (std::uint32_t y = 0; y < frame.height; y += 2) {
        for (std::uint32_t x = 0; x < frame.width; x += 2) {
            const RgbSample p00 = sample_pixel(frame, x, y, config);
            const RgbSample p10 = sample_pixel(frame, x + 1, y, config);
            const RgbSample p01 = sample_pixel(frame, x, y + 1, config);
            const RgbSample p11 = sample_pixel(frame, x + 1, y + 1, config);
            float u_sum = 0.0f;
            float v_sum = 0.0f;
            const RgbSample samples[4] = {p00, p10, p01, p11};
            const std::uint32_t px[4] = {x, x + 1, x, x + 1};
            const std::uint32_t py[4] = {y, y, y + 1, y + 1};
            for (int i = 0; i < 4; ++i) {
                float yy = 0.0f;
                float uu = 0.0f;
                float vv = 0.0f;
                rgb_to_yuv(samples[i].r, samples[i].g, samples[i].b, config, yy, uu, vv);
                y_plane[static_cast<std::size_t>(py[i]) * frame.width + px[i]] = clamp_byte(yy);
                u_sum += uu;
                v_sum += vv;
            }
            const float u = u_sum / 4.0f;
            const float v = v_sum / 4.0f;
            const std::size_t uv_offset =
                static_cast<std::size_t>(y / 2) * uv_stride + x;
            uv_plane[uv_offset] = clamp_byte(u);
            uv_plane[uv_offset + 1] = clamp_byte(v);
        }
    }
    return true;
}

bool rgba_to_bgr24(const graphics::FrameBuffer& frame, const ColorConfig& config,
                   std::vector<std::uint8_t>& out, std::string& error)
{
    error.clear();
    if (!frame.valid()) {
        error = "invalid frame buffer for BGR24 conversion";
        return false;
    }
    if (!valid_color_config(config, &error)) return false;
    const std::size_t row_bytes = static_cast<std::size_t>(frame.width) * 3u;
    out.assign(row_bytes * frame.height, 0);
    for (std::uint32_t y = 0; y < frame.height; ++y) {
        std::uint8_t* row = out.data() + static_cast<std::size_t>(y) * row_bytes;
        for (std::uint32_t x = 0; x < frame.width; ++x) {
            const RgbSample p = sample_pixel(frame, x, y, config);
            row[static_cast<std::size_t>(x) * 3u + 0u] = clamp_byte(p.b * 255.0f);
            row[static_cast<std::size_t>(x) * 3u + 1u] = clamp_byte(p.g * 255.0f);
            row[static_cast<std::size_t>(x) * 3u + 2u] = clamp_byte(p.r * 255.0f);
        }
    }
    return true;
}
} // namespace xel::exporting
