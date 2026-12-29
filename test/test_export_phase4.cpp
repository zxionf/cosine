// 阶段 4：编码后端 / 色彩管理 / 元数据 / 内置 AVI / Media Foundation / 续渲测试
#include "export/avi_sink.hpp"
#include "export/color.hpp"
#include "export/ffmpeg_mux.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/frame_sink.hpp"
#include "export/mf_sink.hpp"
#include "export/metadata.hpp"
#include "export/png_sink.hpp"
#include "export/raw_sink.hpp"
#include "export/video_export.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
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

std::filesystem::path make_temp_dir(const char* tag)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_phase4_" + std::string(tag) + "_" + std::to_string(stamp));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir;
}

std::vector<unsigned char> read_bytes(const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return std::vector<unsigned char>((std::istreambuf_iterator<char>(file)),
                                      std::istreambuf_iterator<char>());
}

std::string read_text(const std::filesystem::path& path)
{
    const auto bytes = read_bytes(path);
    return std::string(bytes.begin(), bytes.end());
}

std::uint32_t read_u32(const std::vector<unsigned char>& bytes, std::size_t offset)
{
    if (offset + 4 > bytes.size()) return 0;
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
}

graphics::FrameBuffer make_solid(std::uint32_t width, std::uint32_t height,
                                 std::uint8_t r, std::uint8_t g, std::uint8_t b,
                                 std::uint8_t a = 255)
{
    graphics::FrameBuffer frame;
    frame.width = width;
    frame.height = height;
    frame.row_stride = width * 4u;
    frame.pixels.resize(static_cast<std::size_t>(width) * height * 4u);
    for (std::size_t i = 0; i < frame.pixels.size(); i += 4) {
        frame.pixels[i + 0] = r;
        frame.pixels[i + 1] = g;
        frame.pixels[i + 2] = b;
        frame.pixels[i + 3] = a;
    }
    return frame;
}

bool has_token(const std::vector<std::string>& args, const std::string& value)
{
    for (const auto& item : args) if (item == value) return true;
    return false;
}

bool has_pair(const std::vector<std::string>& args, const std::string& a, const std::string& b)
{
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == a && args[i + 1] == b) return true;
    }
    return false;
}

bool has_pair_prefix(const std::vector<std::string>& args, const std::string& a,
                     const std::string& prefix)
{
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == a && args[i + 1].rfind(prefix, 0) == 0) return true;
    }
    return false;
}

