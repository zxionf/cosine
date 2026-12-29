#include "export/video_export.hpp"

#include "export/avi_sink.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/mf_sink.hpp"
#include "export/png_sink.hpp"
#include "export/raw_sink.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <string_view>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <signal.h>
#else
#include <signal.h>
#endif

namespace xel::exporting
{
namespace
{
std::atomic_bool g_export_interrupt{false};

std::string lower_copy(std::string_view text)
{
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string trim_copy(std::string_view text)
{
    std::size_t begin = 0;
    while (begin < text.size() && (text[begin] == ' ' || text[begin] == '\t')) ++begin;
    std::size_t end = text.size();
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t')) --end;
    return std::string(text.substr(begin, end - begin));
}

const char* env_value(const char* name)
{
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? value : nullptr;
}

bool parse_u32(std::string_view text, std::uint32_t& out)
{
    std::string value = trim_copy(text);
    if (value.empty() || value[0] == '-') return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0' || parsed > 0xFFFFFFFFull) {
        return false;
    }
    out = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parse_int(std::string_view text, int& out)
{
    std::string value = trim_copy(text);
    if (value.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const long long parsed = std::strtoll(value.c_str(), &end, 10);
    if (errno != 0 || end == value.c_str() || *end != '\0' || parsed < -2147483648LL ||
        parsed > 2147483647LL) {
        return false;
    }
    out = static_cast<int>(parsed);
    return true;
}

bool parse_float(std::string_view text, float& out)
{
    std::string value = trim_copy(text);
    if (value.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    if (errno != 0 || end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool parse_bitrate(std::string_view text, int& out_kbps)
{
    std::string value = lower_copy(trim_copy(text));
    if (value.empty()) return false;
    double multiplier = 1.0;
    if (value.back() == 'k') {
        multiplier = 1.0;
        value.pop_back();
    } else if (value.back() == 'm') {
        multiplier = 1000.0;
        value.pop_back();
    }
    if (value.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(value.c_str(), &end);
    if (errno != 0 || end == value.c_str() || *end != '\0' || !std::isfinite(parsed) ||
        parsed < 0.0 || parsed * multiplier > 2147483647.0) {
        return false;
    }
    out_kbps = static_cast<int>(std::lround(parsed * multiplier));
    return true;
}

bool parse_codec(std::string_view text, VideoCodec& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "h264" || value == "h.264" || value == "avc") {
        out = VideoCodec::H264;
        return true;
    }
    if (value == "h265" || value == "h.265" || value == "hevc") {
        out = VideoCodec::H265;
        return true;
    }
    if (value == "vp9") {
        out = VideoCodec::Vp9;
        return true;
    }
    return false;
}

std::string lower_extension(const std::string& path)
{
    return lower_copy(std::filesystem::path(path).extension().string());
}

std::string path_with_extension(const std::string& path, const std::string& extension)
{
    std::filesystem::path target(path);
    if (target.has_extension()) target.replace_extension(extension);
    else target += extension;
    return target.string();
}

void png_directory_and_base(const std::string& output, std::string& directory, std::string& base)
{
    const std::filesystem::path output_path(output);
    std::filesystem::path dir;
    if (output_path.has_extension()) {
        dir = output_path;
        dir.replace_extension("");
        base = output_path.stem().string();
    } else {
        dir = output_path.filename();
        base = dir.string();
    }
    if (base.empty()) base = "frame";
    dir += "_frames";
    directory = dir.string();
}

bool parse_backend(std::string_view text, EncoderBackend& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "auto") out = EncoderBackend::Auto;
    else if (value == "raw") out = EncoderBackend::Raw;
    else if (value == "png" || value == "png_sequence" || value == "pngsequence") {
        out = EncoderBackend::PngSequence;
    } else if (value == "ffmpeg") out = EncoderBackend::Ffmpeg;
    else if (value == "builtin" || value == "avi") out = EncoderBackend::Builtin;
    else if (value == "mf" || value == "mediafoundation" || value == "media_foundation") {
        out = EncoderBackend::MediaFoundation;
    } else return false;
    return true;
}

bool parse_hardware(std::string_view text, HardwareEncoder& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "none" || value == "0" || value == "off") out = HardwareEncoder::None;
    else if (value == "auto") out = HardwareEncoder::Auto;
    else if (value == "nvenc" || value == "nvidia") out = HardwareEncoder::Nvenc;
    else if (value == "amf" || value == "amd") out = HardwareEncoder::Amf;
    else if (value == "qsv" || value == "intel") out = HardwareEncoder::Qsv;
    else if (value == "videotoolbox" || value == "vt") out = HardwareEncoder::VideoToolbox;
    else return false;
    return true;
}

bool parse_color_matrix(std::string_view text, ColorMatrix& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "bt601" || value == "601") out = ColorMatrix::Bt601;
    else if (value == "bt709" || value == "709") out = ColorMatrix::Bt709;
    else if (value == "bt2020" || value == "2020") out = ColorMatrix::Bt2020;
    else return false;
    return true;
}

bool parse_color_range(std::string_view text, ColorRange& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "limited" || value == "tv") out = ColorRange::Limited;
    else if (value == "full" || value == "pc") out = ColorRange::Full;
    else return false;
    return true;
}

bool parse_color_primaries(std::string_view text, ColorPrimaries& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "auto") out = ColorPrimaries::Auto;
    else if (value == "bt709" || value == "709") out = ColorPrimaries::Bt709;
    else if (value == "bt2020" || value == "2020") out = ColorPrimaries::Bt2020;
    else if (value == "displayp3" || value == "p3" || value == "dci-p3") {
        out = ColorPrimaries::DisplayP3;
    } else return false;
    return true;
}

bool parse_color_transfer(std::string_view text, ColorTransfer& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "auto") out = ColorTransfer::Auto;
    else if (value == "srgb") out = ColorTransfer::Srgb;
    else if (value == "bt709" || value == "709") out = ColorTransfer::Bt709;
    else if (value == "linear") out = ColorTransfer::Linear;
    else if (value == "pq" || value == "smpte2084" || value == "hdr10") out = ColorTransfer::Pq;
    else if (value == "hlg" || value == "arib-std-b67") out = ColorTransfer::Hlg;
    else return false;
    return true;
}

bool parse_alpha_mode(std::string_view text, AlphaMode& out)
{
    const std::string value = lower_copy(trim_copy(text));
    if (value == "preserve") out = AlphaMode::Preserve;
    else if (value == "composite" || value == "flatten") out = AlphaMode::Composite;
    else if (value == "opaque") out = AlphaMode::Opaque;
    else return false;
    return true;
}

bool parse_hex_color(std::string_view text, glm::vec4& out)
{
    std::string value = trim_copy(text);
    if (!value.empty() && value[0] == '#') value.erase(value.begin());
    if (value.size() != 6 && value.size() != 8) return false;
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    int values[4] = {0, 0, 0, 255};
    for (std::size_t i = 0; i < value.size() / 2; ++i) {
        const int hi = hex(value[i * 2]);
        const int lo = hex(value[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        values[i] = hi * 16 + lo;
    }
    out = {values[0] / 255.0f, values[1] / 255.0f, values[2] / 255.0f, values[3] / 255.0f};
    return true;
}

#if defined(_WIN32)
BOOL WINAPI console_ctrl_handler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
        g_export_interrupt.store(true);
        return TRUE;
    }
    return FALSE;
}
#else
void interrupt_signal_handler(int)
{
    g_export_interrupt.store(true);
}
#endif
} // namespace

