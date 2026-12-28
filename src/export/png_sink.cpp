#include "export/png_sink.hpp"

#include "platform/png_writer.hpp"

#include <format>
#include <system_error>
#include <utility>

namespace xel::exporting
{
PngSequenceSink::PngSequenceSink(std::string directory, std::string base_name,
                                 PngSequenceOptions options)
: directory_(std::move(directory)),
  base_name_(base_name.empty() ? "frame" : std::move(base_name)),
  options_(options)
{
}

PngSequenceSink::~PngSequenceSink()
{
    if (opened_ && !closed_) abort();
}

bool PngSequenceSink::open(const VideoMetadata& metadata)
{
    if (!validate_metadata(metadata)) return false;
    if (directory_.empty()) directory_ = ".";
    std::error_code ec;
    std::filesystem::create_directories(directory_, ec);
    if (ec) {
        fail("cannot create PNG sequence directory: " + ec.message());
        return false;
    }
    metadata_ = metadata;
    written_ = 0;
    resumed_frames_ = 0;
    written_files_.clear();
    if (options_.resume) {
        for (std::uint32_t index = 0; index < metadata.frame_count; ++index) {
            const std::filesystem::path frame_path =
                directory_ / std::format("{}_{:04}.png", base_name_, index);
            std::error_code frame_ec;
            if (!std::filesystem::exists(frame_path, frame_ec)) break;
            resumed_frames_ = index + 1;
        }
        written_ = resumed_frames_;
    }
    opened_ = true;
    closed_ = false;
    aborted_ = false;
    return true;
}

bool PngSequenceSink::write_frame(const graphics::FrameBuffer& frame)
{
    if (!opened_ || closed_ || aborted_) {
        fail("PNG sequence sink is not open");
        return false;
    }
    if (!validate_frame(metadata_, frame, written_)) return false;
    const std::filesystem::path path =
        directory_ / std::format("{}_{:04}.png", base_name_, written_);
    if (!backend::write_png(path.string(), frame)) {
        fail("PNG frame write failed: " + path.string());
        return false;
    }
    written_files_.push_back(path);
    ++written_;
    return true;
}

bool PngSequenceSink::close()
{
    if (!opened_ || closed_) {
        fail("PNG sequence sink is not open");
        return false;
    }
    closed_ = true;
    opened_ = false;
    if (aborted_ || failed() || written_ != metadata_.frame_count) {
        if (error_.empty()) {
            fail("PNG sequence incomplete: wrote " + std::to_string(written_) + " of " +
                 std::to_string(metadata_.frame_count));
        }
        if (options_.cleanup_on_failure) cleanup_written();
        return false;
    }
    return true;
}

void PngSequenceSink::abort()
{
    if (closed_ && !aborted_) return;
    aborted_ = true;
    opened_ = false;
    closed_ = true;
    if (options_.cleanup_on_failure) cleanup_written();
}

void PngSequenceSink::cleanup_written()
{
    std::error_code ec;
    for (const auto& path : written_files_) {
        std::filesystem::remove(path, ec);
        ec.clear();
    }
    written_files_.clear();
}
} // namespace xel::exporting
