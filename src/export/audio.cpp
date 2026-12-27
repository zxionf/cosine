#include "export/audio.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <system_error>

namespace xel::exporting
{
namespace
{
bool write_bytes(std::ofstream& file, const unsigned char* data, std::size_t size)
{
    file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    return file.good();
}

void append_u16(std::array<unsigned char, 44>& header, std::size_t offset, std::uint16_t value)
{
    header[offset + 0] = static_cast<unsigned char>(value & 0xFFu);
    header[offset + 1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
}

void append_u32(std::array<unsigned char, 44>& header, std::size_t offset, std::uint32_t value)
{
    header[offset + 0] = static_cast<unsigned char>(value & 0xFFu);
    header[offset + 1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
    header[offset + 2] = static_cast<unsigned char>((value >> 16) & 0xFFu);
    header[offset + 3] = static_cast<unsigned char>((value >> 24) & 0xFFu);
}

void append_tag(std::array<unsigned char, 44>& header, std::size_t offset, const char* tag)
{
    for (int i = 0; i < 4; ++i) header[offset + static_cast<std::size_t>(i)] =
        static_cast<unsigned char>(tag[i]);
}

bool write_pcm_samples(std::ofstream& file, const std::vector<std::int16_t>& samples)
{
    if (samples.empty()) return true;
    const std::size_t bytes = samples.size() * sizeof(std::int16_t);
    if constexpr (std::endian::native == std::endian::little) {
        return write_bytes(file, reinterpret_cast<const unsigned char*>(samples.data()), bytes);
    } else {
        std::vector<unsigned char> converted(bytes);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const std::uint16_t value = static_cast<std::uint16_t>(samples[i]);
            converted[i * 2] = static_cast<unsigned char>(value & 0xFFu);
            converted[i * 2 + 1] = static_cast<unsigned char>((value >> 8) & 0xFFu);
        }
        return write_bytes(file, converted.data(), converted.size());
    }
}

bool prepare_parent(const std::string& path, std::string& error)
{
    const std::filesystem::path target(path);
    if (!target.has_parent_path()) return true;
    std::error_code ec;
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
        error = "cannot create audio output directory: " + ec.message();
        return false;
    }
    return true;
}

void remove_file(const std::string& path)
{
    std::error_code ec;
    std::filesystem::remove(path, ec);
}
} // namespace

bool AudioBuffer::valid() const
{
    if (!valid_audio_format(format)) return false;
    if (samples.empty()) return false;
    return samples.size() % format.channels == 0;
}

bool valid_audio_format(const AudioFormat& format)
{
    if (format.sample_rate < 1000 || format.sample_rate > 384000) return false;
    return format.channels == 1 || format.channels == 2;
}

AudioTimeline::AudioTimeline(AudioFormat format, float fps)
: format_(format), fps_(static_cast<double>(fps)), valid_(valid_audio_format(format))
{
}

std::uint64_t AudioTimeline::sample_at_frame(std::uint32_t frame_index) const
{
    if (!valid()) return 0;
    const double exact =
        static_cast<double>(frame_index) * static_cast<double>(format_.sample_rate) / fps_;
    if (!(exact > 0.0)) return 0;
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::uint64_t>::max());
    if (exact >= kMax) return std::numeric_limits<std::uint64_t>::max();
    return static_cast<std::uint64_t>(std::llround(exact));
}

std::uint64_t AudioTimeline::total_samples(std::uint32_t frame_count) const
{
    return sample_at_frame(frame_count);
}

AudioFrameTime AudioTimeline::frame_at(std::uint32_t frame_index, float time, float dt) const
{
    AudioFrameTime out;
    out.frame_index = frame_index;
    out.time = time;
    out.dt = dt;
    out.format = format_;
    out.sample_start = sample_at_frame(frame_index);
    const std::uint64_t next = sample_at_frame(frame_index + 1);
    const std::uint64_t count = next > out.sample_start ? next - out.sample_start : 0;
    out.sample_count =
        static_cast<std::uint32_t>(std::min<std::uint64_t>(count, 0xFFFFFFFFull));
    return out;
}

bool allocate_audio_buffer(const AudioFormat& format, std::uint64_t sample_frames,
                           AudioBuffer& out, std::string& error)
{
    error.clear();
    out = AudioBuffer{};
    if (!valid_audio_format(format)) {
        error = "invalid audio format (channels must be 1 or 2, sample rate 1000..384000)";
        return false;
    }
    if (sample_frames == 0) {
        error = "audio sample count is zero";
        return false;
    }
    if (sample_frames > std::numeric_limits<std::uint64_t>::max() / format.channels) {
        error = "audio buffer is too large";
        return false;
    }
    const std::uint64_t total_samples = sample_frames * format.channels;
    if (total_samples > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max() /
                                                   sizeof(std::int16_t))) {
        error = "audio buffer is too large";
        return false;
    }
    try {
        out.format = format;
        out.samples.assign(static_cast<std::size_t>(total_samples), 0);
    } catch (const std::exception& e) {
        out = AudioBuffer{};
        error = std::string("cannot allocate audio buffer: ") + e.what();
        return false;
    }
    return true;
}

