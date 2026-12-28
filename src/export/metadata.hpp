#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace xel::exporting
{
struct Chapter
{
    double start_seconds = 0.0;
    double end_seconds = 0.0;
    std::string title;
};

struct SubtitleTrack
{
    std::string path;
    std::string language = "und";
    std::string title;
    // 封闭字幕扩展点：由具体容器/编码后端决定如何映射
    bool closed_caption = false;
};

struct ContainerMetadata
{
    std::string title;
    std::string comment;
    std::string timecode;
    std::string video_language = "und";
    std::vector<Chapter> chapters;
    std::vector<SubtitleTrack> subtitles;

    bool empty() const
    {
        return title.empty() && comment.empty() && timecode.empty() &&
               video_language == "und" && chapters.empty() && subtitles.empty();
    }
};

// FFmpeg metadata/chapter 文本的等号/分号/井号/反斜杠转义
std::string escape_ffmetadata(std::string_view text);

// 写 ffmetadata 章节文件 供 ffmpeg -i chapters.ffmeta -map_chapters 使用
bool write_ffmetadata_chapters(const std::string& path, const ContainerMetadata& metadata,
                               std::string& error);

// 追加标题/注释/时间码/视频语言 metadata 参数
void append_metadata_args(std::vector<std::string>& args, const ContainerMetadata& metadata);
// mov/mp4 使用 muxer -timecode 才能写入时间码轨 其他容器用 metadata 文本
void append_timecode_muxer_arg(std::vector<std::string>& args, const ContainerMetadata& metadata,
                               const std::string& output_path);

// 追加外挂字幕输入/映射/编码参数；first_input_index 是第一个字幕输入的输入序号
bool append_ffmpeg_subtitle_args(const ContainerMetadata& metadata, const std::string& output_path,
                                 std::size_t first_input_index, std::vector<std::string>& args,
                                 std::string& error);
} // namespace xel::exporting
