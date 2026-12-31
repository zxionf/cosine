#include "export/ffmpeg_sink.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

namespace xel::exporting
{
namespace
{
bool has_separator(std::string_view path)
{
    return path.find('/') != std::string_view::npos ||
           path.find('\\') != std::string_view::npos;
}

std::string lower_extension(const std::string& path)
{
    const std::filesystem::path p(path);
    std::string ext = p.extension().string();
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
    const std::streamoff start = std::max<std::streamoff>(0, size - static_cast<std::streamoff>(max_bytes));
    file.seekg(start, std::ios::beg);
    std::string out(static_cast<std::size_t>(size - start), '\0');
    file.read(out.data(), static_cast<std::streamsize>(out.size()));
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return out;
}

#if !defined(_WIN32)
std::vector<std::string> split_path(std::string_view path)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find(':', start);
        const std::size_t stop = end == std::string_view::npos ? path.size() : end;
        if (stop > start) out.emplace_back(path.substr(start, stop - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return out;
}
#endif
} // namespace

std::string find_ffmpeg_executable(std::string_view requested)
{
    using std::filesystem::path;
    const auto usable = [](const path& candidate) {
        std::error_code ec;
        return std::filesystem::exists(candidate, ec) && !std::filesystem::is_directory(candidate, ec);
    };

    if (!requested.empty()) {
        const path direct{std::string(requested)};
        if (usable(direct)) return direct.string();
        if (has_separator(requested)) return {};
    }

    const char* env_path = std::getenv("PATH");
    if (env_path == nullptr) return {};
#if defined(_WIN32)
    std::vector<std::string> dirs;
    std::string_view path_view(env_path);
    std::size_t start = 0;
    while (start <= path_view.size()) {
        const std::size_t end = path_view.find(';', start);
        const std::size_t stop = end == std::string_view::npos ? path_view.size() : end;
        if (stop > start) dirs.emplace_back(path_view.substr(start, stop - start));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
#else
    const std::vector<std::string> dirs = split_path(env_path);
#endif
    const std::string base = requested.empty() ? "ffmpeg" : std::string(requested);
    for (const std::string& dir : dirs) {
        const path candidate = path(dir) / base;
        if (usable(candidate)) return candidate.string();
        if (base.find('.') == std::string::npos) {
#if defined(_WIN32)
            const path with_ext = path(dir) / (base + ".exe");
            if (usable(with_ext)) return with_ext.string();
#endif
        }
    }
    return {};
}

namespace
{
std::string preset_to_nvenc(std::string_view preset)
{
    if (preset == "ultrafast" || preset == "superfast") return "p1";
    if (preset == "veryfast" || preset == "faster") return "p2";
    if (preset == "fast") return "p3";
    if (preset == "medium") return "p4";
    if (preset == "slow" || preset == "slower") return "p5";
    if (preset == "veryslow") return "p6";
    return "p4";
}

std::string preset_to_amf_quality(std::string_view preset)
{
    if (preset == "ultrafast" || preset == "superfast" || preset == "veryfast" ||
        preset == "faster" || preset == "fast") {
        return "speed";
    }
    if (preset == "slow" || preset == "slower" || preset == "veryslow") return "quality";
    return "balanced";
}

std::string preset_to_qsv(std::string_view preset)
{
    if (preset == "ultrafast" || preset == "superfast" || preset == "veryfast") return "veryfast";
    if (preset == "faster" || preset == "fast") return "fast";
    if (preset == "slow" || preset == "slower" || preset == "veryslow") return "slow";
    return "medium";
}
} // namespace

std::string hardware_encoder_name(VideoCodec codec, HardwareEncoder hardware)
{
    if (hardware == HardwareEncoder::None || hardware == HardwareEncoder::Auto) return {};
    switch (hardware) {
        case HardwareEncoder::Nvenc:
            if (codec == VideoCodec::H264) return "h264_nvenc";
            if (codec == VideoCodec::H265) return "hevc_nvenc";
            return {};
        case HardwareEncoder::Amf:
            if (codec == VideoCodec::H264) return "h264_amf";
            if (codec == VideoCodec::H265) return "hevc_amf";
            return {};
        case HardwareEncoder::Qsv:
            if (codec == VideoCodec::H264) return "h264_qsv";
            if (codec == VideoCodec::H265) return "hevc_qsv";
            if (codec == VideoCodec::Vp9) return "vp9_qsv";
            return {};
        case HardwareEncoder::VideoToolbox:
            if (codec == VideoCodec::H264) return "h264_videotoolbox";
            if (codec == VideoCodec::H265) return "hevc_videotoolbox";
            return {};
        case HardwareEncoder::None:
        case HardwareEncoder::Auto:
            break;
    }
    return {};
}

bool ffmpeg_has_encoder(const std::string& executable, std::string_view encoder_name)
{
    if (executable.empty() || encoder_name.empty()) return false;
    const std::string command =
        "\"" + executable + "\" -hide_banner -encoders 2>&1";
#if defined(_WIN32)
    FILE* pipe = _popen(command.c_str(), "r");
#else
    FILE* pipe = popen(command.c_str(), "r");
#endif
    if (pipe == nullptr) return false;
    char buffer[512];
    bool found = false;
    while (!found && std::fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        std::string_view line(buffer);
        std::size_t i = 0;
        while (i < line.size()) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t' ||
                                       line[i] == '\r' || line[i] == '\n')) {
                ++i;
            }
            const std::size_t start = i;
            while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' &&
                   line[i] != '\n') {
                ++i;
            }
            if (line.substr(start, i - start) == encoder_name) {
                found = true;
                break;
            }
        }
    }
