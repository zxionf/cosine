#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

#include <glm/glm.hpp>

namespace xel::exporting
{
// 确定性导出配置：时间只由 frame_index / fps 产生 不读墙钟
struct ExportSpec
{
    std::uint32_t width = 1280;
    std::uint32_t height = 720;
    float fps = 60.0f;
    std::uint32_t frame_count = 1;
    float pixel_scale = 1.0f;
    glm::vec4 clear_color{0.0f, 0.0f, 0.0f, 1.0f};
    bool async_readback = false;
};

struct FrameTime
{
    std::uint32_t frame_index = 0;
    float time = 0.0f;
    float dt = 1.0f / 60.0f;
};

enum class EncoderBackend
{
    Auto,
    Raw,
    PngSequence,
    Ffmpeg,
    Builtin,
    MediaFoundation,
};

enum class HardwareEncoder
{
    None,
    Auto,
    Nvenc,
    Amf,
    Qsv,
    VideoToolbox,
};

enum class ExportStage
{
    Rendering,
    Encoding,
    Finalizing,
    Completed,
};

struct ExportProgress
{
    ExportStage stage = ExportStage::Rendering;
    std::uint32_t frames_total = 0;
    std::uint32_t frames_completed = 0;
    std::uint32_t frames_written = 0;
    std::uint32_t resumed_frames = 0;
    std::uint32_t attempt = 1;
    std::uint32_t attempts = 1;
    double elapsed_seconds = 0.0;

    double fraction() const
    {
        if (frames_total == 0) return 0.0;
        return static_cast<double>(frames_completed) / static_cast<double>(frames_total);
    }
};

using ExportProgressFn = std::function<void(const ExportProgress&)>;
using CancelToken = std::shared_ptr<std::atomic_bool>;

inline CancelToken make_cancel_token()
{
    return std::make_shared<std::atomic_bool>(false);
}

inline void cancel_export(const CancelToken& token)
{
    if (token) token->store(true);
}

inline bool export_cancel_requested(const CancelToken& token)
{
    return token && token->load();
}
} // namespace xel::exporting
