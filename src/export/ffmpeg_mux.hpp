#pragma once

#include "export/metadata.hpp"

#include <string>
#include <vector>

namespace xel::exporting
{
struct FfmpegMuxOptions
{
    std::string executable = "ffmpeg";
    int audio_bitrate_kbps = 128;
    ContainerMetadata metadata{};
};

bool build_ffmpeg_mux_args(const FfmpegMuxOptions& options, const std::string& video_path,
                           const std::string& audio_path, const std::string& output_path,
                           std::vector<std::string>& args, std::string& error);

// 把已编码视频与 PCM/WAV 音频按各自时间轴封装到同一容器
bool mux_audio_video(const FfmpegMuxOptions& options, const std::string& video_path,
                     const std::string& audio_path, const std::string& output_path,
                     std::string& error);
} // namespace xel::exporting
