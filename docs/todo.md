# TODO

## 架构原则

- 分层：examples/编辑器宿主 → cosine（文档/场景/视图/动画）→ ui → graphics → backend/vulkan → platform；export 只依赖 graphics 离屏捕获与通用帧接口
- 上层不直接依赖 Vulkan 细节；backend 保持可替换边界
- CPU 负责布局、物理像素策略、时间求值、顶点提交；GPU 负责 Crisp 二值覆盖与 Smooth AA
- 公共图形 API 保持直觉几何命名，不为旧 API 留兼容层
- 示例与独立 Win32 实验留在 `examples/`，不进入 `src` 依赖图
- 导出与交互渲染共用渲染图，不单独写第二套绘制逻辑；文件删除先确认，测试与快照随行为同步更新

## 当前主线：产品化路线（半成品 → 可交付 v1）

定位：面向 2D 场景与动效的桌面创作工具，提供实时预览 + 确定性 PNG/视频/音频导出。不扩成通用 3D 引擎、完整 IDE 或系统工具合集。

### 阶段 A：可用编辑器 MVP

目标：独立完成 新建项目 → 导入素材 → 摆场景 → 做动画 → 保存 → 重开 → 导出视频。

- [x] 画布直接操作：选中框拖动/缩放/旋转、网格/像素吸附、框选与多选
- [x] 节点编辑操作：复制/粘贴/复制节点、层级调整、z/layer、锁定/隐藏、删除；全部走 `Document::Transaction`
- [x] 时间轴编辑补全：关键帧多选/批量移动/删除/复制粘贴、缓动查看与编辑、轨道添加删除、折叠分组
- [x] 播放与时间轴体验：播放/暂停/循环/拖动/步进帧稳定同步预览、属性面板和时间轴
- [x] 编辑器内导出 UI：输出路径、尺寸、fps、时长/帧数、编码后端、硬件编码与回退、音频、色彩、背景、元数据
- [x] 导出进度/取消/失败原因/重试/续渲提示；完成后可定位输出文件
- [x] 导出配置复用 `cosine_export`，不要把产品操作只留在 `COSINE_EXPORT_*` 环境变量
- [x] 项目生命周期 UI：新建模板、画布尺寸/背景/导出设置、资源导入/替换/缺失修复、恢复提示、关闭未保存提示

### 阶段 B：可发布

- [x] 文本最低产品线：可靠的中英文/CJK 字体回退链，字体加载失败明确提示
- [x] 真实工作流 E2E：新建→加节点→改属性→打关键帧→拖关键帧→undo/redo→保存→重开→恢复→导出
- [x] 导出 E2E：MP4/MOV/AVI、带音频、进度取消、断点续渲、MediaFoundation/FFmpeg 回退
- [x] Windows 打包与发布冒烟：启动、字体、资源路径、配置目录、设置恢复
- [x] 性能预算：目标机器 60fps 预览；导出吞吐基准回归；避免鼠标悬停/布局抖动
- [x] 环境变量仅保留自动化/诊断入口；常规操作全部由 UI 完成

### 阶段 C：差异化与边界收口

- [ ] `pixel_light_studio` 定位收口：作为 cosine 旗舰示例/垂直模板复用主文档与导出，或独立产品化；不再双线并行膨胀
- [ ] XEL 新语法未定稿前冻结解释器重写；v1.0 不依赖 XEL
- [ ] 决定窗口后端主次：Windows-first 以 Win32 为主/GLFW 为后备，或跨平台以 GLFW 为主
- [ ] `code_editor` / `markdown_viewer` 明确为示例与回归场，不进入 cosine 主产品菜单
- [ ] `native_window` / `window_control` / `inject_lab` / `inject_arcade` / `pixel_lens` 保持为独立实验，不纳入主线发布
- [ ] 3D/raytrace/noise/lighting 示例不作为产品发布阻塞项

### 暂缓之后

