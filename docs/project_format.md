# 项目文件格式（`.cosine`）

> 状态：**已定**（2026-10-27），实现见 M6.1。
> 本文是写入/读取实现的唯一依据；实现偏差必须先改本文。
> 相关：`src/model/scene.hpp`、`src/model/property.hpp`、`src/model/timeline.hpp`、`src/model/easing.hpp`。

## 1. 设计目标

- **确定性**：同一项目重复保存，字节完全一致（便于 diff、测试、缓存）。
- **可演进**：新增字段不破坏旧读取器；不兼容变更靠主版本号显式拒绝。
- **自校验**：损坏、截断、文本模式污染都能在读取早期被识别。
- **不存指针**：只存 id，读回时重建父子关系。

## 2. 文件头（16 字节）

| 偏移 | 大小 | 字段 | 值 / 说明 |
|---|---|---|---|
| 0 | 4 | magic | `'C' 'S' 'N' 'P'` = `43 53 4E 50`（cosine scene project） |
| 4 | 4 | guard | `0D 0A 1A 0A`（CR LF SUB LF） |
| 8 | 1 | major | 主版本，不兼容变更时 +1。**从 1 开始** |
| 9 | 1 | minor | 次版本，向后兼容新增时 +1 |
| 10 | 2 | flags | 小端 uint16，见 §2.1 |
| 12 | 4 | header_size | 小端 uint32，当前为 **16** |

### 2.1 flags 位定义

| 位 | 含义 | v1.0 取值 |
|---|---|---|
| 0 | 端序标记（0 = 小端） | 0 |
| 1 | 文件末尾存在 CRC32 | 0（保留，暂不写） |
| 2 | payload 经过压缩 | 0（保留） |
| 3–15 | 保留，必须为 0 | 0 |

读取器必须**忽略未知的保留位**，但若发现不认识的位被置 1，可给出警告。

### 2.2 guard 的作用

`0D 0A 1A 0A` 沿用 PNG 的思路：如果文件被 FTP / 邮件 / Windows 文本模式
把 `0A` 改写成 `0D 0A`，这 4 字节就对不上，读取器可以在解析前直接判定
「文件被文本模式损坏」，而不是解析到一半才报错。

### 2.3 头部十六进制示例

```text
43 53 4E 50  0D 0A 1A 0A  01 03 00 00  10 00 00 00
└─ CSNP ──┘  └─ guard ──┘ └ maj min ┘  └ header 16 ┘
              flags=0x0000 ┘
```

## 3. 端序与读写规则

- **固定小端**。不随平台变化。
- **逐字段显式读写**，禁止把结构体直接 `memcpy` 落盘：

```cpp
// 推荐
void write_u32(std::vector<uint8_t>& out, std::uint32_t v);
std::uint32_t read_u32(std::span<const std::uint8_t> in, std::size_t& offset);

// 禁止
out.insert(out.end(), reinterpret_cast<const uint8_t*>(&some_struct), ...);
```

原因：结构体有填充字节、`std::string`/`std::vector` 内是指针、端序与对齐因编译器而异。

- 浮点按 **IEEE-754 原样**写出（4 字节），不做量化。
- 字符串统一为 **UTF-8** 原样字节，长度用 `u32` 前缀；不写终止符。

## 4. 类型标签（`value_tag`）

`PropertyValue` 是 `std::variant<float, vec2, vec3, vec4, bool, string, uint32_t>`。
**不直接使用 `variant::index()`**（它是实现细节），改用显式且稳定的 tag：

| tag | 类型 | 负载 |
|---|---|---|
| 0 | `float` | 4 字节 |
| 1 | `glm::vec2` | 8 字节（2 × f32） |
| 2 | `glm::vec3` | 12 字节 |
| 3 | `glm::vec4` | 16 字节 |
| 4 | `bool` | 1 字节（0/1） |
| 5 | `std::string` | `u32` 长度 + UTF-8 字节 |
| 6 | `std::uint32_t` | 4 字节 |