void test_color_management()
{
    ColorConfig cfg;
    check(valid_color_config(cfg), "default color config valid");
    ColorConfig bad = cfg;
    bad.background.x = 9.0f;
    std::string error;
    check(!valid_color_config(bad, &error) && !error.empty(),
          "invalid background rejected");
    bad = cfg;
    bad.transfer = ColorTransfer::Pq;
    bad.primaries = ColorPrimaries::Bt709;
    check(!valid_color_config(bad, &error), "HDR with BT709 rejected");

    // alpha 处理与背景合成
    graphics::FrameBuffer frame = make_solid(1, 1, 128, 0, 0, 128);
    ColorConfig composite = cfg;
    composite.alpha = AlphaMode::Composite;
    composite.background = {0.0f, 0.0f, 1.0f, 1.0f};
    apply_alpha_mode(frame, composite, true);
    check(frame.pixels[0] == 128 && frame.pixels[1] == 0 &&
              std::abs(static_cast<int>(frame.pixels[2]) - 127) <= 1 &&
              frame.pixels[3] == 255,
          "alpha composite over blue background");
    frame = make_solid(1, 1, 200, 0, 0, 128);
    composite.alpha = AlphaMode::Opaque;
    apply_alpha_mode(frame, composite, false);
    check(frame.pixels[0] == 200 && frame.pixels[3] == 255,
          "alpha opaque keeps rgb and drops alpha");
    frame = make_solid(1, 1, 10, 20, 30, 40);
    composite.alpha = AlphaMode::Preserve;
    apply_alpha_mode(frame, composite, true);
    check(frame.pixels[3] == 40, "alpha preserve keeps alpha for RGBA sink");

    // NV12 转换: 全白 / 全黑 limited/full
    graphics::FrameBuffer white = make_solid(2, 2, 255, 255, 255, 255);
    std::vector<std::uint8_t> nv12;
    ColorConfig limited = cfg;
    limited.alpha = AlphaMode::Opaque;
    limited.matrix = ColorMatrix::Bt709;
    limited.range = ColorRange::Limited;
    check(rgba_to_nv12(white, limited, nv12, error), "nv12 white conversion");
    check(nv12.size() == 6 && nv12[0] == 235 && nv12[1] == 235 &&
              nv12[2] == 235 && nv12[3] == 235 && nv12[4] == 128 && nv12[5] == 128,
          "nv12 white limited bt709");
    ColorConfig full = limited;
    full.range = ColorRange::Full;
    check(rgba_to_nv12(white, full, nv12, error), "nv12 full conversion");
    check(nv12.size() == 6 && nv12[0] == 255 && nv12[4] == 128,
          "nv12 white full range");

    graphics::FrameBuffer black = make_solid(2, 2, 0, 0, 0, 255);
    check(rgba_to_nv12(black, limited, nv12, error), "nv12 black conversion");
    check(nv12[0] == 16, "nv12 black limited luma");
    check(rgba_to_nv12(black, full, nv12, error) && nv12[0] == 0,
          "nv12 black full luma");

    graphics::FrameBuffer red = make_solid(2, 2, 255, 0, 0, 255);
    check(rgba_to_nv12(red, limited, nv12, error), "nv12 red conversion");
    const std::uint8_t y709 = nv12[0];
    check(y709 >= 62 && y709 <= 64 && nv12[4] <= 104 && nv12[5] >= 236,
          "nv12 red bt709 limited chroma");
    ColorConfig bt601 = limited;
    bt601.matrix = ColorMatrix::Bt601;
    check(rgba_to_nv12(red, bt601, nv12, error) && nv12[0] >= 80 && nv12[0] <= 82,
          "nv12 red bt601 differs from bt709");
    graphics::FrameBuffer odd = make_solid(3, 2, 255, 0, 0, 255);
    check(!rgba_to_nv12(odd, limited, nv12, error) && error.find("even") != std::string::npos,
          "nv12 rejects odd dimensions");

    // BGR24
    std::vector<std::uint8_t> bgr;
    check(rgba_to_bgr24(red, limited, bgr, error), "bgr24 red conversion");
    check(bgr.size() == 12 && bgr[0] == 0 && bgr[1] == 0 && bgr[2] == 255,
          "bgr24 channel order");
}

