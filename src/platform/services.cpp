#include "platform/platform.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace xel::platform
{
namespace
{
class StubSystemServices final : public SystemServices
{
public:
    bool clipboard_get(std::string&) const override { return false; }
    bool clipboard_set(std::string_view) const override { return false; }
    SystemTheme system_theme() const override { return SystemTheme::Unknown; }
    FileDialogResult open_file(const FileDialogOptions&) const override { return {}; }
    FileDialogResult save_file(const FileDialogOptions&) const override { return {}; }
    bool open_path(std::string_view) const override { return false; }
};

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

std::string wide_to_utf8(std::wstring_view text)
{
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0,
                                           nullptr, nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), length, nullptr, nullptr);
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

std::vector<wchar_t> build_filter(const FileDialogOptions& options)
{
    std::vector<wchar_t> filter;
    const auto append_string = [&filter](const std::wstring& value) {
        filter.insert(filter.end(), value.begin(), value.end());
        filter.push_back(L'\0');
    };
    if (options.filters.empty()) {
        append_string(L"All Files (*.*)");
        append_string(L"*.*");
    } else {
        for (const FileFilter& item : options.filters) {
            append_string(utf8_to_wide(item.label.empty() ? "Files" : item.label));
            append_string(utf8_to_wide(item.patterns.empty() ? "*.*" : item.patterns));
        }
    }
    filter.push_back(L'\0');
    return filter;
}

class WindowsSystemServices final : public SystemServices
{
public:
    bool clipboard_get(std::string& out) const override
    {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return false;
        if (!OpenClipboard(nullptr)) return false;
        HANDLE handle = GetClipboardData(CF_UNICODETEXT);
        if (handle == nullptr) {
            CloseClipboard();
            return false;
        }
        const wchar_t* text = static_cast<const wchar_t*>(GlobalLock(handle));
        if (text == nullptr) {
            CloseClipboard();
            return false;
        }
        out = wide_to_utf8(text);
        GlobalUnlock(handle);
        CloseClipboard();
        return true;
    }

    bool clipboard_set(std::string_view text) const override
    {
        const std::wstring wide = utf8_to_wide(text);
        const std::size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
        if (!OpenClipboard(nullptr)) return false;
        EmptyClipboard();
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (memory == nullptr) {
            CloseClipboard();
            return false;
        }
        void* data = GlobalLock(memory);
        if (data == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        std::memcpy(data, wide.c_str(), bytes);
        GlobalUnlock(memory);
        if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        CloseClipboard();
        return true;
    }

    SystemTheme system_theme() const override
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
                          L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                          0, KEY_READ, &key) != ERROR_SUCCESS) {
            return SystemTheme::Unknown;
        }
        DWORD value = 1;
        DWORD size = sizeof(value);
        DWORD type = 0;
        const LONG result = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, &type,
                                             reinterpret_cast<BYTE*>(&value), &size);
        RegCloseKey(key);
        if (result != ERROR_SUCCESS || type != REG_DWORD) return SystemTheme::Unknown;
        return value == 0 ? SystemTheme::Dark : SystemTheme::Light;
    }

    FileDialogResult open_file(const FileDialogOptions& options) const override
    {
        return show_dialog(options, false);
    }

    FileDialogResult save_file(const FileDialogOptions& options) const override
    {
        return show_dialog(options, true);
    }

    bool open_path(std::string_view path) const override
    {
        const std::wstring wide = utf8_to_wide(path);
        if (wide.empty()) return false;
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr,
                                               SW_SHOWNORMAL);
        return reinterpret_cast<std::intptr_t>(result) > 32;
    }

private:
    FileDialogResult show_dialog(const FileDialogOptions& options, bool save) const
    {
        FileDialogResult result;
        result.supported = true;
        wchar_t buffer[2048] = {};
        const std::wstring default_name = utf8_to_wide(options.default_name);
        if (!default_name.empty()) {
            const std::size_t count =
                default_name.size() < (sizeof(buffer) / sizeof(buffer[0]) - 1)
                    ? default_name.size()
                    : (sizeof(buffer) / sizeof(buffer[0]) - 1);
            std::wmemcpy(buffer, default_name.data(), count);
            buffer[count] = L'\0';
        }
        const std::wstring title = utf8_to_wide(options.title);
        const std::wstring initial_dir = utf8_to_wide(options.initial_directory);
        const std::wstring default_ext = utf8_to_wide(options.default_extension);
        std::vector<wchar_t> filter = build_filter(options);

        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = GetActiveWindow() != nullptr ? GetActiveWindow() : GetForegroundWindow();
        dialog.lpstrFilter = filter.data();
        dialog.lpstrFile = buffer;
        dialog.nMaxFile = static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0]));
        dialog.lpstrTitle = title.empty() ? nullptr : title.c_str();
        dialog.lpstrInitialDir = initial_dir.empty() ? nullptr : initial_dir.c_str();
        dialog.lpstrDefExt = default_ext.empty() ? nullptr : default_ext.c_str();
        dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (save) {
            dialog.Flags |= OFN_OVERWRITEPROMPT;
        } else {
            dialog.Flags |= OFN_FILEMUSTEXIST;
        }
        const BOOL ok = save ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog);
        if (!ok) return result;
        result.accepted = true;
        result.path = wide_to_utf8(buffer);
        return result;
    }
};
#endif

