#pragma once

#include "export/color.hpp"
#include "export/export.hpp"
#include "export/frame_sink.hpp"
#include "export/metadata.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace xel::exporting
{
enum class VideoCodec
{
    H264,
    H265,
    Vp9,
};

struct FfmpegOptions
{
    std::string executable = "ffmpeg";
    VideoCodec codec = VideoCodec::H264;
    int crf = 20;
    int bitrate_kbps = 0;
    std::string preset = "medium";
    HardwareEncoder hardware = HardwareEncoder::None;
    ColorConfig color{};
    ContainerMetadata metadata{};
    // 章节 ffmetadata 输入文件 由 FfmpegSink 创建或调用方预先生成
    std::string chapters_path{};
};

// 解析可用 ffmpeg 路径：requested 为空时从 PATH 查找
std::string find_ffmpeg_executable(std::string_view requested = {});

// 构造参数列表（不含可执行文件本身）并做尺寸/编码参数校验
bool build_ffmpeg_args(const FfmpegOptions& options, const VideoMetadata& metadata,
                       const std::string& output_path, std::vector<std::string>& args,
                       std::string& error);

// 硬件编码器名称映射与运行时探测 / 选择
std::string hardware_encoder_name(VideoCodec codec, HardwareEncoder hardware);
bool ffmpeg_has_encoder(const std::string& executable, std::string_view encoder_name);
// requested 为 Auto 时按平台探测；不可用时根据 fallback 回退软件或报错
bool resolve_hardware_encoder(const std::string& executable, HardwareEncoder requested,
                              VideoCodec codec, bool fallback_to_software,
                              HardwareEncoder& actual, std::string& message, std::string& error);

// FFmpeg 管道 Sink：stdin 连续写 RGBA 帧 外部 ffmpeg 负责编码封装
class FfmpegSink final : public FrameSink
{
public:
    FfmpegSink(std::string output_path, FfmpegOptions options = {});
    ~FfmpegSink() override;

    bool open(const VideoMetadata& metadata) override;
    bool write_frame(const graphics::FrameBuffer& frame) override;
    bool close() override;
    void abort() override;

private:
    bool write_all(const unsigned char* data, std::size_t bytes);
    bool wait_process();
    void cleanup_output();

    std::string output_path_;
    std::string log_path_;
    std::string chapters_path_;
    FfmpegOptions options_;
    VideoMetadata metadata_{};
    std::uint32_t written_ = 0;
    bool opened_ = false;
    bool closed_ = false;
    bool aborted_ = false;

#if defined(_WIN32)
    void* process_handle_ = nullptr;
    void* stdin_handle_ = nullptr;
    unsigned long exit_code_ = 1;
    bool exit_ok_ = false;
#else
    int child_pid_ = -1;
    int stdin_fd_ = -1;
    bool exit_ok_ = false;
#endif
};
} // namespace xel::exporting
