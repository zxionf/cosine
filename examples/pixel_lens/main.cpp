// pixel_lens：独立 Win32 像素放大镜
// 通过 Windows Graphics Capture 按窗口抓取画面 再用 GDI 面板显示最近邻放大结果
// 启动：pixel_lens --launch <app.exe> [args...] / --pid <pid> / --title <substring>
// 无参数时附加到当前前台窗口
// 运行：Follow 跟随鼠标 / Lock 后拖拽桌面区域锁定放大位置 / 2x 4x 8x 16x / Grid / Freeze
// 环境变量：COSINE_EXIT_AFTER=秒 冒烟自动退出；COSINE_PIXEL_LENS_ZOOM=2|4|8|16

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
// MinGW WIDL 头把 boolean 和 BYTE 视为同一类型 跳过重复的 IReference<boolean> 特化
#define ____FIReference_1_boolean_INTERFACE_DEFINED__
#include <windows.h>
#include <windowsx.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <roapi.h>
#include <hstring.h>
#include <inspectable.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.h>
#include <windows.graphics.directx.direct3d11.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

extern "C" HRESULT WINAPI CreateDirect3D11DeviceFromDXGIDevice(
    IDXGIDevice* dxgiDevice, IInspectable** graphicsDevice);
extern "C" HRESULT WINAPI WindowsCreateString(LPCWSTR sourceString, UINT32 length,
                                              HSTRING* string);
extern "C" HRESULT WINAPI WindowsDeleteString(HSTRING string);

namespace
{
using Microsoft::WRL::ComPtr;
namespace wgc = ABI::Windows::Graphics::Capture;
namespace wgdx = ABI::Windows::Graphics::DirectX;
namespace wgdx11 = ABI::Windows::Graphics::DirectX::Direct3D11;

constexpr int kContentW = 320;
constexpr int kContentH = 176;
constexpr int kPanelW = 336;
constexpr int kPanelH = 258;
constexpr int kPad = 8;
constexpr int kContentTop = 28;
constexpr int kControlsTop = 210;
constexpr int kControlsH = 20;
constexpr int kInfoTop = 234;
constexpr int kInfoH = 16;
constexpr int kButtonGap = 4;
constexpr int kStagingW = kContentW / 2;
constexpr int kStagingH = kContentH / 2;

constexpr COLORREF kColBg = RGB(0x14, 0x17, 0x1D);
constexpr COLORREF kColHeader = RGB(0x1D, 0x22, 0x2B);
constexpr COLORREF kColBorder = RGB(0x3A, 0x44, 0x52);
constexpr COLORREF kColText = RGB(0xD7, 0xDA, 0xE0);
constexpr COLORREF kColMuted = RGB(0x89, 0x93, 0xA4);
constexpr COLORREF kColAccent = RGB(0xD9, 0x8B, 0x32);
constexpr COLORREF kColButton = RGB(0x25, 0x2C, 0x37);
constexpr COLORREF kColButtonOn = RGB(0x4A, 0x38, 0x21);
constexpr COLORREF kColGrid = RGB(0x4A, 0x53, 0x61);

struct HString
{
    HSTRING value = nullptr;
    explicit HString(const wchar_t* text)
    {
        if (text != nullptr) {
            WindowsCreateString(text, static_cast<UINT32>(std::wcslen(text)), &value);
        }
    }
    ~HString()
    {
        if (value != nullptr) WindowsDeleteString(value);
    }
    HString(const HString&) = delete;
    HString& operator=(const HString&) = delete;
};

struct DxgiAccessVtbl
{
    HRESULT(STDMETHODCALLTYPE* QueryInterface)(void* self, REFIID iid, void** out);
    ULONG(STDMETHODCALLTYPE* AddRef)(void* self);
    ULONG(STDMETHODCALLTYPE* Release)(void* self);
    HRESULT(STDMETHODCALLTYPE* GetInterface)(void* self, REFIID iid, void** out);
};
constexpr GUID kDxgiAccessIid = {0xa9b3d012, 0x3df2, 0x4ee3,
                                {0xb8, 0xd1, 0x86, 0x95, 0xf4, 0x57, 0xd3, 0xc1}};
constexpr GUID kTexture2dIid = {0x6f15aaf2, 0xd208, 0x4e89,
                                {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}};
constexpr GUID kCaptureItemInteropIid = {0x3628e81b, 0x3cac, 0x4c60,
                                          {0xb7, 0xf4, 0x23, 0xce, 0x0e, 0x0c, 0x33, 0x56}};
constexpr GUID kCaptureItemIid = {0x79c3f95b, 0x31f7, 0x4ec2,
                                   {0xa4, 0x64, 0x63, 0x2e, 0xf5, 0xd3, 0x07, 0x60}};
constexpr GUID kFramePoolStaticsIid = {0x7784056a, 0x67aa, 0x4d53,
                                        {0xae, 0x54, 0x10, 0x88, 0xd5, 0xa8, 0xca, 0x21}};
constexpr GUID kFramePoolStatics2Iid = {0x589b103f, 0x6bbc, 0x5df5,
                                         {0xa9, 0x91, 0x02, 0xe2, 0x8b, 0x3b, 0x66, 0xd5}};

struct RectI
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool contains(int px, int py) const
    {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

std::wstring utf8_to_wide(std::string_view text)
{
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        out.data(), length);
    return out;
}

std::wstring lower_wide(std::wstring text)
{
    for (wchar_t& c : text) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return text;
}

std::wstring quote_arg(const std::wstring& arg)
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

void enable_per_monitor_dpi()
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        using SetContextFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetContextFn>(
            reinterpret_cast<void*>(GetProcAddress(user32, "SetProcessDpiAwarenessContext")));
        if (fn != nullptr && fn(reinterpret_cast<HANDLE>(-4))) return;
    }
    SetProcessDPIAware();
}

