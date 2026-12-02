#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"
#include "font_atlas_owner.hpp"
#include "frame_loop.hpp"
#include "pipeline_cache.hpp"
#include "ui_pipeline.hpp"
#include "vertex_layout.hpp"
#include "../render_backend.hpp"
#include "../../graphics/drawable.hpp"
#include "../../graphics/text/font_atlas.hpp"
#include "../../graphics/frame_stats.hpp"

#define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#include <glm/glm.hpp>

#include <chrono>
#include <string>
#include <vector>

namespace xel::backend::vulkan
{

struct UniformBufferObject
{
    alignas(16) glm::mat4 model;
    alignas(16) glm::mat4 view;
    alignas(16) glm::mat4 proj;
};

class Renderer : public RenderBackend
{
public:
    constexpr static int MAX_FRAMES_IN_FLIGHT = FrameLoop::kFramesInFlight;

    // 管线缓存与具体着色器无关（见 PipelineCache）；Renderer 只注册自己的规格。
    Renderer(VulkanContext& context, VulkanResources& resources, FontAtlasOwner& fonts,
             PipelineCache& pipelines);
    ~Renderer() override;

    graphics::FontAtlas& font_atlas() override { return fonts_.atlas(); }
    const graphics::FontAtlas& font_atlas() const { return fonts_.atlas(); }
    // 设备级共享的管线缓存（多窗口下同一个对象）。
    PipelineCache& pipeline_cache() { return pipelines_; }
    PipelineId ui_pipeline_id() const { return ui_pipeline_; }
    const graphics::FrameStats& stats() const override { return frame_stats_; }
    const graphics::FrameStats& frame_stats() const { return frame_stats_; }

    // 一帧：清空 DrawList → append → 录制 → 提交
    // present 由 FrameLoop 做
    void render(const FrameContext& frame, const graphics::Drawable& drawable,
                glm::vec4 clear_color);

    void begin_frame(const FrameContext& frame, glm::vec4 clear_color);
    void draw(const graphics::Drawable& d);
    void end_frame(const FrameContext& frame);

    void set_scissor(float x, float y, float w, float h);
    void reset_scissor();
    void set_pixel_scale(float scale) { pixel_scale_ = scale > 0.0f ? scale : 1.0f; }
    float pixel_scale() const { return pixel_scale_; }
    void set_font_pixel_ratio(float ratio) { fonts_.set_pixel_ratio(ratio); }
    // RenderBackend：一个比例同时作用于渲染投影与字体栅格化。
    void set_scale(float scale) override
    {
        set_pixel_scale(scale);
        set_font_pixel_ratio(scale);
    }

    bool upload_texture(uint32_t image_index, uint32_t width, uint32_t height,
                        const unsigned char* rgba);
    void clear_texture(uint32_t image_index);
    void set_image_name(uint32_t image_index, std::string name);
    static constexpr uint32_t max_image_slots() { return graphics::kMaxImageSlots; }

    std::vector<graphics::TextureResource> texture_resources() const override;

    std::vector<unsigned char> render_offscreen(const graphics::Drawable& drawable,
                                               uint32_t width, uint32_t height,
                                               float pixel_scale = 1.0f);

    std::vector<unsigned char> capture(const graphics::Drawable& drawable, std::uint32_t width,
                                       std::uint32_t height) override
    {
        return render_offscreen(drawable, width, height, pixel_scale_);
    }
private:
    const vk::raii::Pipeline& pipeline_for(vk::Format color_format)
    {
        return pipelines_.pipeline(ui_pipeline_, color_format);
    }
    const vk::raii::PipelineLayout& pipeline_layout() const
    {
        return pipelines_.layout(ui_pipeline_);
    }
    vk::DescriptorSetLayout descriptor_set_layout() const
    {
        return pipelines_.descriptor_set_layout(ui_pipeline_);
    }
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

    struct ImageSlot
    {
        vk::raii::Image image = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        vk::raii::ImageView view = nullptr;
        std::string name;
        uint32_t width = 0;
        uint32_t height = 0;
        bool valid = false;
    };

    void update_image_slot_descriptors(uint32_t image_index);

    vk::raii::DescriptorSet& descriptor_set(uint32_t index, uint32_t slot)
    {
        return descriptor_sets_[index * graphics::kMaxTextureSlots + slot];
    }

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
    FrameContext         current_frame_{};
    bool                 frame_open_ = false;
    graphics::FrameStats frame_stats_{};
    glm::vec4             clear_color_{0.0f, 0.0f, 0.0f, 0.0f};
    std::chrono::steady_clock::time_point last_frame_time_{};
    bool                 has_last_frame_ = false;

    vk::raii::CommandPool   command_pool_         = nullptr;
    std::vector<vk::raii::CommandBuffer> command_buffers_;

    vk::raii::Image        white_image_        = nullptr;
    vk::raii::DeviceMemory white_image_memory_ = nullptr;
    vk::raii::ImageView    white_image_view_   = nullptr;
    vk::raii::Image        placeholder_image_  = nullptr;
    vk::raii::DeviceMemory placeholder_memory_ = nullptr;
    vk::raii::ImageView    placeholder_view_   = nullptr;
    std::vector<ImageSlot> image_slots_;

    vk::raii::DescriptorPool descriptor_pool_ = nullptr;
    std::vector<vk::raii::DescriptorSet> descriptor_sets_;

    std::vector<vk::raii::Buffer> uniform_buffers_;
    std::vector<vk::raii::DeviceMemory> uniform_buffers_memory_;
    std::vector<void*> uniform_buffers_mapped_;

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
    PipelineCache& pipelines_;
    PipelineId ui_pipeline_ = PipelineCache::kInvalid;
};
} // namespace xel::backend::vulkan