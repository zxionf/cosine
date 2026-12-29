#pragma once

#include "export/frame_sink.hpp"

#include <filesystem>
#include <string>
#include <vector>
#include <cstdint>

namespace xel::exporting
{
struct PngSequenceOptions
{
    // 失败或取消时是否删除已经写出的 PNG 帧
    bool cleanup_on_failure = true;
    // 断点续渲：打开时扫描连续已存在帧并从下一帧继续写
    bool resume = false;
};

// PNG 序列 Sink：每帧原子写出一个 PNG 文件 适合调试/逐帧验收
class PngSequenceSink final : public FrameSink
{
public:
    PngSequenceSink(std::string directory, std::string base_name = "frame",
                    PngSequenceOptions options = {});
    ~PngSequenceSink() override;

    bool open(const VideoMetadata& metadata) override;
    bool write_frame(const graphics::FrameBuffer& frame) override;
    bool close() override;
    void abort() override;
    bool supports_alpha() const override { return true; }
    std::uint32_t resume_frame_index() const override { return resumed_frames_; }

private:
    void cleanup_written();

    std::filesystem::path directory_;
    std::string base_name_;
    PngSequenceOptions options_;
    VideoMetadata metadata_{};
    std::vector<std::filesystem::path> written_files_;
    std::uint32_t written_ = 0;
    std::uint32_t resumed_frames_ = 0;
    bool opened_ = false;
    bool closed_ = false;
    bool aborted_ = false;
};
} // namespace xel::exporting
