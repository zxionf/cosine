#pragma once

#include "platform/types.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace xel::platform
{
// 系统服务抽象：文件对话框 / 系统主题 / 剪贴板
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
};

SystemServices& system_services();
void set_system_services(std::unique_ptr<SystemServices> services);
void reset_system_services();

bool clipboard_get_text(std::string& out);
bool clipboard_set_text(std::string_view text);
SystemTheme system_theme();
FileDialogResult open_file_dialog(const FileDialogOptions& options);
FileDialogResult save_file_dialog(const FileDialogOptions& options);

// 窗口后端选择：Auto 默认 GLFW 桌面壳；Win32 后端可选
void set_window_backend_preference(WindowBackendPreference preference);
WindowBackendPreference window_backend_preference();
} // namespace xel::platform
