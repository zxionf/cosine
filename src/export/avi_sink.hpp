#pragma once

#include "export/color.hpp"
#include "export/frame_sink.hpp"
#include "export/metadata.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace xel::exporting
{
// 内置编码器：不依赖外部进程的未压缩 AVI (BGR24)
// 用于无 FFmpeg / 无 Media Foundation 环境下的可切换编码后端
class AviSink final : public FrameSink
{
public:
    AviSink(std::string path, ColorConfig color = {}, ContainerMetadata metadata = {});
    ~AviSink() override;

    bool open(const VideoMetadata& metadata) override;
    bool write_frame(const graphics::FrameBuffer& frame) override;
    bool close() override;
    void abort() override;
    bool supports_alpha() const override { return false; }

private:
    struct IndexEntry
    {
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
    };

    bool write_header();
    bool patch_u32(std::uint32_t position, std::uint32_t value);
    bool write_metadata_chunks();
    void cleanup_file();

    std::string path_;
    ColorConfig color_{};
    ContainerMetadata container_metadata_{};
    VideoMetadata metadata_{};
    std::fstream file_;
    std::vector<IndexEntry> index_;
    std::vector<std::uint8_t> converted_;
    std::uint32_t written_ = 0;
    std::uint32_t frame_bytes_ = 0;
    std::streamoff riff_size_pos_ = 0;
    std::streamoff hdrl_list_pos_ = 0;
    std::streamoff hdrl_size_pos_ = 0;
    std::streamoff strl_list_pos_ = 0;
    std::streamoff strl_size_pos_ = 0;
    std::streamoff movi_list_pos_ = 0;
    std::streamoff movi_size_pos_ = 0;
    std::streamoff movi_fourcc_pos_ = 0;
    bool opened_ = false;
    bool closed_ = false;
    bool aborted_ = false;
};
} // namespace xel::exporting
