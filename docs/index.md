# 文档索引

cosine 是 C++20 + Vulkan 的 2D GUI 与动画引擎，XEL 是配套脚本语言。
设计事实以 `../.design/SPEC.md` 为唯一真相源，本目录放工程文档。

## 阅读顺序

1. `../.design/SPEC.md` — 当前设计事实（编辑器重设计见 `../.design/editor-redesign.md`）
2. `todo.md` — 欠账、暂停池、风险与有意不做的决策
3. `project_format.md` — `.cosine` 项目文件格式
4. `examples.md` — 示例用途、按键、环境变量
5. 按需查阅下表

## 文档地图

| 文档 | 内容 |
|---|---|
| `index.md` | 本页 |
| `todo.md` | 待办：欠账（R/D）、暂停池、风险、未决问题 |
| `todo-fntmsdf.md` | 字体 MSDF 方案：现状、对比、分阶段任务 |
| `ui_theme_tokens.md` | 主题令牌 ↔ 样式角色对照表 |
| `examples.md` | 示例用途、按键、环境变量 |
| `export.md` | 导出编码后端、色彩/元数据、续渲、基准与许可策略 |
| `ci.md` | 构建命令、sanitizer、冒烟、测试规矩 |
| `platform_port.md` | 无窗口后端：CMake 开关、三个注入点、资源读取、安卓差距 |
| `dependencies.md` | 第三方依赖、版本锁定、升级方式 |
| `project_format.md` | `.cosine` 项目文件格式 |
| `font_atlas.md` | 字体图集格式、FreeType 生成、动态字形、DPI |
| `interpreter.md` | XEL 解释器结构与实现笔记 |
| `release_notes_template.md` | 发布说明模板 |
| `sele-0.21.3-agent.md` | sele 执行 agent 操作手册 |
| `review/` | 评估与审计归档（只读） |

## 代码结构

```text
src/
├── core/       纯值工具（UTF-8、DisplayScale）
├── graphics/   DrawList/图元/FontAtlas/FrameStats（零 GPU 依赖）
├── model/      场景、属性、时间轴、缓动、播放器、命令栈、序列化（只依赖 glm）
├── ui/         Node（单类控件树）、布局、样式、语义、输入、滚动、控件
│   └── widgets/  primitives / containers / composites / views
├── backend/    窗口、Vulkan 上下文、swapchain、Renderer（RenderBackend 实现）
├── cosine/     编辑器产品层
│   ├── app/          组合根、外壳、项目动作
│   ├── document/     文档、撤销栈、选中（唯一真值）
│   ├── panels/       场景树/属性/时间轴/预览
│   └── views/        SceneView / TimelineView / PreviewPane（含 SceneView / TimelineView 等领域视图）
└── xel_application.*  窗口 + Vulkan + UI 的装配与事件桥接

examples/       ui_demo / graphics_demo / font_lab / cube / moss / multi_window
test/           CTest 用例（93 个）
interpreter/    XEL 解释器（与 UI 解耦，可嵌入）
scripts/        CI、打包、冒烟
assets/         shader、字体与图集
```

## 快速开始

```bash
./scripts/ci-linux.sh                 # 构建 + 测试
./build/examples/ui_demo              # UI 展示台
./build/examples/graphics_demo        # 图形实验台
./build/src/cosine/cosine             # 编辑器
(cd build/examples && COSINE_EXIT_AFTER=3 ./ui_demo)  # 冒烟
```

各示例的按键与环境变量见 `examples.md`；详细命令见 `ci.md`。