void request_export_cancel()
{
    g_export_interrupt.store(true);
}

bool export_interrupted()
{
    return g_export_interrupt.load();
}

ExportInterruptGuard::ExportInterruptGuard()
{
    g_export_interrupt.store(false);
#if defined(_WIN32)
    installed_ = SetConsoleCtrlHandler(console_ctrl_handler, TRUE) != 0;
#else
    struct sigaction action {};
    action.sa_handler = interrupt_signal_handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    installed_ = sigaction(SIGINT, &action, nullptr) == 0;
#endif
}

ExportInterruptGuard::~ExportInterruptGuard()
{
#if defined(_WIN32)
    if (installed_) SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
#else
    if (installed_) {
        struct sigaction action {};
        action.sa_handler = SIG_DFL;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT, &action, nullptr);
    }
#endif
}

bool video_export_requested()
{
    const char* value = env_value("COSINE_EXPORT_VIDEO");
    if (value == nullptr) return false;
    const std::string_view view{value};
    return view != "0" && view != "false" && view != "FALSE";
}

bool parse_video_export_env(VideoExportConfig& out, std::string& error)
{
    out = VideoExportConfig{};
    error.clear();
    const char* video_env = env_value("COSINE_EXPORT_VIDEO");
    if (video_env == nullptr) {
        error = "COSINE_EXPORT_VIDEO is not set";
        return false;
    }
    const std::string video_value = trim_copy(video_env);

    std::string output;
    if (const char* output_env = env_value("COSINE_EXPORT_OUTPUT")) {
        output = trim_copy(output_env);
    } else if (video_value != "1" && video_value != "true" && video_value != "TRUE" &&
               video_value != "yes") {
        output = video_value;
    }
    if (output.empty()) output = "video.mp4";
    out.output_path = output;

    if (const char* value = env_value("COSINE_EXPORT_WIDTH")) {
        if (!parse_u32(value, out.spec.width) || out.spec.width == 0) {
            error = "invalid COSINE_EXPORT_WIDTH";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_HEIGHT")) {
        if (!parse_u32(value, out.spec.height) || out.spec.height == 0) {
            error = "invalid COSINE_EXPORT_HEIGHT";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_FPS")) {
        if (!parse_float(value, out.spec.fps) || !(out.spec.fps > 0.0f)) {
            error = "invalid COSINE_EXPORT_FPS";
            return false;
        }
    }

    bool has_frames = false;
    std::uint32_t frames = 1;
    if (const char* value = env_value("COSINE_EXPORT_FRAMES")) {
        if (!parse_u32(value, frames) || frames == 0) {
            error = "invalid COSINE_EXPORT_FRAMES";
            return false;
        }
        has_frames = true;
    }
    bool has_seconds = false;
    float seconds = 0.0f;
    if (const char* value = env_value("COSINE_EXPORT_SECONDS")) {
        if (!parse_float(value, seconds) || !(seconds > 0.0f)) {
            error = "invalid COSINE_EXPORT_SECONDS";
            return false;
        }
        has_seconds = true;
    }
    if (has_frames) {
        out.spec.frame_count = frames;
    } else if (has_seconds) {
        out.spec.frame_count = std::max(
            1u, static_cast<std::uint32_t>(std::ceil(seconds * out.spec.fps)));
    } else {
        out.spec.frame_count = 1;
    }

    if (const char* value = env_value("COSINE_EXPORT_CODEC")) {
        if (!parse_codec(value, out.codec)) {
            error = "invalid COSINE_EXPORT_CODEC (expected h264/h265/vp9)";
            return false;
        }
    } else {
        out.codec = lower_extension(out.output_path) == ".webm" ? VideoCodec::Vp9
                                                               : VideoCodec::H264;
    }
    if (const char* value = env_value("COSINE_EXPORT_CRF")) {
        if (!parse_int(value, out.crf) || out.crf < 0 || out.crf > 51) {
            error = "invalid COSINE_EXPORT_CRF (expected 0..51)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_BITRATE")) {
        if (!parse_bitrate(value, out.bitrate_kbps)) {
            error = "invalid COSINE_EXPORT_BITRATE";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_PRESET")) {
        out.preset = trim_copy(value);
        if (out.preset.empty()) out.preset = "medium";
    }
    if (const char* value = env_value("COSINE_EXPORT_FALLBACK")) {
        const std::string fallback = lower_copy(trim_copy(value));
        if (fallback == "raw") out.fallback = FallbackSink::Raw;
        else if (fallback == "png") out.fallback = FallbackSink::Png;
        else {
            error = "invalid COSINE_EXPORT_FALLBACK (expected raw or png)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_QUEUE")) {
        int queue = 4;
        if (!parse_int(value, queue) || queue < 1 || queue > 64) {
            error = "invalid COSINE_EXPORT_QUEUE (expected 1..64)";
            return false;
        }
        out.queue_capacity = static_cast<std::size_t>(queue);
    }
    if (const char* value = env_value("COSINE_FFMPEG")) {
        out.ffmpeg_path = trim_copy(value);
    }

    if (const char* value = env_value("COSINE_EXPORT_AUDIO")) {
        const std::string audio_value = trim_copy(value);
        const std::string lower = lower_copy(audio_value);
        if (lower != "0" && lower != "false") {
            out.audio.enabled = true;
            if (lower != "" && lower != "1" && lower != "true" && lower != "yes") {
                out.audio.output_path = audio_value;
            }
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_AUDIO_OUTPUT")) {
        const std::string path = trim_copy(value);
        if (!path.empty()) {
            out.audio.enabled = true;
            out.audio.output_path = path;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_AUDIO_RATE")) {
        if (!parse_u32(value, out.audio.format.sample_rate) ||
            out.audio.format.sample_rate < 1000 || out.audio.format.sample_rate > 384000) {
            error = "invalid COSINE_EXPORT_AUDIO_RATE (expected 1000..384000)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_AUDIO_CHANNELS")) {
        if (!parse_u32(value, out.audio.format.channels) ||
            (out.audio.format.channels != 1 && out.audio.format.channels != 2)) {
            error = "invalid COSINE_EXPORT_AUDIO_CHANNELS (expected 1 or 2)";
            return false;
        }
    }
    bool audio_container_explicit = false;
    if (const char* value = env_value("COSINE_EXPORT_AUDIO_FORMAT")) {
        const std::string format = lower_copy(trim_copy(value));
        if (format == "wav") out.audio.container = AudioContainer::Wav;
        else if (format == "pcm" || format == "pcm16") out.audio.container = AudioContainer::Pcm16;
        else {
            error = "invalid COSINE_EXPORT_AUDIO_FORMAT (expected wav or pcm)";
            return false;
        }
        audio_container_explicit = true;
    }
    if (const char* value = env_value("COSINE_EXPORT_AUDIO_BITRATE")) {
        if (!parse_bitrate(value, out.audio.bitrate_kbps) || out.audio.bitrate_kbps <= 0 ||
            out.audio.bitrate_kbps > 2000) {
            error = "invalid COSINE_EXPORT_AUDIO_BITRATE (expected 1k..2000k)";
            return false;
        }
    }
    if (out.audio.enabled) {
        if (!audio_container_explicit && !out.audio.output_path.empty()) {
            out.audio.container = lower_extension(out.audio.output_path) == ".pcm"
                                      ? AudioContainer::Pcm16
                                      : AudioContainer::Wav;
        }
        if (out.audio.output_path.empty()) {
            std::filesystem::path audio_path(out.output_path);
            const char* extension = out.audio.container == AudioContainer::Pcm16 ? ".pcm" : ".wav";
            if (audio_path.has_extension()) audio_path.replace_extension(extension);
            else audio_path += extension;
            out.audio.output_path = audio_path.string();
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_BACKEND")) {
        if (!parse_backend(value, out.backend)) {
            error = "invalid COSINE_EXPORT_BACKEND (expected auto/raw/png/ffmpeg/builtin/mf)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_HARDWARE")) {
        if (!parse_hardware(value, out.hardware)) {
            error = "invalid COSINE_EXPORT_HARDWARE";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_HARDWARE_FALLBACK")) {
        const std::string mode = lower_copy(trim_copy(value));
        if (mode == "0" || mode == "false" || mode == "off") out.hardware_fallback = false;
        else if (mode == "1" || mode == "true" || mode == "on") out.hardware_fallback = true;
        else {
            error = "invalid COSINE_EXPORT_HARDWARE_FALLBACK";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_COLOR_MATRIX")) {
        if (!parse_color_matrix(value, out.color.matrix)) {
            error = "invalid COSINE_EXPORT_COLOR_MATRIX (expected bt601/bt709/bt2020)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_COLOR_RANGE")) {
        if (!parse_color_range(value, out.color.range)) {
            error = "invalid COSINE_EXPORT_COLOR_RANGE (expected limited/tv/full/pc)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_COLOR_PRIMARIES")) {
        if (!parse_color_primaries(value, out.color.primaries)) {
            error = "invalid COSINE_EXPORT_COLOR_PRIMARIES";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_COLOR_TRANSFER")) {
        if (!parse_color_transfer(value, out.color.transfer)) {
            error = "invalid COSINE_EXPORT_COLOR_TRANSFER";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_ALPHA")) {
        if (!parse_alpha_mode(value, out.color.alpha)) {
            error = "invalid COSINE_EXPORT_ALPHA (expected preserve/composite/opaque)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_BACKGROUND")) {
        if (!parse_hex_color(value, out.color.background)) {
            error = "invalid COSINE_EXPORT_BACKGROUND (expected #RRGGBB or #RRGGBBAA)";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_METADATA_TITLE")) {
        out.metadata.title = trim_copy(value);
    }
    if (const char* value = env_value("COSINE_EXPORT_METADATA_COMMENT")) {
        out.metadata.comment = trim_copy(value);
    }
    if (const char* value = env_value("COSINE_EXPORT_METADATA_TIMECODE")) {
        out.metadata.timecode = trim_copy(value);
    }
    if (const char* value = env_value("COSINE_EXPORT_METADATA_LANGUAGE")) {
        out.metadata.video_language = trim_copy(value);
    }
    if (const char* value = env_value("COSINE_EXPORT_START_FRAME")) {
        if (!parse_u32(value, out.start_frame)) {
            error = "invalid COSINE_EXPORT_START_FRAME";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_RESUME")) {
        const std::string mode = lower_copy(trim_copy(value));
        if (mode == "1" || mode == "true" || mode == "on") out.resume = true;
        else if (mode == "0" || mode == "false" || mode == "off") out.resume = false;
        else {
            error = "invalid COSINE_EXPORT_RESUME";
            return false;
        }
    }
    if (const char* value = env_value("COSINE_EXPORT_ATTEMPTS")) {
        if (!parse_u32(value, out.max_attempts) || out.max_attempts < 1 ||
            out.max_attempts > 8) {
            error = "invalid COSINE_EXPORT_ATTEMPTS (expected 1..8)";
            return false;
        }
    }
    if (!valid_color_config(out.color, &error)) return false;
    out.spec.pixel_scale = 1.0f;
    out.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    return true;
}

bool create_video_sink(const VideoExportConfig& config, SinkSelection& out,
                       std::string& error)
{
    out = SinkSelection{};
    error.clear();
    if (config.spec.width == 0 || config.spec.height == 0 ||
        !(config.spec.fps > 0.0f) || config.spec.frame_count == 0) {
        error = "invalid video export spec";
        return false;
    }
    if (config.output_path.empty()) {
        error = "video output path is empty";
        return false;
    }
    if (!valid_color_config(config.color, &error)) return false;
    VideoMetadata metadata;
    metadata.width = config.spec.width;
    metadata.height = config.spec.height;
    metadata.fps = config.spec.fps;
    metadata.frame_count = config.spec.frame_count;
    metadata.premultiplied_alpha = true;

    const std::string extension = lower_extension(config.output_path);
    const auto make_raw = [&](const std::string& target, bool fallback,
                              const std::string& message) {
        out.sink = std::make_unique<RawSink>(target);
        out.actual_output_path = target;
        out.used_fallback = fallback;
        out.message = message;
        return true;
    };
    const auto make_png = [&](const std::string& directory, const std::string& base,
                              bool fallback, const std::string& message) {
        PngSequenceOptions options;
        options.cleanup_on_failure = true;
        options.resume = config.resume;
        out.sink = std::make_unique<PngSequenceSink>(directory, base, options);
        out.actual_output_path = directory;
        out.used_fallback = fallback;
        out.message = message;
        return true;
    };
    const auto make_ffmpeg = [&](const std::string& executable, const std::string& target) {
        HardwareEncoder actual_hardware = HardwareEncoder::None;
        std::string hardware_message;
        std::string hardware_error;
        if (!resolve_hardware_encoder(executable, config.hardware, config.codec,
                                      config.hardware_fallback, actual_hardware,
                                      hardware_message, hardware_error)) {
            error = hardware_error;
            return false;
        }
        FfmpegOptions options;
        options.executable = executable;
        options.codec = config.codec;
        options.crf = config.crf;
        options.bitrate_kbps = config.bitrate_kbps;
        options.preset = config.preset;
        options.hardware = actual_hardware;
        options.color = config.color;
        options.metadata = config.metadata;
        std::vector<std::string> args;
        std::string arg_error;
        if (!build_ffmpeg_args(options, metadata, target, args, arg_error)) {
            error = arg_error;
            return false;
        }
        out.sink = std::make_unique<FfmpegSink>(target, options);
        out.actual_output_path = target;
        out.used_fallback = false;
        out.message = hardware_message;
        return true;
    };

    if (config.backend != EncoderBackend::Auto) {
        switch (config.backend) {
            case EncoderBackend::Raw: {
                const std::string target = extension == ".raw"
                                               ? config.output_path
                                               : path_with_extension(config.output_path, ".raw");
                const std::string message =
                    target == config.output_path ? std::string{} : "raw backend: " + target;
                return make_raw(target, false, message);
            }
            case EncoderBackend::PngSequence: {
                std::string directory;
                std::string base;
                png_directory_and_base(config.output_path, directory, base);
                return make_png(directory, base, false, "");
            }
            case EncoderBackend::Builtin: {
                const std::string target = extension == ".avi"
                                               ? config.output_path
                                               : path_with_extension(config.output_path, ".avi");
                out.sink = std::make_unique<AviSink>(target, config.color, config.metadata);
                out.actual_output_path = target;
                out.used_fallback = false;
                out.message = target == config.output_path
                                  ? std::string{}
                                  : "builtin AVI backend: " + target;
                return true;
            }
            case EncoderBackend::MediaFoundation: {
                if (!media_foundation_available()) {
                    error = "Media Foundation is only available on Windows";
                    return false;
                }
                if (config.codec == VideoCodec::Vp9) {
                    error = "Media Foundation sink supports H.264/HEVC only";
                    return false;
                }
                if (extension != ".mp4" && extension != ".mov") {
                    error = "Media Foundation sink requires .mp4 or .mov output";
                    return false;
                }
                MfSinkOptions options;
                options.codec = config.codec;
                options.bitrate_kbps = config.bitrate_kbps;
                options.crf = config.crf;
                options.hardware = config.hardware;
                options.color = config.color;
                out.sink = std::make_unique<MediaFoundationSink>(config.output_path, options);
                out.actual_output_path = config.output_path;
                out.used_fallback = false;
                out.message = config.hardware != HardwareEncoder::None
                                  ? "Media Foundation hardware transforms enabled"
                                  : std::string{};
                return true;
            }
            case EncoderBackend::Ffmpeg: {
                const std::string executable = find_ffmpeg_executable(config.ffmpeg_path);
                if (executable.empty()) {
                    error = "ffmpeg not found";
                    if (!config.ffmpeg_path.empty()) error += " (" + config.ffmpeg_path + ")";
                    return false;
                }
                return make_ffmpeg(executable, config.output_path);
            }
            case EncoderBackend::Auto:
                break;
        }
    }

    if (extension == ".raw") {
        return make_raw(config.output_path, false, "");
    }
    const std::string executable = find_ffmpeg_executable(config.ffmpeg_path);
    if (!executable.empty()) {
        return make_ffmpeg(executable, config.output_path);
    }
    const bool try_media_foundation = media_foundation_available() && config.ffmpeg_path.empty() &&
                                      (extension == ".mp4" || extension == ".mov") &&
                                      config.codec != VideoCodec::Vp9;
    if (try_media_foundation) {
        MfSinkOptions options;
        options.codec = config.codec;
        options.bitrate_kbps = config.bitrate_kbps;
        options.crf = config.crf;
        options.hardware = config.hardware;
        options.color = config.color;
        out.sink = std::make_unique<MediaFoundationSink>(config.output_path, options);
        out.actual_output_path = config.output_path;
        out.used_fallback = false;
        out.message = config.hardware != HardwareEncoder::None
                          ? "Media Foundation hardware transforms enabled"
                          : std::string{};
        return true;
    }

    std::string reason = "ffmpeg not found";
    if (!config.ffmpeg_path.empty()) reason += " (" + config.ffmpeg_path + ")";
    if (config.fallback == FallbackSink::Raw) {
        const std::string target = path_with_extension(config.output_path, ".raw");
        return make_raw(target, true, reason + "; fallback to raw: " + target);
    }
    if (config.fallback == FallbackSink::Png) {
        std::string directory;
        std::string base;
        png_directory_and_base(config.output_path, directory, base);
        return make_png(directory, base, true,
                        reason + "; fallback to PNG sequence: " + directory);
    }
    error = reason + "; no usable fallback sink";
    return false;
}
} // namespace xel::exporting
