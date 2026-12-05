# 编辑器重设计（src/cosine）

> 范围：`src/cosine/`（编辑器产品层），不含 UI 框架与 model 层。
> 目标：先把架构和界面问题说清楚，再给可分批落地的方案。

## 0. 现状与结论

| 文件 | 行数 | 现状 |
|---|---|---|
| `editor.cpp` | 965 | 上帝类：83 个成员与声明，装配 + IO + 撤销 + 主题 + 面板同步 |
| `timeline_view.hpp` | 547 | 自绘控件，无缩放/滚动/分组，轨道名是 `node 3 · prop 7` |
| `debug_window.cpp` | 513 | 第二套属性编辑器，与 Inspector 重叠 |
| `settings_window.cpp` | 394 | 设置项一半没有落到实际行为 |
| `resource_browser.cpp` | 371 | 独立浮动窗口 |
| `scene_view.hpp` | 183 | 绘制控件，无相机、无命中、无选区 |

结论：**能演示，不能工作**。缺的是"编辑闭环"——选中→修改→撤销→保存→再打开，
以及"看得见"的选区、相机与时间轴工具。

## 1. 代码架构缺陷

1. **`Editor` 是上帝类**：83 个成员、965 行，同时持有 Project/Player/CommandStack/
   EditorSettings/所有控件指针，并承担菜单、工具栏、文件对话框、纹理导入、
   主题派生、面板同步。任何新功能都改同一个文件。
2. **同一状态多份副本**：选中节点有 3 份——`Editor::selected_`、`TreeView` 的
   selection path、`TimelineView::selected_node_`，靠多处手工 `refresh/sync` 调用对齐；
   漏一处就是两侧不一致。
3. **撤销覆盖不全**：`add_shape_node`（直接 `scene.create`）、`import_image`
   （直接改 node 字段）、`new_project`/`load_project`（清空栈）都不走 CommandStack。
   "添加节点不能撤销"是最容易被用户撞到的 bug。
4. **快捷键是装饰**：菜单里写着 `Ctrl+S`/`Space`/`Ctrl+Z`，但 `Editor` 没有
   任何键处理（无 `on_event`/`on_key_down`），也没有全局键映射表，按下无效。
5. **文档设置归错层**：画布尺寸、背景、导出设置放在 `EditorSettings`（编辑器全局、
   内存态），不在 `Project` 里；`Timeline` 的 duration/fps 却在 Project 里。
   结果：换项目画布不变、保存项目丢画布、导出设置无法随项目走。
6. **布局硬编码**：`kTreeWidth=280`/`kPropertyWidth=380`/`kTimelineRatio=0.28`
   是常量；Splitter 比例不持久，重启丢失；没有"重置布局"。
7. **视图归属混乱**：`scene_view.hpp`/`timeline_view.hpp` 在 `src/cosine/` 却声明在
   `namespace xel::ui`，又不属于 `cosine_ui` target（被测试直接编译）。
8. **重复实现**：打开/保存对话框各写 50 行同构代码；Assets/Settings/Debug 三处
   重复建窗；`DebugWindow` 与 Inspector 是两套属性编辑。
9. **死配置**：`preview_canvas`/`preview_fit` 只在设置里读写，SceneView 从不使用；
   Export 页没有任何导出动作；`Playback > Reset` 只改本地 `time_` 不 seek Player。
10. **每帧全量刷新**：`tick` 每帧写 timeline/ruler，`sync_property_panel` 重写全部行，
    `refresh_scene_tree` 整树重建（并重置展开态）。
11. **错误只有状态栏一行字**：保存/打开失败不弹窗、不记录，用户看不到原因。
12. **零测试**：`cosine` 层没有任何 CTest；CommandStack/选择/文档逻辑不可测。

## 2. 界面设计缺陷

| 区域 | 问题 |
|---|---|
| 预览 | 无相机（缩放/平移/适配）；画布尺寸设置无效；无画布边框、无安全区/网格；点画布不能选节点；选中节点无描边 |
| Inspector | 一个平铺滚动列表；无分组（Transform/Appearance/Type）；无节点名、可见性、文字内容、纹理路径；无重置/混合值；`pending_before_` 单变量共享 |
| 时间轴 | 轨道标签是内部 id 而非节点名；无节点分组/折叠；不能缩放或横向滚动；轨道行超出面板即截断（无滚动）；不能新建关键帧；duration/fps/loop 无 UI；吸附常开不可控 |
| 外壳 | 工具栏是文字按钮（`Pause?` 是笔误）；无图标；无撤销/重做入口；状态栏只有一行瞬时文字（无项目名/脏标记/时间/FPS）；标题栏不显示文件名 |
| 窗口 | Assets/Settings/Debug 是自由浮动窗口，可盖住画布，带折叠三角；无停靠/记忆位置 |
| 键盘 | 无焦点链、无快捷键、无 Delete/重命名/F2；Tab 顺序未设计 |
| 视觉 | 默认 `rounded_style=false`（直角经典样式），与引擎现代样式不一致；`focus_policy=Always` 导致点击也显示焦点环；图标/文字/控件高度混用固定值 |
| 反馈 | 空项目无引导；保存/导出失败无可见错误；无"未保存更改"确认 |

## 3. 目标架构

