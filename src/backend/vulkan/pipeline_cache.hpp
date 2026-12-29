#pragma once

#include "pipeline_desc.hpp"
#include "vulkan_context.hpp"

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace xel::backend::vulkan
{
using PipelineId = uint32_t;

// 设备级管线缓存：与着色器无关 只按 PipelineDesc 建 / 复用
//
//   id = cache.add("ui", desc)          注册一份规格（同 key 只建一次）
//   cache.pipeline(id, color_format)    首次用到该输出格式时才真正创建 pipeline
//   cache.descriptor_set_layout(id)     调用方据此建描述符池 / 描述符集
//   cache.layout(id)                    推送常量与 bindDescriptorSets 用它
//
// 一个 device 一份；多个窗口（多个 Renderer）共用
class PipelineCache
{
public:
    static constexpr PipelineId kInvalid = ~0u;

    explicit PipelineCache(VulkanContext& context);

    PipelineCache(const PipelineCache&) = delete;
    PipelineCache& operator=(const PipelineCache&) = delete;

    // 同 key 重复注册返回同一个 id（规格不同属于编程错误 忽略后者）
    PipelineId add(std::string_view key, const PipelineDesc& desc);
    bool has(std::string_view key) const;
    PipelineId id(std::string_view key) const;

    const vk::raii::Pipeline& pipeline(PipelineId id, vk::Format color_format,
                                      vk::Format depth_format = vk::Format::eUndefined);
    vk::DescriptorSetLayout descriptor_set_layout(PipelineId id) const;
    const vk::raii::PipelineLayout& layout(PipelineId id) const;

private:
    struct Entry
    {
        std::string key;
        PipelineDesc desc;
        // 多条管线可能共用同一份 layout（见 PipelineDesc::set_layout_key）
        std::shared_ptr<vk::raii::DescriptorSetLayout> set_layout;
        vk::raii::PipelineLayout layout = nullptr;
        // key = 颜色格式 << 32 | 深度格式：同一份规格在不同输出目标上各建一份
        std::unordered_map<std::uint64_t, vk::raii::Pipeline> pipelines;
    };

    Entry& entry(PipelineId id);
    const Entry& entry(PipelineId id) const;
    vk::raii::ShaderModule& shader_module(const std::string& path);
    vk::raii::Pipeline create_pipeline(Entry& item, vk::Format color_format,
                                       vk::Format depth_format);

    VulkanContext& context_;
    // deque：push_back 不会让已发出的引用失效
    std::deque<Entry> entries_;
    std::unordered_map<std::string, PipelineId> by_key_;
    std::unordered_map<std::string, vk::raii::ShaderModule> modules_;

    struct SharedLayout
    {
        std::shared_ptr<vk::raii::DescriptorSetLayout> handle;
        std::vector<vk::DescriptorSetLayoutBinding> bindings;
    };
    std::unordered_map<std::string, SharedLayout> set_layouts_;
};
} // namespace xel::backend::vulkan
