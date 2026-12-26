#include "export/raw_sink.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <system_error>
#include <utility>

namespace xel::exporting
{
RawSink::RawSink(std::string path, RawSinkOptions options)
: path_(std::move(path)), metadata_path_(path_ + ".json"), options_(options)
{
}

RawSink::~RawSink()
{
    if (opened_ && !closed_) {
        abort();
    }
}

bool RawSink::open(const VideoMetadata& metadata)
{
    if (!validate_metadata(metadata)) return false;
    if (path_.empty()) {
        fail("raw sink output path is empty");
        return false;
    }
    const std::filesystem::path path(path_);
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            fail("cannot create raw output directory: " + ec.message());
            return false;
        }
    }
    file_.open(path_, std::ios::binary | std::ios::trunc);
    if (!file_) {
        fail("cannot open raw output: " + path_);
        return false;
    }
    metadata_ = metadata;
    written_ = 0;
    opened_ = true;
    closed_ = false;
    aborted_ = false;
    converted_.clear();
    return true;
}

bool RawSink::write_frame(const graphics::FrameBuffer& frame)
{
    if (!opened_ || closed_ || aborted_) {
        fail("raw sink is not open");
        return false;
    }
    if (!validate_frame(metadata_, frame, written_)) return false;

    if (options_.order == RawPixelOrder::RGBA) {
        file_.write(reinterpret_cast<const char*>(frame.pixels.data()),
                    static_cast<std::streamsize>(frame.byte_size()));
    } else {
        converted_.resize(frame.byte_size());
        const std::size_t pixels = frame.pixels.size() / 4u;
        for (std::size_t i = 0; i < pixels; ++i) {
            converted_[i * 4u + 0u] = frame.pixels[i * 4u + 2u];
            converted_[i * 4u + 1u] = frame.pixels[i * 4u + 1u];
            converted_[i * 4u + 2u] = frame.pixels[i * 4u + 0u];
            converted_[i * 4u + 3u] = frame.pixels[i * 4u + 3u];
        }
        file_.write(reinterpret_cast<const char*>(converted_.data()),
                    static_cast<std::streamsize>(converted_.size()));
    }
    if (!file_.good()) {
        fail("raw sink write failed");
        return false;
    }
    ++written_;
    return true;
}

bool RawSink::close()
{
    if (!opened_ || closed_) {
        fail("raw sink is not open");
        return false;
    }
    closed_ = true;
    opened_ = false;
    file_.flush();
    file_.close();

    if (aborted_ || failed() || written_ != metadata_.frame_count) {
        if (error_.empty()) {
            fail("raw sink incomplete: wrote " + std::to_string(written_) + " of " +
                 std::to_string(metadata_.frame_count));
        }
        cleanup_files();
        return false;
    }

    std::ofstream metadata_file(metadata_path_, std::ios::binary | std::ios::trunc);
    if (!metadata_file) {
        fail("cannot write raw metadata: " + metadata_path_);
        cleanup_files();
        return false;
    }
    const std::string order =
        options_.order == RawPixelOrder::RGBA ? "RGBA" : "BGRA";
    metadata_file << "{\n"
                  << "  \"format\": \"raw-rgba8-srgb\",\n"
                  << "  \"pixel_order\": \"" << order << "\",\n"
                  << "  \"width\": " << metadata_.width << ",\n"
                  << "  \"height\": " << metadata_.height << ",\n"
                  << "  \"fps\": " << std::format("{:.6g}", metadata_.fps) << ",\n"
                  << "  \"frame_count\": " << metadata_.frame_count << ",\n"
                  << "  \"written_frames\": " << written_ << ",\n"
                  << "  \"row_stride\": " << metadata_.width * 4u << ",\n"
                  << "  \"bytes_per_frame\": "
                  << static_cast<std::uint64_t>(metadata_.width) * metadata_.height * 4u << ",\n"
                  << "  \"premultiplied_alpha\": "
                  << (metadata_.premultiplied_alpha ? "true" : "false") << ",\n"
                  << "  \"top_left_origin\": true\n"
                  << "}\n";
    metadata_file.flush();
    if (!metadata_file.good()) {
        fail("raw metadata write failed: " + metadata_path_);
        metadata_file.close();
        cleanup_files();
        return false;
    }
    metadata_file.close();
    return true;
}

void RawSink::abort()
{
    if (closed_ && !aborted_) return;
    aborted_ = true;
    opened_ = false;
    closed_ = true;
    cleanup_files();
}

void RawSink::cleanup_files()
{
    if (file_.is_open()) file_.close();
    std::error_code ec;
    std::filesystem::remove(path_, ec);
    ec.clear();
    std::filesystem::remove(metadata_path_, ec);
}
} // namespace xel::exporting
