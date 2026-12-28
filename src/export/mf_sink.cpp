#include "export/mf_sink.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mfreadwrite.h>
#endif

namespace xel::exporting
{
namespace
{
#if defined(_WIN32)
std::wstring utf8_to_wide(std::string_view text)
{
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length);
    return out;
}

std::string hresult_message(const char* what, HRESULT hr)
{
    return std::format("{} failed (hr=0x{:08x})", what, static_cast<std::uint32_t>(hr));
}

std::uint32_t mf_bitrate_bps(const MfSinkOptions& options, const VideoMetadata& metadata)
{
    if (options.bitrate_kbps > 0) {
        return static_cast<std::uint32_t>(options.bitrate_kbps) * 1000u;
    }
    const double pixels_per_second =
        static_cast<double>(metadata.width) * metadata.height * metadata.fps;
    const double bpp = std::clamp(0.12 * std::pow(0.93, std::max(0, options.crf - 18)), 0.02, 0.40);
    const double bitrate = std::clamp(pixels_per_second * bpp, 300000.0, 40000000.0);
    return static_cast<std::uint32_t>(bitrate);
}

void set_media_type_video(IMFMediaType* type, const GUID& subtype, const VideoMetadata& metadata)
{
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, subtype);
    const std::uint64_t frame_size =
        (static_cast<std::uint64_t>(metadata.width) << 32) |
        static_cast<std::uint64_t>(metadata.height);
    type->SetUINT64(MF_MT_FRAME_SIZE, frame_size);
    const std::uint32_t rate = std::max<std::uint32_t>(
        1, static_cast<std::uint32_t>(std::lround(static_cast<double>(metadata.fps) * 1000.0)));
    const std::uint64_t frame_rate = (static_cast<std::uint64_t>(rate) << 32) | 1000ull;
    type->SetUINT64(MF_MT_FRAME_RATE, frame_rate);
    type->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, (1ull << 32) | 1ull);
    type->SetUINT32(MF_MT_INTERLACE_MODE, 2u); // Progressive
}
#endif
} // namespace

bool media_foundation_available()
{
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
}

MediaFoundationSink::MediaFoundationSink(std::string output_path, MfSinkOptions options)
: output_path_(std::move(output_path)), options_(options)
{
}

MediaFoundationSink::~MediaFoundationSink()
{
    if (opened_ && !closed_) abort();
}

void MediaFoundationSink::release_writer()
{
#if defined(_WIN32)
    if (writer_ != nullptr) {
        static_cast<IMFSinkWriter*>(writer_)->Release();
        writer_ = nullptr;
    }
#else
    writer_ = nullptr;
#endif
}

void MediaFoundationSink::shutdown_platform()
{
#if defined(_WIN32)
    release_writer();
    if (platform_started_) {
        MFShutdown();
        platform_started_ = false;
    }
    if (com_initialized_) {
        CoUninitialize();
        com_initialized_ = false;
    }
#endif
}

void MediaFoundationSink::cleanup_output()
{
    if (!output_path_.empty()) {
        std::error_code ec;
        std::filesystem::remove(output_path_, ec);
    }
}

bool MediaFoundationSink::open(const VideoMetadata& metadata)
{
    if (!validate_metadata(metadata)) return false;
#if !defined(_WIN32)
    (void)metadata;
    fail("Media Foundation is only available on Windows");
    return false;
#else
    if (options_.codec == VideoCodec::Vp9) {
        fail("Media Foundation sink supports H.264/HEVC only");
        return false;
    }
    if ((metadata.width % 2u) != 0u || (metadata.height % 2u) != 0u) {
        fail("Media Foundation sink requires even width and height");
        return false;
    }
    std::string color_error;
    if (!valid_color_config(options_.color, &color_error)) {
        fail(color_error);
        return false;
    }
    if (output_path_.empty()) {
        fail("Media Foundation output path is empty");
        return false;
    }
    const std::filesystem::path output_path(output_path_);
    if (output_path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(output_path.parent_path(), ec);
        if (ec) {
            fail("cannot create Media Foundation output directory: " + ec.message());
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::remove(output_path_, ec);

    const HRESULT co_hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(co_hr)) com_initialized_ = true;
    const HRESULT mf_hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(mf_hr)) {
        shutdown_platform();
        fail(hresult_message("MFStartup", mf_hr));
        return false;
    }
    platform_started_ = true;

    IMFAttributes* attributes = nullptr;
    HRESULT hr = MFCreateAttributes(&attributes, 3);
    if (FAILED(hr) || attributes == nullptr) {
        shutdown_platform();
        fail(hresult_message("MFCreateAttributes", hr));
        return false;
    }
    attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
    if (options_.hardware != HardwareEncoder::None) {
        attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    }

    const std::wstring wide_path = utf8_to_wide(std::filesystem::absolute(output_path).string());
    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL(wide_path.c_str(), nullptr, attributes, &writer);
    attributes->Release();
    if (FAILED(hr) || writer == nullptr) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("MFCreateSinkWriterFromURL", hr));
        return false;
    }
    writer_ = writer;

    IMFMediaType* output_type = nullptr;
    hr = MFCreateMediaType(&output_type);
    if (FAILED(hr) || output_type == nullptr) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("MFCreateMediaType(output)", hr));
        return false;
    }
    const GUID output_subtype =
        options_.codec == VideoCodec::H265 ? MFVideoFormat_HEVC : MFVideoFormat_H264;
    set_media_type_video(output_type, output_subtype, metadata);
    output_type->SetUINT32(MF_MT_AVG_BITRATE, mf_bitrate_bps(options_, metadata));
    DWORD stream_index = 0;
    hr = writer->AddStream(output_type, &stream_index);
    output_type->Release();
    if (FAILED(hr)) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("IMFSinkWriter::AddStream", hr));
        return false;
    }
    stream_index_ = static_cast<std::uint32_t>(stream_index);

    IMFMediaType* input_type = nullptr;
    hr = MFCreateMediaType(&input_type);
    if (FAILED(hr) || input_type == nullptr) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("MFCreateMediaType(input)", hr));
        return false;
    }
    set_media_type_video(input_type, MFVideoFormat_NV12, metadata);
    input_type->SetUINT32(MF_MT_DEFAULT_STRIDE, metadata.width);
    hr = writer->SetInputMediaType(stream_index_, input_type, nullptr);
    input_type->Release();
    if (FAILED(hr)) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("IMFSinkWriter::SetInputMediaType", hr));
        return false;
    }
    hr = writer->BeginWriting();
    if (FAILED(hr)) {
        shutdown_platform();
        cleanup_output();
        fail(hresult_message("IMFSinkWriter::BeginWriting", hr));
        return false;
    }

    metadata_ = metadata;
    sample_duration_ =
        std::max<std::int64_t>(1, static_cast<std::int64_t>(std::llround(10000000.0 / metadata.fps)));
    written_ = 0;
    nv12_.clear();
    opened_ = true;
    closed_ = false;
    aborted_ = false;
    return true;
