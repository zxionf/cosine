// 阶段 3：固定采样率 PCM/WAV 音频时间轴与音视频混流测试
#include "export/audio.hpp"
#include "export/ffmpeg_mux.hpp"
#include "export/ffmpeg_sink.hpp"
#include "graphics/frame_buffer.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
using namespace xel;
using namespace xel::exporting;

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

std::uint16_t read_u16(const std::vector<unsigned char>& bytes, std::size_t offset)
{
    return static_cast<std::uint16_t>(bytes[offset]) |
           static_cast<std::uint16_t>(bytes[offset + 1] << 8);
}

std::uint32_t read_u32(const std::vector<unsigned char>& bytes, std::size_t offset)
{
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

std::vector<unsigned char> read_bytes(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(file)),
                                      std::istreambuf_iterator<char>());
}

std::filesystem::path make_temp_dir(const char* tag)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_audio_" + std::string(tag) + "_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

void test_timeline_and_render()
{
    AudioFormat format;
    format.sample_rate = 48000;
    format.channels = 2;
    check(valid_audio_format(format), "default audio format valid");
    AudioFormat bad = format;
    bad.channels = 3;
    check(!valid_audio_format(bad), "reject invalid channels");
    bad = format;
    bad.sample_rate = 0;
    check(!valid_audio_format(bad), "reject invalid sample rate");

    AudioTimeline timeline(format, 30.0f);
    check(timeline.valid(), "timeline valid");
    check(timeline.sample_at_frame(0) == 0, "timeline frame 0 sample 0");
    check(timeline.sample_at_frame(1) == 1600, "timeline frame 1 sample 1600");
    check(timeline.sample_at_frame(3) == 4800, "timeline frame 3 sample 4800");
    check(timeline.total_samples(5) == 8000, "timeline total samples");

    AudioFormat frac_format;
    frac_format.sample_rate = 44100;
    frac_format.channels = 1;
    const AudioTimeline frac(frac_format, 24.0f);
    std::uint64_t sum = 0;
    for (std::uint32_t frame = 0; frame < 10; ++frame) {
        const AudioFrameTime at = frac.frame_at(frame, static_cast<float>(frame) / 24.0f, 1.0f / 24.0f);
        sum += at.sample_count;
        if (at.sample_start != frac.sample_at_frame(frame)) {
            check(false, "fractional timeline sample start");
            break;
        }
    }
    check(sum == frac.total_samples(10), "fractional timeline counts sum to total");
    check(frac.sample_at_frame(1) == 1838, "fractional timeline rounds deterministically");

    AudioBuffer buffer;
    std::string error;
    std::vector<AudioFrameTime> seen;
    const auto fill = [&](const AudioFrameTime& at, std::int16_t* out) {
        seen.push_back(at);
        for (std::uint32_t i = 0; i < at.sample_count; ++i) {
            const double seconds = static_cast<double>(at.sample_start + i) / 48000.0;
            const auto sample = static_cast<std::int16_t>(std::lround(std::sin(seconds * 6.2831853 * 440.0) * 12000.0));
            out[i * 2] = sample;
            out[i * 2 + 1] = static_cast<std::int16_t>(-sample);
        }
    };
    check(render_audio_timeline(format, 30.0f, 5, fill, buffer, error),
          "render audio timeline succeeds");
    check(buffer.valid() && buffer.sample_frames() == 8000, "rendered audio size");
    check(buffer.format.sample_rate == 48000 && buffer.format.channels == 2,
          "rendered audio format preserved");
    check(seen.size() == 5 && seen[0].frame_index == 0 && seen[0].sample_start == 0 &&
              seen[0].sample_count == 1600 && seen[4].sample_start == 6400,
          "audio callback per-frame timeline");
    check(buffer.samples[0] == 0 && buffer.samples[1] == 0, "audio starts at zero");
    bool nonzero = false;
    for (std::int16_t value : buffer.samples) {
        if (value != 0) {
            nonzero = true;
            break;
        }
    }
    check(nonzero, "rendered audio is not silent");

    // 无回调时输出确定静音
    AudioBuffer silent;
    check(render_audio_timeline(format, 30.0f, 2, {}, silent, error), "silent audio render");
    check(silent.samples.size() == 3200u * 2u && silent.samples[0] == 0 &&
              silent.samples.back() == 0,
          "silent audio zeros");

    // 回调抛异常被捕获并返回错误
    AudioBuffer failed;
    const auto throwing_fill = [](const AudioFrameTime&, std::int16_t*) {
        throw std::runtime_error("boom");
    };
    check(!render_audio_timeline(format, 30.0f, 1, throwing_fill, failed, error) &&
              error.find("boom") != std::string::npos,
          "audio callback exception propagates");

    check(!allocate_audio_buffer(format, 0, failed, error) && !error.empty(),
          "zero sample allocation rejected");
}