void test_metadata_and_args(const std::filesystem::path& dir)
{
    ContainerMetadata meta;
    meta.title = "Demo; #1 = test";
    meta.comment = "comment line";
    meta.timecode = "00:00:01:00";
    meta.video_language = "eng";
    meta.chapters.push_back(Chapter{0.0, 2.5, "Intro; One"});
    meta.chapters.push_back(Chapter{2.5, 5.0, "Main"});
    SubtitleTrack subtitle;
    subtitle.path = "sub.srt";
    subtitle.language = "eng";
    subtitle.title = "English";
    subtitle.closed_caption = true;
    meta.subtitles.push_back(subtitle);
    check(!meta.empty(), "metadata not empty");
    check(escape_ffmetadata("a=b;c#d\\e\nf") == "a\\=b\\;c\\#d\\\\e f",
          "ffmetadata escaping");

    std::vector<std::string> args;
    append_metadata_args(args, meta);
    check(has_pair(args, "-metadata", "title=Demo; #1 = test") &&
              has_pair(args, "-metadata", "comment=comment line") &&
              has_pair(args, "-metadata", "timecode=00:00:01:00") &&
              has_pair(args, "-metadata:s:v:0", "language=eng"),
          "metadata args append");

    const auto chapter_path = dir / "chapters.ffmeta";
    std::string error;
    check(write_ffmetadata_chapters(chapter_path.string(), meta, error),
          "write chapters ffmetadata");
    const std::string chapter_text = read_text(chapter_path);
    check(chapter_text.find(";FFMETADATA1") != std::string::npos &&
              chapter_text.find("[CHAPTER]") != std::string::npos &&
              chapter_text.find("TIMEBASE=1/1000") != std::string::npos &&
              chapter_text.find("START=0") != std::string::npos &&
              chapter_text.find("END=2500") != std::string::npos &&
              chapter_text.find("title=Intro\\; One") != std::string::npos,
          "chapters ffmetadata content");
    ContainerMetadata empty_meta;
    check(!write_ffmetadata_chapters((dir / "none.ffmeta").string(), empty_meta, error),
          "empty chapters rejected");

    // FFmpeg options: 色彩 / 元数据 / 硬件
    VideoMetadata video{320, 240, 30.0f, 10, true};
    FfmpegOptions options;
    options.color = ColorConfig{};
    options.color.matrix = ColorMatrix::Bt601;
    options.color.range = ColorRange::Full;
    options.color.primaries = ColorPrimaries::Bt2020;
    options.color.transfer = ColorTransfer::Hlg;
    options.metadata = meta;
    options.chapters_path = chapter_path.string();
    check(build_ffmpeg_args(options, video, "out.mp4", args, error), "ffmpeg args with color/meta");
    check(has_pair(args, "-color_range", "pc") &&
              has_pair(args, "-colorspace", "smpte170m") &&
              has_pair(args, "-color_primaries", "bt2020") &&
              has_pair(args, "-color_trc", "arib-std-b67") &&
              has_pair_prefix(args, "-x264-params", "colorprim=bt2020") &&
              has_pair(args, "-i", chapter_path.string()) &&
              has_pair(args, "-map_metadata", "1") &&
              has_pair(args, "-map_chapters", "1") &&
              has_pair(args, "-timecode", "00:00:01:00") &&
              has_pair(args, "-metadata", "title=Demo; #1 = test"),
          "ffmpeg color/chapters/metadata args");

    options.hardware = HardwareEncoder::Nvenc;
    check(build_ffmpeg_args(options, video, "out.mp4", args, error), "ffmpeg nvenc args");
    check(has_pair(args, "-c:v", "h264_nvenc") && has_pair(args, "-cq", "20") &&
              has_pair(args, "-rc", "vbr"),
          "nvenc h264 args");
    options.codec = VideoCodec::H265;
    check(build_ffmpeg_args(options, video, "out.mp4", args, error), "ffmpeg hevc nvenc args");
    check(has_pair(args, "-c:v", "hevc_nvenc") && has_pair(args, "-tag:v", "hvc1"),
          "nvenc hevc args");
    options.codec = VideoCodec::Vp9;
    options.hardware = HardwareEncoder::Nvenc;
    check(!build_ffmpeg_args(options, video, "out.webm", args, error) && !error.empty(),
          "nvenc vp9 rejected");
    options.hardware = HardwareEncoder::Qsv;
    check(build_ffmpeg_args(options, video, "out.webm", args, error) &&
              has_pair(args, "-c:v", "vp9_qsv"),
          "qsv vp9 args");
    options.codec = VideoCodec::H264;
    options.hardware = HardwareEncoder::VideoToolbox;
    check(build_ffmpeg_args(options, video, "out.mp4", args, error) &&
              has_pair(args, "-c:v", "h264_videotoolbox"),
          "videotoolbox h264 args");
    check(hardware_encoder_name(VideoCodec::H264, HardwareEncoder::Amf) == "h264_amf",
          "amf encoder name");

    HardwareEncoder actual = HardwareEncoder::Nvenc;
    std::string message;
    check(resolve_hardware_encoder("missing-ffmpeg", HardwareEncoder::Nvenc, VideoCodec::H264,
                                   true, actual, message, error) &&
              actual == HardwareEncoder::None && message.find("fallback") != std::string::npos,
          "hardware fallback when ffmpeg missing");
    check(!resolve_hardware_encoder("missing-ffmpeg", HardwareEncoder::Nvenc,
                                    VideoCodec::H264, false, actual, message, error) &&
              !error.empty(),
          "hardware no fallback error");

    // Mux 字幕/元数据参数
    FfmpegMuxOptions mux;
    mux.metadata = meta;
    check(build_ffmpeg_mux_args(mux, "video.mp4", "audio.wav", "out.mp4", args, error),
          "mux args with subtitles");
    check(has_pair(args, "-map_metadata", "0") && has_pair(args, "-map_chapters", "0") &&
              has_pair(args, "-i", "sub.srt") && has_pair(args, "-map", "2:s:0") &&
              has_pair(args, "-c:s", "mov_text") &&
              has_pair(args, "-metadata:s:s:0", "language=eng") &&
              has_pair(args, "-metadata:s:s:0", "handler_name=Closed Captions"),
          "mux subtitle args");
    check(!build_ffmpeg_mux_args(mux, "video.webm", "audio.wav", "out.webm", args, error) &&
              !error.empty(),
          "mux webm subtitle rejected");
}

