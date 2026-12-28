#include "export/metadata.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <system_error>

namespace xel::exporting
{
namespace
{
std::string lower_extension(const std::string& path)
{
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

std::string escape_value(std::string_view value)
{
    return escape_ffmetadata(value);
}
} // namespace

std::string escape_ffmetadata(std::string_view text)
{
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '\n' || c == '\r') {
            out.push_back(' ');
            continue;
        }
        if (c == '\\' || c == '=' || c == ';' || c == '#') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

bool write_ffmetadata_chapters(const std::string& path, const ContainerMetadata& metadata,
                               std::string& error)
{
    error.clear();
    if (metadata.chapters.empty()) {
        error = "no chapters to write";
        return false;
    }
    const std::filesystem::path target(path);
    if (target.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        if (ec) {
            error = "cannot create chapters directory: " + ec.message();
            return false;
        }
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot open chapters file: " + path;
        return false;
    }
    file << ";FFMETADATA1\n";
    for (const Chapter& chapter : metadata.chapters) {
        const long long start_ms =
            std::max<long long>(0, static_cast<long long>(std::llround(chapter.start_seconds * 1000.0)));
        long long end_ms =
            static_cast<long long>(std::llround(chapter.end_seconds * 1000.0));
        if (end_ms <= start_ms) end_ms = start_ms + 1000;
        file << "[CHAPTER]\n"
             << "TIMEBASE=1/1000\n"
             << "START=" << start_ms << "\n"
             << "END=" << end_ms << "\n"
             << "title=" << escape_value(chapter.title) << "\n";
    }
    file.flush();
    if (!file.good()) {
        file.close();
        std::error_code ec;
        std::filesystem::remove(path, ec);
        error = "chapters write failed: " + path;
        return false;
    }
    file.close();
    return true;
}

void append_metadata_args(std::vector<std::string>& args, const ContainerMetadata& metadata)
{
    if (!metadata.title.empty()) {
        args.push_back("-metadata");
        args.push_back("title=" + metadata.title);
    }
    if (!metadata.comment.empty()) {
        args.push_back("-metadata");
        args.push_back("comment=" + metadata.comment);
    }
    if (!metadata.timecode.empty()) {
        args.push_back("-metadata");
        args.push_back("timecode=" + metadata.timecode);
    }
    if (!metadata.video_language.empty() && metadata.video_language != "und") {
        args.push_back("-metadata:s:v:0");
        args.push_back("language=" + metadata.video_language);
    }
}

void append_timecode_muxer_arg(std::vector<std::string>& args, const ContainerMetadata& metadata,
                               const std::string& output_path)
{
    if (metadata.timecode.empty()) return;
    const std::string extension = lower_extension(output_path);
    if (extension == ".mp4" || extension == ".mov") {
        args.push_back("-timecode");
        args.push_back(metadata.timecode);
    }
}

bool append_ffmpeg_subtitle_args(const ContainerMetadata& metadata, const std::string& output_path,
                                 std::size_t first_input_index, std::vector<std::string>& args,
                                 std::string& error)
{
    error.clear();
    if (metadata.subtitles.empty()) return true;
    const std::string extension = lower_extension(output_path);
    const std::string audio_container = extension;
    if (audio_container == ".webm") {
        error = "webm subtitle muxing is not supported yet";
        return false;
    }
    for (const SubtitleTrack& track : metadata.subtitles) {
        if (track.path.empty()) {
            error = "subtitle track path is empty";
            return false;
        }
        const std::string sub_extension = lower_extension(track.path);
        std::string codec;
        if (sub_extension == ".srt") {
            codec = (extension == ".mp4" || extension == ".mov") ? "mov_text" : "srt";
        } else if (sub_extension == ".ass" || sub_extension == ".ssa") {
            codec = (extension == ".mp4" || extension == ".mov") ? "mov_text" : "ass";
        } else if (sub_extension == ".vtt") {
            codec = (extension == ".mp4" || extension == ".mov") ? "mov_text" : "webvtt";
        } else {
            error = "unsupported subtitle extension: " + track.path;
            return false;
        }
        args.push_back("-i");
        args.push_back(track.path);
        const std::size_t input_index = first_input_index + (&track - metadata.subtitles.data());
        args.push_back("-map");
        args.push_back(std::format("{}:s:0", input_index));
    }
    args.push_back("-c:s");
    if (extension == ".mp4" || extension == ".mov") args.push_back("mov_text");
    else if (extension == ".mkv") args.push_back("srt");
    else error = "unsupported subtitle container: " + output_path;
    if (!error.empty()) return false;
    for (std::size_t i = 0; i < metadata.subtitles.size(); ++i) {
        const SubtitleTrack& track = metadata.subtitles[i];
        args.push_back(std::format("-metadata:s:s:{}", i));
        args.push_back("language=" + (track.language.empty() ? "und" : track.language));
        if (!track.title.empty()) {
            args.push_back(std::format("-metadata:s:s:{}", i));
            args.push_back("title=" + track.title);
        }
        if (track.closed_caption) {
            args.push_back(std::format("-metadata:s:s:{}", i));
            args.push_back("handler_name=Closed Captions");
        }
    }
    return true;
}
} // namespace xel::exporting
