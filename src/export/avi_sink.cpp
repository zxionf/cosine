#include "export/avi_sink.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>
#include <utility>

namespace xel::exporting
{
namespace
{
void write_u16(std::fstream& file, std::uint16_t value)
{
    const unsigned char bytes[2] = {
        static_cast<unsigned char>(value & 0xFFu),
        static_cast<unsigned char>((value >> 8) & 0xFFu),
    };
    file.write(reinterpret_cast<const char*>(bytes), 2);
}

void write_u32(std::fstream& file, std::uint32_t value)
{
    const unsigned char bytes[4] = {
        static_cast<unsigned char>(value & 0xFFu),
        static_cast<unsigned char>((value >> 8) & 0xFFu),
        static_cast<unsigned char>((value >> 16) & 0xFFu),
        static_cast<unsigned char>((value >> 24) & 0xFFu),
    };
    file.write(reinterpret_cast<const char*>(bytes), 4);
}

void write_fourcc(std::fstream& file, const char* tag)
{
    file.write(tag, 4);
}

void write_chunk_header(std::fstream& file, const char* tag, std::uint32_t size)
{
    write_fourcc(file, tag);
    write_u32(file, size);
}
} // namespace

AviSink::AviSink(std::string path, ColorConfig color, ContainerMetadata metadata)
: path_(std::move(path)), color_(color), container_metadata_(std::move(metadata))
{
}

AviSink::~AviSink()
{
    if (opened_ && !closed_) abort();
}

bool AviSink::open(const VideoMetadata& metadata)
{
    if (!validate_metadata(metadata)) return false;
    if (path_.empty()) {
        fail("AVI output path is empty");
        return false;
    }
    std::string color_error;
    if (!valid_color_config(color_, &color_error)) {
        fail(color_error);
        return false;
    }
    const std::uint64_t frame_bytes = static_cast<std::uint64_t>(metadata.width) * metadata.height * 3u;
    if (frame_bytes == 0 || frame_bytes > 0xFFFFFFFFull) {
        fail("AVI frame is too large");
        return false;
    }
    const std::filesystem::path target(path_);
    if (target.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            fail("cannot create AVI output directory: " + ec.message());
            return false;
        }
    }
    file_.open(path_, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
    if (!file_) {
        fail("cannot open AVI output: " + path_);
        return false;
    }
    metadata_ = metadata;
    frame_bytes_ = static_cast<std::uint32_t>(frame_bytes);
    written_ = 0;
    index_.clear();
    converted_.clear();
    if (!write_header()) {
        cleanup_file();
        return false;
    }
    opened_ = true;
    closed_ = false;
    aborted_ = false;
    return true;
}

bool AviSink::patch_u32(std::uint32_t position, std::uint32_t value)
{
    const std::streamoff restore = file_.tellp();
    file_.seekp(position, std::ios::beg);
    if (!file_) return false;
    write_u32(file_, value);
    const bool ok = file_.good();
    file_.seekp(restore, std::ios::beg);
    return ok && file_.good();
}

bool AviSink::write_metadata_chunks()
{
    if (container_metadata_.title.empty() && container_metadata_.comment.empty()) return true;
    std::vector<std::pair<std::string, std::string>> entries;
    if (!container_metadata_.title.empty()) entries.emplace_back("INAM", container_metadata_.title);
    if (!container_metadata_.comment.empty()) entries.emplace_back("ICMT", container_metadata_.comment);
    const auto padded_size = [](std::size_t size) -> std::uint32_t {
        return static_cast<std::uint32_t>((size + 2u) & ~1u);
    };
    std::uint32_t list_data_size = 4;
    for (const auto& [tag, value] : entries) {
        (void)tag;
        list_data_size += 8u + padded_size(value.size());
    }
    write_fourcc(file_, "LIST");
    write_u32(file_, list_data_size);
    write_fourcc(file_, "INFO");
    for (const auto& [tag, value] : entries) {
        const std::size_t size = value.size() + 1u;
        write_chunk_header(file_, tag.c_str(), static_cast<std::uint32_t>(size));
        file_.write(value.data(), static_cast<std::streamsize>(value.size()));
        const char zero = '\0';
        file_.write(&zero, 1);
        if ((size & 1u) != 0u) file_.put('\0');
    }
    return file_.good();
}

bool AviSink::write_header()
{
    write_fourcc(file_, "RIFF");
    riff_size_pos_ = file_.tellp();
    write_u32(file_, 0);
    write_fourcc(file_, "AVI ");

    hdrl_list_pos_ = file_.tellp();
    write_fourcc(file_, "LIST");
    hdrl_size_pos_ = file_.tellp();
    write_u32(file_, 0);
    write_fourcc(file_, "hdrl");

    const std::uint32_t fps_rate = std::max<std::uint32_t>(
        1, static_cast<std::uint32_t>(std::lround(static_cast<double>(metadata_.fps) * 1000.0)));
    const std::uint32_t fps_scale = 1000;
    const std::uint32_t usec_per_frame = std::max<std::uint32_t>(
        1, static_cast<std::uint32_t>(std::lround(1000000.0 / metadata_.fps)));

    write_chunk_header(file_, "avih", 56);
    write_u32(file_, usec_per_frame);
    write_u32(file_, static_cast<std::uint32_t>(
                        static_cast<std::uint64_t>(frame_bytes_) * static_cast<std::uint64_t>(
                            std::max(1.0f, metadata_.fps))));
    write_u32(file_, 0);
    write_u32(file_, 0x10u); // AVIF_HASINDEX
    write_u32(file_, metadata_.frame_count);
    write_u32(file_, 0);
    write_u32(file_, 1);
    write_u32(file_, frame_bytes_);
    write_u32(file_, metadata_.width);
    write_u32(file_, metadata_.height);
    for (int i = 0; i < 4; ++i) write_u32(file_, 0);

    strl_list_pos_ = file_.tellp();
    write_fourcc(file_, "LIST");
    strl_size_pos_ = file_.tellp();
    write_u32(file_, 0);
    write_fourcc(file_, "strl");

    write_chunk_header(file_, "strh", 56);
    write_fourcc(file_, "vids");
    write_fourcc(file_, "DIB ");
    write_u32(file_, 0);
    write_u16(file_, 0);
    write_u16(file_, 0);
    write_u32(file_, 0);
    write_u32(file_, fps_scale);
    write_u32(file_, fps_rate);
    write_u32(file_, 0);
    write_u32(file_, metadata_.frame_count);
    write_u32(file_, frame_bytes_);
    write_u32(file_, 0xFFFFFFFFu);
    write_u32(file_, 0);
    write_u16(file_, 0);
    write_u16(file_, 0);
    write_u16(file_, static_cast<std::uint16_t>(std::min<std::uint32_t>(metadata_.width, 32767u)));
    write_u16(file_, static_cast<std::uint16_t>(std::min<std::uint32_t>(metadata_.height, 32767u)));

    write_chunk_header(file_, "strf", 40);
    write_u32(file_, 40);
    write_u32(file_, metadata_.width);
    write_u32(file_, metadata_.height);
    write_u16(file_, 1);
    write_u16(file_, 24);
    write_u32(file_, 0); // BI_RGB
    write_u32(file_, frame_bytes_);
    write_u32(file_, 0);
    write_u32(file_, 0);
    write_u32(file_, 0);
    write_u32(file_, 0);

    const auto end_strl = file_.tellp();
    if (!patch_u32(static_cast<std::uint32_t>(strl_size_pos_),
                   static_cast<std::uint32_t>(end_strl - strl_list_pos_ - std::streamoff(8)))) {
        return false;
    }
    if (!write_metadata_chunks()) return false;
    const auto end_hdrl = file_.tellp();
    if (!patch_u32(static_cast<std::uint32_t>(hdrl_size_pos_),
                   static_cast<std::uint32_t>(end_hdrl - hdrl_list_pos_ - std::streamoff(8)))) {
        return false;
    }
    file_.seekp(end_hdrl, std::ios::beg);

    movi_list_pos_ = file_.tellp();
    write_fourcc(file_, "LIST");
    movi_size_pos_ = file_.tellp();
    write_u32(file_, 0);
    movi_fourcc_pos_ = file_.tellp();
    write_fourcc(file_, "movi");
    return file_.good();
}

bool AviSink::write_frame(const graphics::FrameBuffer& frame)
{
    if (!opened_ || closed_ || aborted_) {
        fail("AVI sink is not open");
        return false;
    }
    if (!validate_frame(metadata_, frame, written_)) return false;
    std::string error;
    if (!rgba_to_bgr24(frame, color_, converted_, error)) {
        fail(error);
        return false;
    }
    const std::streamoff chunk_pos = file_.tellp();
    write_chunk_header(file_, "00db", frame_bytes_);
    const std::size_t row_bytes = static_cast<std::size_t>(metadata_.width) * 3u;
    for (std::uint32_t row = 0; row < metadata_.height; ++row) {
        const std::uint32_t y = metadata_.height - 1u - row;
        const std::uint8_t* row_data = converted_.data() + static_cast<std::size_t>(y) * row_bytes;
        file_.write(reinterpret_cast<const char*>(row_data),
                    static_cast<std::streamsize>(row_bytes));
    }
    if ((frame_bytes_ & 1u) != 0u) file_.put('\0');
    if (!file_.good()) {
        fail("AVI frame write failed");
        return false;
    }
    IndexEntry entry;
    entry.offset = static_cast<std::uint32_t>(chunk_pos - movi_fourcc_pos_);
    entry.size = frame_bytes_;
    index_.push_back(entry);
    ++written_;
    return true;
}

bool AviSink::close()
{
    if (!opened_ || closed_) {
        fail("AVI sink is not open");
        return false;
    }
    closed_ = true;
    opened_ = false;
    if (aborted_ || failed() || written_ != metadata_.frame_count) {
        if (error_.empty()) {
            fail("AVI incomplete: wrote " + std::to_string(written_) + " of " +
                 std::to_string(metadata_.frame_count));
        }
        cleanup_file();
        return false;
    }
    const std::streamoff movi_end = file_.tellp();
    write_chunk_header(file_, "idx1", static_cast<std::uint32_t>(index_.size() * 16u));
    for (const IndexEntry& item : index_) {
        write_fourcc(file_, "00db");
        write_u32(file_, 0x10u);
        write_u32(file_, item.offset);
        write_u32(file_, item.size);
    }
    const std::streamoff file_end = file_.tellp();
    if (file_end > 0xFFFFFFFFll || !file_.good()) {
        if (error_.empty()) fail("AVI file exceeds RIFF 32-bit size limit");
        cleanup_file();
        return false;
    }
    const bool patched =
        patch_u32(static_cast<std::uint32_t>(riff_size_pos_),
                  static_cast<std::uint32_t>(file_end - 8)) &&
        patch_u32(static_cast<std::uint32_t>(movi_size_pos_),
                  static_cast<std::uint32_t>(movi_end - movi_list_pos_ - std::streamoff(8)));
    file_.flush();
    if (!patched || !file_.good()) {
        if (error_.empty()) fail("AVI header patch failed");
        cleanup_file();
        return false;
    }
    file_.close();
    return true;
}

void AviSink::abort()
{
    if (closed_ && !aborted_) return;
    aborted_ = true;
    opened_ = false;
    closed_ = true;
    cleanup_file();
}

void AviSink::cleanup_file()
{
    if (file_.is_open()) file_.close();
    std::error_code ec;
    std::filesystem::remove(path_, ec);
}
} // namespace xel::exporting
