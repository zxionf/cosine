// 阶段 2：FrameSink / Raw / PNG 序列 / FFmpeg 管道 / 异步 writer 测试
// 纯逻辑 sinks 与参数解析不依赖 GPU；应用导出 smoke 在无 Vulkan 时 skip
#include "export/ffmpeg_sink.hpp"
#include "export/frame_sink.hpp"
#include "export/png_sink.hpp"
#include "export/raw_sink.hpp"
#include "export/video_export.hpp"
#include "graphics/frame_buffer.hpp"
#include "graphics/shapes.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "xel_application.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
using namespace xel;
using namespace xel::exporting;

void set_env_raw(const char* name, const char* value)
{
#if defined(_WIN32)
    _putenv_s(name, value == nullptr ? "" : value);
#else
    if (value == nullptr) unsetenv(name);
    else setenv(name, value, 1);
#endif
}

int g_failures = 0;

void check(bool condition, const char* what)
{
    if (condition) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++g_failures;
}

std::filesystem::path make_temp_dir(const char* tag)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() /
        ("cosine_video_export_" + std::string(tag) + "_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

graphics::FrameBuffer make_frame(std::uint32_t width, std::uint32_t height, unsigned char seed)
{
    graphics::FrameBuffer frame;
    frame.width = width;
    frame.height = height;
    frame.row_stride = width * 4u;
    frame.pixels.resize(static_cast<std::size_t>(width) * height * 4u);
    for (std::size_t i = 0; i < frame.pixels.size(); i += 4) {
        const unsigned char step = static_cast<unsigned char>((i / 4) & 0xFF);
        frame.pixels[i + 0] = static_cast<unsigned char>(seed + step);
        frame.pixels[i + 1] = static_cast<unsigned char>(seed + step + 1u);
        frame.pixels[i + 2] = static_cast<unsigned char>(seed + step + 2u);
        frame.pixels[i + 3] = static_cast<unsigned char>(seed + step + 3u);
    }
    return frame;
}

std::uint32_t hash_frame(const graphics::FrameBuffer& frame)
{
    std::uint32_t h = 2166136261u;
    for (unsigned char byte : frame.pixels) {
        h ^= byte;
        h *= 16777619u;
    }
    return h;
}

std::string read_text(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

std::vector<unsigned char> read_bytes(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(file)),
                                      std::istreambuf_iterator<char>());
}

void clear_export_env()
{
    const char* names[] = {
        "COSINE_EXPORT_VIDEO", "COSINE_EXPORT_OUTPUT", "COSINE_EXPORT_WIDTH",
        "COSINE_EXPORT_HEIGHT", "COSINE_EXPORT_FPS", "COSINE_EXPORT_FRAMES",
        "COSINE_EXPORT_SECONDS", "COSINE_EXPORT_CODEC", "COSINE_EXPORT_CRF",
        "COSINE_EXPORT_BITRATE", "COSINE_EXPORT_PRESET", "COSINE_EXPORT_FALLBACK",
        "COSINE_EXPORT_QUEUE", "COSINE_FFMPEG", "COSINE_EXPORT_AUDIO",
        "COSINE_EXPORT_AUDIO_OUTPUT", "COSINE_EXPORT_AUDIO_RATE",
        "COSINE_EXPORT_AUDIO_CHANNELS", "COSINE_EXPORT_AUDIO_FORMAT",
        "COSINE_EXPORT_AUDIO_BITRATE", "COSINE_EXPORT_BACKEND",
        "COSINE_EXPORT_HARDWARE", "COSINE_EXPORT_HARDWARE_FALLBACK",
        "COSINE_EXPORT_COLOR_MATRIX", "COSINE_EXPORT_COLOR_RANGE",
        "COSINE_EXPORT_COLOR_PRIMARIES", "COSINE_EXPORT_COLOR_TRANSFER",
        "COSINE_EXPORT_ALPHA", "COSINE_EXPORT_BACKGROUND",
        "COSINE_EXPORT_METADATA_TITLE", "COSINE_EXPORT_METADATA_COMMENT",
        "COSINE_EXPORT_METADATA_TIMECODE", "COSINE_EXPORT_METADATA_LANGUAGE",
        "COSINE_EXPORT_START_FRAME", "COSINE_EXPORT_RESUME", "COSINE_EXPORT_ATTEMPTS",
    };
    for (const char* name : names) set_env_raw(name, "");
}

void set_env(const char* name, const char* value)
{
    set_env_raw(name, value == nullptr ? "" : value);
}

struct FakeSink final : FrameSink
{
    std::mutex mutex;
    std::condition_variable cv;
    bool block_first = false;
    bool first_started = false;
    bool release_first = false;
    int fail_on_frame = -1;
    int calls = 0;
    bool aborted = false;
    bool closed = false;
    bool close_result = true;
    std::vector<std::uint32_t> hashes;
    VideoMetadata metadata{};