std::mutex& services_mutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unique_ptr<SystemServices>& services_storage()
{
    static std::unique_ptr<SystemServices> services;
    return services;
}

std::unique_ptr<SystemServices> make_default_services()
{
#if defined(_WIN32)
    return std::make_unique<WindowsSystemServices>();
#else
    return std::make_unique<StubSystemServices>();
#endif
}

WindowBackendPreference& preference_storage()
{
    static WindowBackendPreference preference = WindowBackendPreference::Auto;
    return preference;
}

InterruptHandler g_interrupt_handler = nullptr;

#if defined(_WIN32)
BOOL WINAPI console_ctrl_handler(DWORD type)
{
    if (g_interrupt_handler == nullptr) return FALSE;
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
        g_interrupt_handler();
        return TRUE;
    }
    return FALSE;
}
#else
void posix_signal_handler(int)
{
    if (g_interrupt_handler != nullptr) g_interrupt_handler();
}
#endif
} // namespace

struct ChildProcess::Impl
{
#if defined(_WIN32)
    HANDLE process = nullptr;
    HANDLE stdin_handle = nullptr;
#else
    int pid = -1;
    int stdin_fd = -1;
#endif
};

ChildProcess::ChildProcess() = default;

ChildProcess::~ChildProcess()
{
    close_stdin();
    terminate();
}

