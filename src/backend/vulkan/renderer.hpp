#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"
#include "font_atlas_owner.hpp"
#include "frame_loop.hpp"
#include "vertex_layout.hpp"
#include "../render_backend.hpp"
#include "../../graphics/drawable.hpp"
#include "../../graphics/font_atlas.hpp"
#include "../../graphics/frame_stats.hpp"

#define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#include <glm/glm.hpp>

#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

namespace xel::backend::vulkan
{

struct UniformBufferObject
{
    alignas(16) glm::mat4 model;
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
};

struct PushConstant
{
    glm::vec2 scale;
    glm::vec2 translate;
    float time;
    // 1 / pixel_scale：物理像素 → 逻辑像素，只用于 fwidth 退化时的 AA 兜底宽度。
    float inv_pixel_scale;
};

// ── 渲染器：不持有交换链、不认识窗口 ────────────────────────────
//
// 它负责"把一份 DrawList 录成一帧并提交"，目标由调用方给的 `FrameContext`
// 决定。因此同一个 Renderer 可以服务任意格式的 target（交换链 BGRA / 离屏 RGBA /
// 将来 HDR），也可以同时被多个窗口的 FrameLoop 驱动。
class Renderer : public RenderBackend
{
public:
    constexpr static int MAX_FRAMES_IN_FLIGHT = FrameLoop::kFramesInFlight;

    Renderer(VulkanContext& context, VulkanResources& resources, FontAtlasOwner& fonts);
    ~Renderer() override;

    graphics::FontAtlas& font_atlas() override { return fonts_.atlas(); }
    const graphics::FontAtlas& font_atlas() const { return fonts_.atlas(); }
    const graphics::FrameStats& stats() const override { return frame_stats_; }
    const graphics::FrameStats& frame_stats() const { return frame_stats_; }

    // 一帧：清空 DrawList → append → 录制 → 提交（不 present）。
    // present 由 FrameLoop 做，因为交换链时序不属于"怎么画"。
    void render(const FrameContext& frame, const graphics::Drawable& drawable,
                glm::vec4 clear_color);

    // 增量接口（同一帧内多次提交不同 Drawable）。
    void begin_frame(const FrameContext& frame, glm::vec4 clear_color);
    void draw(const graphics::Drawable& d);
    void end_frame(const FrameContext& frame);

    void set_scissor(float x, float y, float w, float h);
    void reset_scissor();
    // 逻辑像素 → framebuffer 像素的比例。后端不关心这是「UI 缩放」还是别的：
    // 它只负责把收到的顶点坐标按这个比例映射到物理像素（投影 / scissor / 离屏尺寸）。
    void set_pixel_scale(float scale) { pixel_scale_ = scale > 0.0f ? scale : 1.0f; }
    float pixel_scale() const { return pixel_scale_; }
    void set_font_pixel_ratio(float ratio) { fonts_.set_pixel_ratio(ratio); }
    // RenderBackend：一个比例同时作用于渲染投影与字体栅格化。
    void set_scale(float scale) override
    {
        set_pixel_scale(scale);
        set_font_pixel_ratio(scale);
    }

    // 图片槽（CO-2）：RGBA8 上传到第 index 个图片槽（0 基，最多 kMaxImageSlots 张）。
    // 槽位重建 image/view 后，会把它写回所有帧的 descriptor set，下一帧生效。
    // 返回 false 表示 index 越界、尺寸为 0 或像素为空。
    bool upload_texture(uint32_t image_index, uint32_t width, uint32_t height,
                        const unsigned char* rgba);
    // 把槽恢复为占位纹理（棋盘格），不释放槽位。
    void clear_texture(uint32_t image_index);
    static constexpr uint32_t max_image_slots() { return graphics::kMaxImageSlots; }

    // 离屏渲染一帧到 RGBA8（sRGB 编码），返回像素（行优先，从顶部开始）。
    // pixel_scale 为 1 时逻辑坐标与像素一一对应；目标不参与 swapchain 生命周期。
    std::vector<unsigned char> render_offscreen(const graphics::Drawable& drawable,
                                               uint32_t width, uint32_t height,
                                               float pixel_scale = 1.0f);
    // RenderBackend：离屏读回（用当前 pixel_scale_）。
    std::vector<unsigned char> capture(const graphics::Drawable& drawable, std::uint32_t width,
                                       std::uint32_t height) override
    {
        return render_offscreen(drawable, width, height, pixel_scale_);
    }
private:
    void create_descriptor_set_layout();
    // 每种输出格式一个 pipeline（交换链 BGRA / 离屏 RGBA / 将来 HDR）。
    // 首次使用某格式时才创建。
    const vk::raii::Pipeline& pipeline_for(vk::Format color_format);
    vk::raii::Pipeline create_pipeline_for(vk::Format color_format);
    void create_command_pool();
    void create_white_texture();
    void create_placeholder_texture();
    void create_texture_image();
    void create_texture_image_view();
    void create_texture_sampler();
    void create_dynamic_buffers();
    void create_uniform_buffers();
    void create_descriptor_pool();
    void create_descriptor_sets();
    void create_command_buffers();
    void create_sync_objects();
    void recreate_render_finished_semaphores();