#if defined(_WIN32)
    _pclose(pipe);
#else
    pclose(pipe);
#endif
    return found;
}

bool resolve_hardware_encoder(const std::string& executable, HardwareEncoder requested,
                              VideoCodec codec, bool fallback_to_software,
                              HardwareEncoder& actual, std::string& message, std::string& error)
{
    actual = HardwareEncoder::None;
    message.clear();
    error.clear();
    if (requested == HardwareEncoder::None) return true;
    const auto fallback = [&](const std::string& reason) {
        if (!fallback_to_software) {
            error = reason;
            return false;
        }
        message = reason + "; fallback to software";
        actual = HardwareEncoder::None;
        return true;
    };
    if (requested == HardwareEncoder::Auto) {
        std::vector<HardwareEncoder> candidates;
#if defined(_WIN32)
        candidates = {HardwareEncoder::Nvenc, HardwareEncoder::Amf, HardwareEncoder::Qsv};
#elif defined(__APPLE__)
        candidates = {HardwareEncoder::VideoToolbox};
#else
        candidates = {HardwareEncoder::Nvenc, HardwareEncoder::Qsv};
#endif
        for (HardwareEncoder candidate : candidates) {
            const std::string name = hardware_encoder_name(codec, candidate);
            if (!name.empty() && ffmpeg_has_encoder(executable, name)) {
                actual = candidate;
                return true;
            }
        }
        return fallback("no supported hardware encoder available");
    }
    const std::string name = hardware_encoder_name(codec, requested);
    if (name.empty()) {
        return fallback("hardware encoder not supported for selected codec");
    }
    if (!ffmpeg_has_encoder(executable, name)) {
        return fallback("hardware encoder not found: " + name);
    }
    actual = requested;
    return true;
}