```text
src/cosine/
├── main.cpp
├── app/
│   ├── editor_app.{hpp,cpp}       组合根：Document + Actions + Shell + Panels
│   └── action.{hpp,cpp}           动作表：id/label/shortcut/enabled/execute
├── document/
│   ├── document.{hpp,cpp}         Project + path + dirty + CommandStack + 变更通知
│   ├── selection.{hpp,cpp}        NodeId 选择（唯一真值）+ 变化通知
│   └── document_actions.{hpp,cpp} 新建/打开/保存/添加/删除/重命名/导入
├── shell/
│   ├── shell.{hpp,cpp}            菜单/工具栏/状态栏（只绑定 Action）
│   ├── layout_state.{hpp,cpp}     Splitter 比例、面板可见性、窗口位置
│   └── theme_builder.{hpp,cpp}    EditorSettings → Theme（纯函数）
├── panels/
│   ├── scene_panel.{hpp,cpp}      场景树 + 添加/删除/重命名
│   ├── inspector_panel.{hpp,cpp}  属性注册表驱动的分组行
│   ├── preview_panel.{hpp,cpp}    预览 + 相机工具条
│   └── timeline_panel.{hpp,cpp}   时间轴 + 头部工具（缩放/添加关键帧/时长）
├── views/
│   ├── scene_view.{hpp,cpp}       绘制 + 相机 + 命中 + 选区叠加
│   └── timeline_view.{hpp,cpp}    分组轨道/缩放/滚动
├── settings/
│   ├── editor_settings.{hpp,cpp}  带序列化的用户配置
│   └── settings_dialog.{hpp,cpp}
└── util/texture_cache.{hpp,cpp}
```

数据流（单向）：

```text
用户操作 → Action → Document 命令 → 模型变更 → notify
                                            ├→ ScenePanel / Inspector / Timeline / Preview 刷新
                                            └→ Shell（dirty 标记、撤销可用性）
```

## 4. 关键决策

- **D1 Document 单一真值**：`Project` + 路径 + `dirty` + `CommandStack` + `Selection`
  收进 `Document`；面板只读 + 订阅，禁止各自存选中副本。
- **D2 Action 层**：菜单、工具栏、快捷键共用一张动作表；快捷键由 Shell 装到 root，
  解决"菜单写死快捷键"的假象。`enabled` 由 Document 状态推导（如无撤销则灰显）。
- **D3 属性注册表**：Inspector 用 `PropertyId → {label, 范围, 步长, 单位, 控件类型}`
  描述字段，与时间轴共用同一套属性 id；分组用现成 `Section`。
- **D4 预览相机**：`SceneView` 增加 `camera{zoom, offset}`、画布矩形、命中测试与
  选中描边；工具条提供 适配/1:1/缩放百分比。`preview_canvas` 由 Document 提供。
- **D5 时间轴 2.0**：按场景节点分组（可折叠），标签用节点名 + 属性名；滚轮缩放、
  平移、行区域滚动；头部提供添加/删除关键帧、duration/fps/loop、吸附开关。
- **D6 布局持久化**：`layout_state` 存 Splitter 比例与面板可见性，随 `EditorSettings`
  落盘；提供"重置布局"。
- **D7 文档设置入项目**：画布尺寸/背景/导出参数进 `Project`（`.cosine` 版本 +1，
  旧文件按默认值读）。编辑器全局偏好（主题/密度/快捷键）仍留在 `EditorSettings`。
- **D8 撤销完整**：所有模型变更走命令（含添加/删除/重命名节点、导入图片、
  项目设置）。`dirty` 由命令栈状态推导，关闭前确认。

## 5. 分阶段计划

| 阶段 | 内容 | 验收 |
|---|---|---|
| **P0 结构与基线** | 拆 `Document`/`Selection`/`Action` 骨架；视图迁入 `views/` 并统一命名空间；Inspector 同步改为订阅 | 界面像素不变，`ctest` 全绿，`Editor` < 300 行 |
| **P1 编辑闭环** | Action 表 + 真快捷键；添加/删除/重命名节点、导入图片入命令栈；dirty 标记与关闭确认；`step_frame` 用 timeline.fps；Reset 真正 seek | 全操作可撤销；`Ctrl+S`/`Space`/`Del` 生效 |
| **P2 Inspector 2.0** | 属性注册表 + 分组（Transform/Appearance/Type）；补 name/visible/text/texture；空选中引导；重置与单位 | 所有节点字段可编辑；与时间轴属性一致 |
| **P3 预览 2.0** | 相机（缩放/平移/适配）、画布边框、选区描边、点击命中选中、网格/安全区开关 | 画布尺寸生效；点谁选谁 |
| **P4 时间轴 2.0** | 节点分组轨道、缩放入平、行滚动、添加/删除关键帧、duration/fps/loop、吸附开关 | 10 条轨道可完整操作 |
| **P5 外壳与视觉** | 图标工具栏（Icon+SdfAtlas）、状态栏分段（项目/选中/时间/FPS）、面板标题条、默认圆角主题、设置窗口重排、布局持久化 | 视觉统一；布局重启保持 |
| **P6 文档与导出** | 项目设置入 `.cosine`（版本 +1）；PNG/帧序列导出；最近文件 | 保存重开画布一致；导出可运行 |

前置：**先修 `Widget → Node` 迁移遗留**——当前 `test/` 仍 include `ui/element/widget.hpp`，
全量构建在测试目标上失败，无法作为验收基线。这一步是 P0 的入口条件。
