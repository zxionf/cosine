#include "export/ffmpeg_mux.hpp"
#include "platform/platform.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string_view>
#include <system_error>

namespace xel::exporting
{
namespace
{
std::string lower_extension(const std::string& path)
{
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::string read_log_tail(const std::string& path, std::size_t max_bytes)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) return {};
    const std::streamoff start =
        std::max<std::streamoff>(0, size - static_cast<std::streamoff>(max_bytes));
    file.seekg(start, std::ios::beg);
    std::string out(static_cast<std::size_t>(size - start), '\0');
    file.read(out.data(), static_cast<std::streamsize>(out.size()));
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return out;
}

void cleanup_mux_files(const std::string& output_path, const std::string& log_path)
{
    std::error_code ec;
    std::filesystem::remove(output_path, ec);
    ec.clear();
    std::filesystem::remove(log_path, ec);
}

} // namespace

bool build_ffmpeg_mux_args(const FfmpegMuxOptions& options, const std::string& video_path,
                           const std::string& audio_path, const std::string& output_path,
                           std::vector<std::string>& args, std::string& error)
{
    args.clear();
    error.clear();
    if (video_path.empty() || audio_path.empty() || output_path.empty()) {
        error = "mux paths must not be empty";
        return false;
    }
    if (options.audio_bitrate_kbps < 0) {
        error = "audio bitrate must not be negative";
        return false;
    }
    const std::string extension = lower_extension(output_path);
    args.reserve(44);
    args.push_back("-y");
    args.push_back("-hide_banner");
    args.push_back("-loglevel");
    args.push_back("error");
    args.push_back("-i");
    args.push_back(video_path);
    args.push_back("-i");
    args.push_back(audio_path);
    if (!options.metadata.subtitles.empty() &&
        !append_ffmpeg_subtitle_args(options.metadata, output_path, 2, args, error)) {
        return false;
    }
    args.push_back("-map");
    args.push_back("0:v:0");
    args.push_back("-map");
    args.push_back("1:a:0");
    args.push_back("-c:v");
    args.push_back("copy");
    if (extension == ".webm") {
        args.push_back("-c:a");
        args.push_back("libopus");
    } else {
        args.push_back("-c:a");
        args.push_back("aac");
    }
    if (options.audio_bitrate_kbps > 0) {
        args.push_back("-b:a");
        args.push_back(std::format("{}k", options.audio_bitrate_kbps));
    }
    args.push_back("-shortest");
    args.push_back("-map_metadata");
    args.push_back("0");
    args.push_back("-map_chapters");
    args.push_back("0");
    append_metadata_args(args, options.metadata);
    append_timecode_muxer_arg(args, options.metadata, output_path);
    if (extension == ".mp4" || extension == ".mov") {
        args.push_back("-movflags");
        args.push_back("+faststart");
    }
    args.push_back(output_path);
    return true;
}

bool mux_audio_video(const FfmpegMuxOptions& options, const std::string& video_path,
                     const std::string& audio_path, const std::string& output_path,
                     std::string& error)
{
    error.clear();
    std::vector<std::string> args;
    if (!build_ffmpeg_mux_args(options, video_path, audio_path, output_path, args, error)) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(video_path, ec)) {
        error = "mux video input does not exist: " + video_path;
        return false;
    }
    ec.clear();
    if (!std::filesystem::exists(audio_path, ec)) {
        error = "mux audio input does not exist: " + audio_path;
        return false;
    }
    const std::filesystem::path out_path(output_path);
    if (out_path.has_parent_path()) {
        ec.clear();
        std::filesystem::create_directories(out_path.parent_path(), ec);
        if (ec) {
            error = "cannot create mux output directory: " + ec.message();
            return false;
        }
    }
    const std::string log_path = output_path + ".mux.log";
    ec.clear();
    std::filesystem::remove(log_path, ec);
    std::filesystem::remove(output_path, ec);

    platform::ProcessOptions launch;
    launch.executable = options.executable;
    launch.args = args;
    launch.log_path = log_path;
    launch.stdin_pipe = false;
    platform::ChildProcess process;
    std::string start_error;
    if (!process.start(launch, start_error)) {
        cleanup_mux_files(output_path, log_path);
        error = "failed to start ffmpeg mux: " + start_error;
        return false;
    }
    int exit_code = 1;
    const bool waited = process.wait(exit_code);
    const bool exit_ok = waited && exit_code == 0;
    const std::string tail = read_log_tail(log_path, 2048);

    ec.clear();
    const bool output_ok = std::filesystem::exists(output_path, ec) &&
                           std::filesystem::file_size(output_path, ec) > 0;
    if (!exit_ok || !output_ok) {
        cleanup_mux_files(output_path, log_path);
        if (!exit_ok) {
            error = "ffmpeg mux failed";
            if (!tail.empty()) error += ": " + tail;
        } else {
            error = "ffmpeg mux did not produce a valid output file";
        }
        return false;
    }
    ec.clear();
    std::filesystem::remove(log_path, ec);
    return true;
}
} // namespace xel::exporting
