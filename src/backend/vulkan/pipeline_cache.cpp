#include "pipeline_cache.hpp"

#include "platform/asset_path.hpp"

#include <array>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace xel::backend::vulkan
{
namespace
{
std::vector<char> read_file(const std::string& filename)
{
    std::ifstream file(filename, std::ios::ate | std::ios::binary);
    if (!file.is_open()) {
        throw std::runtime_error("[File] failed to open: " + filename +
                                 "\nhint: ensure the shader was built into assets/shaders.");
    }
    std::vector<char> buffer(file.tellg());
    file.seekg(0, std::ios::beg);
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    return buffer;
}
} // namespace

PipelineCache::PipelineCache(VulkanContext& context) : context_{context} {}

PipelineId PipelineCache::add(std::string_view key, const PipelineDesc& desc)
{
    const std::string name{key};
    if (const auto it = by_key_.find(name); it != by_key_.end()) return it->second;

    Entry item;
    item.key = name;
    item.desc = desc;

    std::vector<vk::DescriptorSetLayoutBinding> bindings;
    bindings.reserve(desc.bindings.size());
    for (const auto& binding : desc.bindings) {
        bindings.push_back({
            .binding = binding.binding,
            .descriptorType = binding.type,
            .descriptorCount = binding.count,
            .stageFlags = binding.stages
        });
    }

    // 共用 layout 的管线必须声明完全相同的绑定 否则绑同一批描述符集是非法操作
    const std::string layout_key = desc.set_layout_key.empty() ? name : desc.set_layout_key;
    if (const auto it = set_layouts_.find(layout_key); it != set_layouts_.end()) {
        if (it->second.bindings != bindings) {
            throw std::runtime_error("[PipelineCache] pipeline '" + name +
                                     "' shares set layout '" + layout_key +
                                     "' but declares different bindings");
        }
        item.set_layout = it->second.handle;
    } else {
        const vk::DescriptorSetLayoutCreateInfo set_layout_info{
            .bindingCount = static_cast<uint32_t>(bindings.size()),
            .pBindings = bindings.data()
        };
        SharedLayout shared;
        shared.handle = std::make_shared<vk::raii::DescriptorSetLayout>(
            vk::raii::DescriptorSetLayout{context_.device(), set_layout_info});
        shared.bindings = bindings;
        item.set_layout = shared.handle;
        set_layouts_.emplace(layout_key, std::move(shared));
    }

    const vk::PushConstantRange push_range{desc.push_stages, 0, desc.push_size};
    const vk::PipelineLayoutCreateInfo layout_info{
        .setLayoutCount = 1,
        .pSetLayouts = &**item.set_layout,
        .pushConstantRangeCount = desc.push_size > 0 ? 1u : 0u,
        .pPushConstantRanges = desc.push_size > 0 ? &push_range : nullptr
    };
    item.layout = vk::raii::PipelineLayout{context_.device(), layout_info};

    entries_.push_back(std::move(item));
    const auto id = static_cast<PipelineId>(entries_.size() - 1);
    by_key_.emplace(name, id);
    return id;
}

bool PipelineCache::has(std::string_view key) const
{
    return by_key_.find(std::string{key}) != by_key_.end();
}

PipelineId PipelineCache::id(std::string_view key) const
{
    const auto it = by_key_.find(std::string{key});
    return it == by_key_.end() ? kInvalid : it->second;
}

PipelineCache::Entry& PipelineCache::entry(PipelineId id)
{
    if (id >= entries_.size()) throw std::out_of_range("PipelineCache: bad PipelineId");
    return entries_[id];
}

const PipelineCache::Entry& PipelineCache::entry(PipelineId id) const
{
    if (id >= entries_.size()) throw std::out_of_range("PipelineCache: bad PipelineId");
    return entries_[id];
}

vk::DescriptorSetLayout PipelineCache::descriptor_set_layout(PipelineId id) const
{
    return **entry(id).set_layout;
}

const vk::raii::PipelineLayout& PipelineCache::layout(PipelineId id) const
{
    return entry(id).layout;
}

vk::raii::ShaderModule& PipelineCache::shader_module(const std::string& path)
{
    if (const auto it = modules_.find(path); it != modules_.end()) return it->second;

    const std::vector<char> code = read_file(require_asset(path).string());
    const vk::ShaderModuleCreateInfo info{
        .codeSize = code.size() * sizeof(char),
        .pCode = reinterpret_cast<const uint32_t*>(code.data())
    };
    return modules_.emplace(path, vk::raii::ShaderModule{context_.device(), info}).first->second;
}

const vk::raii::Pipeline& PipelineCache::pipeline(PipelineId id, vk::Format color_format,
                                                  vk::Format depth_format)
{
    // 目标带深度附件时 管线也必须声明同一格式（即使不测深度）
    // 否则 pipeline rendering 的附件集合与管线不匹配 属于非法，
    // 所以深度格式始终参与管线缓存 key 与 PipelineRenderingCreateInfo
    Entry& item = entry(id);
    if (item.desc.depth_test && depth_format == vk::Format::eUndefined) {
        throw std::runtime_error("[PipelineCache] pipeline '" + item.key +
                                 "' requires a depth attachment");
    }

    const std::uint64_t key =
        (static_cast<std::uint64_t>(color_format) << 32) | static_cast<std::uint32_t>(depth_format);
    if (const auto it = item.pipelines.find(key); it != item.pipelines.end()) {
        return it->second;
    }
    return item.pipelines.emplace(key, create_pipeline(item, color_format, depth_format)).first->second;
}

vk::raii::Pipeline PipelineCache::create_pipeline(Entry& item, vk::Format color_format,
                                                 vk::Format depth_format)
{
    const PipelineDesc& desc = item.desc;
    vk::raii::ShaderModule& module = shader_module(desc.shader);

    const vk::PipelineShaderStageCreateInfo shader_stages[] = {
        {.stage = vk::ShaderStageFlagBits::eVertex,
         .module = module,
         .pName = desc.vertex_entry.c_str()},
        {.stage = vk::ShaderStageFlagBits::eFragment,
         .module = module,
         .pName = desc.fragment_entry.c_str()}
    };

    std::vector<vk::DynamicState> dynamic_states = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor
    };
    const vk::PipelineDynamicStateCreateInfo dynamic_state_info{
        .dynamicStateCount = static_cast<uint32_t>(dynamic_states.size()),
        .pDynamicStates = dynamic_states.data()
    };

    const vk::VertexInputBindingDescription vertex_binding{
        .binding = 0,
        .stride = desc.vertices.stride,
        .inputRate = vk::VertexInputRate::eVertex
    };
    std::vector<vk::VertexInputAttributeDescription> attributes;
    attributes.reserve(desc.vertices.attributes.size());
    for (const auto& attribute : desc.vertices.attributes) {
        attributes.push_back({
            .location = attribute.location,
            .binding = 0,
            .format = attribute.format,
            .offset = attribute.offset
        });
    }
    const vk::PipelineVertexInputStateCreateInfo vertex_input_info{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertex_binding,
        .vertexAttributeDescriptionCount = static_cast<uint32_t>(attributes.size()),
        .pVertexAttributeDescriptions = attributes.data()
    };

    const vk::PipelineInputAssemblyStateCreateInfo input_assembly_info{
        .topology = desc.topology
    };

    // 视口与 scissor 都是动态状态 每帧由命令缓冲覆盖；这里只满足创建期校验
    const vk::Viewport viewport{
        .x = 0.0f, .y = 0.0f, .width = 1.0f, .height = 1.0f, .minDepth = 0.0f, .maxDepth = 1.0f
    };
    const vk::Rect2D scissor{.offset = vk::Offset2D{0, 0}, .extent = vk::Extent2D{1, 1}};
    const vk::PipelineViewportStateCreateInfo viewport_state{
        .viewportCount = 1,
        .pViewports = &viewport,
        .scissorCount = 1,
        .pScissors = &scissor
    };

    const vk::PipelineRasterizationStateCreateInfo rasterizer{
        .depthClampEnable        = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode             = vk::PolygonMode::eFill,
        .cullMode                = desc.cull_mode,
        .frontFace               = desc.front_face,
        .depthBiasEnable         = desc.depth_bias_enable ? vk::True : vk::False,
        .depthBiasConstantFactor = desc.depth_bias_constant,
        .depthBiasSlopeFactor    = desc.depth_bias_slope,
        .lineWidth               = desc.line_width
    };

    // 2D 管线无深度附件 全 false 的深度状态对它是无害的且省去一个分支
    const vk::PipelineDepthStencilStateCreateInfo depth_stencil{
        .depthTestEnable       = desc.depth_test && depth_format != vk::Format::eUndefined,
        .depthWriteEnable      = desc.depth_write && depth_format != vk::Format::eUndefined,
        .depthCompareOp        = desc.depth_compare,
        .depthBoundsTestEnable = vk::False,
        .stencilTestEnable     = vk::False
    };

    const vk::PipelineMultisampleStateCreateInfo multisampling{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = vk::False
    };

    const vk::PipelineColorBlendStateCreateInfo color_blending{
        .logicOpEnable = vk::False,
        .logicOp = vk::LogicOp::eCopy,
        .attachmentCount = 1,
        .pAttachments = &desc.blend
    };

    vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo> chain = {
        {.stageCount          = 2,
         .pStages             = shader_stages,
         .pVertexInputState   = &vertex_input_info,
         .pInputAssemblyState = &input_assembly_info,
         .pViewportState      = &viewport_state,
         .pRasterizationState = &rasterizer,
         .pMultisampleState   = &multisampling,
         .pDepthStencilState  = &depth_stencil,
         .pColorBlendState    = &color_blending,
         .pDynamicState       = &dynamic_state_info,
         .layout              = item.layout,
         .renderPass          = nullptr},
        // pipeline rendering：输出格式由调用方（swapchain / 离屏目标）决定
        // depthAttachmentFormat 必须与渲染时实际传入的深度附件格式一致
        {.colorAttachmentCount = 1,
         .pColorAttachmentFormats = &color_format,
         .depthAttachmentFormat = depth_format}
    };

    return vk::raii::Pipeline{context_.device(), nullptr,
                              chain.get<vk::GraphicsPipelineCreateInfo>()};
}
} // namespace xel::backend::vulkan
