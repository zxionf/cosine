#pragma once

#include "export/frame_sink.hpp"

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace xel::exporting
{
enum class RawPixelOrder
{
    RGBA,
    BGRA,
};

struct RawSinkOptions
{
    RawPixelOrder order = RawPixelOrder::RGBA;
};

// Raw 流：连续像素数据 + <path>.json 元数据 失败/取消时清理半成品
class RawSink final : public FrameSink
{
public:
    explicit RawSink(std::string path, RawSinkOptions options = {});
    ~RawSink() override;

    bool open(const VideoMetadata& metadata) override;
    bool write_frame(const graphics::FrameBuffer& frame) override;
    bool close() override;
    void abort() override;
    bool supports_alpha() const override { return true; }

private:
    void cleanup_files();

    std::string path_;
    std::string metadata_path_;
    RawSinkOptions options_;
    VideoMetadata metadata_{};
    std::ofstream file_;
    std::vector<unsigned char> converted_;
    std::uint32_t written_ = 0;
    bool opened_ = false;
    bool closed_ = false;
    bool aborted_ = false;
};
} // namespace xel::exporting
