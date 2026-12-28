#pragma once

#include "export/audio.hpp"
#include "export/color.hpp"
#include "export/export.hpp"
#include "export/frame_sink.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/metadata.hpp"
#include "export/png_sink.hpp"
#include "export/raw_sink.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace xel::exporting
{
enum class FallbackSink
{
    Raw,
    Png,
};

struct AudioExportConfig
{
    bool enabled = false;
    AudioFormat format{};
    AudioContainer container = AudioContainer::Wav;
    std::string output_path;
    int bitrate_kbps = 128;
};

struct VideoExportConfig
{
    ExportSpec spec;
    std::string output_path;
    std::string ffmpeg_path;
    VideoCodec codec = VideoCodec::H264;
    int crf = 20;
    int bitrate_kbps = 0;
    std::string preset = "medium";
    FallbackSink fallback = FallbackSink::Raw;
    std::size_t queue_capacity = 4;
    AudioExportConfig audio;

    EncoderBackend backend = EncoderBackend::Auto;
    HardwareEncoder hardware = HardwareEncoder::None;
    bool hardware_fallback = true;
    ColorConfig color{};
    ContainerMetadata metadata{};

    // 分段/断点续渲/重试/进度
    std::uint32_t start_frame = 0;
    bool resume = false;
    std::uint32_t max_attempts = 1;
    ExportProgressFn progress;
    CancelToken cancel_token;
};

struct SinkSelection
{
    std::unique_ptr<FrameSink> sink;
    std::string actual_output_path;
    bool used_fallback = false;
    std::string message;
};

bool create_video_sink(const VideoExportConfig& config, SinkSelection& out,
                       std::string& error);

bool video_export_requested();
bool parse_video_export_env(VideoExportConfig& out, std::string& error);

// Ctrl+C / 取消信号：由导出循环检查并在帧间中止
void request_export_cancel();
bool export_interrupted();

class ExportInterruptGuard
{
public:
    ExportInterruptGuard();
    ~ExportInterruptGuard();
    ExportInterruptGuard(const ExportInterruptGuard&) = delete;
    ExportInterruptGuard& operator=(const ExportInterruptGuard&) = delete;

private:
    bool installed_ = false;
};
} // namespace xel::exporting