bool ChildProcess::start(const ProcessOptions& options, std::string& error)
{
    error.clear();
    if (impl_ && valid()) {
        error = "process already started";
        return false;
    }
#if defined(_WIN32)
    const std::wstring executable_w = utf8_to_wide(options.executable);
    if (executable_w.empty()) {
        error = "process executable path is not valid UTF-8";
        return false;
    }
    std::wstring command_line = quote_windows_arg(executable_w);
    for (const std::string& arg : options.args) {
        const std::wstring arg_w = utf8_to_wide(arg);
        if (arg_w.empty() && !arg.empty()) {
            error = "process argument is not valid UTF-8";
            return false;
        }
        command_line.push_back(L' ');
        command_line += quote_windows_arg(arg_w);
    }
    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    const auto open_null = [&attributes](DWORD access) {
        return CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    };
    HANDLE log_handle = INVALID_HANDLE_VALUE;
    if (options.log_path.empty()) {
        log_handle = open_null(GENERIC_WRITE);
        if (log_handle == INVALID_HANDLE_VALUE) {
            error = "cannot open process log device";
            return false;
        }
    } else {
        const std::wstring log_w = utf8_to_wide(options.log_path);
        if (log_w.empty()) {
            error = "process log path is not valid UTF-8";
            return false;
        }
        log_handle = CreateFileW(log_w.c_str(), GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, &attributes,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (log_handle == INVALID_HANDLE_VALUE) {
            error = "cannot create process log file";
            return false;
        }
    }
    HANDLE input_handle = INVALID_HANDLE_VALUE;
    HANDLE stdin_write = INVALID_HANDLE_VALUE;
    if (options.stdin_pipe) {
        if (!CreatePipe(&input_handle, &stdin_write, &attributes, 0)) {
            CloseHandle(log_handle);
            error = "cannot create process stdin pipe";
            return false;
        }
        if (!SetHandleInformation(stdin_write, HANDLE_FLAG_INHERIT, 0)) {
            CloseHandle(input_handle);
            CloseHandle(stdin_write);
            CloseHandle(log_handle);
            error = "cannot isolate process stdin pipe";
            return false;
        }
    } else {
        input_handle = open_null(GENERIC_READ);
        if (input_handle == INVALID_HANDLE_VALUE) {
            CloseHandle(log_handle);
            error = "cannot open process null input";
            return false;
        }
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input_handle;
    startup.hStdOutput = log_handle;
    startup.hStdError = log_handle;
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(nullptr, command_line.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process);
    CloseHandle(input_handle);
    CloseHandle(log_handle);
    if (!created) {
        const DWORD code = GetLastError();
        if (stdin_write != INVALID_HANDLE_VALUE) CloseHandle(stdin_write);
        error = "error " + std::to_string(code);
        return false;
    }
    CloseHandle(process.hThread);
    impl_ = std::make_unique<Impl>();
    impl_->process = process.hProcess;
    impl_->stdin_handle = stdin_write == INVALID_HANDLE_VALUE ? nullptr : stdin_write;
    return true;
#else
    int pipe_fds[2] = {-1, -1};
    if (options.stdin_pipe && pipe(pipe_fds) != 0) {
        error = "cannot create process stdin pipe: " + std::string(std::strerror(errno));
        return false;
    }
    int log_fd = -1;
    if (options.log_path.empty()) {
        log_fd = ::open("/dev/null", O_WRONLY);
    } else {
        log_fd = ::open(options.log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    }
    if (log_fd < 0) {
        error = "cannot create process log file: " + std::string(std::strerror(errno));
        if (pipe_fds[0] >= 0) ::close(pipe_fds[0]);
        if (pipe_fds[1] >= 0) ::close(pipe_fds[1]);
        return false;
    }
    int null_fd = -1;
    if (!options.stdin_pipe) {
        null_fd = ::open("/dev/null", O_RDONLY);
        if (null_fd < 0) {
            error = "cannot open process null input: " + std::string(std::strerror(errno));
            ::close(log_fd);
            return false;
        }
    }
    std::vector<std::string> argv_storage;
    argv_storage.reserve(options.args.size() + 1);
    argv_storage.push_back(options.executable);
    for (const std::string& arg : options.args) argv_storage.push_back(arg);
    std::vector<char*> argv;
    argv.reserve(argv_storage.size() + 1);
    for (std::string& item : argv_storage) argv.push_back(item.data());
    argv.push_back(nullptr);
    const pid_t pid = fork();
    if (pid < 0) {
        error = "failed to fork process: " + std::string(std::strerror(errno));
        if (pipe_fds[0] >= 0) ::close(pipe_fds[0]);
        if (pipe_fds[1] >= 0) ::close(pipe_fds[1]);
        if (null_fd >= 0) ::close(null_fd);
        ::close(log_fd);
        return false;
    }
    if (pid == 0) {
        if (options.stdin_pipe) {
            dup2(pipe_fds[0], STDIN_FILENO);
            ::close(pipe_fds[0]);
            ::close(pipe_fds[1]);
        } else if (null_fd >= 0) {
            dup2(null_fd, STDIN_FILENO);
            ::close(null_fd);
        }
        dup2(log_fd, STDOUT_FILENO);
        dup2(log_fd, STDERR_FILENO);
        ::close(log_fd);
        execvp(argv[0], argv.data());
        _exit(127);
    }
    if (options.stdin_pipe) {
        ::close(pipe_fds[0]);
    }
    if (null_fd >= 0) ::close(null_fd);
    ::close(log_fd);
    impl_ = std::make_unique<Impl>();
    impl_->pid = pid;
    impl_->stdin_fd = options.stdin_pipe ? pipe_fds[1] : -1;
    return true;
#endif
}

bool ChildProcess::write_stdin(const void* data, std::size_t bytes, std::string& error)
{
    error.clear();
    const auto* bytes_ptr = static_cast<const unsigned char*>(data);
#if defined(_WIN32)
    if (!impl_ || impl_->stdin_handle == nullptr) {
        error = "process stdin is closed";
        return false;
    }
    std::size_t offset = 0;
    while (offset < bytes) {
        const DWORD chunk =
            static_cast<DWORD>(std::min<std::size_t>(bytes - offset, 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(impl_->stdin_handle, bytes_ptr + offset, chunk, &written, nullptr) ||
            written == 0) {
            error = "error " + std::to_string(GetLastError());
            return false;
        }
        offset += written;
    }
    return true;
#else
    if (!impl_ || impl_->stdin_fd < 0) {
        error = "process stdin is closed";
        return false;
    }
    std::size_t offset = 0;
    while (offset < bytes) {
        const ssize_t written = ::write(impl_->stdin_fd, bytes_ptr + offset, bytes - offset);
        if (written <= 0) {
            if (written < 0 && errno == EINTR) continue;
            if (written == 0) error = "write returned 0";
            else error = "write failed: " + std::string(std::strerror(errno));
            return false;
        }
        offset += static_cast<std::size_t>(written);
    }
    return true;
#endif
}

void ChildProcess::close_stdin()
{
    if (!impl_) return;
#if defined(_WIN32)
    if (impl_->stdin_handle != nullptr) {
        CloseHandle(impl_->stdin_handle);
        impl_->stdin_handle = nullptr;
    }
#else
    if (impl_->stdin_fd >= 0) {
        ::close(impl_->stdin_fd);
        impl_->stdin_fd = -1;
    }
#endif
}

bool ChildProcess::wait(int& exit_code)
{
    if (!impl_ || !valid()) return false;
#if defined(_WIN32)
    WaitForSingleObject(impl_->process, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(impl_->process, &code);
    CloseHandle(impl_->process);
    impl_->process = nullptr;
    exit_code = static_cast<int>(code);
    return true;
#else
    int status = 0;
    int rc = 0;
    do {
        rc = waitpid(impl_->pid, &status, 0);
    } while (rc < 0 && errno == EINTR);
    impl_->pid = -1;
    if (rc < 0) return false;
    if (WIFEXITED(status)) exit_code = WEXITSTATUS(status);
    else if (WIFSIGNALED(status)) exit_code = 128 + WTERMSIG(status);
    else exit_code = 1;
    return true;
#endif
}

void ChildProcess::terminate()
{
    if (!impl_) return;
#if defined(_WIN32)
    if (impl_->process != nullptr) {
        TerminateProcess(impl_->process, 1);
        WaitForSingleObject(impl_->process, INFINITE);
        CloseHandle(impl_->process);
        impl_->process = nullptr;
    }
#else
    if (impl_->pid > 0) {
        kill(impl_->pid, SIGTERM);
        int status = 0;
        while (waitpid(impl_->pid, &status, 0) < 0 && errno == EINTR) {}
        impl_->pid = -1;
    }
#endif
}

bool ChildProcess::valid() const
{
    if (!impl_) return false;
#if defined(_WIN32)
    return impl_->process != nullptr;
#else
    return impl_->pid > 0;
#endif
}

bool replace_file(std::string_view from, std::string_view to, std::string& error)
{
    error.clear();
#if defined(_WIN32)
    const std::wstring from_w = utf8_to_wide(from);
    const std::wstring to_w = utf8_to_wide(to);
    if (from_w.empty() || to_w.empty()) {
        error = "path is not valid UTF-8";
        return false;
    }
    if (!MoveFileExW(from_w.c_str(), to_w.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        error = "error " + std::to_string(GetLastError());
        return false;
    }
    return true;
#else
    std::error_code ec;
    std::filesystem::rename(std::string(from), std::string(to), ec);
    if (ec) {
        error = ec.message();
        return false;
    }
    return true;
#endif
}

bool install_interrupt_handler(InterruptHandler handler)
{
    g_interrupt_handler = handler;
#if defined(_WIN32)
    return SetConsoleCtrlHandler(console_ctrl_handler, TRUE) != 0;
#else
    struct sigaction action {};
    action.sa_handler = posix_signal_handler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    return sigaction(SIGINT, &action, nullptr) == 0;
#endif
}

void restore_interrupt_handler()
{
#if defined(_WIN32)
    SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
#else
    struct sigaction action {};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    action.sa_flags = 0;
    sigaction(SIGINT, &action, nullptr);
#endif
    g_interrupt_handler = nullptr;
}

const char* window_backend_name(WindowBackendPreference preference)
{
    switch (preference) {
        case WindowBackendPreference::Auto: return "auto";
        case WindowBackendPreference::Glfw: return "glfw";
        case WindowBackendPreference::Win32: return "win32";
    }
    return "unknown";
}

SystemServices& system_services()
{
    std::lock_guard lock(services_mutex());
    auto& services = services_storage();
    if (!services) services = make_default_services();
    return *services;
}

void set_system_services(std::unique_ptr<SystemServices> services)
{
    std::lock_guard lock(services_mutex());
    services_storage() = std::move(services);
}

void reset_system_services()
{
    std::lock_guard lock(services_mutex());
    services_storage().reset();
}

bool clipboard_get_text(std::string& out)
{
    return system_services().clipboard_get(out);
}

bool clipboard_set_text(std::string_view text)
{
    return system_services().clipboard_set(text);
}

SystemTheme system_theme()
{
    return system_services().system_theme();
}

FileDialogResult open_file_dialog(const FileDialogOptions& options)
{
    return system_services().open_file(options);
}

FileDialogResult save_file_dialog(const FileDialogOptions& options)
{
    return system_services().save_file(options);
}

bool open_path(std::string_view path)
{
    return system_services().open_path(path);
}

void set_window_backend_preference(WindowBackendPreference preference)
{
    preference_storage() = preference;
}

WindowBackendPreference window_backend_preference()
{
    return preference_storage();
}
} // namespace xel::platform
