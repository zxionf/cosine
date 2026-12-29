# TODO

## 暂停池

| 项 | 挂起原因 | 重启条件 |
|---|---|---|
| 亚像素策略 | 需与 pixel_snap 做矩阵实验 | 有实测数据后 |
| TextSpan 文本片段 | 无富文本需求 | 编辑器行内多色 |
| SDF / MSDF | 圆角与图标已走 SDF；字体仍逐字号栅格化 | 超大字号 / 描边字体 |
| IME preedit | 无中文输入实测 | 真实输入法场景 |
| 缓动曲线可配置 | 四档够用 | 动画需求复杂 |
| SceneView rotation 单测 | 靠截图人工验收 | 旋转逻辑再改时 |

## Graphics 层性能与契约修正（Crisp 去 CPU 像素栅格）

目标契约：CPU 只做布局/物理像素吸附/线宽量化/顶点提交；GPU 负责 Crisp 二值覆盖与 Smooth AA；运行时禁止逐像素扫描/排序/像素带提交。

- [x] 批次 1：冻结契约与顶点数回归测试（竖线/斜线/圆/大圆角/大网格）
- [x] 批次 2：轴对齐 Rect/Frame/水平竖线直达 4 顶点或 4 条带
- [x] 批次 3：GPU Crisp 图元（线段/折线/圆/环/椭圆/圆弧/三角形/圆角矩形，crisp_kind 高位置位）
- [x] 批次 4：移除运行时 CPU pixel raster（cell 收集/排序/emit_crisp_cells）
- [x] 批次 5：Polyline 去拷贝/去临时分配、顶点直写（draw_polyline_style 直通）
- [ ] 批次 6：Smooth polyline overdraw/重叠问题评估（仍需单独处理半透明重叠）
- [x] 批次 7：更新测试/快照基线/示例冒烟（全屏帧率由用户实机确认）

## 长期架构路线

目标：把 cosine 收敛为稳定的 2D GUI/动画引擎，同时具备编辑器、离屏导出和视频输出的长期扩展能力。示例和实验代码不反灌核心层。

### 架构分层与依赖方向

```text
examples / 编辑器宿主
  → cosine（文档 / 场景 / 视图 / 动画）
  → ui（控件 / 布局 / 主题 / 交互）
  → graphics（图元 / 文字 / 图像 / 裁剪 / 离屏）
  → backend/vulkan（Renderer / 管线 / 资源）
  → platform（窗口 / 输入 / DPI / 系统服务）

export（目标模块）
  → 只依赖 graphics 的离屏捕获与通用帧接口
  → 通过可替换 Sink 接 raw / PNG 序列 / FFmpeg / Media Foundation
```

原则：

- 上层不直接依赖 Vulkan 细节，backend 保持可替换边界
- CPU 负责布局、物理像素策略、时间求值、顶点提交，GPU 负责绘制
- 公共图形 API 保持直觉几何命名，不为旧 API 留兼容层
- 示例和独立 Win32 实验留在 `examples/`，不进入 `src` 依赖图
- 导出管线与交互渲染共用渲染图，不单独写第二套绘制逻辑
- 文件删除必须先确认，测试和快照基线随行为变化同步更新

### 阶段 0：现有基础收敛

- [ ] 完成 `R15` 文本 shaping（BiDi / 复杂字形 / 字体回退 / IME）
- [ ] 完成 `G1` 圆角嵌套裁剪（子项/图片/阴影不再被矩形 scissor 切直角）
- [ ] 完成 `G2` 字体 MSDF 路线（按 `docs/todo-fntmsdf.md` P0–P3）
- [ ] 完成 `G3` 图标清单与 SVG 输入评估
- [x] 补齐 `R17` 序列化资源引用
- [x] 补齐自动保存 / 崩溃恢复（`D07`）
- [x] 收敛 UI 间距 token 与滚动条宽度/命中区策略
- [ ] 清理 Smooth 折线半透明 overdraw 与批次状态边界

### 阶段 1：离屏渲染与确定性时间

目标：同一套场景既能在窗口里实时运行，也能离线逐帧渲染。

- [x] 抽出通用 `RenderTarget`：固定尺寸、格式、sRGB/alpha 规则、可复用帧缓冲
- [x] 复用离屏资源（image/framebuffer/staging/command buffer），禁止每帧重建
- [x] 提供 headless/隐藏窗口导出入口，不依赖窗口消息循环的墙钟节奏
- [x] 场景与动画接口支持显式 `update(dt, time)` 或 frame index 时间源
- [x] 导出循环固定 fps / 帧数，不受机器性能、VSync、掉帧影响
- [x] 统一 PNG 导出与视频导出前置捕获路径：`capture_frame(w, h) -> 像素缓冲`
- [x] 定义画面格式契约：RGBA8 / BGRA8、sRGB、预乘 alpha、行对齐、背景填充
- [x] 支持导出视口与窗口尺寸解耦，UI 按导出视口重新 layout
- [x] 提供 staging 双缓冲/异步读回选项，避免大分辨率导出等待 GPU

### 阶段 2：视频导出 MVP

目标：先跑通确定性离线视频，不引入重依赖。

