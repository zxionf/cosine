# 移植 / 嵌入（无窗口后端）

`cosine_backend` 不依赖 GLFW、不认识任何窗口库类型。上层工程（例如安卓）引用它时
只需要提供 3 个注入点就能出帧。桌面平台层在 `cosine_platform`（`cosine_platform_glfw` 保留为别名）：
窗口 facade (`platform/window.{hpp,cpp}`) + `platform::WindowBackend` 接口，
GLFW (`platform/window_glfw.cpp`) 与可选 Win32 (`platform/window_win32.cpp`) 各自实现；
`platform::SystemServices` 提供文件对话框 / 系统主题 / 剪贴板 / 打开路径；`cosine_services` 还提供原子文件替换 / 子进程管道 / 控制台中断。`cosine_app`（`Application`）与示例 / 编辑器 / 测试也都在桌面层。
公共头不再包含 GLFW 或使用 `_WIN32` 条件编译；窗口属性和系统服务由平台层提供。

## 构建开关

```cmake
set(COSINE_BUILD_DESKTOP OFF)          # 非 Android 默认 ON  Android 默认 OFF
add_subdirectory(path/to/cosine)
target_link_libraries(my_app PRIVATE cosine_backend)
```

| 选项 | 默认 | 作用 |
|---|---|---|
| `COSINE_BUILD_DESKTOP` | 非 Android = ON / Android = OFF | GLFW、`cosine_platform`、`cosine_app` |
| `COSINE_BUILD_EXAMPLES` / `_TESTS` / `_TOOLS` / `_INTERPRETER` / `BUILD_EDITOR` | 跟 `COSINE_BUILD_DESKTOP` | 各自子目录 |
| `COSINE_VULKAN_INCLUDE_DIR` | 空 | 额外的 Vulkan 头目录（NDK 自带的头没有 `vulkan_raii.hpp` 时指向 Vulkan-Headers） |

- 关闭桌面层后 `cosine_backend` 的编译命令里没有任何 GLFW 路径。
- shader 用宿主机的 `slangc` 在构建期编成 SPIR-V（交叉编译也能跑宿主工具）：
  `-DSLANGC_EXECUTABLE=<path>`。仓库里只有 `.slang`，`glslc` 不再是必需。
- Android 上 `find_package(Vulkan)` 找不到时自动用 NDK sysroot 的 `vulkan` 存根，
  不设 `Vulkan::Vulkan` 的 SDK 路径。

## 平台服务与窗口后端

- 窗口后端选择：`platform::WindowBackendPreference` 或环境变量 `COSINE_WINDOW_BACKEND=auto|glfw|win32`
  - `Auto` 默认 GLFW，保持现有桌面壳行为
  - `Win32` 后端仅 Windows 构建：原生 HWND、Win32 surface (`VK_KHR_win32_surface`)、输入/字符/滚轮/缩放/刷新消息映射
  - 窗口公开 API：`backend::Window` 不再暴露 GLFW 句柄；测试与多后端统一用 `get_extent()` / `set_window_size()` / `backend_name()`
- 系统服务抽象 `platform::SystemServices`：`platform/platform.hpp`
  - 剪贴板：`clipboard_get_text` / `clipboard_set_text`
  - 系统主题：`system_theme()`（Windows 读取 `AppsUseLightTheme`）
  - 文件对话框：`open_file_dialog` / `save_file_dialog`（Windows 原生对话框；无实现平台返回 `supported=false`，UI 可回退自绘对话框）
  - 打开路径：`open_path`（Windows `ShellExecuteW`；无实现返回 false）
  - 测试/宿主可通过 `set_system_services()` 注入替身
- 文件/进程服务（`cosine_services`，Windows 实现集中在 `platform/services.cpp`）
  - 原子替换：`replace_file`（Windows `MoveFileExW`，POSIX `fs::rename`）
  - 子进程：`ChildProcess`（stdin 管道 / 日志重定向 / 退出码）
  - 控制台中断：`install_interrupt_handler` / `restore_interrupt_handler`
- 示例隔离：`native_window` / `window_control` / `inject_lab` / `inject_arcade` / `pixel_lens` 仍为独立 Win32 程序，不包含 `src` 公共头

Win32 后端评估结论：基础窗口、输入/字符/滚轮映射、DPI 缩放、窗口缩放刷新、Vulkan surface 已接通并可通过窗口缩放契约与导出冒烟；`Auto` 仍优先 GLFW，Win32 作为可选项用于后续主后端演进。未对齐项：透明 framebuffer、触控/笔、系统托盘/原生菜单、多显示器高级 DPI 策略，仍留待后续。

## IME 平台接口

- `WindowBackend` 提供 `set_ime_active(bool)` 与 `set_ime_cursor_area(pos, size)`；`backend::Window` 负责逻辑 UI 坐标 → 窗口坐标换算
- 平台事件 `InputEvent::Type::ImePreedit`（UTF-8，空串取消）与 `ImeCommit`（UTF-8 最终提交）
- Windows：平台库链接 `imm32`；Win32 后端原生 WndProc 处理 `WM_IME_START/COMPOSITION/END` 与 `WM_IME_SETCONTEXT`，GLFW 后端通过 `glfwGetWin32Window` 子类化 WNDPROC 走同一套逻辑；IME 默认关闭 焦点进入 `TextInput` 后启用，失焦/禁用关闭
- `UiHost::ime` / `UIContext::ime` 注入激活与候选区定位；`EventRouter` 只把 IME 事件送给焦点控件（遵守模态作用域），不会送给 key_capture 浮层
- 非 Windows 的 GLFW 后端 IME 方法为 no-op；UI 层的 `ImePreedit/ImeCommit` 事件与 TextInput preedit/commit 仍可通过合成事件测试