    bool open(const VideoMetadata& meta) override
    {
        std::lock_guard lock(mutex);
        metadata = meta;
        return true;
    }

    bool write_frame(const graphics::FrameBuffer& frame) override
    {
        std::unique_lock lock(mutex);
        const int index = calls;
        if (block_first && index == 0) {
            first_started = true;
            cv.notify_all();
            cv.wait(lock, [this] { return release_first; });
        }
        if (index == fail_on_frame) {
            fail("fake write failure");
            return false;
        }
        ++calls;
        hashes.push_back(hash_frame(frame));
        return true;
    }

    bool close() override
    {
        std::lock_guard lock(mutex);
        closed = true;
        return close_result;
    }

    void abort() override
    {
        std::lock_guard lock(mutex);
        aborted = true;
    }

    void wait_first_started()
    {
        std::unique_lock lock(mutex);
        cv.wait(lock, [this] { return first_started; });
    }

    void release()
    {
        std::lock_guard lock(mutex);
        release_first = true;
        cv.notify_all();
    }
};

void test_raw_sink(const std::filesystem::path& dir)
{
    const std::filesystem::path path = dir / "frames.raw";
    VideoMetadata meta;
    meta.width = 2;
    meta.height = 2;
    meta.fps = 24.0f;
    meta.frame_count = 2;

    {
        RawSink sink(path.string());
        check(sink.open(meta), "raw sink open");
        const graphics::FrameBuffer f0 = make_frame(2, 2, 1);
        const graphics::FrameBuffer f1 = make_frame(2, 2, 31);
        check(sink.write_frame(f0), "raw sink write frame 0");
        check(sink.write_frame(f1), "raw sink write frame 1");
        check(sink.close(), "raw sink close");
    }
    const std::vector<unsigned char> bytes = read_bytes(path);
    const graphics::FrameBuffer expected0 = make_frame(2, 2, 1);
    const graphics::FrameBuffer expected1 = make_frame(2, 2, 31);
    check(bytes.size() == expected0.byte_size() + expected1.byte_size(), "raw sink byte size");
    check(bytes.size() >= expected0.byte_size() &&
              std::memcmp(bytes.data(), expected0.pixels.data(), expected0.byte_size()) == 0,
          "raw sink frame 0 order/bytes");
    check(bytes.size() >= expected0.byte_size() + expected1.byte_size() &&
              std::memcmp(bytes.data() + expected0.byte_size(), expected1.pixels.data(),
                          expected1.byte_size()) == 0,
          "raw sink frame 1 order/bytes");
    const std::string metadata = read_text(std::filesystem::path(path.string() + ".json"));
    check(metadata.find("\"width\": 2") != std::string::npos &&
              metadata.find("\"height\": 2") != std::string::npos &&
              metadata.find("\"fps\": 24") != std::string::npos &&
              metadata.find("\"frame_count\": 2") != std::string::npos &&
              metadata.find("\"pixel_order\": \"RGBA\"") != std::string::npos,
          "raw metadata fields");

    // BGRA 通道顺序
    const std::filesystem::path bgra_path = dir / "bgra.raw";
    {
        RawSink sink(bgra_path.string(), RawSinkOptions{RawPixelOrder::BGRA});
        check(sink.open(meta), "raw bgra open");
        check(sink.write_frame(make_frame(2, 2, 1)), "raw bgra frame 0");
        check(sink.write_frame(make_frame(2, 2, 31)), "raw bgra frame 1");
        check(sink.close(), "raw bgra close");
    }
    const std::vector<unsigned char> bgra = read_bytes(bgra_path);
    check(bgra.size() == bytes.size(), "raw bgra size");
    check(bgra.size() >= 4 && bgra[0] == expected0.pixels[2] && bgra[2] == expected0.pixels[0],
          "raw bgra channel swap");

    // 不完整 close 清理半成品
    const std::filesystem::path partial = dir / "partial.raw";
    {
        RawSink sink(partial.string());
        check(sink.open(meta), "raw partial open");
        check(sink.write_frame(make_frame(2, 2, 1)), "raw partial frame");
        check(!sink.close(), "raw incomplete close fails");
        check(!sink.error().empty(), "raw incomplete error set");
    }
    std::error_code ec;
    check(!std::filesystem::exists(partial, ec), "raw incomplete file removed");
    check(!std::filesystem::exists(std::filesystem::path(partial.string() + ".json"), ec),
          "raw incomplete metadata removed");

    // 尺寸不匹配直接失败
    {
        RawSink sink((dir / "mismatch.raw").string());
        check(sink.open(meta), "raw mismatch open");
        check(!sink.write_frame(make_frame(3, 2, 1)), "raw mismatched frame rejected");
        check(!sink.error().empty(), "raw mismatch error set");
        sink.abort();
    }
}