- [x] 定义 `FrameSink`：`open / write_frame / close`，与渲染端解耦
- [x] 实现 Raw Sink：RGBA/BGRA 原始帧 + 尺寸/fps/帧数元数据
- [x] 实现 PNG 序列 Sink，作为调试、逐帧验收和失败恢复格式
- [x] 实现可选 FFmpeg 管道 Sink：stdin 写 raw 帧，外部 ffmpeg 编码 mp4/webm
- [x] 支持 `COSINE_EXPORT_VIDEO` / fps / 帧数或秒数 / 宽高 / 输出路径
- [x] 找不到 ffmpeg 时回退 raw 或 PNG 序列并明确报错
- [x] 独立 writer 线程 + 有界队列，编码不阻塞渲染
- [x] 进程/管道失败、Ctrl+C、半成品文件清理与错误传播
- [x] 编码参数：H.264/H.265、CRF/码率、preset、输出偶数尺寸检查
- [x] 小分辨率/短帧数导出冒烟与 sink 单元测试（帧数/尺寸/顺序/哈希）

### 阶段 3：交互脚本与音频

- [x] UI 示例支持脚本化输入事件（hover / click / key / drag），按帧号注入
- [x] 可选输入录制与重放，用于展示真实交互的演示视频
- [x] 明确实时窗口录制与离线导出的边界：系统窗口捕获只作为可选工具，不进核心渲染图
- [x] 音频导出最小流程：固定采样率 PCM/WAV 输出
- [x] 音视频混流 mux（视频帧时间轴 + PCM 时间轴）
- [x] 音频时间与动画时间统一到导出会话，禁止使用实时音频设备时钟

边界说明：离线导出统一走离屏 RenderTarget 与 FrameSink；实时系统窗口抓取只在 examples/pixel_lens 等独立工具中使用，不进入核心渲染图。

### 阶段 4：编码器产品化与性能

- [x] 编码后端抽象：Raw / PNG 序列 / FFmpeg 管道 / 内置编码器可切换
- [x] Windows 产品化路径：Media Foundation `IMFSinkWriter` H.264/HEVC（不依赖外部 ffmpeg）
- [x] 可选硬件编码路径（NVENC / AMF / QSV / VideoToolbox 按平台接入）
- [x] 色彩管理：HDR/线性/色彩范围、YUV 转换、alpha 处理、背景填充
- [x] 专业中间格式评估：PNG 序列 / EXR 序列（高要求合成/调色流程）
- [x] 容器元数据：时间码、标题、帧率、章节、字幕/封闭字幕扩展点
- [x] 大分辨率导出性能基准：4K / 60fps / 长时长的内存、带宽、编码吞吐
- [x] 导出进度、取消、分段、断点续渲和失败重试
- [x] 第三方编解码许可与分发策略评审（不默认捆绑受许可限制的二进制）

阶段 4 详情见 `docs/export.md`。当前范围：8-bit SDR 色彩转换与元数据/标签完整，10-bit HDR 源/色调映射留待后续；EXR 仅完成评估未引入依赖；硬件编码实际可用性取决于驱动与编码器运行时。

### 阶段 5：编辑器与长期平台能力

建议顺序：5.1 文档模型 → 5.2 平台服务抽象 → 5.3 编辑能力 → 5.4 文本与本地化 → 5.5/5.6 示例与契约缺口可并行。

#### 5.1 文档模型与持久化（优先）
- [x] 补齐 `R17` 序列化资源引用（与 `docs/project_format.md` 对齐）
- [x] 保存/读取往返与失败恢复测试（资源、场景、属性、选择状态）
- [x] 自动保存 / 崩溃恢复（`D07`）
- [x] 检查资源 override 与 `pixel_light_studio` 默认路径契约，不覆盖手动修改

5.1 详情：项目格式升级到 v1.3（`texture_resource` + 资源引用表 + `selected_node`，项目目录内相对路径）；保存改为临时文件原子替换；`AutosaveManager` 周期写 `.cosine + .meta` 并在 Editor 启动时恢复脏文档；资源测试覆盖 override 优先级与默认烘焙不被覆盖。

#### 5.2 平台服务抽象
- [x] 抽象窗口/输入/DPI/文件对话框/系统主题/剪贴板服务
- [x] 公共头逐步移出 GLFW / `_WIN32` 直接依赖
- [x] 可选 Win32 后端评估与接入（先解耦，不重写 GLFW）
- [x] 独立 Win32 示例（native_window / window_control / inject_lab / inject_arcade）保持隔离

5.2 详情：新增 `platform::WindowBackend` facade 与 GLFW/Win32 双后端（`COSINE_WINDOW_BACKEND` 切换）；`platform::SystemServices` 提供剪贴板/系统主题/文件对话框与注入测试；`ProjectActions` 与 `code_editor` 接入平台文件对话框/剪贴板；公共头无 GLFW include 与 `_WIN32` 条件编译；Win32 后端通过窗口缩放契约与 Vulkan 导出冒烟。

#### 5.3 编辑能力
- [x] 撤销/重做和编辑操作的事务边界
- [x] 动画求值与属性面板显示统一（`D08`）

