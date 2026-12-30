#pragma once

#include "vulkan_context.hpp"
#include "vulkan_resources.hpp"
#include "font_atlas_owner.hpp"
#include "frame_loop.hpp"
#include "pipeline_cache.hpp"
#include "ui_pipeline.hpp"
#include "image_slots.hpp"
#include "offscreen_target.hpp"
#include "../render_backend.hpp"
#include "../../graphics/frame_buffer.hpp"
#include "../../graphics/drawable.hpp"
#include "../../graphics/mesh.hpp"
#include "../../graphics/scene3d.hpp"
#include "../../graphics/text/font_atlas.hpp"
#include "../../graphics/frame_stats.hpp"

// #define GLM_FORCE_DEFAULT_ALIGNED_GENTYPES
#include <glm/glm.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace xel::backend::vulkan
{

struct UniformBufferObject
{
    // 相机 UBO：只有 scene3d.slang 读取；2D 管线不用
    alignas(16) glm::mat4 view_proj;
    alignas(16) glm::vec4 camera_pos;
    alignas(16) glm::vec4 light_dir;
};
static_assert(sizeof(UniformBufferObject) == sizeof(graphics::SceneCamera),
              "UBO must match graphics::SceneCamera");

class Renderer : public RenderBackend
{
public:
    constexpr static int MAX_FRAMES_IN_FLIGHT = FrameLoop::kFramesInFlight;

    using MeshId = std::uint32_t;
    static constexpr MeshId kInvalidMesh = ~0u;

    // 管线缓存与具体着色器无关（见 PipelineCache）；Renderer 只注册自己的规格
    Renderer(VulkanContext& context, VulkanResources& resources, FontAtlasOwner& fonts,
             PipelineCache& pipelines);
    ~Renderer() override;

    graphics::FontAtlas& font_atlas() override { return fonts_.atlas(); }
    const graphics::FontAtlas& font_atlas() const { return fonts_.atlas(); }
    bool font_cjk_loaded() const override { return fonts_.cjk_font_loaded(); }
    std::string font_status() const override { return fonts_.font_status(); }
    std::string font_warning() const override { return fonts_.font_warning(); }
    // 设备级共享的管线缓存（多窗口下同一个对象）
    PipelineCache& pipeline_cache() { return pipelines_; }
    PipelineId ui_pipeline_id() const { return ui_pipeline_; }
    PipelineId scene3d_pipeline_id() const { return scene3d_pipeline_; }
    PipelineId scene3d_line_pipeline_id() const { return scene3d_line_pipeline_; }
    PipelineId light2d_pipeline_id() const { return light2d_pipeline_; }
    const graphics::FrameStats& stats() const override { return frame_stats_; }
    const graphics::FrameStats& frame_stats() const { return frame_stats_; }

    // 一帧：清空 DrawList → append → 录制 → 提交
    // present 由 FrameLoop 做
    void render(const FrameContext& frame, const graphics::Drawable& drawable,
                glm::vec4 clear_color);

    void begin_frame(const FrameContext& frame, glm::vec4 clear_color);
    void draw(const graphics::Drawable& d);
    // 3D 内容：必须在 append UI 之前调用（本帧先 3D 后 UI 的顺序 = 调用顺序）
    void draw_scene3d(const graphics::Scene3D& scene);
    void end_frame(const FrameContext& frame);

    void set_scissor(float x, float y, float w, float h);
    void reset_scissor();
    void set_pixel_scale(float scale) { pixel_scale_ = scale > 0.0f ? scale : 1.0f; }
    float pixel_scale() const { return pixel_scale_; }
    void set_font_pixel_ratio(float ratio) { fonts_.set_pixel_ratio(ratio); }
    // RenderBackend：一个比例同时作用于渲染投影与字体栅格化
    void set_scale(float scale) override
    {
        set_pixel_scale(scale);
        set_font_pixel_ratio(scale);
    }

    float scale() const override { return pixel_scale_; }

    // 调试像素检查器：启用时主画面渲染到 swapchain 后复制 source texture
    // 再按物理像素 nearest blit 到面板区域 最后叠加 overlay chrome
    struct InspectorFrame
    {
        bool enabled = false;
        bool freeze = false;
        std::uint32_t zoom = 1;
        std::int32_t source_x = 0;
        std::int32_t source_y = 0;
        std::uint32_t source_width = 0;
        std::uint32_t source_height = 0;
        std::int32_t dest_x = 0;
        std::int32_t dest_y = 0;
        std::uint32_t dest_width = 0;
        std::uint32_t dest_height = 0;
        const graphics::Drawable* overlay = nullptr;
    };
    void set_inspector_frame(const InspectorFrame& frame) { inspector_frame_ = frame; }

    graphics::TextureHandle create_texture(std::uint32_t width, std::uint32_t height,
                                          const unsigned char* rgba,
                                          graphics::TextureFormat format,
                                          graphics::TextureWrap wrap,
                                          graphics::TextureFilter filter =
                                              graphics::TextureFilter::Linear) override;
    bool destroy_texture(graphics::TextureHandle handle) override;
    void set_texture_name(graphics::TextureHandle handle, std::string name) override;
    std::uint32_t live_texture_count() const override { return image_slots_.live_count(); }
    std::uint32_t max_texture_slots() const override { return graphics::kMaxImageSlots; }

    std::vector<graphics::TextureResource> texture_resources() const override;

    // 3D 网格：一次性上传到 device-local 只读缓冲 不经每帧 staging
    MeshId create_mesh(const graphics::Mesh& mesh);
    void destroy_mesh(MeshId id);
    bool has_mesh(MeshId id) const { return meshes_.find(id) != meshes_.end(); }

    std::vector<unsigned char> render_offscreen(const graphics::Drawable& drawable,
                                               uint32_t width, uint32_t height,
                                               float pixel_scale = 1.0f);

    // 3D 内容的离屏读回：与窗口路径共用同一套深度/管线 快照才能逐像素对应
    std::vector<unsigned char> capture_scene3d(const graphics::Scene3D& scene, uint32_t width,
                                               uint32_t height, float pixel_scale = 1.0f);

    // 3D + 2D 叠加层：与窗口路径的批顺序一致（先 3D 后 UI）
    std::vector<unsigned char> capture_scene3d(const graphics::Scene3D& scene,
                                               const graphics::Drawable& overlay, uint32_t width,
                                               uint32_t height, float pixel_scale = 1.0f);

    // ── 统一离屏捕获 API（阶段 1）───────────────────────────────
    struct OffscreenStats
    {
        std::uint64_t captures = 0;
        std::uint64_t target_allocations = 0;
        std::uint64_t readback_allocations = 0;
        std::uint64_t command_allocations = 0;
        std::uint64_t target_reuses = 0;
    };

    struct CaptureTicket
    {
        std::uint32_t id = 0;
        bool valid() const { return id != 0; }
    };

    graphics::FrameBuffer capture_frame(const graphics::Drawable& drawable,
                                        const CaptureOptions& options) override;
    graphics::FrameBuffer capture_frame(const graphics::Drawable* drawable,
                                        const graphics::Scene3D* scene,
                                        const CaptureOptions& options);

    // 异步读回：双 staging 槽 提交后返回 ticket 由 poll/finish 取回像素
    CaptureTicket begin_capture_frame(const graphics::Drawable* drawable,
                                      const graphics::Scene3D* scene,
                                      const CaptureOptions& options);
    bool poll_capture_frame(CaptureTicket ticket);
    bool finish_capture_frame(CaptureTicket ticket, graphics::FrameBuffer& out);

    void set_time_seconds(float seconds) { explicit_time_seconds_ = seconds; }
    void clear_time_seconds() { explicit_time_seconds_.reset(); }
    bool has_time_seconds() const { return explicit_time_seconds_.has_value(); }
    float current_time_seconds() const;
    float last_capture_time_seconds() const { return last_capture_time_seconds_; }
    OffscreenStats offscreen_stats() const { return offscreen_stats_; }

    std::vector<unsigned char> capture(const graphics::Drawable& drawable, std::uint32_t width,
                                       std::uint32_t height) override
    {
        return render_offscreen(drawable, width, height, pixel_scale_);
    }
private:
    const vk::raii::Pipeline& pipeline_for(vk::Format color_format,
                                           vk::Format depth_format = vk::Format::eUndefined)
    {
        return pipelines_.pipeline(ui_pipeline_, color_format, depth_format);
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
    void create_raytrace_accum_sampler();
    bool ensure_raytrace_accum(vk::Extent2D extent);
    void update_raytrace_accum_descriptor();
    void prepare_raytrace_accumulation(const RenderTarget& target);
    void draw_raytrace_accum_prepass(vk::raii::CommandBuffer& command_buffer,
                                     const RenderTarget& target, uint32_t frame_index);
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
    // 把 Scene3D 的实体面与线框追加成批（窗口与离屏共用）
    void append_scene3d(const graphics::Scene3D& scene, glm::vec2 clip);
    void update_push_constants(uint32_t frame_index, const RenderTarget& target);
    // UI 管线的帧级推送常量：一帧只算一次 绑管线时才真正下发
    PushConstant frame_push_{};

    struct ReadbackSlot
    {
        vk::raii::Buffer buffer = nullptr;
        vk::raii::DeviceMemory memory = nullptr;
        void* mapped = nullptr;
        vk::DeviceSize size = 0;
    };

    struct CaptureSlotState
    {
        bool active = false;
        std::uint32_t ticket = 0;
    };

    struct PendingCapture
    {
        std::uint32_t slot = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        bool ready = false;
        graphics::FrameBuffer frame;
    };

    void ensure_readback(std::uint32_t slot, vk::DeviceSize bytes);
    void finalize_capture_slot(std::uint32_t slot);
    void record_offscreen_capture(std::uint32_t slot, const graphics::Drawable* drawable,
                                  const graphics::Scene3D* scene,
                                  const CaptureOptions& options,
                                  const RenderTarget& target);

    void upload_vertex_data(vk::raii::CommandBuffer& command_buffer, uint32_t frame_index);
    void record_batches(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                        uint32_t frame_index, float scale, std::size_t begin_batch = 0,
                        std::size_t end_batch = static_cast<std::size_t>(-1));

    void begin_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target,
                         glm::vec4 clear_color);
    void begin_rendering_load(vk::raii::CommandBuffer& command_buffer,
                              const RenderTarget& target);
    void ensure_inspector_source(vk::Extent2D extent, vk::Format format);
    void begin_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target);
    void end_rendering(vk::raii::CommandBuffer& command_buffer, const RenderTarget& target);

    void update_texture_descriptor(std::uint32_t slot);
    void update_font_sampler_descriptors();
    // 句柄 → 着色器里的纹理数组下标：世代对不上或槽未上传就落到占位槽
    std::uint32_t resolve_texture_index(graphics::TextureHandle handle) const;
    vk::Sampler font_sampler() const
    {
        return fonts_.atlas().dynamic_sizes() ? fonts_.sampler() : fonts_.nearest_sampler();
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

    // 光追时间累积：一帧一张历史颜色纹理 只在相机/场景/参数变化或尺寸变化时重置
    vk::raii::Image        raytrace_accum_image_  = nullptr;
    vk::raii::DeviceMemory raytrace_accum_memory_ = nullptr;
    vk::raii::ImageView    raytrace_accum_view_   = nullptr;
    vk::raii::Sampler      raytrace_accum_sampler_ = nullptr;
    vk::Extent2D           raytrace_accum_extent_{0, 0};

    vk::raii::DescriptorPool descriptor_pool_ = nullptr;
    std::vector<vk::raii::DescriptorSet> descriptor_sets_;

    std::vector<vk::raii::Buffer> uniform_buffers_;
    std::vector<vk::raii::DeviceMemory> uniform_buffers_memory_;
    std::vector<void*> uniform_buffers_mapped_;

    float pixel_scale_ = 1.0f;
    bool  dynamic_sizes_ = true;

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

    struct MeshBuffers
    {
        vk::raii::Buffer       vertex_buffer = nullptr;
        vk::raii::DeviceMemory vertex_memory = nullptr;
        vk::raii::Buffer       index_buffer = nullptr;
        vk::raii::DeviceMemory index_memory = nullptr;
        std::uint32_t          index_count = 0;
    };
    std::unordered_map<MeshId, MeshBuffers> meshes_;
    MeshId                                  next_mesh_id_ = 0;

    static constexpr size_t MAX_VERTICES_ = 65536 * 4;
    static constexpr size_t MAX_INDICES_ = 65536 * 4 * 3 / 2;
    static constexpr size_t MAX_VERTEX_BYTES_ = sizeof(graphics::Vertex) * MAX_VERTICES_;
    static constexpr size_t MAX_INDEX_BYTES_ = sizeof(uint32_t) * MAX_INDICES_;

    VulkanContext& context_;
    VulkanResources& resources_;
    FontAtlasOwner& fonts_;
    PipelineCache& pipelines_;
    PipelineId ui_pipeline_ = PipelineCache::kInvalid;
    PipelineId scene3d_pipeline_ = PipelineCache::kInvalid;
    PipelineId scene3d_line_pipeline_ = PipelineCache::kInvalid;
    PipelineId grid_pipeline_ = PipelineCache::kInvalid;
    PipelineId noise_pipeline_ = PipelineCache::kInvalid;
    PipelineId raytrace_pipeline_ = PipelineCache::kInvalid;
    PipelineId raytrace_composite_pipeline_ = PipelineCache::kInvalid;
    PipelineId light2d_pipeline_ = PipelineCache::kInvalid;
    bool raytrace_accum_requested_ = false;
    bool raytrace_accum_active_ = false;
    bool raytrace_accum_alloc_reset_ = true;
    bool raytrace_accum_reset_ = true;
    bool raytrace_have_push_ = false;
    float raytrace_accum_weight_ = 1.0f;
    uint32_t raytrace_accum_frames_ = 0;
    graphics::RaytracePush raytrace_pending_push_{};
    graphics::RaytracePush raytrace_stored_push_{};
    // 累积跨帧串行依赖：下一帧记录前等上一帧提交完成
    bool raytrace_accum_submitted_ = false;
    vk::Fence raytrace_accum_fence_{};
    // 本帧的 3D 相机（draw_scene3d 设置 end_frame 写 UBO）
    // 存值而不是指针：调用方传的常是临时 Scene3D end_frame 时早已水解析
    graphics::Camera scene_camera_;
    glm::vec3        scene_light_{-0.45f, -0.72f, -0.52f};
    bool             scene_camera_valid_ = false;
    // 必须声明在 context_/resources_ 之后：它的构造要用到这两个引用
    ImageSlots image_slots_{context_, resources_};

    OffscreenTarget offscreen_target_;
    std::vector<ReadbackSlot> readback_slots_;
    std::vector<vk::raii::CommandBuffer> offscreen_command_buffers_;
    std::vector<vk::raii::Fence> offscreen_fences_;
    std::array<CaptureSlotState, 2> capture_slots_{};
    std::unordered_map<std::uint32_t, PendingCapture> pending_captures_;
    std::uint32_t next_capture_ticket_ = 1;
    std::uint32_t next_capture_slot_ = 0;
    OffscreenStats offscreen_stats_{};
    std::optional<float> explicit_time_seconds_;
    float last_capture_time_seconds_ = 0.0f;

    struct InspectorSource
    {
        vk::raii::Image image = nullptr;
        vk::raii::DeviceMemory memory{nullptr};
        vk::Extent2D extent{};
        vk::Format format = vk::Format::eUndefined;
        vk::ImageLayout layout = vk::ImageLayout::eUndefined;
        bool valid = false;
    };
    InspectorSource inspector_source_;
    InspectorFrame inspector_frame_{};
};
} // namespace xel::backend::vulkan