void test_png_sink(const std::filesystem::path& dir)
{
    const std::filesystem::path out_dir = dir / "png_ok";
    VideoMetadata meta;
    meta.width = 8;
    meta.height = 4;
    meta.fps = 10.0f;
    meta.frame_count = 2;
    {
        PngSequenceSink sink(out_dir.string(), "shot", PngSequenceOptions{true});
        check(sink.open(meta), "png sink open");
        check(sink.write_frame(make_frame(8, 4, 1)), "png frame 0");
        check(sink.write_frame(make_frame(8, 4, 21)), "png frame 1");
        check(sink.close(), "png sink close");
    }
    const auto p0 = out_dir / "shot_0000.png";
    const auto p1 = out_dir / "shot_0001.png";
    const std::vector<unsigned char> bytes0 = read_bytes(p0);
    const std::vector<unsigned char> bytes1 = read_bytes(p1);
    const unsigned char png_magic[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    check(bytes0.size() > 8 && std::memcmp(bytes0.data(), png_magic, 8) == 0,
          "png frame 0 magic");
    check(bytes1.size() > 8 && std::memcmp(bytes1.data(), png_magic, 8) == 0,
          "png frame 1 magic");

    // 失败清理：默认清理
    VideoMetadata short_meta = meta;
    const std::filesystem::path clean_dir = dir / "png_clean";
    {
        PngSequenceSink sink(clean_dir.string(), "shot", PngSequenceOptions{true});
        check(sink.open(short_meta), "png clean open");
        check(sink.write_frame(make_frame(8, 4, 1)), "png clean frame");
        check(!sink.close(), "png incomplete close fails");
    }
    std::error_code ec;
    check(!std::filesystem::exists(clean_dir / "shot_0000.png", ec),
          "png cleanup removes partial frame");

    // 保留半成品选项
    const std::filesystem::path keep_dir = dir / "png_keep";
    {
        PngSequenceSink sink(keep_dir.string(), "shot", PngSequenceOptions{false});
        check(sink.open(short_meta), "png keep open");
        check(sink.write_frame(make_frame(8, 4, 1)), "png keep frame");
        check(!sink.close(), "png keep incomplete close fails");
    }
    check(std::filesystem::exists(keep_dir / "shot_0000.png", ec),
          "png keep option retains partial frame");
}

std::vector<graphics::FrameBuffer> make_frames(std::uint32_t count, std::uint32_t w = 4,
                                               std::uint32_t h = 2)
{
    std::vector<graphics::FrameBuffer> frames;
    frames.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        frames.push_back(make_frame(w, h, static_cast<unsigned char>(i * 17u + 1u)));
    }
    return frames;
}

void test_async_sink_writer()
{
    // 顺序/哈希/最大队列深度
    {
        FakeSink sink;
        VideoMetadata meta{4, 2, 30.0f, 4, true};
        AsyncSinkWriter writer(sink, 2);
        check(writer.start(meta), "async writer start");
        auto frames = make_frames(4);
        std::vector<std::uint32_t> expected;
        for (const auto& frame : frames) expected.push_back(hash_frame(frame));
        for (auto& frame : frames) check(writer.submit(std::move(frame)), "async writer submit");
        check(writer.finish(), "async writer finish");
        check(writer.max_queue_depth() <= 2, "async writer bounded queue");
        check(writer.frames_written() == 4, "async writer frame count");
        check(sink.calls == 4 && sink.hashes == expected, "async writer order and hashes");
        check(sink.closed && !sink.aborted, "async writer close sink");
    }

    // 队列满 try_submit 非阻塞失败 / submit 阻塞背压
    {
        FakeSink sink;
        sink.block_first = true;
        VideoMetadata meta{4, 2, 30.0f, 4, true};
        AsyncSinkWriter writer(sink, 2);
        check(writer.start(meta), "bounded writer start");
        auto frames = make_frames(4);
        check(writer.submit(std::move(frames[0])), "bounded submit 0");
        sink.wait_first_started();
        check(writer.try_submit(std::move(frames[1])), "bounded try_submit 1");
        check(writer.try_submit(std::move(frames[2])), "bounded try_submit 2");
        check(!writer.try_submit(std::move(frames[3])), "bounded try_submit rejects full queue");
        check(!writer.failed(), "try_submit full is not failure");
        sink.release();
        check(writer.submit(std::move(frames[3])), "bounded blocking submit after drain");
        check(writer.finish(), "bounded writer finish");
        check(sink.calls == 4 && writer.max_queue_depth() == 2, "bounded queue max depth");
    }

    // sink 失败传播 + abort 清理
    {
        FakeSink sink;
        sink.fail_on_frame = 1;
        VideoMetadata meta{4, 2, 30.0f, 3, true};
        AsyncSinkWriter writer(sink, 2);
        check(writer.start(meta), "failing writer start");
        auto frames = make_frames(3);
        (void)writer.submit(std::move(frames[0]));
        (void)writer.submit(std::move(frames[1]));
        check(!writer.finish(), "failing writer finish false");
        check(writer.error().find("fake write failure") != std::string::npos,
              "failing writer error propagated");
        check(sink.aborted && !sink.closed, "failing writer aborts sink");
    }

    // cancel 清理
    {
        FakeSink sink;
        VideoMetadata meta{4, 2, 30.0f, 2, true};
        AsyncSinkWriter writer(sink, 2);
        check(writer.start(meta), "cancel writer start");
        auto frames = make_frames(2);
        check(writer.submit(std::move(frames[0])), "cancel submit 0");
        check(writer.cancel(), "cancel returns true");
        check(sink.aborted, "cancel aborts sink");
        check(writer.failed(), "cancel marks failed");
    }
}