建议加一条 `static_assert` 或用 switch 全覆盖，保证 tag 与 variant 分支同步演进。

## 5. payload 布局

顺序固定：`节点表 → 时间轴元数据 → 轨道表 → 项目设置 → 结束标记 →（可选）CRC32`。

### 5.1 节点表

```text
node_count u32
每个节点:
  id            u64
  type          u8       0=Group 1=Shape 2=Text 3=Image 4=Camera
  flags         u8       bit0 visible(默认1)  bit1 ellipse
  position      f32 × 2
  rotation      f32       弧度
  scale         f32 × 2
  size          f32 × 2   Shape / Image
  color         f32 × 4
  text_size     f32
  texture_id    u32
  zoom          f32
  name          u32 长度 + UTF-8
  text          u32 长度 + UTF-8
  texture_path  u32 长度 + UTF-8   ← v1.1 新增：图片资源路径
  child_count   u32
  child_ids     u64 × child_count     ← 保留顺序
  texture_resource u32              ← v1.3 新增：资源表引用 id 0=仅用 texture_path
  layer u32                         ← v1.4 新增：渲染层级（越大越靠上）
```

- **只存 `child_ids`，不存 `parent_id`**：读回时遍历一次把 `parent` 反推出来，
  避免两份关系不一致。根节点 = 没有被任何 `child_ids` 引用的节点。
- **`Scene` 的 root 也是一个普通节点**（id 最小、无父），会一并写出。
  读回时取「未被引用为 child 且 id 最小」的那个节点作为 root，
  这样「新节点自动挂到 root」的语义得以恢复。
- `children` 的**顺序即绘制顺序**，必须原样保留（`paint_order` 依赖它）。
- 所有字段**无条件写出**（即使该类型用不到），保证布局与版本一致、读取代码简单。

### 5.2 时间轴元数据

```text
duration    f32
fps         f32
loop        u8        0/1
time_scale  f32
```

### 5.3 轨道表

```text
track_count u32
每条轨道:
  node_id       u64
  property_id   u32       见 src/model/property.hpp（1=Position … 10=TextureId）
  key_count     u32
  每个关键帧:
    time        f32
    easing      u8        0=Linear 1=EaseIn 2=EaseOut 3=EaseInOut 4=CubicBezier
    custom      f32 × 4   x1,y1,x2,y2（easing != CubicBezier 时写默认值）
    value_tag   u8        见 §4
    value       按 tag 的负载
```

### 5.4 项目设置（v1.2）

```text
canvas              f32 × 2
background          f32 × 4   RGBA（线性）
export_size         f32 × 2
export_fps          u32
export_background   f32 × 4
```

读 v1.0 / v1.1 文件时使用默认值（1280×720、1920×1080@30）。

### 5.5 资源引用表与编辑器状态（v1.3）

```text
resource_count u32
每条资源:
  id       u32      唯一且 >= 1
  type     u8       0=Image
  path     u32 长度 + UTF-8   项目目录内保存相对路径 目录外保留原路径
selected_node u64    0=无选中
```

- 节点的 `texture_resource` 引用资源表 id；读回时解析为 `texture_path` 方便运行时使用。
- 保存项目时写入前把项目目录内绝对资源路径规范成相对路径；资源实际文件不入 `.cosine`，只存引用。
- `selected_node` 保存编辑器选择状态，读回后若节点不存在则拒绝文件。
- 读 v1.0 / v1.1 / v1.2 时资源表为空、`selected_node` 为 0；旧节点只有 `texture_path`。

### 5.6 结束标记与可选校验

```text
end_marker  u32 = 'E' 'N' 'D' '!'  → 字节 45 4E 44 21
crc32       u32（仅当 flags.bit1 = 1）  覆盖 header 起到 end_marker（含）的全部字节
```

`end_marker` 用于区分「文件正常结束」与「被截断但恰好前面对得上」。

## 6. 确定性要求

