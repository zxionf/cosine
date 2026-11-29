# 文档索引

cosine 是一个 C++20 + Vulkan 的 2D GUI 与动画引擎项目，XEL 是它的脚本语言。
本页是文档入口；根目录 README 由作者维护，本目录只放工程文档。

## 阅读顺序

1. `../.design/SPEC.md` — 当前设计事实（唯一真相源）
2. `todo.md` — 待办：欠账、暂停池、风险、未决问题、有意不做的决策
   （图形/抗锯齿专题见 `todo-graphics.md`，文字距离场见 `todo-fntmsdf.md`）
3. `plan_archive.md` — 已完成阶段的计划原文归档
4. `project_format.md` — `.cosine` 项目文件格式
5. `examples.md` — 示例用途、按键、环境变量
6. `.design/uml/` — UI 层架构图（PlantUML，一图一文件）
7. 按需深入具体主题（见下表）

## 文档地图

| 文档 | 内容 |
|---|---|
| `index.md` | 本页：入口与索引 |
| `todo.md` | 待办：欠账（R/D）、暂停池、风险、未决问题、有意不做的决策 |
| `todo-graphics.md` | 图形与抗锯齿专题待办：SDF 现状、G1–G4 任务、已决策项、验证命令 |
| `todo-fntmsdf.md` | 文字 MSDF 方案：现状盘点、方案对比、P0–P3 分阶段任务、预算与回退 |
| `p2-render-layering.md` | P2 渲染层重构方案：打破单 renderer 假设、pipeline 按格式缓存、FrameLoop 拆分 |
| `architecture-review-src.md` | `src/`（UI 之外）架构复评：分层诊断、P0–P3 重组计划、验证硬指标 |
| `../.design/uml/` | UI 层架构图：包依赖、`Node`、控件分类、层叠、布局流水线、事件派发、模态、主题（PlantUML） |
| `ui_theme_tokens.md` | 主题令牌 ↔ 样式角色对照表（12 个角色） |
| `examples.md` | 示例用途、按键、环境变量 |
| `ci.md` | 构建命令、sanitizer、冒烟、测试分层与质量门、远端 CI 现状 |
| `dependencies.md` | 第三方依赖、版本锁定、升级方式 |
| `packaging.md` | 版本号、Linux/Windows 打包、资源与字体策略、运行依赖 |
| `project_format.md` | `.cosine` 项目文件格式 |
| `font_atlas.md` | 字体图集格式、FreeType 生成、动态字形、DPI |
| `history.md` | 已完成基线（M0 之前的骨架阶段）与历史变更摘要 |
| `plan_archive.md` | 已完成阶段（M1–M6.4b）的计划原文归档 |
| `interpreter.md` | XEL 解释器结构与实现笔记 |
| `release_notes_template.md` | 发布说明模板 |
| `readme_draft.md` | README 建议稿（未应用，供作者定稿） |
| `project_assessment.md` | 项目评估与改进清单（**历史归档**，结论停在 0.3.0） |
| `sele-report.md` | sele 0.21.4 在 Windows 上的 bug 报告（上游反馈稿） |
| `sele-0.21.3-agent.md` | sele 执行 agent 操作手册 |
| `review/` | 评估与审计归档（只读，不再改动） |

## 代码结构速查

```text
src/
├── model/            项目模型：场景图、属性、时间轴、缓动、播放器、命令栈、序列化（只依赖 glm）
├── backend/          窗口、Vulkan 上下文、swapchain、renderer、资源路径
│   └── vulkan/       RenderTarget、Renderer、顶点布局（DrawList 消费端）
├── events/           InputEvent、KeyCode/Modifier
├── graphics/         DrawList/Drawable、图元、FontAtlas、FrameStats（零 GPU 依赖）
├── ui/               UI 层（按职责分目录；不依赖 model / backend）
│   ├── geom/         纯几何与尺寸分配（Rect / Align / LayoutBudget）
│   ├── layout/       布局意图 / 工具 / 测量缓存
│   ├── style/        主题 / 样式角色 / 过渡槽 / 绘制部件
│   ├── input/        Interaction（交互状态唯一所有者）
│   ├── semantics/    语义投影（WidgetRole / Semantics）
│   ├── node/         Node（含布局机制）/ Widget（别名）
│   ├── system/       UIRoot / UISystem / UIContext
│   └── core/ containers/ composites/ views/    控件（按复杂度分四级）
├── cosine/           编辑器产品层（含 SceneView / TimelineView 等领域视图）
└── xel_application.* 窗口 + Vulkan + UI 的装配与事件桥接

examples/
├── ui_demo/          UI 展示台（分区式，注册表驱动）
├── graphics_demo/    图形绘制实验台（不依赖 UI，支持缩放）
├── font_lab/         字体实验室
└── moss/             手写冒烟用例

test/                 CTest 用例（87 个，全部在 Release 下也真实执行）
interpreter/          XEL 解释器（与 UI 解耦，可嵌入）
scripts/              CI、打包、冒烟脚本
assets/               shader、字体与图集
```

## 快速开始

```bash
# 构建 + 测试
./scripts/ci-linux.sh

# 运行示例
./build/examples/ui_demo        # UI 展示台（第二行标签页切分区）
./build/examples/graphics_demo   # 图形实验台（滚轮缩放 / 拖拽平移）

# 运行编辑器（产品）
./build/src/cosine/cosine

# 冒烟（正常退出）
(cd build/examples && COSINE_EXIT_AFTER=3 ./ui_demo)

# 打包
./scripts/package-linux.sh
```

各示例的按键与环境变量见 `examples.md`；详细命令见 `ci.md` 与 `packaging.md`。