void test_wav_and_pcm_files(const std::filesystem::path& dir)
{
    AudioBuffer buffer;
    std::string error;
    const auto fill = [](const AudioFrameTime& at, std::int16_t* out) {
        for (std::uint32_t i = 0; i < at.sample_count; ++i) {
            const auto v = static_cast<std::int16_t>((at.sample_start + i) & 0x7FFF);
            out[i * 2] = v;
            out[i * 2 + 1] = static_cast<std::int16_t>(-v);
        }
    };
    AudioFormat format;
    format.sample_rate = 8000;
    format.channels = 2;
    check(render_audio_timeline(format, 10.0f, 2, fill, buffer, error),
          "render wav test audio");
    const std::filesystem::path wav_path = dir / "tone.wav";
    check(write_wav_file(wav_path.string(), buffer, error),
          "write wav file succeeds");
    const std::vector<unsigned char> wav = read_bytes(wav_path);
    check(wav.size() == 44u + buffer.byte_size(), "wav file size");
    check(wav.size() >= 44 && std::memcmp(wav.data(), "RIFF", 4) == 0 &&
              std::memcmp(wav.data() + 8, "WAVE", 4) == 0 &&
              std::memcmp(wav.data() + 12, "fmt ", 4) == 0 &&
              std::memcmp(wav.data() + 36, "data", 4) == 0,
          "wav header tags");
    check(read_u32(wav, 4) == wav.size() - 8u, "wav RIFF size");
    check(read_u16(wav, 20) == 1, "wav PCM tag");
    check(read_u16(wav, 22) == 2, "wav channels");
    check(read_u32(wav, 24) == 8000, "wav sample rate");
    check(read_u32(wav, 28) == 8000u * 4u, "wav byte rate");
    check(read_u16(wav, 32) == 4, "wav block align");
    check(read_u16(wav, 34) == 16, "wav bits per sample");
    check(read_u32(wav, 40) == buffer.byte_size(), "wav data size");
    check(wav[44] == 0 && wav[45] == 0 && wav[46] == 0 && wav[47] == 0,
          "wav first frame sample bytes");

    const std::filesystem::path pcm_path = dir / "tone.pcm";
    check(write_pcm16_file(pcm_path.string(), buffer, error), "write pcm16 file succeeds");
    const std::vector<unsigned char> pcm = read_bytes(pcm_path);
    check(pcm.size() == buffer.byte_size(), "pcm16 raw byte size");
    check(pcm.size() >= 4 && std::memcmp(pcm.data(), wav.data() + 44, pcm.size()) == 0,
          "pcm16 matches wav data payload");
    const std::filesystem::path pcm2_path = dir / "tone2.pcm";
    check(write_audio_file(pcm2_path.string(), buffer, AudioContainer::Pcm16, error),
          "write audio file pcm container");
    check(read_bytes(pcm2_path).size() == pcm.size(), "audio file pcm payload size");

    AudioBuffer invalid;
    check(!write_wav_file((dir / "bad.wav").string(), invalid, error) && !error.empty(),
          "invalid audio buffer wav rejected");
    check(!write_pcm16_file((dir / "bad.pcm").string(), invalid, error) && !error.empty(),
          "invalid audio buffer pcm rejected");
}

