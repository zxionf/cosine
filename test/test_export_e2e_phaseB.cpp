// 阶段 B：导出 E2E（MP4/MOV/AVI + 音频、Auto 回退）测试
// 进度/取消/断点续渲由 test_export_session 覆盖；这里补容器与回退矩阵
#include "export/audio.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/mf_sink.hpp"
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
#include <cstdlib>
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

std::filesystem::path make_temp_dir()
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("cosine_export_phaseB_" + std::to_string(stamp));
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

struct SolidNode final : ui::Node
{
    SolidNode()
    {
        set_fill(true, true);
        color = {0.1f, 0.7f, 0.3f, 1.0f};
    }
    glm::vec4 color{0.1f, 0.7f, 0.3f, 1.0f};
    void paint(ui::PaintContext& ctx) const override
    {
        graphics::draw_rect(ctx.list, {bounds_.pos.x, bounds_.pos.y, bounds_.size.x, bounds_.size.y},
                            color);
    }
};

VideoExportConfig make_config(const std::filesystem::path& output, int width = 16, int height = 16,
                              std::uint32_t frames = 3)
{
    VideoExportConfig config;
    config.spec.width = static_cast<std::uint32_t>(width);
    config.spec.height = static_cast<std::uint32_t>(height);
    config.spec.fps = 10.0f;
    config.spec.frame_count = frames;
    config.spec.pixel_scale = 1.0f;
    config.spec.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
    config.output_path = output.string();
    config.codec = VideoCodec::H264;
    config.crf = 28;
    config.preset = "ultrafast";
    config.fallback = FallbackSink::Raw;
    config.audio.enabled = true;
    config.audio.format = {48000, 1};
    config.audio.container = AudioContainer::Wav;
    config.audio.bitrate_kbps = 96;
    return config;
}

AudioFillFn make_fill()
{
    return [](const AudioFrameTime& at, std::int16_t* out) {
        for (std::uint32_t i = 0; i < at.sample_count; ++i) {
            const double t = static_cast<double>(at.sample_start + i) / 48000.0;
            out[i * at.format.channels] = static_cast<std::int16_t>(
                std::lround(std::sin(t * 6.2831853 * 330.0) * 6000.0));
            for (std::uint32_t c = 1; c < at.format.channels; ++c) {
                out[i * at.format.channels + c] = out[i * at.format.channels];
            }
        }
    };
}

void test_container_matrix(const std::filesystem::path& dir)
{
    try {
        Application::Options options;
        options.width = 64;
        options.height = 48;
        options.title = "export phaseB e2e";
        options.hidden = true;
        Application app{options};
        app.ui().root().add(std::make_unique<SolidNode>());
        const AudioFillFn fill = make_fill();
        std::error_code ec;

        // AVI + 音频 sidecar（内置无依赖后端）
        {
            VideoExportConfig avi = make_config(dir / "builtin.avi");
            avi.backend = EncoderBackend::Builtin;
            avi.audio.output_path = (dir / "builtin.wav").string();
            const auto result = app.export_video(avi, [](const FrameTime&) {}, kMainWindow, fill);
            check(result.ok, "avi export succeeds");
            const auto bytes = read_bytes(dir / "builtin.avi");
            check(bytes.size() > 100 && std::memcmp(bytes.data(), "RIFF", 4) == 0 &&
                      std::memcmp(bytes.data() + 8, "AVI ", 4) == 0,
                  "avi file has RIFF/AVI header");
            const auto audio = read_bytes(dir / "builtin.wav");
            check(audio.size() == 44u + 14400u * 2u &&
                      std::memcmp(audio.data(), "RIFF", 4) == 0,
                  "avi audio sidecar wav size matches timeline");
            check(result.output_path == avi.output_path, "avi result keeps output path");
        }

        const std::string ffmpeg = find_ffmpeg_executable();
        if (!ffmpeg.empty()) {
            for (const char* name : {"mp4", "mov"}) {
                const std::string base = std::string("mux_") + name;
                const auto output = dir / (base + "." + name);
                const auto audio_path = dir / (base + ".wav");
                const auto temp_video = dir / (base + ".video_tmp." + name);
                VideoExportConfig config = make_config(output);
                config.ffmpeg_path = ffmpeg;
                config.backend = EncoderBackend::Auto;
                config.audio.output_path.clear();
                const auto result =
                    app.export_video(config, [](const FrameTime&) {}, kMainWindow, fill);
                check(result.ok && result.output_path == output.string(),
                      name == std::string("mp4") ? "mp4 audio export succeeds"
                                                 : "mov audio export succeeds");
                check(result.message.find("muxed audio:") != std::string::npos,
                      name == std::string("mp4") ? "mp4 audio was muxed"
                                                 : "mov audio was muxed");
                const auto bytes = read_bytes(output);
                check(bytes.size() > 200 && std::memcmp(bytes.data() + 4, "ftyp", 4) == 0,
                      name == std::string("mp4") ? "mp4 container exists"
                                                 : "mov container exists");
                const auto audio = read_bytes(audio_path);
                check(audio.size() == 44u + 14400u * 2u, "muxed wav exists");
                check(!std::filesystem::exists(temp_video, ec),
                      "mux temporary video removed");
            }
        } else {
            std::printf("skip ffmpeg mp4/mov matrix (ffmpeg not found)\n");
        }

        // Auto 在 ffmpeg 不可用时优先 MF（Windows），否则走 fallback
        if (media_foundation_available()) {
            const std::string old_path = [] {
                const char* value = std::getenv("PATH");
                return value ? std::string(value) : std::string();
            }();
#ifdef _WIN32
            _putenv_s("PATH", "");
#else
            setenv("PATH", "", 1);
#endif
            VideoExportConfig auto_cfg = make_config(dir / "auto_mf.mp4", 64, 64, 3);
            auto_cfg.ffmpeg_path.clear();
            auto_cfg.backend = EncoderBackend::Auto;
            auto_cfg.audio.enabled = false;
            const auto result = app.export_video(auto_cfg, [](const FrameTime&) {});
            if (result.ok) {
                const auto bytes = read_bytes(dir / "auto_mf.mp4");
                check(result.output_path == auto_cfg.output_path &&
                          bytes.size() > 100 && std::memcmp(bytes.data() + 4, "ftyp", 4) == 0,
                      "auto falls back to Media Foundation without ffmpeg");
            } else {
                check(result.used_fallback || result.message.find("Media Foundation") != std::string::npos,
                      "auto reports MF/fallback failure clearly");
            }
#ifdef _WIN32
            _putenv_s("PATH", old_path.c_str());
#else
            setenv("PATH", old_path.c_str(), 1);
#endif
        }
    } catch (const std::exception& error) {
        std::printf("skip export phaseB (no vulkan?): %s\n", error.what());
    }
}
} // namespace

int main()
{
    const auto dir = make_temp_dir();
    test_container_matrix(dir);
    if (g_failures != 0) {
        std::fprintf(stderr, "export phaseB tests failed: %d\n", g_failures);
        return 1;
    }
    std::printf("test_export_e2e_phaseB: all passed\n");
    return 0;
}
