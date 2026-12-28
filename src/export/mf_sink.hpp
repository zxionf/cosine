#pragma once

#include "export/color.hpp"
#include "export/export.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/frame_sink.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace xel::exporting
{
struct MfSinkOptions
{
    VideoCodec codec = VideoCodec::H264;
    int bitrate_kbps = 0;
    int crf = 20;
    HardwareEncoder hardware = HardwareEncoder::None;
    ColorConfig color{};
};

bool media_foundation_available();

// Windows Media Foundation IMFSinkWriter：H.264 / HEVC，不依赖外部 ffmpeg
// 输入帧在 CPU 转为 NV12，支持 even 尺寸校验与 alpha/背景合成
class MediaFoundationSink final : public FrameSink
{
public:
    MediaFoundationSink(std::string output_path, MfSinkOptions options = {});
    ~MediaFoundationSink() override;

    bool open(const VideoMetadata& metadata) override;
    bool write_frame(const graphics::FrameBuffer& frame) override;
    bool close() override;
    void abort() override;
    bool supports_alpha() const override { return false; }

private:
    void release_writer();
    void shutdown_platform();
    void cleanup_output();

    std::string output_path_;
    MfSinkOptions options_;
    VideoMetadata metadata_{};
    std::vector<std::uint8_t> nv12_;
    std::int64_t sample_duration_ = 0;
    std::uint32_t stream_index_ = 0;
    std::uint32_t written_ = 0;
    void* writer_ = nullptr;
    bool platform_started_ = false;
    bool com_initialized_ = false;
    bool opened_ = false;
    bool closed_ = false;
    bool aborted_ = false;
};
} // namespace xel::exporting
