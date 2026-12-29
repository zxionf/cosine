#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include <cstddef>

namespace xel::exporting
{
// 固定采样率的 16-bit PCM 格式：时间只由导出会话的 frame/fps 推导
struct AudioFormat
{
    std::uint32_t sample_rate = 48000;
    std::uint32_t channels = 2;
};

struct AudioBuffer
{
    AudioFormat format{};
    // 交错 interleaved 16-bit signed PCM
    std::vector<std::int16_t> samples;

    std::uint64_t sample_frames() const
    {
        return format.channels == 0 ? 0 : samples.size() / format.channels;
    }
    std::size_t byte_size() const { return samples.size() * sizeof(std::int16_t); }
    bool valid() const;
};

struct AudioFrameTime
{
    std::uint32_t frame_index = 0;
    float time = 0.0f;
    float dt = 0.0f;
    AudioFormat format{};
    // 每声道采样帧偏移与本视频帧覆盖的采样帧数
    std::uint64_t sample_start = 0;
    std::uint32_t sample_count = 0;
};

// 每帧回调：向 out 写入 sample_count * channels 个交错 int16 采样
using AudioFillFn = std::function<void(const AudioFrameTime&, std::int16_t* out)>;

bool valid_audio_format(const AudioFormat& format);

// 音频时间轴：sample_at_frame = round(frame_index * sample_rate / fps)
class AudioTimeline
{
public:
    AudioTimeline(AudioFormat format, float fps);

    bool valid() const { return valid_ && fps_ > 0.0; }
    AudioFormat format() const { return format_; }
    double fps() const { return fps_; }

    std::uint64_t sample_at_frame(std::uint32_t frame_index) const;
    std::uint64_t total_samples(std::uint32_t frame_count) const;
    AudioFrameTime frame_at(std::uint32_t frame_index, float time, float dt) const;

private:
    AudioFormat format_{};
    double fps_ = 0.0;
    bool valid_ = false;
};

bool allocate_audio_buffer(const AudioFormat& format, std::uint64_t sample_frames,
                           AudioBuffer& out, std::string& error);

// 独立生成整段 PCM：按帧号调用 fill 与视频时间轴完全一致 不接触实时音频设备
bool render_audio_timeline(const AudioFormat& format, float fps, std::uint32_t frame_count,
                           const AudioFillFn& fill, AudioBuffer& out, std::string& error);

enum class AudioContainer
{
    Wav,
    Pcm16,
};

bool write_audio_file(const std::string& path, const AudioBuffer& buffer,
                      AudioContainer container, std::string& error);
bool write_wav_file(const std::string& path, const AudioBuffer& buffer, std::string& error);
bool write_pcm16_file(const std::string& path, const AudioBuffer& buffer, std::string& error);
} // namespace xel::exporting