struct FindWindowData
{
    DWORD pid = 0;
    std::wstring title_part;
    HWND best = nullptr;
    long long best_area = 0;
};

BOOL CALLBACK enum_windows_proc(HWND hwnd, LPARAM lparam)
{
    auto* data = reinterpret_cast<FindWindowData*>(lparam);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect)) return TRUE;
    const long long width = rect.right - rect.left;
    const long long height = rect.bottom - rect.top;
    if (width < 32 || height < 32) return TRUE;
    wchar_t class_name[64] = {};
    GetClassNameW(hwnd, class_name, 63);
    if (std::wcscmp(class_name, L"ConsoleWindowClass") == 0) return TRUE;

    if (data->pid != 0) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != data->pid) return TRUE;
    }
    if (!data->title_part.empty()) {
        wchar_t title[512] = {};
        GetWindowTextW(hwnd, title, 511);
        const std::wstring lowered = lower_wide(title);
        if (lowered.find(lower_wide(data->title_part)) == std::wstring::npos) return TRUE;
    }
    const long long area = width * height;
    if (area > data->best_area) {
        data->best_area = area;
        data->best = hwnd;
    }
    return TRUE;
}

HWND find_target_window(DWORD pid, const std::wstring& title_part)
{
    FindWindowData data;
    data.pid = pid;
    data.title_part = title_part;
    EnumWindows(enum_windows_proc, reinterpret_cast<LPARAM>(&data));
    return data.best;
}

struct LensApp
{
    HWND lens_hwnd = nullptr;
    HWND target_hwnd = nullptr;
    HANDLE launched_process = nullptr;
    bool launched = false;

    ComPtr<ID3D11Device> d3d_device;
    ComPtr<ID3D11DeviceContext> d3d_context;
    ComPtr<wgdx11::IDirect3DDevice> capture_device;
    ComPtr<wgc::IGraphicsCaptureItem> capture_item;
    ComPtr<wgc::IDirect3D11CaptureFramePool> frame_pool;
    ComPtr<wgc::IGraphicsCaptureSession> capture_session;
    ComPtr<wgc::IDirect3D11CaptureFrame> held_frame;
    ComPtr<ID3D11Texture2D> held_texture;
    ComPtr<ID3D11Texture2D> frozen_texture;
    ComPtr<ID3D11Texture2D> staging_texture;
    uint32_t frame_width = 0;
    uint32_t frame_height = 0;

    int zoom = 8;
    bool locked = false;
    bool grid = true;
    bool freeze = false;
    bool selecting = false;
    bool dragging_panel = false;
    POINT drag_offset{};
    POINT locked_center{};
    POINT follow_center{};
    bool has_center = false;
    POINT frame_origin{};
    bool cursor_in_lens = false;
    HHOOK mouse_hook = nullptr;
    ULONGLONG start_ms = 0;
    double exit_after = 0.0;

    HDC memdc = nullptr;
    HBITMAP dib = nullptr;
    HGDIOBJ old_bitmap = nullptr;
    void* bits = nullptr;
    HFONT font_title = nullptr;
    HFONT font_button = nullptr;
    HFONT font_info = nullptr;
    std::vector<std::pair<COLORREF, HBRUSH>> brush_cache;