- [ ] 复杂文本 shaping / BiDi / `TextSpan` / emoji 彩色字体
- [ ] MSDF 字体、10-bit HDR/EXR、插件系统、docking、多文档标签、无障碍
- [ ] R15 剩余 shaping、G1 圆角嵌套裁剪、G2 字体 MSDF、G3 SVG 图标评估、Smooth polyline overdraw
- [ ] 平台高级能力：托盘/原生菜单、多显示器 DPI、触控/笔、拖放文件

## 引擎剩余待办

### Graphics / 文本（阶段 0 未完成项）

- [ ] 完成 `R15` 文本 shaping（BiDi / 复杂字形 / 字体回退；IME 已做）
- [ ] 完成 `G1` 圆角嵌套裁剪（子项/图片/阴影不再被矩形 scissor 切直角）
- [ ] 完成 `G2` 字体 MSDF 路线（按 `docs/todo-fntmsdf.md` P0–P3）
- [ ] 完成 `G3` 图标清单与 SVG 输入评估
- [ ] 清理 Smooth 折线半透明 overdraw 与批次状态边界（Graphics 批次 6）
- [ ] 清理历史告警：`renderer.cpp` `waitForFences` nodiscard 未使用返回值

### 文本与字体回退（5.4 剩余）

- [ ] `TextSpan` 富文本评估（真实需求出现时）
- [x] 字体回退链基础（阶段 B）：多候选字体列表 + 按 codepoint 尝试 loader 链；Windows/Unix 系统字体目录扫描；`COSINE_CJK_FONT_FACE` 独立生效；缺字在全部字体失败后缓存并在新增字体时失效；找不到可用字体时状态栏 + 启动对话框明确提示
- [ ] 字体回退链进阶（5.4 剩余）：
  - 缺口：无 family/weight/italic 匹配与按 run 选字；无 emoji/彩色字体；无图集淘汰/分页
  - 缺口：`default8.png` 仅 256 个 ASCII 位图格且无动态 glyph loader
  - 缺口：无 DirectWrite/CoreText/fontconfig 字体矩阵与系统字体枚举 API

### 平台细节收口（model/cosine 不直接依赖 windows.h）

- [ ] 原子文件替换移入 platform：`src/model/serialize.cpp`、`src/cosine/document/autosave.cpp` 当前在 `_WIN32` 下直接 `#include <windows.h>` 调 `MoveFileExA`
- [ ] 打开输出路径移入 platform：`src/cosine/app/editor.cpp` 当前在 `_WIN32` 下直接 `#include <windows.h>` 调 `ShellExecuteA`
- [ ] 清理后依赖图验收：model / cosine 不再直接依赖 `windows.h`；export 里的平台相关代码（`ffmpeg_sink.cpp` / `ffmpeg_mux.cpp` / `video_export.cpp`）按需评估是否一并迁入 platform 服务

### XEL

- [ ] XEL 新语法定稿后收敛正式 BNF 并重写解释器

## 暂停池

| 项 | 挂起原因 | 重启条件 |
|---|---|---|
| 亚像素策略 | 需与 pixel_snap 做矩阵实验 | 有实测数据后 |
| TextSpan 文本片段 | 无富文本需求 | 编辑器行内多色 |
| SDF / MSDF | 圆角与图标已走 SDF；字体仍逐字号栅格化 | 超大字号 / 描边字体 |
| 缓动曲线可配置 | 四档够用 | 动画需求复杂 |
| SceneView rotation 单测 | 靠截图人工验收 | 旋转逻辑再改时 |

### 验收与基线

- [x] 每次架构改动保持全量 ctest 通过
- [x] 图形/UI 行为变化同步重录对应 snapshot 基线（Zed-like 视觉升级后已重录 ui_style_snapshot / ui_render_snapshot）
- [x] 导出链路验证帧数、时间、尺寸、颜色格式、字体和恢复状态一致
- [x] 示例冒烟无 Vulkan validation error
- [x] 构建命令保持 `-j4`，不引入 Python/Node 依赖

## UI 视觉升级（Zed-like 风格）