## 三个注入点

1. **实例扩展**：`VulkanContext(std::vector<const char*>)`
   桌面用 `backend::window_instance_extensions()`（GLFW 提供）；安卓 =
   `{VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME}`。
   （校验层不可用时自动跳过，实例 apiVersion 取 `min(loader, 1.3)`，loader < 1.3 直接报错。）
2. **surface**：平台自己建 `VkSurfaceKHR`（`glfwCreateWindowSurface` /
   `vkCreateAndroidSurfaceKHR`），交给 `Surface(context, raw, window_state)` 接管
   （RAII 负责销毁）。
3. **`vulkan::WindowState`**（`backend/vulkan/window_state.hpp`）：三个纯虚
   - `framebuffer_size()` 当前像素尺寸，未就绪/最小化返回 0
   - `take_resize_flag()` 尺寸变了没（取后复位）
   - `quit_requested()` false = 暂停/退出 跳过这一帧

## 资源读取

`backend::set_asset_reader(AssetReader)` 注入字节读取回调（安卓用 `AAssetManager` 读 APK 里的
`assets/`）；不注入时走文件系统搜索路径（`COSINE_ASSET_DIR` → 可执行文件旁 `assets/` → 构建期注入目录）。

**编译期嵌入**：`shaders/{ui,scene3d,grid}.slang.spv` 与 `fonts/default8.png` 由
`cmake/embed_assets.cmake` 生成字节数组编进 `cosine_backend`（`platform/embedded_assets.hpp`）；
`read_asset` 在文件系统找不到时用这份兑底 所以安卓不打包 assets 也能拿到 shader 与字体。

用到 `read_asset` 的地方：
- `pipeline_cache`：`shaders/*.spv`
- `font_atlas_owner`：`fonts/default8.png` 回退（安卓上 `find_cjk_font()` 找不到系统字体，自动走这条）

## 最小出帧骨架

```cpp
VulkanContext context({VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME});
VkSurfaceKHR raw;                                // 平台创建
context.initialize_device(surface);              // 选物理设备 + 逻辑设备（要用到 surface）
VulkanResources resources{context};
FontAtlasOwner fonts{context, resources};
PipelineCache cache{context};
SwapChain swap{context, surface, resources};
Renderer renderer{context, resources, fonts, cache};
FrameLoop loop{context, swap};

while (running) {
    if (!loop.ensure_current()) continue;        // 尺寸变化内部重建 swapchain
    FrameContext frame;
    if (!loop.acquire(frame)) continue;
    renderer.begin_frame(frame, clear_color);
    renderer.draw(drawable);                     // 或 draw_scene3d
    renderer.end_frame(frame);
    loop.present(frame);
}
```

不需要 `Application` / `Window` / `EventRouter` / `UiRuntime`。

## 安卓落地（txelui 为参考实现）

`D:/zxionf/AndroidStudio/txelui` 的 `app/src/main/cpp/native-lib.cpp` 是完整参考：

- Gradle/CMake：`COSINE_BUILD_* = OFF` + `add_subdirectory(cosine)`；`add_compile_definitions(VK_USE_PLATFORM_ANDROID_KHR)`；
  `CMAKE_CXX_STANDARD 20`；链接 `cosine_backend`。Android SDK 的 CMake 要升到 4.x（cosine 要 4.0）
- 取 `ANativeWindow*`（`ANativeWindow_fromSurface` → `VK_USE_PLATFORM_ANDROID_KHR` + `vkCreateAndroidSurfaceKHR`），
  `WindowState` 用 `ANativeWindow_getWidth/Height`、`take_resize_flag` / `quit_requested` 两个 atomic
- 生命周期：`SurfaceHolder.surfaceCreated` → `nativeStart` 起渲染线程；`surfaceDestroyed` → 停线程并 join 后再
  `ANativeWindow_release`（必须在回调返回前停）；`surfaceChanged` → `request_resize`
- 出帧：`loop.ensure_current()`（false 就跳过这帧）→ `loop.acquire` → `renderer.render(frame, overlay, clear)`
  → `loop.present(frame)`
- 已验证：模拟器 x86_64（API 35）与真机 arm64 都出画面（`render loop start: 1260x2624`）。

## 安卓现状差距（还没做）

- **设备门槛是 Vulkan 1.3 core**：`PhysicalDeviceVulkan13Features`（synchronization2 + dynamic
  rendering）+ `pipelineBarrier2`。1.2 设备要走 `VK_KHR_dynamic_rendering` /
  `VK_KHR_synchronization2` 扩展路径（1.1 还要 `spirv_1_3` 与旧 barrier API）。已验证的设备都过了。
- **256 个采样器数组**：`ui.slang` 的 `Sampler2D textures[256]` 与布局 `descriptorCount=256`
  受 `maxPerStageDescriptorSamplers` 限制（规范只保证 16/阶段）。已验证的设备都过了。
- `preTransform = currentTransform` 已照抄，但投影没有跟着旋（`currentTransform` 非 identity 时画面方向会错）。
- `compositeAlpha` 已改成从 `supportedCompositeAlpha` 挑；`wideLines` 已有回退；
  `samplerAnisotropy` 仍被当作硬条件。
- 字体只能退回 `fonts/default8.png`（`FontFace` 只接受文件路径）；界面用 `UiRuntime` 需要先喂 `set_viewport`
  与 `set_display_scale`（安卓的 density 当 ui_scale）。
