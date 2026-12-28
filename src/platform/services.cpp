#include "platform/platform.hpp"

#include <atomic>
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
} // namespace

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

void set_window_backend_preference(WindowBackendPreference preference)
{
    preference_storage() = preference;
}

WindowBackendPreference window_backend_preference()
{
    return preference_storage();
}
} // namespace xel::platform