目标：借鉴 Zed 视觉美学提升默认主题与控件观感，不做功能/布局升级；常规操作不变。

- 色调：默认中性灰黑，强调色使用低饱和蓝；降低语义色饱和度；选中/悬停用轻微叠色而非高饱和实块
- 圆角：docked 面板默认直角 `radius_panel=0`；card/row 4；控件 4；浮层/窗口/tooltip 6；仅 pill 保持胶囊
- 密度：默认 body 13 / small 11 / heading 15 / control_height 26 / row_height 24；保留三档 density
- 删除 `rounded_style` 设置：移除字段、设置持久化、Settings 下拉、`COSINE_EDITOR_ROUNDED` 诊断覆盖与相关测试/文档引用
- Panel / ScrollPanel / Splitter：Flush 贴边表面默认无圆角无边框无外围 padding；1px hairline splitter + 较宽透明 hit 区；Card/Elevated/Window 与浮层保留圆角
- 控件：Button/Input/Dropdown/Checkbox/Tab/Menu/ScrollBar/Tooltip/Window 收敛边框、高度、状态叠色与 1px focus
- 文档与验收：更新 `docs/ui_theme_tokens.md` / `docs/ci.md`；重录 UI snapshots；全量 ctest 与示例冒烟通过
- 实施进度（按顺序）：
  - [x] 主题令牌、中性灰黑+低饱和蓝、字号/密度/圆角默认值
  - [x] 删除 `rounded_style` 设置及相关持久化/UI/环境变量/测试
  - [x] Panel / ScrollPanel Flush 贴边规则、Dialog/Card/Overlay padding 显式化
  - [x] Splitter 1px 视觉线 + ScrollBar/Tooltip/Menu/Dropdown/Window 浮层圆角与边框规则
  - [x] 控件密度与状态收敛（Button/Input/Checkbox/Tab/Menu/Window chrome）
  - [x] 文档更新、snapshot 重录、全量测试与示例冒烟

## UI 视觉升级第二阶段（从 UI 基础层到产品，待讨论确认后开工）

判断：第一轮只完成主题令牌/表面/基础贴边规则；产品层仍有大量旧密度、硬编码尺寸、单一控件形态与浮层无阴影问题，需要从 UI 基础组件到产品窗口系统做完整收敛。

### 现状问题清单
- UI 基础层：间距/行高/工具栏高度仍散落硬编码（8/12/14/16/30/32/34/40）；控件缺少 Primary/Secondary/Ghost/Danger/Toggle/Icon 变体；Checkbox 为内缩方块而非勾形、Radio/Slider 偏旧 ImGui 观感；TabBar 仅按钮块；浮层无阴影；Dialog primary 标记无视觉差。
- 产品 Shell：工具栏按钮无分组/分隔；MenuBar 无 active 指示；面板头部各自手拼 Hbox；StatusBar 无分段分隔。
- ScenePanel：Tree 无类型图标/indent guide；[hidden]/[locked] 仅文本；根节点未弱化。
- InspectorPanel：属性行用单个 DragFloat 内嵌标签，缺少标准 label+value property grid；Section 层级弱；Reset 是普通宽按钮。
- Preview/SceneView：选中框/8 控制点/旋转手柄仍有旧硬编码颜色与白块；缺少画布/工作区层级、主次网格、拖动参考线；预览工具栏未分组。
- Timeline：工具栏按钮无分组；Ruler/轨道/关键帧/播放头层级平；标题行用 button_disabled；关键帧仅纯菱形；缺少 hover/选中强化与时间气泡。
- 产品窗口：SettingsWindow 仍为 16px Label/40px 行高/按钮式竖向 TabBar；ExportDialog 字段平铺且按钮在 ScrollPanel 内容内随滚动消失；ResourceBrowser 硬编码 40/110/240；DebugWindow 16px/34px 行高与主界面两套画风。