void test_ffmpeg_args_and_config()
{
    VideoMetadata meta{320, 240, 30.0f, 60, true};
    FfmpegOptions options;
    options.codec = VideoCodec::H264;
    options.crf = 23;
    options.preset = "fast";
    std::vector<std::string> args;
    std::string error;
    check(build_ffmpeg_args(options, meta, "out.mp4", args, error), "h264 args build");
    const auto has_pair = [&](const std::string& a, const std::string& b) {
        for (std::size_t i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == a && args[i + 1] == b) return true;
        }
        return false;
    };
    check(has_pair("-c:v", "libx264") && has_pair("-crf", "23") &&
              has_pair("-preset", "fast") && has_pair("-pix_fmt", "yuv420p") &&
              has_pair("-f", "rawvideo") && has_pair("-s", "320x240"),
          "h264 default crf args");
    check(!has_pair("-b:v", "0"), "crf mode has no bitrate");

    options.bitrate_kbps = 2500;
    check(build_ffmpeg_args(options, meta, "out.mp4", args, error), "h264 bitrate args build");
    check(has_pair("-b:v", "2500k"), "bitrate argument present");

    options.bitrate_kbps = 0;
    options.codec = VideoCodec::H265;
    check(build_ffmpeg_args(options, meta, "out.mp4", args, error), "h265 args build");
    check(has_pair("-c:v", "libx265") && has_pair("-tag:v", "hvc1"), "h265 args");

    options.codec = VideoCodec::Vp9;
    check(build_ffmpeg_args(options, meta, "out.webm", args, error), "vp9 args build");
    check(has_pair("-c:v", "libvpx-vp9") && has_pair("-deadline", "good"), "vp9 args");

    options.codec = VideoCodec::H264;
    check(!build_ffmpeg_args(options, meta, "out.webm", args, error) &&
              error.find("webm") != std::string::npos,
          "webm rejects h264");
    VideoMetadata odd{321, 240, 30.0f, 10, true};
    check(!build_ffmpeg_args(options, odd, "out.mp4", args, error) &&
              error.find("even") != std::string::npos,
          "odd dimensions rejected");
    options.crf = 99;
    check(!build_ffmpeg_args(options, meta, "out.mp4", args, error), "invalid crf rejected");

    // 环境变量解析
    clear_export_env();
    check(!video_export_requested(), "video export not requested by default");
    set_env("COSINE_EXPORT_VIDEO", "build/test.mp4");
    set_env("COSINE_EXPORT_WIDTH", "64");
    set_env("COSINE_EXPORT_HEIGHT", "32");
    set_env("COSINE_EXPORT_FPS", "10");
    set_env("COSINE_EXPORT_SECONDS", "0.5");
    set_env("COSINE_EXPORT_CODEC", "h265");
    set_env("COSINE_EXPORT_CRF", "28");
    set_env("COSINE_EXPORT_PRESET", "slow");
    set_env("COSINE_EXPORT_FALLBACK", "png");
    set_env("COSINE_EXPORT_QUEUE", "8");
    VideoExportConfig config;
    check(video_export_requested(), "video export requested");
    check(parse_video_export_env(config, error), "env config parse");
    check(config.output_path == "build/test.mp4" && config.spec.width == 64 &&
              config.spec.height == 32 && std::fabs(config.spec.fps - 10.0f) < 1e-4f &&
              config.spec.frame_count == 5,
          "env config dimensions/fps/seconds");
    check(config.codec == VideoCodec::H265 && config.crf == 28 &&
              config.preset == "slow" && config.fallback == FallbackSink::Png &&
              config.queue_capacity == 8,
          "env config codec/params/fallback/queue");

    set_env("COSINE_EXPORT_FRAMES", "3");
    set_env("COSINE_EXPORT_BITRATE", "4M");
    set_env("COSINE_EXPORT_OUTPUT", "override.mp4");
    check(parse_video_export_env(config, error), "env config parse frames override");
    check(config.spec.frame_count == 3 && config.output_path == "override.mp4" &&
              config.bitrate_kbps == 4000,
          "env config frames/output/bitrate");

    set_env("COSINE_EXPORT_AUDIO", "1");
    set_env("COSINE_EXPORT_AUDIO_RATE", "44100");
    set_env("COSINE_EXPORT_AUDIO_CHANNELS", "1");
    set_env("COSINE_EXPORT_AUDIO_FORMAT", "pcm");
    set_env("COSINE_EXPORT_AUDIO_BITRATE", "256k");
    check(parse_video_export_env(config, error), "env config parse audio");
    check(config.audio.enabled && config.audio.format.sample_rate == 44100 &&
              config.audio.format.channels == 1 &&
              config.audio.container == AudioContainer::Pcm16 &&
              config.audio.bitrate_kbps == 256 && config.audio.output_path == "override.pcm",
          "env audio config parsed");

    set_env("COSINE_EXPORT_AUDIO", "build/custom_audio.wav");
    set_env("COSINE_EXPORT_AUDIO_RATE", "");
    set_env("COSINE_EXPORT_AUDIO_CHANNELS", "");
    set_env("COSINE_EXPORT_AUDIO_FORMAT", "");
    set_env("COSINE_EXPORT_AUDIO_BITRATE", "");
    check(parse_video_export_env(config, error), "env config parse audio path");
    check(config.audio.enabled && config.audio.output_path == "build/custom_audio.wav" &&
              config.audio.container == AudioContainer::Wav &&
              config.audio.format.sample_rate == 48000 &&
              config.audio.format.channels == 2 && config.audio.bitrate_kbps == 128,
          "env audio path derives wav defaults");

    set_env("COSINE_EXPORT_AUDIO", "0");
    check(parse_video_export_env(config, error) && !config.audio.enabled,
          "env audio zero disables");

    set_env("COSINE_EXPORT_BACKEND", "builtin");
    set_env("COSINE_EXPORT_HARDWARE", "nvenc");
    set_env("COSINE_EXPORT_HARDWARE_FALLBACK", "0");
    set_env("COSINE_EXPORT_COLOR_MATRIX", "bt2020");
    set_env("COSINE_EXPORT_COLOR_RANGE", "full");
    set_env("COSINE_EXPORT_COLOR_PRIMARIES", "bt2020");
    set_env("COSINE_EXPORT_COLOR_TRANSFER", "hlg");
    set_env("COSINE_EXPORT_ALPHA", "composite");
    set_env("COSINE_EXPORT_BACKGROUND", "#112233");
    set_env("COSINE_EXPORT_METADATA_TITLE", "My Title");
    set_env("COSINE_EXPORT_METADATA_COMMENT", "My Comment");
    set_env("COSINE_EXPORT_METADATA_TIMECODE", "00:00:01:00");
    set_env("COSINE_EXPORT_METADATA_LANGUAGE", "eng");
    set_env("COSINE_EXPORT_START_FRAME", "7");
    set_env("COSINE_EXPORT_RESUME", "1");
    set_env("COSINE_EXPORT_ATTEMPTS", "3");
    check(parse_video_export_env(config, error), "env phase4 config parse");
    check(config.backend == EncoderBackend::Builtin &&
              config.hardware == HardwareEncoder::Nvenc && !config.hardware_fallback &&
              config.color.matrix == ColorMatrix::Bt2020 &&
              config.color.range == ColorRange::Full &&
              config.color.primaries == ColorPrimaries::Bt2020 &&
              config.color.transfer == ColorTransfer::Hlg &&
              config.color.alpha == AlphaMode::Composite &&
              std::fabs(config.color.background.x - 0x11 / 255.0f) < 1e-4f &&
              config.metadata.title == "My Title" && config.metadata.comment == "My Comment" &&
              config.metadata.timecode == "00:00:01:00" &&
              config.metadata.video_language == "eng" && config.start_frame == 7 &&
              config.resume && config.max_attempts == 3,
          "env phase4 fields parsed");
    set_env("COSINE_EXPORT_BACKEND", "bad");
    check(!parse_video_export_env(config, error) && !error.empty(),
          "env invalid backend rejected");
    set_env("COSINE_EXPORT_BACKEND", "builtin");
    set_env("COSINE_EXPORT_BACKGROUND", "#xyzxyz");
    check(!parse_video_export_env(config, error) && !error.empty(),
          "env invalid background rejected");
    clear_export_env();

    set_env("COSINE_EXPORT_VIDEO", "0");
    check(!video_export_requested(), "video export zero disables");
    clear_export_env();
}