#endif
}

bool MediaFoundationSink::write_frame(const graphics::FrameBuffer& frame)
{
    if (!opened_ || closed_ || aborted_) {
        fail("Media Foundation sink is not open");
        return false;
    }
    if (!validate_frame(metadata_, frame, written_)) return false;
#if !defined(_WIN32)
    fail("Media Foundation is only available on Windows");
    return false;
#else
    std::string color_error;
    if (!rgba_to_nv12(frame, options_.color, nv12_, color_error)) {
        fail(color_error);
        return false;
    }
    IMFSample* sample = nullptr;
    HRESULT hr = MFCreateSample(&sample);
    if (FAILED(hr) || sample == nullptr) {
        fail(hresult_message("MFCreateSample", hr));
        return false;
    }
    IMFMediaBuffer* buffer = nullptr;
    hr = MFCreateMemoryBuffer(static_cast<DWORD>(nv12_.size()), &buffer);
    if (FAILED(hr) || buffer == nullptr) {
        sample->Release();
        fail(hresult_message("MFCreateMemoryBuffer", hr));
        return false;
    }
    BYTE* raw = nullptr;
    DWORD max_length = 0;
    DWORD current_length = 0;
    hr = buffer->Lock(&raw, &max_length, &current_length);
    if (FAILED(hr) || raw == nullptr || max_length < nv12_.size()) {
        buffer->Release();
        sample->Release();
        fail(hresult_message("IMFMediaBuffer::Lock", hr));
        return false;
    }
    std::copy(nv12_.begin(), nv12_.end(), raw);
    buffer->Unlock();
    buffer->SetCurrentLength(static_cast<DWORD>(nv12_.size()));
    sample->AddBuffer(buffer);
    buffer->Release();
    const LONGLONG timestamp = static_cast<LONGLONG>(written_) * sample_duration_;
    sample->SetSampleTime(timestamp);
    sample->SetSampleDuration(sample_duration_);
    hr = static_cast<IMFSinkWriter*>(writer_)->WriteSample(stream_index_, sample);
    sample->Release();
    if (FAILED(hr)) {
        fail(hresult_message("IMFSinkWriter::WriteSample", hr));
        return false;
    }
    ++written_;
    return true;
#endif
}

bool MediaFoundationSink::close()
{
    if (!opened_ || closed_) {
        fail("Media Foundation sink is not open");
        return false;
    }
    closed_ = true;
    opened_ = false;
#if !defined(_WIN32)
    fail("Media Foundation is only available on Windows");
    return false;
#else
    bool ok = written_ == metadata_.frame_count;
    if (ok) {
        const HRESULT hr = static_cast<IMFSinkWriter*>(writer_)->Finalize();
        if (FAILED(hr)) {
            fail(hresult_message("IMFSinkWriter::Finalize", hr));
            ok = false;
        }
    } else if (error_.empty()) {
        fail("Media Foundation sink incomplete: wrote " + std::to_string(written_) + " of " +
             std::to_string(metadata_.frame_count));
    }
    shutdown_platform();
    std::error_code ec;
    const bool output_ok =
        std::filesystem::exists(output_path_, ec) &&
        std::filesystem::file_size(output_path_, ec) > 0;
    if (ok && output_ok) return true;
    if (error_.empty() && !output_ok) fail("Media Foundation did not produce a valid output file");
    cleanup_output();
    return false;
#endif
}

void MediaFoundationSink::abort()
{
    if (closed_ && !aborted_) return;
    aborted_ = true;
    opened_ = false;
    closed_ = true;
    shutdown_platform();
    cleanup_output();
    if (error_.empty()) fail("Media Foundation sink aborted");
}
} // namespace xel::exporting
