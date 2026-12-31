#pragma once

#include "platform/types.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xel::platform
{
// 系统服务抽象：文件对话框 / 系统主题 / 剪贴板 / 打开路径
// 默认实现按平台选择 也可由宿主/测试注入替换
class SystemServices
{
public:
    virtual ~SystemServices() = default;

    virtual bool clipboard_get(std::string& out) const = 0;
    virtual bool clipboard_set(std::string_view text) const = 0;
    virtual SystemTheme system_theme() const = 0;
    virtual FileDialogResult open_file(const FileDialogOptions& options) const = 0;
    virtual FileDialogResult save_file(const FileDialogOptions& options) const = 0;
    virtual bool open_path(std::string_view path) const = 0;
};

SystemServices& system_services();
void set_system_services(std::unique_ptr<SystemServices> services);
void reset_system_services();

bool clipboard_get_text(std::string& out);
bool clipboard_set_text(std::string_view text);
SystemTheme system_theme();
FileDialogResult open_file_dialog(const FileDialogOptions& options);
FileDialogResult save_file_dialog(const FileDialogOptions& options);
bool open_path(std::string_view path);

// 文件原子替换：先写临时文件 再替换目标
bool replace_file(std::string_view from, std::string_view to, std::string& error);

// 控制台中断回调：Ctrl+C / Ctrl+Break
using InterruptHandler = void (*)();
bool install_interrupt_handler(InterruptHandler handler);
void restore_interrupt_handler();

// 子进程：stdout/stderr 汇入日志文件 stdin 可接管道或空设备
struct ProcessOptions
{
    std::string executable;
    std::vector<std::string> args;
    std::string log_path;
    bool stdin_pipe = false;
};

class ChildProcess
{
public:
    ChildProcess();
    ~ChildProcess();
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    // 启动失败写 error（UTF-8）
    bool start(const ProcessOptions& options, std::string& error);
    // 写 stdin 管道 失败写 error
    bool write_stdin(const void* data, std::size_t bytes, std::string& error);
    void close_stdin();
    // 等待退出并取退出码
    bool wait(int& exit_code);
    // 终止并等待
    void terminate();
    bool valid() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// 窗口后端选择：Auto 默认 GLFW 桌面壳；Win32 后端可选
void set_window_backend_preference(WindowBackendPreference preference);
WindowBackendPreference window_backend_preference();
} // namespace xel::platform