5.3 详情：`Document::Transaction` 提供 begin/commit/rollback 边界（事务内多命令合并一条 undo、延迟通知、快照兜底与回滚），`Command::changes_structure` 统一 structure/model 分流；属性面板拖动/色板/文本/名称/可见性与时间轴选项/关键帧拖动均按事务提交，取消或值未变自动回滚。`model/evaluation` 提供 `property_animated`/`evaluate_property`/`evaluate_scene`；基础场景保持作者值，预览、导出与属性面板统一读派生求值场景；编辑已动画属性在当前时间自动写入关键帧（`SetKeyValueCommand`），非动画属性写基础字段（`SetPropertyValueCommand`）。

#### 5.4 文本与本地化
- [ ] 文本富内容 / `TextSpan` 评估（真实需求出现时）
- [ ] `R15` 文本 shaping 前置收敛：BiDi / 复杂字形 / 字体回退
- [ ] 字体回退链（R15 字体部分）：当前只有单 `FontFace` + 缺字 `?` + 基准字号缩放 + `default8.png` 最终回退
  - 缺口：无多字体列表 / 按 codepoint 或 run 选字；无 family/weight/italic 回退；无 emoji/彩色字体；无图集淘汰/分页；`default8.png` 仅 256 个 ASCII 位图格且无动态 glyph loader
  - 缺口：`FontAtlas` 只有一个 `glyph_loader_`，`missing_` 按 `(size, cp)` 永久缓存；找不到 TTF 时直接丢弃 CJK；`COSINE_CJK_FONT_FACE` 只在 `COSINE_CJK_FONT` 存在时生效；无系统字体枚举/字体矩阵（DirectWrite/CoreText/fontconfig）
- [x] IME preedit 实测与输入法场景

5.4 IME 部分详情：平台事件 `ImePreedit/ImeCommit`，`WindowBackend` 增加 IME 激活与候选区接口（Windows 双后端接 Imm32，GLFW Windows 子类化 WNDPROC，非 Windows no-op）；`UiHost/UIContext` 注入 IME 回调，`EventRouter` 只把 IME 事件送给焦点控件；`TextInput` 支持 preedit 显示/取消、commit 替换选区、焦点/禁用清理及光标区域更新；`InputScript` 支持 IME 事件序列化；新增 `test_ui_ime` 与 `examples/ime_lab`。仅完成 IME 范围，TextSpan 与 R15 其余 shaping 项未动。

#### 5.5 示例与工具收口
- [x] 后续实验示例统一遵守不改 `src`、独立构建、冒烟退出规范
- [x] `code_editor`：真实窗口键鼠自动化、IME、多页签、搜索替换
- [x] `markdown_viewer`：表格、图片、HTML、任务列表
- [ ] XEL 新语法定稿后收敛正式 BNF 并重写解释器（等待新语法最终定稿）

5.5 详情：新增 `test_example_conventions` 锁定示例 CMake target、Application 外壳、独立 Win32 示例隔离与 `COSINE_EXIT_AFTER`；`code_editor` 增加页签栏 / 新建切换关闭页签、Ctrl+F/H 搜索替换 Overlay、`TextBuffer::find_next/replace_selection`、IME preedit/commit、自测扩展与 `COSINE_EDITOR_AUTOTEST=1` 真实窗口键鼠自动化；`markdown_viewer` 增加 GFM 表格、任务列表、Markdown/HTML 图片与基础 HTML 标签解析、图片加载缓存与占位态，并扩展 selftest；新增 CTest `example_code_editor_selftest`、`example_code_editor_window`、`example_markdown_selftest`。XEL 新语法仍未定稿 旧解释器未重写。

#### 5.6 已知契约缺口
- [x] 修复 `ScrollPanel::set_context()` 覆盖 `panel_padding`
- [x] 补齐 `ScrollPanel` 通过 `Node*` 调用 `clear_children/detach_child/replace_child/raise_child` 到 `content_` 的转发契约
- [x] 阶段 0 的 UI 间距 token 与滚动条宽度/命中区策略随平台抽象一并收敛

5.6 详情：删除 `Theme::panel_padding` 死令牌 统一使用 `padding`（Panel/ScrollPanel 构造与 set_context 同源）；`Node` 新增单虚函数 `child_container()` 钩子 非虚 clear/detach/replace/raise 经它转发 到 `ScrollPanel::content_`（K5 预算 44/46）；`make_scrollbar_style` 统一非负与 `hit_width >= width` 收敛，`ScrollBarGeometry` 让 `scrollbar_margin` 在轨道/命中区/让位尺寸上一致生效，ScrollView/ListView/Table/TreeView 共用同一宽度与命中区策略；新增 `test_ui_phase56`。

### 验收与基线

- [ ] 每次架构改动保持全量 ctest 通过
- [ ] 图形/UI 行为变化同步重录对应 snapshot 基线
- [ ] 导出链路验证帧数、时间、尺寸、颜色格式、字体和恢复状态一致
- [ ] 示例冒烟无 Vulkan validation error
- [ ] 构建命令保持 `-j4`，不引入 Python/Node 依赖