### 分层实施计划
- Phase 1 UI 基础组件（共享层，影响所有示例）：
  - [x] Button 变体 Primary/Secondary/Ghost/Danger（Toggle/Icon 由 Ghost + 专属控件承接）；Dialog primary/danger 真正生效
  - [x] Checkbox 勾形、Radio、Slider、ColorInput 形态收敛
  - [x] Input/DragFloat/Dropdown 统一 inset 表单风格；TabBar 顶部下划线式 + 垂直 sidebar 式
  - [x] MenuBar/MenuPopup/DropdownList hover/active/selected/checkmark 与轻阴影
  - [x] Window 标题栏统一 32px 左右、控制图标/命中区、Dialog footer 分隔；浮层/菜单/Tooltip 轻量分层阴影
  - [x] ScrollBar/Tooltip 收尾；明确 spacing 尺度与组件高度从主题派生（新增 panel_header/toolbar/status/property_row/window_title/shadow 令牌）
- Phase 2 产品 Shell 与主面板：
  - [x] Shell：工具栏分组+组间 hairline、菜单栏/工具栏/面板头/状态栏统一 chrome 与分隔、StatusBar 分段
  - [x] 统一 PanelHeader 组件（标题/图标/右侧 actions/hairline），替换 Scene/Properties/Preview/Timeline 手拼头部
  - [x] Scene 树：indent guide、hidden/locked 状态标记、hover/selected 分层、root muted
  - [x] Inspector property grid：左 label 右 value、行高 `property_row_height`、Section 标题 muted 紧凑、Reset Ghost 按钮
  - [x] Timeline 视觉重绘：工具条分组、ruler tick/播放头 handle+时间气泡、轨道交替底/选中叠色、关键帧菱形尺寸与选中 halo、空状态
  - [x] Preview/SceneView：画布/工作区层级、选中框/控制点/旋转手柄重绘、网格主次层级、预览工具条分组
- Phase 3 产品窗口与生命周期 UI：
  - [x] SettingsWindow：sidebar list 式竖向 Tab、13px/28–32px 行高、分组标题与分隔线
  - [x] ExportDialog：字段分组（Output/Advanced/Encoding/Audio/Color/Metadata）、固定 footer 按钮条不随滚动、Export Primary / Cancel Secondary / Retry / Open Output Ghost、进度与结果固定展示
  - [x] ResourceBrowser：34px 顶栏/26px 控件/紧凑分类 sidebar/24px 文件行/预览信息分层
  - [x] DebugWindow：已统一主题字号与行高（复核无需额外改动）
  - [x] New Project / Recover / Unsaved / Rename / Missing Resource 对话框统一按钮层级、footer、错误提示与 Danger 动作
- Phase 4 收口与回归：
  - [x] 更新 `docs/ui_theme_tokens.md`：派生尺寸、elevation/shadow、Button variants、PanelHeader、property grid、timeline 规范
  - [x] 重录 `ui_style_snapshot`（scene `0x0d2195a4` / light `0xfac4ff8e`）；`ui_render_snapshot` `0xb9ce675b`
  - [x] 增加视觉约束扫描：`test_example_conventions` 禁止产品层回流旧硬编码色值/尺寸与硬编码主要 Label 字号
  - [x] 生成固定场景导出 PNG 供人工检查：`build/ui_phase2_{editor,empty,settings,export,assets,debug}.png`
  - [x] 全量 ctest + 示例冒烟通过

### 待确认决策
- [x] 优先级确认：UI 基础控件 → 主编辑器 Shell/主面板 → Export/Settings/Assets/Debug
- [x] 允许修改共享 UI 组件（示例统一跟随）；产品专属视觉留在 `src/cosine`
- [x] 风格强度：维持克制 Zed-like
- [x] 主窗口保留系统原生标题栏，仅统一内部浮窗 chrome；自绘一体化顶栏另行评估
- [x] 浮层阴影先做分层圆角矩形近似，后续再评估 SDF soft shadow
- [ ] 是否有必要同步审计 SDF 图标：14/16px、统一线宽、单色 + active accent（未开始，候选）
- [x] 默认保持 body 13 / small 11 / control 26 / row 24，并让 Settings/Export/Debug 也切同密度