void test_avi_sink(const std::filesystem::path& dir)
{
    const auto path = dir / "builtin.avi";
    ContainerMetadata meta;
    meta.title = "Builtin Test";
    meta.comment = "AVI comment";
    VideoMetadata video{2, 2, 30.0f, 2, true};
    {
        AviSink sink(path.string(), ColorConfig{}, meta);
        check(sink.open(video), "avi open");
        check(sink.write_frame(make_solid(2, 2, 255, 0, 0, 255)), "avi frame 0");
        check(sink.write_frame(make_solid(2, 2, 0, 255, 0, 255)), "avi frame 1");
        check(sink.close(), "avi close");
    }
    const auto bytes = read_bytes(path);
    check(bytes.size() > 100 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
              std::memcmp(bytes.data() + 8, "AVI ", 4) == 0,
          "avi RIFF header");
    check(read_u32(bytes, 4) == bytes.size() - 8, "avi RIFF size patched");
    const auto find_tag = [&](const char* tag, std::size_t start) {
        for (std::size_t i = start; i + 4 <= bytes.size(); ++i) {
            if (std::memcmp(bytes.data() + i, tag, 4) == 0) return i;
        }
        return std::size_t{0};
    };
    check(find_tag("hdrl", 0) != 0 && find_tag("strl", 0) != 0 &&
              find_tag("movi", 0) != 0 && find_tag("idx1", 0) != 0 &&
              find_tag("INAM", 0) != 0,
          "avi structural chunks");
    const std::size_t movi = find_tag("movi", 0);
    check(movi != 0 && std::memcmp(bytes.data() + movi + 4, "00db", 4) == 0 &&
              read_u32(bytes, movi + 8) == 12,
          "avi first frame chunk");
    check(bytes[movi + 12] == 0 && bytes[movi + 13] == 0 && bytes[movi + 14] == 255,
          "avi BGR24 red pixel order");
    const auto title_pos = find_tag("INAM", 0);
    check(title_pos != 0 && title_pos + 8 < bytes.size() &&
              std::memcmp(bytes.data() + title_pos + 8, "Builtin Test", 12) == 0,
          "avi INFO title metadata");

    const auto partial = dir / "partial.avi";
    {
        AviSink sink(partial.string());
        check(sink.open(video), "avi partial open");
        check(sink.write_frame(make_solid(2, 2, 255, 0, 0, 255)), "avi partial frame");
        check(!sink.close(), "avi incomplete close fails");
    }
    std::error_code ec;
    check(!std::filesystem::exists(partial, ec), "avi incomplete file removed");

    ColorConfig odd_color;
    odd_color.background = {2.0f, 0.0f, 0.0f, 1.0f};
    AviSink bad(path.string(), odd_color, {});
    check(!bad.open(video), "avi invalid color rejected");
}

