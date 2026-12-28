#pragma once

#include "graphics/frame_buffer.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace xel::exporting
{
struct VideoMetadata
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float fps = 30.0f;
    std::uint32_t frame_count = 0;
    bool premultiplied_alpha = true;
};

// 帧输出端点：与渲染端解耦 只接收已捕获的 RGBA8Srgb FrameBuffer
class FrameSink
{
public:
    virtual ~FrameSink() = default;

    virtual bool open(const VideoMetadata& metadata) = 0;
    virtual bool write_frame(const graphics::FrameBuffer& frame) = 0;
    virtual bool close() = 0;
    // 失败/取消时清理半成品 默认无操作
    virtual void abort() {}
    // 是否保留 RGBA alpha 通道：视频编码器默认合成到背景
    virtual bool supports_alpha() const { return false; }
    // 断点续渲：open 后已存在的连续帧数 非连续序列 Sink 返回 0
    virtual std::uint32_t resume_frame_index() const { return 0; }

    const std::string& error() const { return error_; }
    bool failed() const { return !error_.empty(); }

protected:
    bool validate_metadata(const VideoMetadata& metadata);
    bool validate_frame(const VideoMetadata& metadata, const graphics::FrameBuffer& frame,
                        std::uint32_t written);
    void fail(std::string message);

    std::string error_;
};

// 有界队列 + 独立 writer 线程：渲染端只负责提交帧 编码不阻塞渲染主路径
class AsyncSinkWriter
{
public:
    explicit AsyncSinkWriter(FrameSink& sink, std::size_t queue_capacity = 4);
    ~AsyncSinkWriter();

    AsyncSinkWriter(const AsyncSinkWriter&) = delete;
    AsyncSinkWriter& operator=(const AsyncSinkWriter&) = delete;

    bool start(const VideoMetadata& metadata);
    // 队列满时等待 writer 消费 形成有界背压
    bool submit(graphics::FrameBuffer frame);
    // 队列满立即失败 不阻塞；失败时不消费调用方的帧
    bool try_submit(graphics::FrameBuffer&& frame);
    bool finish();
    bool cancel();

    bool failed() const;
    std::string error() const;
    std::size_t max_queue_depth() const;
    std::uint32_t frames_written() const;
    std::size_t queue_capacity() const { return capacity_; }

private:
    void worker_main();

    FrameSink& sink_;
    std::size_t capacity_ = 4;
    VideoMetadata metadata_{};
    std::deque<graphics::FrameBuffer> queue_;
    mutable std::mutex mutex_;
    std::condition_variable not_empty_;
    std::condition_variable not_full_;
    std::thread worker_;
    bool started_ = false;
    bool finished_ = false;
    bool closing_ = false;
    bool cancelled_ = false;
    bool failed_ = false;
    std::uint32_t written_ = 0;
    std::size_t max_depth_ = 0;
    std::string error_;
};
} // namespace xel::exporting
