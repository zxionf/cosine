// export_bench：导出链路的大分辨率/长时长内存与 CPU 转换/编码吞吐基准

#include "export/avi_sink.hpp"
#include "export/color.hpp"
#include "export/ffmpeg_sink.hpp"
#include "export/png_sink.hpp"
#include "export/raw_sink.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace
{
using namespace xel;
using namespace xel::exporting;

double mib(std::uint64_t bytes)
{
    return static_cast<double>(bytes) / (1024.0 * 1024.0);
}

std::uint32_t arg_u32(int argc, char** argv, const char* name, std::uint32_t fallback)
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) {
            const unsigned long value = std::strtoul(argv[i + 1], nullptr, 10);
            if (value > 0) return static_cast<std::uint32_t>(value);
        }
    }
    return fallback;
}

double arg_double(int argc, char** argv, const char* name, double fallback)
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) {
            const double value = std::strtod(argv[i + 1], nullptr);
            if (value > 0.0) return value;
        }
    }
    return fallback;
}

std::string arg_string(int argc, char** argv, const char* name, const char* fallback)
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return fallback;
}

graphics::FrameBuffer make_frame(std::uint32_t width, std::uint32_t height)
{
    graphics::FrameBuffer frame;
    frame.width = width;
    frame.height = height;
    frame.row_stride = width * 4u;
    frame.pixels.resize(static_cast<std::size_t>(width) * height * 4u);
    for (std::uint32_t y = 0; y < height; ++y) {
        std::uint8_t* row = frame.pixels.data() + static_cast<std::size_t>(y) * frame.row_stride;
        for (std::uint32_t x = 0; x < width; ++x) {
            row[x * 4u + 0] = static_cast<std::uint8_t>(x * 255u / std::max(1u, width));
            row[x * 4u + 1] = static_cast<std::uint8_t>(y * 255u / std::max(1u, height));
            row[x * 4u + 2] = static_cast<std::uint8_t>((x + y) & 0xFFu);
            row[x * 4u + 3] = 255;
        }
    }
    return frame;
}
} // namespace

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("usage: export_bench [--width 3840] [--height 2160] [--fps 60] "
                        "[--frames 8] [--seconds 60] [--queue 4] "
                        "[--mode convert|raw|png|avi|ffmpeg] [--output path]\n");
            return 0;
        }
    }
    const std::uint32_t width = arg_u32(argc, argv, "--width", 3840);
    const std::uint32_t height = arg_u32(argc, argv, "--height", 2160);
    const double fps = arg_double(argc, argv, "--fps", 60.0);
    const std::uint32_t frames = arg_u32(argc, argv, "--frames", 8);
    const double long_seconds = arg_double(argc, argv, "--seconds", 60.0);
    const std::uint32_t queue = arg_u32(argc, argv, "--queue", 4);
    const std::string mode = arg_string(argc, argv, "--mode", "convert");
    const std::string output = arg_string(argc, argv, "--output", "build/export_bench");

    if ((width % 2u) != 0u || (height % 2u) != 0u) {
        std::fprintf(stderr, "export_bench: width/height must be even for NV12 benchmark\n");
        return 1;
    }
    const graphics::FrameBuffer frame = make_frame(width, height);
    const std::uint64_t frame_bytes = static_cast<std::uint64_t>(width) * height * 4u;
    const std::uint64_t nv12_bytes = static_cast<std::uint64_t>(width) * height * 3u / 2u;
    const std::uint64_t bgr24_bytes = static_cast<std::uint64_t>(width) * height * 3u;
    const std::uint64_t long_frames = static_cast<std::uint64_t>(std::ceil(long_seconds * fps));
    const std::uint64_t long_audio_bytes =
        static_cast<std::uint64_t>(long_seconds * 48000.0 * 2.0 * 2.0);

    std::printf("resolution %ux%u @ %.3g fps, sample frames %u, long duration %.1fs (%llu frames)\n",
                width, height, fps, frames, long_seconds,
                static_cast<unsigned long long>(long_frames));
    std::printf("memory/frame: RGBA %.2f MiB, NV12 %.2f MiB, BGR24 %.2f MiB\n",
                mib(frame_bytes), mib(nv12_bytes), mib(bgr24_bytes));
    std::printf("queue memory (%u RGBA frames): %.2f MiB; long PCM audio buffer: %.2f MiB\n",
                queue, mib(frame_bytes * queue), mib(long_audio_bytes));

    ColorConfig color;
    std::vector<std::uint8_t> converted;
    std::string error;
    if (mode == "convert" || mode == "raw" || mode == "avi" || mode == "png" || mode == "ffmpeg") {
        const auto start = std::chrono::steady_clock::now();
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (!rgba_to_nv12(frame, color, converted, error)) {
                std::fprintf(stderr, "export_bench: nv12 conversion failed: %s\n",
                             error.c_str());
                return 1;
            }
        }
        const double nv12_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("CPU RGBA->NV12: %.2f ms/frame, %.1f fps, %.1f MiB/s input\n",
                    nv12_seconds * 1000.0 / frames, frames / nv12_seconds,
                    mib(frame_bytes * static_cast<std::uint64_t>(frames)) / nv12_seconds);

        const auto start_bgr = std::chrono::steady_clock::now();
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (!rgba_to_bgr24(frame, color, converted, error)) {
                std::fprintf(stderr, "export_bench: bgr24 conversion failed: %s\n",
                             error.c_str());
                return 1;
            }
        }
        const double bgr_seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start_bgr).count();
        std::printf("CPU RGBA->BGR24: %.2f ms/frame, %.1f fps, %.1f MiB/s input\n",
                    bgr_seconds * 1000.0 / frames, frames / bgr_seconds,
                    mib(frame_bytes * static_cast<std::uint64_t>(frames)) / bgr_seconds);
    }

    VideoMetadata metadata;
    metadata.width = width;
    metadata.height = height;
    metadata.fps = static_cast<float>(fps);
    metadata.frame_count = frames;
    metadata.premultiplied_alpha = true;

    std::unique_ptr<FrameSink> sink;
    if (mode == "raw") {
        sink = std::make_unique<RawSink>(output + ".raw");
    } else if (mode == "png") {
        sink = std::make_unique<PngSequenceSink>(output + "_frames", "frame");
    } else if (mode == "avi") {
        sink = std::make_unique<AviSink>(output + ".avi", color);
    } else if (mode == "ffmpeg") {
        FfmpegOptions options;
        options.preset = "ultrafast";
        options.codec = VideoCodec::H264;
        sink = std::make_unique<FfmpegSink>(output + ".mp4", options);
    } else if (mode != "convert") {
        std::fprintf(stderr, "export_bench: unknown mode: %s\n", mode.c_str());
        return 1;
    }
    if (sink) {
        if (!sink->open(metadata)) {
            std::fprintf(stderr, "export_bench: sink open failed: %s\n", sink->error().c_str());
            return 1;
        }
        const auto start = std::chrono::steady_clock::now();
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (!sink->write_frame(frame)) {
                std::fprintf(stderr, "export_bench: sink frame failed: %s\n",
                             sink->error().c_str());
                sink->abort();
                return 1;
            }
        }
        if (!sink->close()) {
            std::fprintf(stderr, "export_bench: sink close failed: %s\n", sink->error().c_str());
            return 1;
        }
        const double seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::printf("sink %s: %.2f fps, %.1f MiB/s input, total %.2f s, output %s\n",
                    mode.c_str(), frames / seconds,
                    mib(frame_bytes * static_cast<std::uint64_t>(frames)) / seconds, seconds,
                    output.c_str());
    }
    return 0;
}