void test_png_resume(const std::filesystem::path& dir)
{
    const auto sequence_dir = dir / "resume_frames";
    VideoMetadata video{4, 4, 10.0f, 4, true};
    PngSequenceOptions preserve;
    preserve.cleanup_on_failure = false;
    {
        PngSequenceSink sink(sequence_dir.string(), "frame", preserve);
        check(sink.open(video), "png resume seed open");
        check(sink.write_frame(make_solid(4, 4, 255, 0, 0, 255)), "png seed frame 0");
        check(sink.write_frame(make_solid(4, 4, 0, 255, 0, 255)), "png seed frame 1");
        check(!sink.close(), "png seed incomplete close");
    }
    std::error_code ec;
    check(std::filesystem::exists(sequence_dir / "frame_0000.png", ec) &&
              std::filesystem::exists(sequence_dir / "frame_0001.png", ec),
          "png seed partial preserved");
    const auto old0 = read_bytes(sequence_dir / "frame_0000.png");

    PngSequenceOptions resume;
    resume.resume = true;
    {
        PngSequenceSink sink(sequence_dir.string(), "frame", resume);
        check(sink.open(video), "png resume open");
        check(sink.resume_frame_index() == 2, "png resume detects contiguous frames");
        check(sink.write_frame(make_solid(4, 4, 0, 0, 255, 255)), "png resume frame 2");
        check(sink.write_frame(make_solid(4, 4, 255, 255, 0, 255)), "png resume frame 3");
        check(sink.close(), "png resume close");
    }
    check(std::filesystem::exists(sequence_dir / "frame_0002.png", ec) &&
              std::filesystem::exists(sequence_dir / "frame_0003.png", ec),
          "png resume writes remaining frames");
    check(read_bytes(sequence_dir / "frame_0000.png") == old0,
          "png resume keeps existing frames");

    // 续渲失败只清理本次新写帧
    const auto abort_dir = dir / "resume_abort_frames";
    {
        PngSequenceOptions seed_preserve = preserve;
        PngSequenceSink seed(abort_dir.string(), "frame", seed_preserve);
        check(seed.open(video), "png abort seed open");
        check(seed.write_frame(make_solid(4, 4, 10, 20, 30, 255)), "png abort seed 0");
        (void)seed.close();
    }
    {
        PngSequenceSink sink(abort_dir.string(), "frame", resume);
        check(sink.open(video), "png abort resume open");
        check(sink.resume_frame_index() == 1, "png abort resume index");
        check(sink.write_frame(make_solid(4, 4, 40, 50, 60, 255)), "png abort resume frame 1");
        sink.abort();
    }
    check(std::filesystem::exists(abort_dir / "frame_0000.png", ec) &&
              !std::filesystem::exists(abort_dir / "frame_0001.png", ec),
          "png resume abort preserves old and cleans new");
}

void test_media_foundation_sink(const std::filesystem::path& dir)
{
    if (!media_foundation_available()) {
        std::printf("skip: Media Foundation not available on this platform\n");
        return;
    }
    const auto output = dir / "mf_direct.mp4";
    MfSinkOptions options;
    options.codec = VideoCodec::H264;
    options.crf = 28;
    VideoMetadata video{64, 64, 10.0f, 3, true};
    MediaFoundationSink sink(output.string(), options);
    if (!sink.open(video)) {
        check(false, ("Media Foundation open: " + sink.error()).c_str());
        return;
    }
    check(sink.write_frame(make_solid(64, 64, 255, 0, 0, 255)), "mf frame 0");
    check(sink.write_frame(make_solid(64, 64, 0, 255, 0, 255)), "mf frame 1");
    check(sink.write_frame(make_solid(64, 64, 0, 0, 255, 255)), "mf frame 2");
    check(sink.close(), "mf close");
    const auto bytes = read_bytes(output);
    check(bytes.size() > 100 && std::memcmp(bytes.data() + 4, "ftyp", 4) == 0,
          "mf mp4 exists with ftyp box");

    VideoMetadata odd{65, 64, 10.0f, 1, true};
    MediaFoundationSink odd_sink((dir / "mf_odd.mp4").string(), options);
    check(!odd_sink.open(odd) && odd_sink.error().find("even") != std::string::npos,
          "mf rejects odd dimensions");
    MfSinkOptions vp9;
    vp9.codec = VideoCodec::Vp9;
    MediaFoundationSink vp9_sink((dir / "mf_vp9.mp4").string(), vp9);
    check(!vp9_sink.open(video), "mf rejects vp9");
}

