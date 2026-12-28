#include "export/ffmpeg_mux.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <string_view>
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
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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

std::string read_log_tail(const std::string& path, std::size_t max_bytes)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size <= 0) return {};
    const std::streamoff start =
        std::max<std::streamoff>(0, size - static_cast<std::streamoff>(max_bytes));
    file.seekg(start, std::ios::beg);
    std::string out(static_cast<std::size_t>(size - start), '\0');
    file.read(out.data(), static_cast<std::streamsize>(out.size()));
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ')) {
        out.pop_back();
    }
    return out;
}

void cleanup_mux_files(const std::string& output_path, const std::string& log_path)
{
    std::error_code ec;
    std::filesystem::remove(output_path, ec);
    ec.clear();
    std::filesystem::remove(log_path, ec);
}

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

std::wstring quote_windows_arg(const std::wstring& arg)
{
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (auto it = arg.begin();;) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(*it);
        }
        ++it;
    }
    out.push_back(L'"');
    return out;
}
#endif
} // namespace

bool build_ffmpeg_mux_args(const FfmpegMuxOptions& options, const std::string& video_path,
                           const std::string& audio_path, const std::string& output_path,
                           std::vector<std::string>& args, std::string& error)
{
    args.clear();
    error.clear();
    if (video_path.empty() || audio_path.empty() || output_path.empty()) {
        error = "mux paths must not be empty";
        return false;
    }
    if (options.audio_bitrate_kbps < 0) {
        error = "audio bitrate must not be negative";
        return false;
    }
    const std::string extension = lower_extension(output_path);
    args.reserve(44);
    args.push_back("-y");
    args.push_back("-hide_banner");
    args.push_back("-loglevel");
    args.push_back("error");
    args.push_back("-i");
    args.push_back(video_path);
    args.push_back("-i");
    args.push_back(audio_path);
    if (!options.metadata.subtitles.empty() &&
        !append_ffmpeg_subtitle_args(options.metadata, output_path, 2, args, error)) {
        return false;
    }
    args.push_back("-map");
    args.push_back("0:v:0");
    args.push_back("-map");
    args.push_back("1:a:0");
    args.push_back("-c:v");
    args.push_back("copy");
    if (extension == ".webm") {
        args.push_back("-c:a");
        args.push_back("libopus");
    } else {
        args.push_back("-c:a");
        args.push_back("aac");
    }
    if (options.audio_bitrate_kbps > 0) {
        args.push_back("-b:a");
        args.push_back(std::format("{}k", options.audio_bitrate_kbps));
    }
    args.push_back("-shortest");
    args.push_back("-map_metadata");
    args.push_back("0");
    args.push_back("-map_chapters");
    args.push_back("0");
    append_metadata_args(args, options.metadata);
    append_timecode_muxer_arg(args, options.metadata, output_path);
    if (extension == ".mp4" || extension == ".mov") {
        args.push_back("-movflags");
        args.push_back("+faststart");
    }
    args.push_back(output_path);
    return true;
}

bool mux_audio_video(const FfmpegMuxOptions& options, const std::string& video_path,
                     const std::string& audio_path, const std::string& output_path,
                     std::string& error)
{
    error.clear();
    std::vector<std::string> args;
    if (!build_ffmpeg_mux_args(options, video_path, audio_path, output_path, args, error)) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(video_path, ec)) {
        error = "mux video input does not exist: " + video_path;
        return false;
    }
    ec.clear();
    if (!std::filesystem::exists(audio_path, ec)) {
        error = "mux audio input does not exist: " + audio_path;
        return false;
    }
    const std::filesystem::path out_path(output_path);
    if (out_path.has_parent_path()) {
        ec.clear();
        std::filesystem::create_directories(out_path.parent_path(), ec);
        if (ec) {
            error = "cannot create mux output directory: " + ec.message();
            return false;
        }
    }
    const std::string log_path = output_path + ".mux.log";
    ec.clear();
    std::filesystem::remove(log_path, ec);
    std::filesystem::remove(output_path, ec);

#if defined(_WIN32)
    const std::wstring executable_w = utf8_to_wide(options.executable);
    if (executable_w.empty()) {
        error = "mux ffmpeg path is not valid UTF-8";
        return false;
    }
    std::wstring command_line = quote_windows_arg(executable_w);
    for (const std::string& arg : args) {
        command_line.push_back(L' ');
        command_line += quote_windows_arg(utf8_to_wide(arg));
    }

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    const std::wstring log_w = utf8_to_wide(log_path);
    HANDLE log_handle = CreateFileW(log_w.c_str(), GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes,
                                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log_handle == INVALID_HANDLE_VALUE) {
        error = "cannot create mux log file";
        return false;
    }
    HANDLE nul_handle = CreateFileW(L"NUL", GENERIC_READ,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = nul_handle;
    startup.hStdOutput = log_handle;
    startup.hStdError = log_handle;
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    CloseHandle(log_handle);
    if (nul_handle != INVALID_HANDLE_VALUE) CloseHandle(nul_handle);
    if (!created) {
        const DWORD code = GetLastError();
        cleanup_mux_files(output_path, log_path);
        error = "failed to start ffmpeg mux: error " + std::to_string(code);
        return false;
    }
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD exit_code = 1;
    GetExitCodeProcess(process.hProcess, &exit_code);
    CloseHandle(process.hProcess);
    const bool exit_ok = exit_code == 0;
    const std::string tail = read_log_tail(log_path, 2048);
#else
    const int log_fd = ::open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (log_fd < 0) {
        error = "cannot create mux log file";
        return false;
    }
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(options.executable.c_str()));
    for (std::string& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        ::close(log_fd);
        cleanup_mux_files(output_path, log_path);
        error = "failed to fork ffmpeg mux";
        return false;
    }
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_RDONLY);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            ::close(devnull);
        }
        dup2(log_fd, STDOUT_FILENO);
        dup2(log_fd, STDERR_FILENO);
        ::close(log_fd);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    ::close(log_fd);
    int status = 0;
    int rc = 0;
    do {
        rc = waitpid(pid, &status, 0);
    } while (rc < 0 && errno == EINTR);
    const bool exit_ok = rc >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    const std::string tail = read_log_tail(log_path, 2048);
#endif

    ec.clear();
    const bool output_ok = std::filesystem::exists(output_path, ec) &&
                           std::filesystem::file_size(output_path, ec) > 0;
    if (!exit_ok || !output_ok) {
        cleanup_mux_files(output_path, log_path);
        if (!exit_ok) {
            error = "ffmpeg mux failed";
            if (!tail.empty()) error += ": " + tail;
        } else {
            error = "ffmpeg mux did not produce a valid output file";
        }
        return false;
    }
    ec.clear();
    std::filesystem::remove(log_path, ec);
    return true;
}
} // namespace xel::exporting