bool build_ffmpeg_args(const FfmpegOptions& options, const VideoMetadata& metadata,
                       const std::string& output_path, std::vector<std::string>& args,
                       std::string& error)
{
    args.clear();
    if (metadata.width == 0 || metadata.height == 0 || !(metadata.fps > 0.0f) ||
        metadata.frame_count == 0) {
        error = "invalid video metadata";
        return false;
    }
    if ((metadata.width % 2u) != 0u || (metadata.height % 2u) != 0u) {
        error = "video encoding requires even width and height";
        return false;
    }
    if (options.crf < 0 || options.crf > 51) {
        error = "crf must be in range 0..51";
        return false;
    }
    if (options.bitrate_kbps < 0) {
        error = "bitrate must not be negative";
        return false;
    }
    if (output_path.empty()) {
        error = "video output path is empty";
        return false;
    }
    if (!valid_color_config(options.color, &error)) return false;
    const std::string extension = lower_extension(output_path);
    if (extension == ".webm" && (options.codec == VideoCodec::H264 ||
                                 options.codec == VideoCodec::H265)) {
        error = "webm container requires vp9 codec";
        return false;
    }
    const bool hardware_requested =
        options.hardware != HardwareEncoder::None && options.hardware != HardwareEncoder::Auto;
    const std::string hardware_encoder =
        hardware_requested ? hardware_encoder_name(options.codec, options.hardware) : std::string{};
    if (hardware_requested && hardware_encoder.empty()) {
        error = "hardware encoder is not supported for selected codec";
        return false;
    }

    std::string preset = options.preset.empty() ? "medium" : options.preset;
    args.reserve(40);
    args.push_back("-y");
    args.push_back("-hide_banner");
    args.push_back("-loglevel");
    args.push_back("error");
    args.push_back("-f");
    args.push_back("rawvideo");
    args.push_back("-pix_fmt");
    args.push_back("rgba");
    args.push_back("-s");
    args.push_back(std::format("{}x{}", metadata.width, metadata.height));
    args.push_back("-r");
    args.push_back(std::format("{:.6g}", metadata.fps));
    args.push_back("-i");
    args.push_back("-");
    if (!options.chapters_path.empty()) {
        args.push_back("-i");
        args.push_back(options.chapters_path);
        args.push_back("-map_metadata");
        args.push_back("1");
        args.push_back("-map_chapters");
        args.push_back("1");
    }

    const bool use_bitrate = options.bitrate_kbps > 0;
    if (hardware_requested) {
        args.push_back("-c:v");
        args.push_back(hardware_encoder);
        switch (options.hardware) {
            case HardwareEncoder::Nvenc:
                args.push_back("-preset");
                args.push_back(preset_to_nvenc(preset));
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-rc");
                    args.push_back("vbr");
                    args.push_back("-cq");
                    args.push_back(std::to_string(options.crf));
                    args.push_back("-b:v");
                    args.push_back("0");
                }
                break;
            case HardwareEncoder::Amf:
                args.push_back("-quality");
                args.push_back(preset_to_amf_quality(preset));
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-rc");
                    args.push_back("cqp");
                    args.push_back("-qp_i");
                    args.push_back(std::to_string(options.crf));
                    args.push_back("-qp_p");
                    args.push_back(std::to_string(options.crf));
                }
                break;
            case HardwareEncoder::Qsv:
                args.push_back("-preset");
                args.push_back(preset_to_qsv(preset));
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-global_quality");
                    args.push_back(std::to_string(options.crf));
                }
                break;
            case HardwareEncoder::VideoToolbox:
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-q:v");
                    args.push_back(std::to_string(std::clamp(100 - options.crf * 2, 1, 100)));
                }
                break;
            case HardwareEncoder::None:
            case HardwareEncoder::Auto:
                break;
        }
        if (options.codec == VideoCodec::H265 && (extension == ".mp4" || extension == ".mov")) {
            args.push_back("-tag:v");
            args.push_back("hvc1");
        }
    } else {
        switch (options.codec) {
            case VideoCodec::H264:
                args.push_back("-c:v");
                args.push_back("libx264");
                args.push_back("-preset");
                args.push_back(preset);
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                args.push_back("-x264-params");
                args.push_back(std::format("colorprim={}:transfer={}:colormatrix={}:fullrange={}",
                                           color_primaries_ffmpeg_name(options.color.primaries),
                                           color_transfer_ffmpeg_name(options.color.transfer),
                                           color_matrix_ffmpeg_name(options.color.matrix),
                                           options.color.range == ColorRange::Full ? "on" : "off"));
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-crf");
                    args.push_back(std::to_string(options.crf));
                }
                break;
            case VideoCodec::H265:
                args.push_back("-c:v");
                args.push_back("libx265");
                args.push_back("-preset");
                args.push_back(preset);
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                args.push_back("-x265-params");
                args.push_back(std::format("colorprim={}:transfer={}:colormatrix={}:range={}",
                                           color_primaries_ffmpeg_name(options.color.primaries),
                                           color_transfer_ffmpeg_name(options.color.transfer),
                                           color_matrix_ffmpeg_name(options.color.matrix),
                                           options.color.range == ColorRange::Full ? "full" : "limited"));
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-crf");
                    args.push_back(std::to_string(options.crf));
                }
                if (extension == ".mp4" || extension == ".mov") {
                    args.push_back("-tag:v");
                    args.push_back("hvc1");
                }
                break;
            case VideoCodec::Vp9:
                args.push_back("-c:v");
                args.push_back("libvpx-vp9");
                args.push_back("-pix_fmt");
                args.push_back("yuv420p");
                args.push_back("-deadline");
                args.push_back("good");
                if (use_bitrate) {
                    args.push_back("-b:v");
                    args.push_back(std::format("{}k", options.bitrate_kbps));
                } else {
                    args.push_back("-b:v");
                    args.push_back("0");
                    args.push_back("-crf");
                    args.push_back(std::to_string(options.crf));
                }
                break;
        }
    }

    args.push_back("-color_primaries");
    args.push_back(color_primaries_ffmpeg_name(options.color.primaries));
    args.push_back("-color_trc");
    args.push_back(color_transfer_ffmpeg_name(options.color.transfer));
    args.push_back("-colorspace");
    args.push_back(color_matrix_ffmpeg_name(options.color.matrix));
    args.push_back("-color_range");
    args.push_back(color_range_ffmpeg_name(options.color.range));

    append_metadata_args(args, options.metadata);
    append_timecode_muxer_arg(args, options.metadata, output_path);
    if (extension == ".mp4" || extension == ".mov") {
        args.push_back("-movflags");
        args.push_back("+faststart");
    }
    args.push_back(output_path);
    return true;
}