保存时按以下规则排序，保证同一项目产生相同字节：

| 内容 | 排序键 |
|---|---|
| 节点 | `id` 升序 |
| 轨道 | `(node_id, property_id)` 升序 |
| 关键帧 | `time` 升序；`time` 相同则保持插入顺序（稳定排序） |
| 字符串 | UTF-8 原样，不做规范化 |

`NodeId` 自增不复用、`PropertyId` 是编译期常量，两者都已经满足「稳定 id」前提。

## 7. 版本与兼容

- **major 不同 → 直接拒绝**：

  ```text
  error: unsupported project version 2.0 (this build supports 1.x)
  ```

- **minor 更高 → 默认拒绝**（避免静默丢字段），错误信息带文件版本与支持版本。
- **minor 更低 → 正常读取**：读取器必须能读所有 `minor <= 自身` 的文件。

### 版本变更记录

| 版本 | 变更 |
|---|---|
| 1.0 | 初版：节点表 + 时间轴元数据 + 轨道表 + `END!` |
| 1.1 | 节点表末尾新增 `texture_path`（图片资源路径）。`texture_id` 语义收紧为「运行时纹理句柄，0 = 未绑定」（世代 + 槽号，仅运行时有效，不跨进程稳定；槽回收后旧句柄自动失效）。读 1.0 文件时 `texture_path` 留空，由编辑器按需重新绑定。 |
| 1.2 | 轨道表后新增项目设置（画布尺寸/底色、导出尺寸/帧率/底色）。读 1.0 / 1.1 文件时用默认值。 |
| 1.3 | 节点表末尾新增 `texture_resource`；项目设置后新增资源引用表和编辑器选择状态 `selected_node`。读 1.0/1.1/1.2 时资源表为空、选择为 0。 |
| 1.4 | 节点 flags 增加 `locked` 位（0x04），节点表末尾新增 `layer u32`。读旧版本时 `locked=false`、`layer=0`。 |
- 读取器**不做「尽力解析」**：宁可报错，也不要写出损坏文件。

## 8. 错误处理

| 情况 | 提示 |
|---|---|
| 魔术头不匹配 | `not a cosine project (bad magic)` |
| guard 不匹配 | `project file was corrupted by text-mode transfer` |
| 版本不支持 | `unsupported project version X.Y (this build supports 1.x)` |
| 读到文件尾但仍缺字段 | `unexpected end of file at offset N` |
| 长度字段超限 | `length N exceeds limit`（单字符串上限 64 MB，节点数上限 1,000,000） |
| `child_ids` 自引用 / 成环 | `invalid hierarchy: cycle at node N` |
| `child_ids` 重复引用 | `invalid hierarchy: node N has multiple parents` |
| 资源 id 为 0 / 重复 | `invalid resource id` / `duplicate resource id N` |
| 未知资源类型 | `unknown resource type N` |
| 节点引用不存在的资源 | `node N references unknown resource R` |
| 选中节点不存在 | `selection references unknown node N` |

## 9. 演进策略

- **不引入 chunk**：当前字段集稳定，版本号足以表达演进。
- **何时改成 chunk**：出现「可选大块资源」时（内嵌图片、图集缓存、脚本源码），
  再改为 `type(4) + size(4) + payload`，未知 chunk 直接跳过。
- **压缩**：需要时置 `flags.bit2`，压缩算法写入 payload 头部（`u8 codec`），
  读取器不支持该 codec 时报错。
- **CRC32**：v1.0 先不启用（`flags.bit1 = 0`），字段位置已预留，后续启用不需改版本。

## 10. 未定项

1. 资源已决定不内嵌：v1.3 资源表只存路径引用，项目目录内保存相对路径，目录外保留原路径。
2. 压缩 codec 选型（zstd / lz4 / 无）。
3. 是否需要「增量保存 / 撤销记录落盘」。

压缩与增量保存后续需要时再决定并记入 `docs/todo.md`。