    HBRUSH brush(COLORREF color)
    {
        for (auto& [key, value] : brush_cache) {
            if (key == color) return value;
        }
        HBRUSH created = CreateSolidBrush(color);
        brush_cache.push_back({color, created});
        return created;
    }

    void fill_rect(int x, int y, int w, int h, COLORREF color)
    {
        if (w <= 0 || h <= 0) return;
        RECT rect{x, y, x + w, y + h};
        FillRect(memdc, &rect, brush(color));
    }

    void frame_rect(int x, int y, int w, int h, COLORREF color)
    {
        fill_rect(x, y, w, 1, color);
        fill_rect(x, y + h - 1, w, 1, color);
        fill_rect(x, y, 1, h, color);
        fill_rect(x + w - 1, y, 1, h, color);
    }

    void draw_text(int x, int y, int w, int h, const wchar_t* text, COLORREF color, HFONT font)
    {
        if (memdc == nullptr || font == nullptr) return;
        HGDIOBJ old = SelectObject(memdc, font);
        SetBkMode(memdc, TRANSPARENT);
        SetTextColor(memdc, color);
        RECT rect{x, y, x + w, y + h};
        DrawTextW(memdc, text, -1, &rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        SelectObject(memdc, old);
    }

    RectI mode_button() const { return {kPad, kControlsTop, 56, kControlsH}; }
    RectI grid_button() const { return {kPad + 56 + kButtonGap, kControlsTop, 44, kControlsH}; }
    RectI freeze_button() const
    {
        return {kPad + 56 + kButtonGap + 44 + kButtonGap, kControlsTop, 54, kControlsH};
    }
    RectI zoom_button(int index) const
    {
        const int start = freeze_button().x + freeze_button().w + kButtonGap;
        return {start + index * (32 + kButtonGap), kControlsTop, 32, kControlsH};
    }
    RectI close_button() const { return {kPanelW - 24, 4, 18, 16}; }

    void draw_button(RectI rect, const wchar_t* label, bool selected)
    {
        fill_rect(rect.x, rect.y, rect.w, rect.h, selected ? kColButtonOn : kColButton);
        frame_rect(rect.x, rect.y, rect.w, rect.h, selected ? kColAccent : kColBorder);
        draw_text(rect.x, rect.y, rect.w, rect.h, label, selected ? kColAccent : kColText,
                  font_button);
    }

    bool create_backbuffer()
    {
        memdc = CreateCompatibleDC(nullptr);
        if (memdc == nullptr) return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = kPanelW;
        info.bmiHeader.biHeight = -kPanelH;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        dib = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dib == nullptr) return false;
        old_bitmap = SelectObject(memdc, dib);
        font_title = CreateFontW(-13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                 DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        font_button = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        font_info = CreateFontW(-10, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");
        return true;
    }

    void release_gdi()
    {
        for (auto& [key, value] : brush_cache) {
            if (value != nullptr) DeleteObject(value);
        }
        brush_cache.clear();
        if (font_title != nullptr) DeleteObject(font_title);
        if (font_button != nullptr) DeleteObject(font_button);
        if (font_info != nullptr) DeleteObject(font_info);
        font_title = font_button = font_info = nullptr;
        if (memdc != nullptr && old_bitmap != nullptr) SelectObject(memdc, old_bitmap);
        old_bitmap = nullptr;
        if (dib != nullptr) DeleteObject(dib);
        dib = nullptr;
        bits = nullptr;
        if (memdc != nullptr) DeleteDC(memdc);
        memdc = nullptr;
    }

    bool init_capture()
    {
        D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                       D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 2,
                                       D3D11_SDK_VERSION, &d3d_device, nullptr, &d3d_context);
        if (FAILED(hr)) {
            std::fprintf(stderr, "pixel_lens: D3D11CreateDevice failed (0x%08lx)\n",
                         static_cast<unsigned long>(hr));
            return false;
        }
        ComPtr<IDXGIDevice> dxgi;
        hr = d3d_device.As(&dxgi);
        if (FAILED(hr)) return false;
        hr = CreateDirect3D11DeviceFromDXGIDevice(
            dxgi.Get(), reinterpret_cast<IInspectable**>(capture_device.GetAddressOf()));
        if (FAILED(hr)) {
            std::fprintf(stderr, "pixel_lens: CreateDirect3D11DeviceFromDXGIDevice failed\n");
            return false;
        }

        ComPtr<IGraphicsCaptureItemInterop> interop;
        HString item_class(L"Windows.Graphics.Capture.GraphicsCaptureItem");
        hr = RoGetActivationFactory(item_class.value, kCaptureItemInteropIid,
                                    reinterpret_cast<void**>(interop.GetAddressOf()));
        if (FAILED(hr)) {
            std::fprintf(stderr, "pixel_lens: GraphicsCaptureItem activation failed\n");
            return false;
        }
        hr = interop->CreateForWindow(
            target_hwnd,
            kCaptureItemIid, reinterpret_cast<void**>(capture_item.GetAddressOf()));
        if (FAILED(hr) || !capture_item) {
            std::fprintf(stderr, "pixel_lens: CreateForWindow capture item failed\n");
            return false;
        }

        ABI::Windows::Graphics::SizeInt32 size{};
        hr = capture_item->get_Size(&size);
        if (FAILED(hr) || size.Width <= 0 || size.Height <= 0) {
            std::fprintf(stderr, "pixel_lens: capture item has invalid size\n");
            return false;
        }

        HString pool_class(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool");
        ComPtr<wgc::IDirect3D11CaptureFramePoolStatics2> statics2;
        hr = RoGetActivationFactory(
            pool_class.value,
            kFramePoolStatics2Iid, reinterpret_cast<void**>(statics2.GetAddressOf()));
        if (SUCCEEDED(hr) && statics2) {
            hr = statics2->CreateFreeThreaded(
                capture_device.Get(),
                wgdx::DirectXPixelFormat_B8G8R8A8UIntNormalized, 3, size,
                frame_pool.GetAddressOf());
        } else {
            hr = E_FAIL;
        }
        if (FAILED(hr) || !frame_pool) {
            ComPtr<wgc::IDirect3D11CaptureFramePoolStatics> statics;
            hr = RoGetActivationFactory(
                pool_class.value,
                kFramePoolStaticsIid, reinterpret_cast<void**>(statics.GetAddressOf()));
            if (SUCCEEDED(hr) && statics) {
                hr = statics->Create(capture_device.Get(),
                                     wgdx::DirectXPixelFormat_B8G8R8A8UIntNormalized, 3, size,
                                     frame_pool.GetAddressOf());
            }
        }
        if (FAILED(hr) || !frame_pool) {
            std::fprintf(stderr, "pixel_lens: capture frame pool creation failed\n");
            return false;
        }

        hr = frame_pool->CreateCaptureSession(capture_item.Get(),
                                              capture_session.GetAddressOf());
        if (FAILED(hr) || !capture_session) {
            std::fprintf(stderr, "pixel_lens: CreateCaptureSession failed\n");
            return false;
        }

        ComPtr<wgc::IGraphicsCaptureSession2> session2;
        if (SUCCEEDED(capture_session.As(&session2)) && session2) {
            boolean value = 0;
            (void)session2->put_IsCursorCaptureEnabled(value);
        }
        ComPtr<wgc::IGraphicsCaptureSession3> session3;
        if (SUCCEEDED(capture_session.As(&session3)) && session3) {
            boolean value = 0;
            (void)session3->put_IsBorderRequired(value);
        }
        hr = capture_session->StartCapture();
        if (FAILED(hr)) {
            std::fprintf(stderr, "pixel_lens: StartCapture failed\n");
            return false;
        }

        D3D11_TEXTURE2D_DESC staging_desc{};
        staging_desc.Width = kStagingW;
        staging_desc.Height = kStagingH;
        staging_desc.MipLevels = 1;
        staging_desc.ArraySize = 1;
        staging_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        staging_desc.SampleDesc.Count = 1;
        staging_desc.Usage = D3D11_USAGE_STAGING;
        staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        hr = d3d_device->CreateTexture2D(&staging_desc, nullptr, staging_texture.GetAddressOf());
        if (FAILED(hr)) {
            std::fprintf(stderr, "pixel_lens: staging texture creation failed\n");
            return false;
        }
        return true;
    }

    bool extract_texture(const ComPtr<wgc::IDirect3D11CaptureFrame>& frame,
                         ComPtr<ID3D11Texture2D>& texture)
    {
        ComPtr<wgdx11::IDirect3DSurface> surface;
        HRESULT hr = frame->get_Surface(surface.GetAddressOf());
        if (FAILED(hr) || !surface) return false;
        void* raw_access = nullptr;
        hr = surface->QueryInterface(kDxgiAccessIid, &raw_access);
        if (FAILED(hr) || raw_access == nullptr) return false;
        auto* vtbl = *reinterpret_cast<DxgiAccessVtbl**>(raw_access);
        hr = vtbl->GetInterface(raw_access, kTexture2dIid,
                                reinterpret_cast<void**>(texture.GetAddressOf()));
        vtbl->Release(raw_access);
        if (FAILED(hr)) return false;
        return texture != nullptr;
    }

    void poll_capture()
    {
        if (!frame_pool) return;
        for (int i = 0; i < 8; ++i) {
            ComPtr<wgc::IDirect3D11CaptureFrame> frame;
            const HRESULT hr = frame_pool->TryGetNextFrame(frame.GetAddressOf());
            if (FAILED(hr) || !frame) break;
            if (freeze) {
                frame.Reset();
                continue;
            }
            ComPtr<ID3D11Texture2D> texture;
            if (extract_texture(frame, texture)) {
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                held_frame = frame;
                held_texture = texture;
                frame_width = desc.Width;
                frame_height = desc.Height;
            }
        }
    }

    void toggle_freeze()
    {
        freeze = !freeze;
        if (freeze) {
            if (held_texture) {
                D3D11_TEXTURE2D_DESC desc{};
                held_texture->GetDesc(&desc);
                frame_width = desc.Width;
                frame_height = desc.Height;
                desc.Usage = D3D11_USAGE_DEFAULT;
                desc.BindFlags = 0;
                desc.CPUAccessFlags = 0;
                desc.MiscFlags = 0;
                frozen_texture.Reset();
                if (SUCCEEDED(d3d_device->CreateTexture2D(&desc, nullptr,
                                                          frozen_texture.GetAddressOf()))) {
                    d3d_context->CopyResource(frozen_texture.Get(), held_texture.Get());
                }
            }
            held_frame.Reset();
            held_texture.Reset();
        } else {
            frozen_texture.Reset();
        }
    }

    void update_mapping()
    {
        RECT wr{};
        RECT cr{};
        GetWindowRect(target_hwnd, &wr);
        GetClientRect(target_hwnd, &cr);
        POINT client_origin{0, 0};
        ClientToScreen(target_hwnd, &client_origin);
        const int ww = wr.right - wr.left;
        const int wh = wr.bottom - wr.top;
        if (frame_width != 0 && frame_height != 0 &&
            static_cast<int>(frame_width) == ww && static_cast<int>(frame_height) == wh) {
            frame_origin = {wr.left, wr.top};
        } else if (frame_width != 0 && frame_height != 0 &&
                   static_cast<int>(frame_width) == cr.right &&
                   static_cast<int>(frame_height) == cr.bottom) {
            frame_origin = client_origin;
        } else {
            frame_origin = {wr.left, wr.top};
        }

        POINT cursor{};
        GetCursorPos(&cursor);
        RECT lens_rect{};
        GetWindowRect(lens_hwnd, &lens_rect);
        cursor_in_lens = PtInRect(&lens_rect, cursor) != FALSE;
    }

    POINT screen_to_frame(POINT screen) const
    {
        return {screen.x - frame_origin.x, screen.y - frame_origin.y};
    }

    void update_follow_center()
    {
        if (locked || cursor_in_lens) return;
        POINT cursor{};
        GetCursorPos(&cursor);
        follow_center = screen_to_frame(cursor);
        has_center = true;
    }

    void render_magnifier()
    {
        ID3D11Texture2D* source = nullptr;
        if (freeze && frozen_texture) source = frozen_texture.Get();
        else if (held_texture) source = held_texture.Get();
        if (source == nullptr || frame_width == 0 || frame_height == 0) return;
        const int sw = std::max(1, kContentW / zoom);
        const int sh = std::max(1, kContentH / zoom);
        if (static_cast<int>(frame_width) < sw || static_cast<int>(frame_height) < sh) return;

        POINT center = locked ? locked_center : follow_center;
        if (!has_center && !locked) center = {static_cast<LONG>(frame_width / 2),
                                              static_cast<LONG>(frame_height / 2)};
        int sx = center.x - sw / 2;
        int sy = center.y - sh / 2;
        sx = std::clamp(sx, 0, static_cast<int>(frame_width) - sw);
        sy = std::clamp(sy, 0, static_cast<int>(frame_height) - sh);

        D3D11_BOX box{};
        box.left = static_cast<UINT>(sx);
        box.top = static_cast<UINT>(sy);
        box.front = 0;
        box.right = static_cast<UINT>(sx + sw);
        box.bottom = static_cast<UINT>(sy + sh);
        box.back = 1;
        d3d_context->CopySubresourceRegion(staging_texture.Get(), 0, 0, 0, 0, source, 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(d3d_context->Map(staging_texture.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;

        auto* dst_base = static_cast<unsigned char*>(bits);
        const int content_x = kPad;
        const int content_y = kContentTop;
        for (int row = 0; row < sh; ++row) {
            const auto* src_row = static_cast<const unsigned char*>(mapped.pData) +
                                  row * mapped.RowPitch;
            for (int dy = 0; dy < zoom; ++dy) {
                unsigned char* dst_row = dst_base +
                    ((content_y + row * zoom + dy) * kPanelW + content_x) * 4;
                for (int col = 0; col < sw; ++col) {
                    const unsigned char* src = src_row + col * 4;
                    for (int dx = 0; dx < zoom; ++dx) {
                        unsigned char* dst = dst_row + (col * zoom + dx) * 4;
                        dst[0] = src[0];
                        dst[1] = src[1];
                        dst[2] = src[2];
                        dst[3] = src[3];
                    }
                }
            }
        }
        d3d_context->Unmap(staging_texture.Get(), 0);
    }

    void render_panel()
    {
        if (memdc == nullptr || bits == nullptr) return;
        fill_rect(0, 0, kPanelW, kPanelH, kColBg);
        fill_rect(0, 0, kPanelW, kContentTop, kColHeader);
        fill_rect(0, kContentTop + kContentH, kPanelW,
                  kPanelH - (kContentTop + kContentH), kColBg);
        fill_rect(0, kContentTop, kPad, kContentH, kColBg);
        fill_rect(kPad + kContentW, kContentTop, kPad, kContentH, kColBg);

        render_magnifier();

        // grid per physical source pixel
        if (grid) {
            for (int x = 0; x <= kContentW; x += zoom) {
                fill_rect(kPad + x, kContentTop, 1, kContentH, kColGrid);
            }
            for (int y = 0; y <= kContentH; y += zoom) {
                fill_rect(kPad, kContentTop + y, kContentW, 1, kColGrid);
            }
        }
        frame_rect(0, 0, kPanelW, kPanelH, kColBorder);
        fill_rect(0, 23, kPanelW, 1, kColBorder);
        frame_rect(kPad, kContentTop, kContentW, kContentH, kColBorder);

        draw_text(kPad, 3, 220, 18, L"PIXEL LENS", kColText, font_title);
        const RectI close = close_button();
        fill_rect(close.x, close.y, close.w, close.h, kColButton);
        frame_rect(close.x, close.y, close.w, close.h, kColBorder);
        draw_text(close.x, close.y, close.w, close.h, L"X", kColText, font_button);

        draw_button(mode_button(), locked ? L"Lock" : L"Follow", locked);
        draw_button(grid_button(), L"Grid", grid);
        draw_button(freeze_button(), L"Freeze", freeze);
        static constexpr const wchar_t* kZoomLabels[4] = {L"2x", L"4x", L"8x", L"16x"};
        static constexpr int kZooms[4] = {2, 4, 8, 16};
        for (int i = 0; i < 4; ++i) {
            draw_button(zoom_button(i), kZoomLabels[i], zoom == kZooms[i]);
        }

        POINT center = locked ? locked_center : follow_center;
        const int sw = std::max(1, kContentW / zoom);
        const int sh = std::max(1, kContentH / zoom);
        if (has_center || locked) {
            const int max_w = std::max(0, static_cast<int>(frame_width) - sw);
            const int max_h = std::max(0, static_cast<int>(frame_height) - sh);
            const int sx = std::clamp(static_cast<int>(center.x) - sw / 2, 0, max_w);
            const int sy = std::clamp(static_cast<int>(center.y) - sh / 2, 0, max_h);
            wchar_t info[128] = {};
            std::swprintf(info, 128, L"(%d, %d)  %dx%d px", sx, sy, sw, sh);
            draw_text(kPad, kInfoTop, kContentW, kInfoH, info, kColMuted, font_info);
        } else {
            draw_text(kPad, kInfoTop, kContentW, kInfoH, L"waiting for frame", kColMuted,
                      font_info);
        }
        if (freeze) {
            draw_text(kContentW - 70, kInfoTop, 70, kInfoH, L"FROZEN", kColAccent, font_info);
        }
    }

    void refresh()
    {
        render_panel();
        if (lens_hwnd != nullptr) InvalidateRect(lens_hwnd, nullptr, FALSE);
    }

    bool launch_target(const std::wstring& command_line)
    {
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        std::wstring mutable_cmd = command_line;
        if (!CreateProcessW(nullptr, mutable_cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                            nullptr, &startup, &process)) {
            std::fprintf(stderr, "pixel_lens: failed to launch target\n");
            return false;
        }
        CloseHandle(process.hThread);
        launched_process = process.hProcess;
        launched = true;
        const ULONGLONG start = GetTickCount64();
        while (GetTickCount64() - start < 12000) {
            target_hwnd = find_target_window(process.dwProcessId, L"");
            if (target_hwnd != nullptr) return true;
            DWORD exit_code = 0;
            if (GetExitCodeProcess(process.hProcess, &exit_code) && exit_code != STILL_ACTIVE) {
                std::fprintf(stderr, "pixel_lens: target exited before creating a window\n");
                return false;
            }
            Sleep(40);
        }
        std::fprintf(stderr, "pixel_lens: timed out waiting for target window\n");
        return false;
    }
};

LensApp* g_app = nullptr;

LRESULT CALLBACK mouse_hook_proc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code >= 0 && g_app != nullptr && g_app->locked && !g_app->dragging_panel &&
        g_app->lens_hwnd != nullptr) {
        const auto* data = reinterpret_cast<MSLLHOOKSTRUCT*>(lparam);
        RECT lens_rect{};
        GetWindowRect(g_app->lens_hwnd, &lens_rect);
        const bool in_lens = PtInRect(&lens_rect, data->pt) != FALSE;
        if (!in_lens) {
            if (wparam == WM_LBUTTONDOWN) {
                g_app->selecting = true;
                g_app->locked_center = g_app->screen_to_frame(data->pt);
                g_app->has_center = true;
                g_app->refresh();
                return 1;
            }
            if (wparam == WM_MOUSEMOVE && g_app->selecting) {
                g_app->locked_center = g_app->screen_to_frame(data->pt);
                g_app->has_center = true;
                g_app->refresh();
                return 1;
            }
            if (wparam == WM_LBUTTONUP && g_app->selecting) {
                g_app->selecting = false;
                g_app->refresh();
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

LRESULT CALLBACK lens_window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (g_app == nullptr) return DefWindowProcW(hwnd, msg, wparam, lparam);
    LensApp& app = *g_app;
    switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (app.memdc != nullptr) {
                BitBlt(dc, 0, 0, kPanelW, kPanelH, app.memdc, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_TIMER: {
            if (wparam != 1) break;
            if (!IsWindow(app.target_hwnd)) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (app.exit_after > 0.0) {
                const double elapsed = static_cast<double>(GetTickCount64() - app.start_ms) / 1000.0;
                if (elapsed >= app.exit_after) {
                    DestroyWindow(hwnd);
                    return 0;
                }
            }
            app.update_mapping();
            app.poll_capture();
            app.update_follow_center();
            app.render_panel();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            const int x = GET_X_LPARAM(lparam);
            const int y = GET_Y_LPARAM(lparam);
            if (app.close_button().contains(x, y)) {
                DestroyWindow(hwnd);
                return 0;
            }
            if (app.mode_button().contains(x, y)) {
                app.locked = !app.locked;
                app.has_center = true;
                if (app.locked) app.locked_center = app.follow_center;
                app.refresh();
                return 0;
            }
            if (app.grid_button().contains(x, y)) {
                app.grid = !app.grid;
                app.refresh();
                return 0;
            }
            if (app.freeze_button().contains(x, y)) {
                app.toggle_freeze();
                app.refresh();
                return 0;
            }
            static constexpr int kZooms[4] = {2, 4, 8, 16};
            for (int i = 0; i < 4; ++i) {
                if (app.zoom_button(i).contains(x, y)) {
                    app.zoom = kZooms[i];
                    app.refresh();
                    return 0;
                }
            }
            if (y <= 23) {
                POINT cursor{};
                GetCursorPos(&cursor);
                RECT wr{};
                GetWindowRect(hwnd, &wr);
                app.dragging_panel = true;
                app.drag_offset = {cursor.x - wr.left, cursor.y - wr.top};
                SetCapture(hwnd);
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE:
            if (app.dragging_panel && GetCapture() == hwnd) {
                POINT cursor{};
                GetCursorPos(&cursor);
                const int nx = cursor.x - app.drag_offset.x;
                const int ny = cursor.y - app.drag_offset.y;
                SetWindowPos(hwnd, HWND_TOPMOST, nx, ny, 0, 0,
                             SWP_NOSIZE | SWP_NOACTIVATE);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (app.dragging_panel) {
                app.dragging_panel = false;
                ReleaseCapture();
                return 0;
            }
            break;
        case WM_KEYDOWN:
            if (wparam == VK_ESCAPE) {
                DestroyWindow(hwnd);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY: {
            KillTimer(hwnd, 1);
            if (app.mouse_hook != nullptr) {
                UnhookWindowsHookEx(app.mouse_hook);
                app.mouse_hook = nullptr;
            }
            PostQuitMessage(0);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}
} // namespace

int main(int argc, char** argv)
{
    enable_per_monitor_dpi();
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.push_back(utf8_to_wide(argv[i]));

    LensApp app;
    g_app = &app;
    app.start_ms = GetTickCount64();
    if (const char* env = std::getenv("COSINE_EXIT_AFTER")) {
        app.exit_after = std::atof(env);
    }
    if (const char* env = std::getenv("COSINE_PIXEL_LENS_ZOOM")) {
        const int zoom = std::atoi(env);
        if (zoom == 2 || zoom == 4 || zoom == 8 || zoom == 16) app.zoom = zoom;
    }

    std::wstring title_part;
    bool launch_mode = false;
    bool has_target_arg = false;
    if (!args.empty()) {
        if (args[0] == L"--launch") {
            if (args.size() < 2) {
                std::fprintf(stderr, "pixel_lens: --launch needs a command\n");
                return 2;
            }
            launch_mode = true;
            has_target_arg = true;
        } else if (args[0] == L"--pid") {
            if (args.size() < 2) {
                std::fprintf(stderr, "pixel_lens: --pid needs a value\n");
                return 2;
            }
            const DWORD pid = static_cast<DWORD>(_wcstoui64(args[1].c_str(), nullptr, 10));
            if (pid != 0) app.target_hwnd = find_target_window(pid, L"");
            if (app.target_hwnd == nullptr) {
                std::fprintf(stderr, "pixel_lens: no window for pid\n");
                return 1;
            }
            has_target_arg = true;
        } else if (args[0] == L"--title") {
            if (args.size() < 2) {
                std::fprintf(stderr, "pixel_lens: --title needs a value\n");
                return 2;
            }
            title_part = args[1];
            app.target_hwnd = find_target_window(0, title_part);
            if (app.target_hwnd == nullptr) {
                std::fprintf(stderr, "pixel_lens: no window matching title\n");
                return 1;
            }
            has_target_arg = true;
        } else {
            std::fprintf(stderr,
                         "usage: pixel_lens [--launch <cmd> [args...] | --pid <pid> | "
                         "--title <substring>]\n");
            return 2;
        }
    }
    if (launch_mode) {
        std::wstring command;
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (i > 1) command.push_back(L' ');
            command += quote_arg(args[i]);
        }
        if (!app.launch_target(command)) return 1;
    }
    if (!has_target_arg && app.target_hwnd == nullptr) {
        app.target_hwnd = GetForegroundWindow();
        if (app.target_hwnd == nullptr || !IsWindow(app.target_hwnd)) {
            std::fprintf(stderr, "pixel_lens: no foreground window to inspect\n");
            return 1;
        }
    }
    if (app.target_hwnd == nullptr || !IsWindow(app.target_hwnd)) {
        std::fprintf(stderr, "pixel_lens: invalid target window\n");
        return 1;
    }

    const HRESULT ro = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(ro) && ro != RPC_E_CHANGED_MODE) {
        std::fprintf(stderr, "pixel_lens: RoInitialize failed (0x%08lx)\n",
                     static_cast<unsigned long>(ro));
        return 1;
    }

    if (!app.create_backbuffer()) {
        std::fprintf(stderr, "pixel_lens: failed to create panel buffer\n");
        return 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = lens_window_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"CosinePixelLensWindow_v1";
    if (RegisterClassExW(&wc) == 0) {
        std::fprintf(stderr, "pixel_lens: RegisterClass failed\n");
        return 1;
    }

    const int screen_w = GetSystemMetrics(SM_CXSCREEN);
    const int panel_x = std::max(0, screen_w - kPanelW - 16);
    app.lens_hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName,
                                    L"PIXEL LENS", WS_POPUP, panel_x, 16, kPanelW, kPanelH,
                                    nullptr, nullptr, wc.hInstance, nullptr);
    if (app.lens_hwnd == nullptr) {
        std::fprintf(stderr, "pixel_lens: CreateWindow failed\n");
        return 1;
    }

    if (!app.init_capture()) {
        DestroyWindow(app.lens_hwnd);
        app.release_gdi();
        return 1;
    }
    app.mouse_hook = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook_proc,
                                       GetModuleHandleW(nullptr), 0);

    ShowWindow(app.lens_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(app.lens_hwnd);
    SetTimer(app.lens_hwnd, 1, 16, nullptr);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    app.release_gdi();
    if (app.mouse_hook != nullptr) UnhookWindowsHookEx(app.mouse_hook);
    if (app.launched_process != nullptr) CloseHandle(app.launched_process);
    if (SUCCEEDED(ro)) RoUninitialize();
    g_app = nullptr;
    return 0;
}