FfmpegSink::FfmpegSink(std::string output_path, FfmpegOptions options)
: output_path_(std::move(output_path)), log_path_(output_path_ + ".ffmpeg.log"),
  options_(std::move(options))
{
}

FfmpegSink::~FfmpegSink()
{
    if (opened_ && !closed_) abort();
}

bool FfmpegSink::open(const VideoMetadata& metadata)
{
    if (!validate_metadata(metadata)) return false;
    const std::string executable = find_ffmpeg_executable(options_.executable);
    if (executable.empty()) {
        fail("ffmpeg executable not found: " + options_.executable);
        return false;
    }
    if (!options_.metadata.chapters.empty()) {
        chapters_path_ = output_path_ + ".chapters.ffmeta";
        std::string chapter_error;
        if (!write_ffmetadata_chapters(chapters_path_, options_.metadata, chapter_error)) {
            fail(chapter_error);
            return false;
        }
        options_.chapters_path = chapters_path_;
    }
    std::vector<std::string> args;
    std::string arg_error;
    if (!build_ffmpeg_args(options_, metadata, output_path_, args, arg_error)) {
        if (!chapters_path_.empty()) {
            std::error_code chapter_ec;
            std::filesystem::remove(chapters_path_, chapter_ec);
            chapters_path_.clear();
        }
        fail(arg_error);
        return false;
    }

    const std::filesystem::path out_path(output_path_);
    if (out_path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(out_path.parent_path(), ec);
        if (ec) {
            fail("cannot create video output directory: " + ec.message());
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::remove(log_path_, ec);

    platform::ProcessOptions launch;
    launch.executable = executable;
    launch.args = args;
    launch.log_path = log_path_;
    launch.stdin_pipe = true;
    std::string start_error;
    if (!process_.start(launch, start_error)) {
        std::filesystem::remove(log_path_, ec);
        fail("failed to start ffmpeg: " + start_error);
        return false;
    }
    exit_code_ = 1;
    exit_ok_ = false;

    metadata_ = metadata;
    written_ = 0;
    opened_ = true;
    closed_ = false;
    aborted_ = false;
    return true;
}

bool FfmpegSink::write_all(const unsigned char* data, std::size_t bytes)
{
    std::string write_error;
    if (!process_.write_stdin(data, bytes, write_error)) {
        const std::string tail = read_log_tail(log_path_, 1024);
        std::string message = "ffmpeg pipe write failed";
        if (!write_error.empty()) message += ": " + write_error;
        if (!tail.empty()) message += ": " + tail;
        fail(message);
        return false;
    }
    return true;
}

bool FfmpegSink::write_frame(const graphics::FrameBuffer& frame)
{
    if (!opened_ || closed_ || aborted_) {
        fail("ffmpeg sink is not open");
        return false;
    }
    if (!validate_frame(metadata_, frame, written_)) return false;
    if (!write_all(frame.pixels.data(), frame.byte_size())) return false;
    ++written_;
    return true;
}

bool FfmpegSink::wait_process()
{
    int code = 1;
    if (!process_.wait(code)) return false;
    exit_code_ = code;
    exit_ok_ = code == 0;
    return exit_ok_;
}

void FfmpegSink::cleanup_output()
{
    std::error_code ec;
    std::filesystem::remove(output_path_, ec);
    ec.clear();
    std::filesystem::remove(log_path_, ec);
    if (!chapters_path_.empty()) {
        ec.clear();
        std::filesystem::remove(chapters_path_, ec);
        chapters_path_.clear();
    }
}

bool FfmpegSink::close()
{
    if (!opened_ || closed_) {
        fail("ffmpeg sink is not open");
        return false;
    }
    closed_ = true;
    opened_ = false;
    process_.close_stdin();
    const bool exit_ok = wait_process();
    const std::string tail = read_log_tail(log_path_, 2048);
    std::error_code ec;
    const bool output_exists = std::filesystem::exists(output_path_, ec);
    const bool output_nonempty =
        output_exists && std::filesystem::file_size(output_path_, ec) > 0;

    if (written_ == metadata_.frame_count && exit_ok && output_nonempty) {
        std::filesystem::remove(log_path_, ec);
        if (!chapters_path_.empty()) {
            ec.clear();
            std::filesystem::remove(chapters_path_, ec);
            chapters_path_.clear();
        }
        return true;
    }

    if (error_.empty()) {
        if (written_ != metadata_.frame_count) {
            fail("ffmpeg sink incomplete: wrote " + std::to_string(written_) + " of " +
                 std::to_string(metadata_.frame_count));
        } else if (!exit_ok) {
            std::string message = "ffmpeg exited with failure (code " +
                                  std::to_string(exit_code_) + ")";
            if (!tail.empty()) message += ": " + tail;
            fail(message);
        } else {
            fail("ffmpeg did not produce a valid output file");
        }
    }
    cleanup_output();
    return false;
}

void FfmpegSink::abort()
{
    if (closed_ && !aborted_) return;
    aborted_ = true;
    opened_ = false;
    closed_ = true;
    process_.close_stdin();
    process_.terminate();
    cleanup_output();
    if (error_.empty()) fail("ffmpeg sink aborted");
}
} // namespace xel::exporting