void test_mux_args_and_real()
{
    FfmpegMuxOptions options;
    options.audio_bitrate_kbps = 128;
    std::vector<std::string> args;
    std::string error;
    check(build_ffmpeg_mux_args(options, "video.mp4", "audio.wav", "out.mp4", args, error),
          "mux args mp4 build");
    const auto has = [&](const std::string& value) {
        for (const auto& item : args) {
            if (item == value) return true;
        }
        return false;
    };
    const auto has_pair = [&](const std::string& a, const std::string& b) {
        for (std::size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == a && args[i + 1] == b) return true;
        }
        return false;
    };
    check(has_pair("-c:v", "copy") && has_pair("-c:a", "aac") &&
              has_pair("-b:a", "128k") && has("-shortest") && has_pair("-movflags", "+faststart"),
          "mux mp4 args");
    check(build_ffmpeg_mux_args(options, "video.webm", "audio.wav", "out.webm", args, error) &&
              has_pair("-c:a", "libopus"),
          "mux webm args use opus");
    check(!build_ffmpeg_mux_args(options, "", "audio.wav", "out.mp4", args, error) &&
              !error.empty(),
          "mux rejects empty input path");

    const std::string executable = find_ffmpeg_executable();
    if (executable.empty()) {
        std::printf("skip: ffmpeg not available for mux smoke\n");
        return;
    }
    const auto dir = make_temp_dir("mux");
    FfmpegOptions video_options;
    video_options.executable = executable;
    video_options.codec = VideoCodec::H264;
    video_options.crf = 28;
    video_options.preset = "ultrafast";
    VideoMetadata meta{64, 64, 10.0f, 4, true};
    FfmpegSink sink((dir / "video.mp4").string(), video_options);
    if (!sink.open(meta)) {
        std::printf("skip: ffmpeg encode open failed: %s\n", sink.error().c_str());
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        return;
    }
    graphics::FrameBuffer frame;
    frame.width = 64;
    frame.height = 64;
    frame.row_stride = 64 * 4;
    frame.pixels.resize(64u * 64u * 4u);
    for (int i = 0; i < 4; ++i) {
        for (std::size_t p = 0; p < 64u * 64u; ++p) {
            frame.pixels[p * 4] = static_cast<unsigned char>((p + i * 31) & 0xFF);
            frame.pixels[p * 4 + 1] = static_cast<unsigned char>((p / 4 + i * 17) & 0xFF);
            frame.pixels[p * 4 + 2] = static_cast<unsigned char>((i * 60) & 0xFF);
            frame.pixels[p * 4 + 3] = 255;
        }
        check(sink.write_frame(frame), "mux test video frame");
    }
    check(sink.close(), "mux test video close");

    AudioBuffer audio;
    std::string error_audio;
    const auto fill = [](const AudioFrameTime& at, std::int16_t* out) {
        for (std::uint32_t i = 0; i < at.sample_count; ++i) {
            const double t = static_cast<double>(at.sample_start + i) / 48000.0;
            const auto v = static_cast<std::int16_t>(std::lround(std::sin(t * 6.2831853 * 330.0) * 9000.0));
            out[i * 2] = v;
            out[i * 2 + 1] = v;
        }
    };
    AudioFormat format;
    format.sample_rate = 48000;
    format.channels = 2;
    check(render_audio_timeline(format, 10.0f, 4, fill, audio, error_audio),
          "mux test audio render");
    check(write_wav_file((dir / "audio.wav").string(), audio, error_audio),
          "mux test wav write");

    FfmpegMuxOptions mux;
    mux.executable = executable;
    mux.audio_bitrate_kbps = 128;
    const std::filesystem::path output = dir / "muxed.mp4";
    check(mux_audio_video(mux, (dir / "video.mp4").string(), (dir / "audio.wav").string(),
                          output.string(), error),
          "ffmpeg mux real succeeds");
    std::error_code ec;
    check(std::filesystem::exists(output, ec) && std::filesystem::file_size(output, ec) > 500,
          "muxed output exists and nonempty");
    check(!std::filesystem::exists(std::filesystem::path(output.string() + ".mux.log"), ec),
          "mux log removed on success");

    check(!mux_audio_video(mux, (dir / "missing.mp4").string(), (dir / "audio.wav").string(),
                            (dir / "bad.mp4").string(), error) &&
              !error.empty(),
          "mux missing input reports error");
    check(!std::filesystem::exists(dir / "bad.mp4", ec), "mux failure cleans partial output");
    std::filesystem::remove_all(dir, ec);
}
} // namespace

int main()
{
    test_timeline_and_render();
    const auto dir = make_temp_dir("files");
    test_wav_and_pcm_files(dir);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    test_mux_args_and_real();
    if (g_failures != 0) {
        std::fprintf(stderr, "audio export tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("audio export tests passed\n");
    return 0;
}