    void update_uniform_buffer(uint32_t frame_index, vk::Extent2D extent);
    void update_push_constants(uint32_t frame_index, const RenderTarget& target);

    void upload_vertex_data(vk::raii::CommandBuffer& command_buffer, uint32_t frame_index);
    void record_batches(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                        uint32_t frame_index, float scale);

    void begin_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                         glm::vec4 clear_color);
    void begin_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target);
    void end_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target);

    // 图片槽的 GPU 资源。尺寸可变，重建时整个替换。
    struct ImageSlot
    {
        vk::raii::Image image = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        vk::raii::ImageView view = nullptr;
        bool valid = false;
    };

    void update_image_slot_descriptors(uint32_t image_index);

    vk::raii::DescriptorSet& descriptor_set(uint32_t index, uint32_t slot)
    {
        return descriptor_sets_[index * graphics::kMaxTextureSlots + slot];
    }

    // 资源工具（image / buffer / 单次命令）已抽到 VulkanResources。
    // 这里只保留与 rendertarget 相关的 layout 转换。
    std::vector<char> read_file(const std::string& filename);
    vk::raii::ShaderModule create_shader_module(const std::vector<char>& code) const;
    void transition_image_layout(
        vk::raii::CommandBuffer& command_buffer,
        const RenderTarget&     target,
        vk::ImageLayout         old_layout,
        vk::ImageLayout         new_layout,
        vk::AccessFlags2        src_access_mask,
        vk::AccessFlags2        dst_access_mask,
        vk::PipelineStageFlags2 src_stage_mask,
        vk::PipelineStageFlags2 dst_stage_mask
    );

    graphics::DrawList   draw_list_;
    RenderTarget         active_target_{};
    // 当前正在录制的帧（begin_frame 设置，end_frame 使用）。
    FrameContext         current_frame_{};
    bool                 frame_open_ = false;
    graphics::FrameStats frame_stats_{};
    glm::vec4             clear_color_{0.0f, 0.0f, 0.0f, 0.0f};
    std::chrono::steady_clock::time_point last_frame_time_{};
    bool                 has_last_frame_ = false;


    vk::raii::DescriptorSetLayout descriptor_set_layout_ = nullptr;

    vk::raii::PipelineLayout pipeline_layout_ = nullptr;
    // vk::Format → 已编译的 pipeline。不可变、可共享、创建昂贵，因此缓存。
    std::unordered_map<vk::Format, vk::raii::Pipeline> pipelines_;

    vk::raii::CommandPool   command_pool_         = nullptr;
    std::vector<vk::raii::CommandBuffer> command_buffers_;

    // 字体纹理与 sampler 属于 FontAtlasOwner（设备级共享），这里不再持有。

    vk::raii::Image        white_image_        = nullptr;
    vk::raii::DeviceMemory white_image_memory_ = nullptr;
    vk::raii::ImageView    white_image_view_   = nullptr;
    // 未加载的图片槽共用的占位视图（棋盘格），避免显示成纯白或字体片段。
    vk::raii::Image        placeholder_image_  = nullptr;
    vk::raii::DeviceMemory placeholder_memory_ = nullptr;
    vk::raii::ImageView    placeholder_view_   = nullptr;
    std::vector<ImageSlot> image_slots_;

    vk::raii::DescriptorPool descriptor_pool_ = nullptr;
    std::vector<vk::raii::DescriptorSet> descriptor_sets_;

    std::vector<vk::raii::Buffer> uniform_buffers_;
    std::vector<vk::raii::DeviceMemory> uniform_buffers_memory_;
    std::vector<void*> uniform_buffers_mapped_;

    // 同步对象与帧索引已移到 FrameLoop（交换链时序不属于"怎么画"）。
    float pixel_scale_ = 1.0f;

    // 顶点和索引
    std::vector<vk::raii::Buffer>       staging_vertex_buffers_;
    std::vector<vk::raii::DeviceMemory> staging_vertex_memories_;
    std::vector<void*>                  staging_vertex_mapped_;

    std::vector<vk::raii::Buffer>       staging_index_buffers_;
    std::vector<vk::raii::DeviceMemory> staging_index_memories_;
    std::vector<void*>                  staging_index_mapped_;

    std::vector<vk::raii::Buffer>       device_vertex_buffers_;
    std::vector<vk::raii::DeviceMemory> device_vertex_memories_;
    std::vector<vk::raii::Buffer>       device_index_buffers_;
    std::vector<vk::raii::DeviceMemory> device_index_memories_;

    static constexpr size_t MAX_VERTICES_ = 65536 * 4;
    static constexpr size_t MAX_INDICES_ = 65536 * 4 * 3 / 2;

    VulkanContext& context_;
    VulkanResources& resources_;
    FontAtlasOwner& fonts_;
};
} // namespace xel::backend::vulkan