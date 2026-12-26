#include "export/frame_sink.hpp"

#include <utility>

namespace xel::exporting
{
bool FrameSink::validate_metadata(const VideoMetadata& metadata)
{
    if (metadata.width == 0 || metadata.height == 0) {
        fail("video metadata has zero dimensions");
        return false;
    }
    if (!(metadata.fps > 0.0f)) {
        fail("video metadata has invalid fps");
        return false;
    }
    if (metadata.frame_count == 0) {
        fail("video metadata has zero frame count");
        return false;
    }
    return true;
}

bool FrameSink::validate_frame(const VideoMetadata& metadata,
                               const graphics::FrameBuffer& frame, std::uint32_t written)
{
    if (!frame.valid() || frame.format != graphics::FrameFormat::RGBA8Srgb) {
        fail("frame buffer is invalid");
        return false;
    }
    if (frame.width != metadata.width || frame.height != metadata.height) {
        fail("frame dimensions do not match video metadata");
        return false;
    }
    if (written >= metadata.frame_count) {
        fail("frame count exceeds video metadata");
        return false;
    }
    return true;
}

void FrameSink::fail(std::string message)
{
    if (error_.empty()) error_ = std::move(message);
}

AsyncSinkWriter::AsyncSinkWriter(FrameSink& sink, std::size_t queue_capacity)
: sink_(sink), capacity_(queue_capacity == 0 ? 1 : queue_capacity)
{
}

AsyncSinkWriter::~AsyncSinkWriter()
{
    if (started_ && !finished_) {
        cancel();
    }
    if (worker_.joinable()) worker_.join();
}

bool AsyncSinkWriter::start(const VideoMetadata& metadata)
{
    std::lock_guard lock(mutex_);
    if (started_) {
        error_ = "sink writer already started";
        return false;
    }
    started_ = true;
    finished_ = false;
    closing_ = false;
    cancelled_ = false;
    failed_ = false;
    error_.clear();
    queue_.clear();
    written_ = 0;
    max_depth_ = 0;
    metadata_ = metadata;
    if (!sink_.open(metadata)) {
        failed_ = true;
        finished_ = true;
        error_ = sink_.error().empty() ? "sink open failed" : sink_.error();
        started_ = false;
        return false;
    }
    worker_ = std::thread([this] { worker_main(); });
    return true;
}

bool AsyncSinkWriter::submit(graphics::FrameBuffer frame)
{
    std::unique_lock lock(mutex_);
    if (!started_ || finished_ || failed_ || cancelled_ || closing_) {
        if (error_.empty()) error_ = "sink writer is not accepting frames";
        return false;
    }
    if (!frame.valid() || frame.format != graphics::FrameFormat::RGBA8Srgb) {
        error_ = "invalid frame submitted to sink writer";
        return false;
    }
    if (frame.width != metadata_.width || frame.height != metadata_.height) {
        error_ = "frame dimensions do not match video metadata";
        return false;
    }
    not_full_.wait(lock, [this] {
        return queue_.size() < capacity_ || failed_ || cancelled_ || closing_;
    });
    if (failed_ || cancelled_ || closing_) {
        if (error_.empty()) error_ = "sink writer stopped before frame submit";
        return false;
    }
    queue_.push_back(std::move(frame));
    if (queue_.size() > max_depth_) max_depth_ = queue_.size();
    not_empty_.notify_one();
    return true;
}

bool AsyncSinkWriter::try_submit(graphics::FrameBuffer&& frame)
{
    std::lock_guard lock(mutex_);
    if (!started_ || finished_ || failed_ || cancelled_ || closing_) {
        if (error_.empty()) error_ = "sink writer is not accepting frames";
        return false;
    }
    if (!frame.valid() || frame.format != graphics::FrameFormat::RGBA8Srgb) {
        error_ = "invalid frame submitted to sink writer";
        return false;
    }
    if (frame.width != metadata_.width || frame.height != metadata_.height) {
        error_ = "frame dimensions do not match video metadata";
        return false;
    }
    if (queue_.size() >= capacity_) return false;
    queue_.push_back(std::move(frame));
    if (queue_.size() > max_depth_) max_depth_ = queue_.size();
    not_empty_.notify_one();
    return true;
}

void AsyncSinkWriter::worker_main()
{
    for (;;) {
        graphics::FrameBuffer frame;
        {
            std::unique_lock lock(mutex_);
            not_empty_.wait(lock, [this] {
                return !queue_.empty() || closing_ || cancelled_ || failed_;
            });
            if (cancelled_ || failed_) break;
            if (queue_.empty()) {
                if (closing_) break;
                continue;
            }
            frame = std::move(queue_.front());
            queue_.pop_front();
            not_full_.notify_one();
        }

        const bool ok = sink_.write_frame(frame);
        if (!ok) {
            std::string message =
                sink_.error().empty() ? "sink write_frame failed" : sink_.error();
            {
                std::lock_guard lock(mutex_);
                failed_ = true;
                if (error_.empty()) error_ = std::move(message);
                queue_.clear();
                closing_ = true;
                not_full_.notify_all();
                not_empty_.notify_all();
            }
            sink_.abort();
            break;
        }
        {
            std::lock_guard lock(mutex_);
            ++written_;
        }
    }
}

bool AsyncSinkWriter::finish()
{
    {
        std::lock_guard lock(mutex_);
        if (!started_ || finished_) {
            if (error_.empty()) error_ = "sink writer is not running";
            return false;
        }
        closing_ = true;
        not_empty_.notify_all();
        not_full_.notify_all();
    }
    if (worker_.joinable()) worker_.join();

    std::string final_error;
    bool ok = false;
    {
        std::lock_guard lock(mutex_);
        if (failed_ || cancelled_) {
            final_error = error_;
            ok = false;
        } else {
            ok = true;
        }
    }
    if (ok) {
        if (!sink_.close()) {
            std::lock_guard lock(mutex_);
            failed_ = true;
            error_ = sink_.error().empty() ? "sink close failed" : sink_.error();
            final_error = error_;
            ok = false;
        }
    }
    {
        std::lock_guard lock(mutex_);
        finished_ = true;
        started_ = false;
        if (!ok && final_error.empty()) final_error = error_;
    }
    return ok;
}

bool AsyncSinkWriter::cancel()
{
    {
        std::lock_guard lock(mutex_);
        if (!started_) return false;
        cancelled_ = true;
        closing_ = true;
        queue_.clear();
        if (error_.empty()) error_ = "export canceled";
        not_full_.notify_all();
        not_empty_.notify_all();
    }
    if (worker_.joinable()) worker_.join();
    sink_.abort();
    {
        std::lock_guard lock(mutex_);
        finished_ = true;
        started_ = false;
        failed_ = true;
    }
    return true;
}

bool AsyncSinkWriter::failed() const
{
    std::lock_guard lock(mutex_);
    return failed_ || cancelled_ || !error_.empty();
}

std::string AsyncSinkWriter::error() const
{
    std::lock_guard lock(mutex_);
    return error_;
}

std::size_t AsyncSinkWriter::max_queue_depth() const
{
    std::lock_guard lock(mutex_);
    return max_depth_;
}

std::uint32_t AsyncSinkWriter::frames_written() const
{
    std::lock_guard lock(mutex_);
    return written_;
}
} // namespace xel::exporting
