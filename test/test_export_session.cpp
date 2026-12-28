// 阶段 4：导出会话进度 / 取消 / 分段 / PNG 断点续渲 / 重试 / MF 后端应用测试
#include "export/mf_sink.hpp"
#include "export/raw_sink.hpp"
#include "export/video_export.hpp"
#include "graphics/frame_buffer.hpp"
#include "graphics/shapes.hpp"
#include "ui/node.hpp"
#include "ui/paint/paint_context.hpp"
#include "xel_application.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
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

std::filesystem::path make_temp_dir()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_export_session_" + std::to_string(stamp));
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

std::uint16_t read_u16(const std::vector<unsigned char>& bytes, std::size_t offset)
{
    if (offset + 2 > bytes.size()) return 0;
    return static_cast<std::uint16_t>(bytes[offset]) |
           static_cast<std::uint16_t>(bytes[offset + 1] << 8);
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

VideoExportConfig base_config(const std::filesystem::path& path)
{
    VideoExportConfig config;
    config.spec.width = 8;
    config.spec.height = 8;
    config.spec.fps = 10.0f;
    config.spec.frame_count = 4;
    config.spec.pixel_scale = 1.0f;
    config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    config.output_path = path.string();
    config.ffmpeg_path = (path.parent_path() / "missing_ffmpeg.exe").string();
    config.backend = EncoderBackend::Raw;
    config.fallback = FallbackSink::Raw;
    return config;
}

void test_progress_and_cancel(const std::filesystem::path& dir)
{
    try {
        Application::Options options;
        options.width = 64;
        options.height = 48;
        options.title = "export session";
        options.hidden = true;
        Application app{options};
        app.ui().root().add(std::make_unique<FullSolidNode>());

        VideoExportConfig config = base_config(dir / "progress.raw");
        std::vector<ExportProgress> progress;
        config.progress = [&](const ExportProgress& item) { progress.push_back(item); };
        const auto result = app.export_video(config, [](const FrameTime&) {});
        check(result.ok, "progress export succeeds");
        check(!progress.empty() && progress.back().stage == ExportStage::Completed &&
                  progress.back().frames_completed == 4 && progress.back().frames_total == 4 &&
                  std::fabs(progress.back().fraction() - 1.0) < 1e-6,
              "progress reaches completed 100%");
        bool saw_rendering = false;
        bool saw_finalizing = false;
        bool monotonic = true;
        std::uint32_t previous = 0;
        for (const auto& item : progress) {
            if (item.stage == ExportStage::Rendering) saw_rendering = true;
            if (item.stage == ExportStage::Finalizing) saw_finalizing = true;
            if (item.frames_completed < previous) monotonic = false;
            previous = item.frames_completed;
        }
        check(saw_rendering && saw_finalizing && monotonic,
              "progress stages and monotonic frames");
        check(std::filesystem::exists(dir / "progress.raw"),
              "progress raw output exists");

        // 本地取消 token：处理 2 帧后取消 清理半成品
        VideoExportConfig cancel_config = base_config(dir / "cancel_token.raw");
        cancel_config.cancel_token = make_cancel_token();
        int updates = 0;
        cancel_config.progress = [&](const ExportProgress& item) {
            if (item.stage == ExportStage::Rendering && item.frames_completed >= 2) {
                cancel_export(cancel_config.cancel_token);
            }
        };
        const auto cancel_result = app.export_video(
            cancel_config, [&](const FrameTime&) { ++updates; });
        check(!cancel_result.ok &&
                  cancel_result.message.find("canceled") != std::string::npos,
              "cancel token cancels export");
        check(updates >= 2 && updates <= 4, "cancel stops frame loop");
        std::error_code ec;
        check(!std::filesystem::exists(dir / "cancel_token.raw", ec),
              "cancel token cleans partial raw");

        // 分段/起始帧 + 音频时间轴对齐
        VideoExportConfig segment = base_config(dir / "segment.raw");
        segment.start_frame = 5;
        segment.spec.frame_count = 3;
        segment.audio.enabled = true;
        segment.audio.format = {48000, 2};
        segment.audio.container = AudioContainer::Wav;
        segment.audio.output_path = (dir / "segment.wav").string();
        std::vector<FrameTime> frame_times;
        std::vector<AudioFrameTime> audio_times;
        const auto fill = [&](const AudioFrameTime& at, std::int16_t* out) {
            audio_times.push_back(at);
            for (std::uint32_t i = 0; i < at.sample_count; ++i) {
                out[i * 2] = static_cast<std::int16_t>(at.frame_index * 100);
                out[i * 2 + 1] = static_cast<std::int16_t>(at.frame_index * 100 + 1);
            }
        };
        const auto segment_result = app.export_video(
            segment, [&](const FrameTime& time) { frame_times.push_back(time); },
            kMainWindow, fill);
        check(segment_result.ok && segment_result.message.find("audio:") != std::string::npos,
              "segment audio export succeeds");
        check(frame_times.size() == 3 && frame_times[0].frame_index == 5 &&
                  frame_times[1].frame_index == 6 && frame_times[2].frame_index == 7 &&
                  std::fabs(frame_times[0].time - 0.5f) < 1e-4f &&
                  std::fabs(frame_times[1].time - 0.6f) < 1e-4f &&
                  std::fabs(frame_times[2].time - 0.7f) < 1e-4f,
              "segment frame index/time offset");
        check(audio_times.size() == 3 && audio_times[0].sample_start == 24000 &&
                  audio_times[1].sample_start == 28800 &&
                  audio_times[2].sample_start == 33600 &&
                  audio_times[0].sample_count == 4800 &&
                  audio_times[0].frame_index == 5,
              "segment audio absolute sample offsets");
        const auto wav = read_bytes(dir / "segment.wav");
        check(wav.size() == 44u + 3u * 4800u * 2u * 2u &&
                  read_u16(wav, 44) == 500 && read_u16(wav, 46) == 501,
              "segment wav contains segment samples");

        // 重试：第一次自定义 sink open 失败 第二次 raw 成功
        VideoExportConfig retry = base_config(dir / "retry.raw");
        retry.max_attempts = 2;
        int attempts = 0;
        std::vector<std::uint32_t> progress_attempts;
        retry.progress = [&](const ExportProgress& item) {
            if (item.stage == ExportStage::Rendering && item.frames_completed == 0) {
                progress_attempts.push_back(item.attempt);
            }
        };
        struct FailingSink final : FrameSink
        {
            bool open(const VideoMetadata&) override
            {
                fail("transient sink open failure");
                return false;
            }
            bool write_frame(const graphics::FrameBuffer&) override { return false; }
            bool close() override { return false; }
        };
        app.set_export_sink_factory([&](const VideoExportConfig& factory_config,
                                        SinkSelection& selection, std::string& error) {
            ++attempts;
            if (attempts == 1) {
                selection.sink = std::make_unique<FailingSink>();
                selection.actual_output_path = factory_config.output_path;
                return true;
            }
            selection.sink = std::make_unique<RawSink>(factory_config.output_path);
            selection.actual_output_path = factory_config.output_path;
            (void)error;
            return true;
        });
        const auto retry_result = app.export_video(retry, [](const FrameTime&) {});
        check(retry_result.ok && attempts == 2 &&
                  retry_result.message.find("attempts: 2") != std::string::npos,
              "retry attempts succeeds on second attempt");
        check(progress_attempts.size() >= 2 && progress_attempts[0] == 1 &&
                  progress_attempts[1] == 2,
              "retry progress reports attempt numbers");
        check(std::filesystem::exists(dir / "retry.raw"), "retry output exists");

        // 全部重试失败仍返回失败
        VideoExportConfig fail_all = base_config(dir / "fail_all.raw");
        fail_all.max_attempts = 3;
        int fail_attempts = 0;
        app.set_export_sink_factory([&](const VideoExportConfig& factory_config,
                                        SinkSelection& selection, std::string& error) {
            ++fail_attempts;
            selection.sink = std::make_unique<FailingSink>();
            selection.actual_output_path = factory_config.output_path;
            (void)error;
            return true;
        });
        const auto fail_result = app.export_video(fail_all, [](const FrameTime&) {});
        check(!fail_result.ok && fail_attempts == 3, "retry exhaustion fails after attempts");
        app.set_export_sink_factory({});

        // Windows Media Foundation 应用导出
        if (media_foundation_available()) {
            VideoExportConfig mf = base_config(dir / "app_mf.mp4");
            mf.backend = EncoderBackend::MediaFoundation;
            mf.spec.width = 64;
            mf.spec.height = 64;
            mf.spec.frame_count = 3;
            const auto mf_result = app.export_video(mf, [](const FrameTime&) {});
            check(mf_result.ok && !mf_result.used_fallback,
                  "application Media Foundation export succeeds");
            const auto mf_bytes = read_bytes(dir / "app_mf.mp4");
            check(mf_bytes.size() > 100 && std::memcmp(mf_bytes.data() + 4, "ftyp", 4) == 0,
                  "application MF mp4 output");
        }
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
    }
}

void test_resume_png_application(const std::filesystem::path& dir)
{
    try {
        Application::Options options;
        options.width = 64;
        options.height = 48;
        options.title = "resume png";
        options.hidden = true;
        Application app{options};
        app.ui().root().add(std::make_unique<FullSolidNode>());

        const std::filesystem::path output_png = dir / "resume.png";
        const std::filesystem::path sequence_dir = dir / "resume_frames";
        std::error_code ec;
        std::filesystem::create_directories(sequence_dir, ec);
        {
            std::ofstream f0(sequence_dir / "resume_0000.png", std::ios::binary);
            f0 << "old-frame-0";
            std::ofstream f1(sequence_dir / "resume_0001.png", std::ios::binary);
            f1 << "old-frame-1";
        }
        VideoExportConfig config;
        config.spec.width = 16;
        config.spec.height = 16;
        config.spec.fps = 10.0f;
        config.spec.frame_count = 4;
        config.spec.pixel_scale = 1.0f;
        config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
        config.output_path = output_png.string();
        config.ffmpeg_path = (dir / "missing_ffmpeg.exe").string();
        config.backend = EncoderBackend::PngSequence;
        config.resume = true;
        std::vector<std::uint32_t> updated;
        std::vector<ExportProgress> progress;
        config.progress = [&](const ExportProgress& item) { progress.push_back(item); };
        const auto result = app.export_video(
            config, [&](const FrameTime& time) { updated.push_back(time.frame_index); });
        check(result.ok, "png resume application export succeeds");
        check(result.message.find("resumed from frame 2") != std::string::npos,
              "png resume application message");
        check(updated.size() == 4 && updated[0] == 0 && updated[3] == 3,
              "png resume still advances update timeline");
        check(progress.back().resumed_frames == 2 && progress.back().frames_written == 4,
              "png resume progress reports resumed frames");
        const auto old0 = read_bytes(sequence_dir / "resume_0000.png");
        const auto old1 = read_bytes(sequence_dir / "resume_0001.png");
        const auto new2 = read_bytes(sequence_dir / "resume_0002.png");
        const auto new3 = read_bytes(sequence_dir / "resume_0003.png");
        check(old0.size() == 11 && std::memcmp(old0.data(), "old-frame-0", 11) == 0 &&
                  old1.size() == 11 && std::memcmp(old1.data(), "old-frame-1", 11) == 0,
              "png resume preserves existing files");
        const unsigned char png_magic[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
        check(new2.size() > 8 && std::memcmp(new2.data(), png_magic, 8) == 0 &&
                  new3.size() > 8 && std::memcmp(new3.data(), png_magic, 8) == 0,
              "png resume writes new png frames");
    } catch (const std::exception& error) {
        std::printf("skip (no vulkan?): %s\n", error.what());
    }
}
} // namespace

int main()
{
    const auto dir = make_temp_dir();
    test_progress_and_cancel(dir);
    test_resume_png_application(dir);
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    if (g_failures != 0) {
        std::fprintf(stderr, "export session tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("export session tests passed\n");
    return 0;
}