bool render_audio_timeline(const AudioFormat& format, float fps, std::uint32_t frame_count,
                           const AudioFillFn& fill, AudioBuffer& out, std::string& error)
{
    error.clear();
    if (frame_count == 0) {
        error = "audio frame count is zero";
        return false;
    }
    if (!valid_audio_format(format)) {
        error = "invalid audio format";
        return false;
    }
    if (!(fps > 0.0f)) {
        error = "invalid audio fps";
        return false;
    }
    const AudioTimeline timeline(format, fps);
    const std::uint64_t total = timeline.total_samples(frame_count);
    if (!allocate_audio_buffer(format, total, out, error)) return false;
    const std::uint32_t channels = format.channels;
    for (std::uint32_t i = 0; i < frame_count; ++i) {
        const float time = static_cast<float>(i) / fps;
        const float dt = 1.0f / fps;
        const AudioFrameTime at = timeline.frame_at(i, time, dt);
        if (at.sample_count == 0 || !fill) continue;
        std::int16_t* dst = out.samples.data() + at.sample_start * channels;
        try {
            fill(at, dst);
        } catch (const std::exception& e) {
            out = AudioBuffer{};
            error = std::string("audio fill callback failed: ") + e.what();
            return false;
        }
    }
    return true;
}

bool write_audio_file(const std::string& path, const AudioBuffer& buffer,
                      AudioContainer container, std::string& error)
{
    switch (container) {
        case AudioContainer::Wav: return write_wav_file(path, buffer, error);
        case AudioContainer::Pcm16: return write_pcm16_file(path, buffer, error);
    }
    error = "unknown audio container";
    return false;
}

bool write_wav_file(const std::string& path, const AudioBuffer& buffer, std::string& error)
{
    error.clear();
    if (!buffer.valid()) {
        error = "invalid audio buffer";
        return false;
    }
    if (path.empty()) {
        error = "WAV output path is empty";
        return false;
    }
    const std::uint64_t data_bytes64 =
        static_cast<std::uint64_t>(buffer.samples.size()) * sizeof(std::int16_t);
    if (data_bytes64 > static_cast<std::uint64_t>(0xFFFFFFFFu) - 36u) {
        error = "WAV data exceeds 32-bit RIFF limit";
        return false;
    }
    if (!prepare_parent(path, error)) return false;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open WAV output: " + path;
        return false;
    }
    const std::uint32_t data_bytes = static_cast<std::uint32_t>(data_bytes64);
    const std::uint16_t channels = static_cast<std::uint16_t>(buffer.format.channels);
    const std::uint32_t sample_rate = buffer.format.sample_rate;
    const std::uint16_t block_align = static_cast<std::uint16_t>(channels * 2u);
    const std::uint32_t byte_rate = sample_rate * block_align;

    std::array<unsigned char, 44> header{};
    append_tag(header, 0, "RIFF");
    append_u32(header, 4, 36u + data_bytes);
    append_tag(header, 8, "WAVE");
    append_tag(header, 12, "fmt ");
    append_u32(header, 16, 16u);
    append_u16(header, 20, 1u);
    append_u16(header, 22, channels);
    append_u32(header, 24, sample_rate);
    append_u32(header, 28, byte_rate);
    append_u16(header, 32, block_align);
    append_u16(header, 34, 16u);
    append_tag(header, 36, "data");
    append_u32(header, 40, data_bytes);

    bool ok = write_bytes(file, header.data(), header.size());
    if (ok) ok = write_pcm_samples(file, buffer.samples);
    file.flush();
    if (!file.good()) ok = false;
    file.close();
    if (!ok) {
        remove_file(path);
        error = "WAV write failed: " + path;
        return false;
    }
    return true;
}

bool write_pcm16_file(const std::string& path, const AudioBuffer& buffer, std::string& error)
{
    error.clear();
    if (!buffer.valid()) {
        error = "invalid audio buffer";
        return false;
    }
    if (path.empty()) {
        error = "PCM output path is empty";
        return false;
    }
    if (!prepare_parent(path, error)) return false;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open PCM output: " + path;
        return false;
    }
    bool ok = write_pcm_samples(file, buffer.samples);
    file.flush();
    if (!file.good()) ok = false;
    file.close();
    if (!ok) {
        remove_file(path);
        error = "PCM write failed: " + path;
        return false;
    }
    return true;
}
} // namespace xel::exporting