void test_ffmpeg_metadata_real(const std::filesystem::path& dir)
{
    const std::string executable = find_ffmpeg_executable();
    if (executable.empty()) {
        std::printf("skip: ffmpeg not available for metadata smoke\n");
        return;
    }
    FfmpegOptions options;
    options.executable = executable;
    options.codec = VideoCodec::H264;
    options.crf = 30;
    options.preset = "ultrafast";
    options.metadata.title = "Phase 4 Title";
    options.metadata.timecode = "00:00:00:00";
    options.metadata.chapters.push_back(Chapter{0.0, 0.2, "Intro"});
    VideoMetadata video{32, 32, 10.0f, 3, true};
    FfmpegSink sink((dir / "meta.mp4").string(), options);
    if (!sink.open(video)) {
        std::printf("skip: ffmpeg metadata encode open failed: %s\n", sink.error().c_str());
        return;
    }
    for (int i = 0; i < 3; ++i) {
        check(sink.write_frame(make_solid(32, 32, static_cast<std::uint8_t>(i * 80), 0, 0, 255)),
              "ffmpeg metadata frame");
    }
    check(sink.close(), "ffmpeg metadata close");
    std::error_code ec;
    check(std::filesystem::exists(dir / "meta.mp4", ec) &&
              std::filesystem::file_size(dir / "meta.mp4", ec) > 100,
          "ffmpeg metadata mp4 exists");
    check(!std::filesystem::exists(dir / "meta.mp4.chapters.ffmeta", ec),
          "ffmpeg chapters temp removed");
}

void test_backend_factory(const std::filesystem::path& dir)
{
    VideoExportConfig config;
    config.spec.width = 16;
    config.spec.height = 16;
    config.spec.fps = 10.0f;
    config.spec.frame_count = 2;
    config.output_path = (dir / "out.mp4").string();
    config.ffmpeg_path = (dir / "missing" / "ffmpeg.exe").string();
    std::string error;
    SinkSelection selection;

    config.backend = EncoderBackend::Raw;
    check(create_video_sink(config, selection, error) &&
              selection.actual_output_path.find(".raw") != std::string::npos &&
              dynamic_cast<RawSink*>(selection.sink.get()) != nullptr,
          "explicit raw backend");
    config.backend = EncoderBackend::PngSequence;
    check(create_video_sink(config, selection, error) &&
              dynamic_cast<PngSequenceSink*>(selection.sink.get()) != nullptr &&
              selection.used_fallback == false,
          "explicit png backend");
    config.backend = EncoderBackend::Builtin;
    check(create_video_sink(config, selection, error) &&
              selection.actual_output_path.find(".avi") != std::string::npos &&
              dynamic_cast<AviSink*>(selection.sink.get()) != nullptr,
          "explicit builtin avi backend");
    config.backend = EncoderBackend::Ffmpeg;
    check(!create_video_sink(config, selection, error) && !error.empty(),
          "explicit ffmpeg missing fails");
    config.backend = EncoderBackend::MediaFoundation;
#if defined(_WIN32)
    check(create_video_sink(config, selection, error) &&
              dynamic_cast<MediaFoundationSink*>(selection.sink.get()) != nullptr,
          "explicit media foundation backend");
#else
    check(!create_video_sink(config, selection, error), "mf backend unavailable off Windows");
#endif
    config.backend = EncoderBackend::Auto;
    config.fallback = FallbackSink::Png;
    check(create_video_sink(config, selection, error) && selection.used_fallback &&
              selection.message.find("ffmpeg not found") != std::string::npos,
          "auto fallback png with explicit missing ffmpeg");

    const std::string executable = find_ffmpeg_executable();
    if (!executable.empty()) {
        config.ffmpeg_path = executable;
        config.fallback = FallbackSink::Raw;
        config.hardware = HardwareEncoder::None;
        check(create_video_sink(config, selection, error) &&
                  dynamic_cast<FfmpegSink*>(selection.sink.get()) != nullptr,
              "auto selects ffmpeg when available");
        config.hardware = HardwareEncoder::Auto;
        check(create_video_sink(config, selection, error) &&
                  dynamic_cast<FfmpegSink*>(selection.sink.get()) != nullptr,
              "auto hardware resolves without error");
    }
}
} // namespace

int main()
{
    const auto dir = make_temp_dir("test");
    test_color_management();
    test_metadata_and_args(dir);
    test_avi_sink(dir);
    test_png_resume(dir);
    test_media_foundation_sink(dir);
    test_ffmpeg_metadata_real(dir);
    test_backend_factory(dir);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    if (g_failures != 0) {
        std::fprintf(stderr, "export phase4 tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("export phase4 tests passed\n");
    return 0;
}