void test_sink_factory_fallback(const std::filesystem::path& dir)
{
    VideoExportConfig config;
    config.spec.width = 8;
    config.spec.height = 8;
    config.spec.fps = 10.0f;
    config.spec.frame_count = 2;
    config.output_path = (dir / "fallback.mp4").string();
    config.ffmpeg_path = (dir / "missing" / "ffmpeg.exe").string();
    config.fallback = FallbackSink::Raw;
    SinkSelection selection;
    std::string error;
    check(create_video_sink(config, selection, error), "raw fallback factory");
    check(selection.used_fallback &&
              selection.actual_output_path.find(".raw") != std::string::npos &&
              selection.message.find("ffmpeg not found") != std::string::npos,
          "raw fallback metadata");

    config.fallback = FallbackSink::Png;
    check(create_video_sink(config, selection, error), "png fallback factory");
    check(selection.used_fallback &&
              selection.actual_output_path.find("_frames") != std::string::npos &&
              selection.message.find("PNG sequence") != std::string::npos,
          "png fallback metadata");
}

void test_ffmpeg_real_encode(const std::filesystem::path& dir)
{
    const std::string executable = find_ffmpeg_executable();
    if (executable.empty()) {
        std::printf("skip: ffmpeg not available for real encode smoke\n");
        return;
    }
    FfmpegOptions options;
    options.executable = executable;
    options.codec = VideoCodec::H264;
    options.crf = 28;
    options.preset = "ultrafast";
    VideoMetadata meta{32, 32, 10.0f, 3, true};
    FfmpegSink sink((dir / "tiny.mp4").string(), options);
    if (!sink.open(meta)) {
        std::printf("skip: ffmpeg encode open failed: %s\n", sink.error().c_str());
        return;
    }
    for (int i = 0; i < 3; ++i) {
        const graphics::FrameBuffer frame =
            make_frame(32, 32, static_cast<unsigned char>(i * 40 + 10));
        check(sink.write_frame(frame), "ffmpeg real frame write");
    }
    const bool ok = sink.close();
    check(ok, "ffmpeg real encode close");
    if (!ok) {
        std::printf("ffmpeg encode error: %s\n", sink.error().c_str());
        return;
    }
    std::error_code ec;
    const auto path = dir / "tiny.mp4";
    check(std::filesystem::exists(path, ec) && std::filesystem::file_size(path, ec) > 100,
          "ffmpeg mp4 output exists");

    // 奇数尺寸在 open 阶段明确拒绝
    VideoMetadata odd{33, 32, 10.0f, 1, true};
    FfmpegSink odd_sink((dir / "odd.mp4").string(), options);
    check(!odd_sink.open(odd) && odd_sink.error().find("even") != std::string::npos,
          "ffmpeg odd dimensions rejected");

    // 不完整帧数 close 失败并清理半成品
    const auto partial = dir / "partial.mp4";
    {
        FfmpegSink partial_sink(partial.string(), options);
        check(partial_sink.open(meta), "ffmpeg partial open");
        check(partial_sink.write_frame(make_frame(32, 32, 10)), "ffmpeg partial frame");
        check(!partial_sink.close(), "ffmpeg incomplete close fails");
        check(partial_sink.error().find("incomplete") != std::string::npos,
              "ffmpeg incomplete error");
    }
    check(!std::filesystem::exists(partial, ec), "ffmpeg partial output removed");
    check(!std::filesystem::exists(std::filesystem::path(partial.string() + ".ffmpeg.log"), ec),
          "ffmpeg partial log removed");

    // abort 清理
    const auto aborted_path = dir / "aborted.mp4";
    {
        FfmpegSink abort_sink(aborted_path.string(), options);
        check(abort_sink.open(meta), "ffmpeg abort open");
        (void)abort_sink.write_frame(make_frame(32, 32, 10));
        abort_sink.abort();
        check(abort_sink.failed(), "ffmpeg abort sets error");
    }
    check(!std::filesystem::exists(aborted_path, ec), "ffmpeg abort output removed");
}

