# cosine

C++20 + Vulkan 的 2D GUI 与动画引擎。控件、布局、文本与批绘制全部自带实现，
不依赖第三方 UI 库。XEL 是配套脚本语言，解释器在 `interpreter/`。

## 能力

- **GUI**：单类 `Node` 控件树、measure/arrange、`Vbox`/`Hbox`/`Grid`/`Wrap`、
  百分比与 flex 尺寸、绝对定位 + z-index、焦点与 Tab 遍历、手势、三模式平滑滚动。
- **控件**：Panel/Label/Button/Checkbox/Radio/Slider/Progress/TextInput/ScrollView/
  TabView/Splitter/Dropdown/Dialog/MenuBar/Table/TreeView/Image 等 以及
  悬停提示 HoverHelpHost（`semantics_help` + 宿主提供的富内容）。
- **样式**：暗/亮主题、按角色取样式、状态过渡、密度档位、圆角 SDF。
- **文本**：UTF-8 与 CJK、FreeType 运行时图集、按字号逐档栅格化、换行/省略号/对齐、
  测量缓存、DPI 缩放。
- **动画**：缓动曲线、场景图、属性系统、时间轴与关键帧、播放器、`SceneView`。
- **渲染**：DrawList 批处理、scissor 栈、16 个纹理槽、`RenderBackend` 抽象、
  离屏 `capture`、帧统计。
- **编辑器**：场景树、属性面板、时间轴、资源浏览器、撤销栈、`.cosine` 项目格式。

## 构建

需要 CMake ≥ 4.0、C++20 编译器、Vulkan SDK 与 Slang（`slangc`）。

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure
```

也可用脚本：`./scripts/ci-linux.sh`（构建 + 测试），
`COSINE_SANITIZE=address ./scripts/ci-linux.sh`（ASAN）。

## 运行

```bash
./build/src/cosine/cosine                          # 编辑器（产品本体）
./build/examples/ui_demo                           # UI 展示台
./build/examples/graphics_demo                     # 图形实验台
./build/examples/cube                              # 三维旋转立方体（GPU 3D，G 键对照 CPU 路径）
./build/examples/grid                              # 无限网格地面（程序化着色器 + 距离渐隐）
./build/examples/city                              # 等距体素小城（正交投影，P 切透视）
./build/examples/shading                           # 调试着色（法线 / 深度 / uv 可视化）
./build/examples/scene3d                           # 3D 管线展示（体素地形 + 图元 + 投影标签）
./build/examples/node_editor                       # 节点编辑器（Blender 风格连线求值）
./build/examples/noise                             # 程序化噪声展示台（GPU 噪声 + 参数面板）
./build/examples/normals                           # 法线实验室（着色 / 向量 / 非均匀缩放 / 法线贴图）
./build/examples/lighting                          # 光照实验室（单方向光 + 多种光照模型对比）
./build/examples/pixel_light_studio                # 星露谷风格 2D 物理光照（地图 + 元素测试场）
./build/examples/primitive_demo                    # 图元展示台（ui_scale + 网格选框）
./build/examples/interaction_demo                  # 帧号输入脚本 + 录制重放 + 音频混流
./build/examples/code_editor                       # 多页签/搜索替换/IME 代码编辑器
./build/examples/markdown_viewer                   # Markdown 阅读器（表格/图片/HTML/任务列表）
./build/examples/ime_lab                           # IME preedit / commit 实测
./build/examples/native_window                     # 原生 Win32 窗口 + 亚克力自定义标题栏（Windows）
(cd build/examples && COSINE_EXIT_AFTER=3 ./ui_demo)  # 冒烟：无 VUID 即通过
```

示例的按键与环境变量见 `docs/examples.md`。

## 目录

```text
src/
├── core/       纯值工具（UTF-8、DisplayScale）
├── graphics/   DrawList/图元/FontAtlas/FrameStats
├── model/      场景、属性、时间轴、播放、命令栈、序列化
├── ui/         Node、布局、样式、语义、输入、控件
├── backend/    窗口与 Vulkan（RenderBackend 实现）
├── cosine/     编辑器产品层
└── xel_application.*  窗口 + Vulkan + UI 装配
interpreter/    XEL 解释器
examples/       ui_demo / graphics_demo / font_lab / ime_lab / cube / grid / city / shading / scene3d / node_editor / noise / normals / lighting / moss / multi_window / pixel_light_studio / primitive_demo / interaction_demo / native_window
test/           CTest 用例
scripts/        CI、打包、冒烟
assets/         shader、字体与图集
```

## 文档

入口 `docs/index.md`：示例、CI、依赖、项目格式、字体图集、待办。