struct FullSolidNode final : ui::Node
{
    glm::vec4 color{0.0f, 1.0f, 0.0f, 1.0f};
    FullSolidNode() { set_fill(true, true); }
    void paint(ui::PaintContext& ctx) const override
    {
        graphics::draw_rect(ctx.list,
                            {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y},
                            color);
    }
};

void test_application_video_fallback(const std::filesystem::path& dir)
{
    try {
        Application::Options options;
        options.width = 64;
        options.height = 48;
        options.title = "video export fallback";
        options.hidden = true;
        Application app{options};
        auto node = std::make_unique<FullSolidNode>();
        app.ui().root().add(std::move(node));

        VideoExportConfig config;
        config.spec.width = 16;
        config.spec.height = 16;
        config.spec.fps = 10.0f;
        config.spec.frame_count = 2;
        config.spec.pixel_scale = 1.0f;
        config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
        config.output_path = (dir / "app_fallback.mp4").string();
        config.ffmpeg_path = (dir / "missing" / "ffmpeg.exe").string();
        config.fallback = FallbackSink::Raw;
        const auto result = app.export_video(config, [](const exporting::FrameTime&) {});
        check(result.ok && result.used_fallback, "application video raw fallback succeeds");
        check(result.message.find("ffmpeg not found") != std::string::npos,
              "application fallback warning");
        const std::filesystem::path raw_path = dir / "app_fallback.raw";
        std::error_code ec;
        const auto bytes = read_bytes(raw_path);
        check(std::filesystem::exists(raw_path, ec) &&
                  bytes.size() == 16u * 16u * 4u * 2u,
              "application raw fallback bytes");
        check(bytes.size() >= 4 && bytes[0] < 40 && bytes[1] > 200 && bytes[2] < 40,
              "application raw frame content order");

        // 应用音频回退：无 ffmpeg 时视频回退 raw 音频仍独立写 wav
        VideoExportConfig audio_config = config;
        audio_config.output_path = (dir / "app_audio.mp4").string();
        audio_config.audio.enabled = true;
        audio_config.audio.format = {48000, 2};
        audio_config.audio.container = AudioContainer::Wav;
        audio_config.audio.output_path = (dir / "app_audio.wav").string();
        std::vector<exporting::AudioFrameTime> audio_frames;
        const auto audio_fill = [&](const exporting::AudioFrameTime& at, std::int16_t* out) {
            audio_frames.push_back(at);
            const std::uint32_t channels = at.format.channels;
            for (std::uint32_t i = 0; i < at.sample_count; ++i) {
                const auto value = static_cast<std::int16_t>((at.sample_start + i) & 0x3FFF);
                for (std::uint32_t c = 0; c < channels; ++c) {
                    out[i * channels + c] = static_cast<std::int16_t>(value + c);
                }
            }
        };
        const auto audio_result = app.export_video(audio_config, [](const exporting::FrameTime&) {},
                                                   kMainWindow, audio_fill);
        check(audio_result.ok && audio_result.used_fallback,
              "application audio raw fallback succeeds");
        check(audio_result.message.find("ffmpeg not found") != std::string::npos &&
                  audio_result.message.find("audio:") != std::string::npos,
              "application audio fallback message");
        check(audio_frames.size() == 2 && audio_frames[0].frame_index == 0 &&
                  audio_frames[0].sample_start == 0 && audio_frames[0].sample_count == 4800 &&
                  audio_frames[1].frame_index == 1 && audio_frames[1].sample_start == 4800 &&
                  audio_frames[1].sample_count == 4800 &&
                  std::fabs(audio_frames[0].time) < 1e-4f &&
                  std::fabs(audio_frames[1].time - 0.1f) < 1e-4f &&
                  audio_frames[0].format.sample_rate == 48000 &&
                  audio_frames[0].format.channels == 2,
              "application audio timeline matches frame time");
        const std::filesystem::path audio_wav = dir / "app_audio.wav";
        const auto audio_bytes = read_bytes(audio_wav);
        check(std::filesystem::exists(audio_wav, ec) &&
                  audio_bytes.size() == 44u + 9600u * 2u * 2u,
              "application audio wav size");
        check(audio_bytes.size() >= 48 && std::memcmp(audio_bytes.data(), "RIFF", 4) == 0 &&
                  audio_bytes[44] == 0 && audio_bytes[45] == 0 && audio_bytes[46] == 1 &&
                  audio_bytes[47] == 0,
              "application audio wav payload");

        // 取消信号：首帧 update 请求取消 半成品清理
        VideoExportConfig cancel_config = config;
        cancel_config.output_path = (dir / "cancel.mp4").string();
        const auto cancel_result = app.export_video(
            cancel_config, [](const exporting::FrameTime& time) {
                if (time.frame_index == 0) exporting::request_export_cancel();
            });
        check(!cancel_result.ok &&
                  cancel_result.message.find("canceled") != std::string::npos,
              "application video cancel propagates");
        check(!std::filesystem::exists(dir / "cancel.raw", ec),
              "application video cancel cleans raw partial");

        VideoExportConfig cancel_audio_config = audio_config;
        cancel_audio_config.output_path = (dir / "cancel_audio.mp4").string();
        cancel_audio_config.audio.output_path = (dir / "cancel_audio.wav").string();
        const auto cancel_audio_result = app.export_video(
            cancel_audio_config, [](const exporting::FrameTime& time) {
                if (time.frame_index == 0) exporting::request_export_cancel();
            },
            kMainWindow, audio_fill);
        check(!cancel_audio_result.ok &&
                  cancel_audio_result.message.find("canceled") != std::string::npos &&
                  !std::filesystem::exists(dir / "cancel_audio.raw", ec) &&
                  !std::filesystem::exists(dir / "cancel_audio.wav", ec),
              "application audio cancel cleans outputs");

        // 真实 ffmpeg：应用视频 + PCM 音频混流
        const std::string ffmpeg = exporting::find_ffmpeg_executable();
        if (!ffmpeg.empty()) {
            VideoExportConfig mux_config;
            mux_config.spec.width = 32;
            mux_config.spec.height = 32;
            mux_config.spec.fps = 10.0f;
            mux_config.spec.frame_count = 3;
            mux_config.spec.pixel_scale = 1.0f;
            mux_config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
            mux_config.output_path = (dir / "app_mux.mp4").string();
            mux_config.ffmpeg_path = ffmpeg;
            mux_config.fallback = FallbackSink::Raw;
            mux_config.codec = VideoCodec::H264;
            mux_config.crf = 28;
            mux_config.preset = "ultrafast";
            mux_config.audio.enabled = true;
            mux_config.audio.format = {48000, 1};
            mux_config.audio.container = AudioContainer::Wav;
            mux_config.audio.output_path = (dir / "app_mux.wav").string();
            mux_config.audio.bitrate_kbps = 96;
            const auto mux_fill = [](const exporting::AudioFrameTime& at, std::int16_t* out) {
                for (std::uint32_t i = 0; i < at.sample_count; ++i) {
                    const auto v = static_cast<std::int16_t>(
                        std::lround(std::sin(static_cast<double>(at.sample_start + i) / 48000.0 *
                                             6.2831853 * 330.0) *
                                    8000.0));
                    out[i] = v;
                }
            };
            const auto mux_result = app.export_video(mux_config,
                                                     [](const exporting::FrameTime&) {},
                                                     kMainWindow, mux_fill);
            check(mux_result.ok && !mux_result.used_fallback,
                  "application audio/video mux succeeds");
            check(mux_result.output_path == mux_config.output_path &&
                      mux_result.message.find("muxed audio") != std::string::npos,
                  "application mux result metadata");
            const std::filesystem::path mux_output = dir / "app_mux.mp4";
            const std::filesystem::path mux_audio = dir / "app_mux.wav";
            const std::filesystem::path mux_temp = dir / "app_mux.video_tmp.mp4";
            check(std::filesystem::exists(mux_output, ec) &&
                      std::filesystem::file_size(mux_output, ec) > 500,
                  "application mux video exists");
            check(std::filesystem::exists(mux_audio, ec) &&
                      std::filesystem::file_size(mux_audio, ec) == 44u + 14400u * 2u,
                  "application mux sidecar wav exists");
            check(!std::filesystem::exists(mux_temp, ec),
                  "application mux removes temporary video");
        }

        // 应用 run() 环境变量入口：固定 fps/帧数 + fallback
        clear_export_env();
        set_env("COSINE_EXPORT_VIDEO", (dir / "env_output.mp4").string().c_str());
        set_env("COSINE_EXPORT_WIDTH", "8");
        set_env("COSINE_EXPORT_HEIGHT", "8");
        set_env("COSINE_EXPORT_FPS", "5");
        set_env("COSINE_EXPORT_FRAMES", "2");
        set_env("COSINE_EXPORT_FALLBACK", "raw");
        set_env("COSINE_FFMPEG", (dir / "missing" / "ffmpeg.exe").string().c_str());
        set_env("COSINE_EXPORT_AUDIO", (dir / "env_audio.wav").string().c_str());
        app.set_audio_fill([](const exporting::AudioFrameTime& at, std::int16_t* out) {
            for (std::uint32_t i = 0; i < at.sample_count; ++i) {
                for (std::uint32_t c = 0; c < at.format.channels; ++c) {
                    out[i * at.format.channels + c] = static_cast<std::int16_t>(100 + c);
                }
            }
        });
        const int code = app.run([](float) {});
        check(code == 0, "application run video env exit code");
        const auto env_raw = read_bytes(dir / "env_output.raw");
        check(env_raw.size() == 8u * 8u * 4u * 2u, "application run env raw bytes");
        const auto env_audio = read_bytes(dir / "env_audio.wav");
        check(env_audio.size() == 44u + 19200u * 2u * 2u,
              "application run env audio bytes");
        check(env_audio.size() >= 48 && env_audio[44] == 100 && env_audio[45] == 0 &&
                  env_audio[46] == 101 && env_audio[47] == 0,
              "application run env audio payload");
        clear_export_env();
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
    }
}
} // namespace

int main()
{
    const std::filesystem::path temp = make_temp_dir("test");
    test_raw_sink(temp);
    test_png_sink(temp);
    test_async_sink_writer();
    test_ffmpeg_args_and_config();
    test_sink_factory_fallback(temp);
    test_ffmpeg_real_encode(temp);
    test_application_video_fallback(temp);

    std::error_code ec;
    std::filesystem::remove_all(temp, ec);
    if (g_failures != 0) {
        std::fprintf(stderr, "video export tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("video export tests passed\n");
    return 0;
}
