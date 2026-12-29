#include "model/evaluation.hpp"
#include "model/scene.hpp"
#include "model/timeline.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
using namespace xel;

bool nearly(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) < eps;
}

void test_lerp_property()
{
    using model::PropertyValue;

    assert(nearly(std::get<float>(model::lerp_property(PropertyValue{0.0f}, PropertyValue{10.0f}, 0.5f)), 5.0f));

    const auto v2 = model::lerp_property(PropertyValue{glm::vec2{0.0f, 0.0f}},
                                        PropertyValue{glm::vec2{10.0f, 20.0f}}, 0.25f);
    assert(nearly(std::get<glm::vec2>(v2).x, 2.5f));
    assert(nearly(std::get<glm::vec2>(v2).y, 5.0f));

    const auto v4 = model::lerp_property(PropertyValue{glm::vec4{0.0f, 0.0f, 0.0f, 1.0f}},
                                        PropertyValue{glm::vec4{1.0f, 1.0f, 1.0f, 0.0f}}, 0.5f);
    assert(nearly(std::get<glm::vec4>(v4).x, 0.5f));

    // 阶跃类型：不到终点保持前值
    assert(std::get<bool>(model::lerp_property(PropertyValue{true}, PropertyValue{false}, 0.99f)));
    assert(!std::get<bool>(model::lerp_property(PropertyValue{true}, PropertyValue{false}, 1.0f)));
    assert(std::get<std::string>(model::lerp_property(PropertyValue{std::string{"a"}},
                                                     PropertyValue{std::string{"b"}}, 0.5f))
           == "a");
}

void test_track_sample()
{
    // 空轨道返回默认值
    model::Track empty(scene::kInvalidNode, model::prop::Position);
    assert(nearly(std::get<float>(empty.sample(0.0f)), 0.0f));

    // 单帧：恒定
    model::Track one(scene::kInvalidNode, model::prop::Position);
    one.add_key({1.0f, glm::vec2{5.0f, 0.0f}, model::Easing::Linear});
    assert(nearly(std::get<glm::vec2>(one.sample(0.0f)).x, 5.0f));
    assert(nearly(std::get<glm::vec2>(one.sample(99.0f)).x, 5.0f));

    // 两帧线性
    model::Track two(scene::kInvalidNode, model::prop::Position);
    two.add_key({0.0f, glm::vec2{0.0f, 0.0f}, model::Easing::Linear});
    two.add_key({2.0f, glm::vec2{100.0f, 0.0f}, model::Easing::Linear});
    assert(nearly(std::get<glm::vec2>(two.sample(1.0f)).x, 50.0f));
    // 两端外推取端点
    assert(nearly(std::get<glm::vec2>(two.sample(-5.0f)).x, 0.0f));
    assert(nearly(std::get<glm::vec2>(two.sample(50.0f)).x, 100.0f));

    // 乱序添加也会排序
    model::Track unsorted(scene::kInvalidNode, model::prop::Position);
    unsorted.add_key({2.0f, glm::vec2{100.0f, 0.0f}, model::Easing::Linear});
    unsorted.add_key({0.0f, glm::vec2{0.0f, 0.0f}, model::Easing::Linear});
    assert(unsorted.keys().size() == 2);
    assert(nearly(unsorted.keys()[0].time, 0.0f));
}

void test_track_easing()
{
    model::Track linear(scene::kInvalidNode, model::prop::Position);
    linear.add_key({0.0f, glm::vec2{0.0f, 0.0f}, model::Easing::Linear});
    linear.add_key({1.0f, glm::vec2{100.0f, 0.0f}, model::Easing::Linear});

    model::Track ease_in(scene::kInvalidNode, model::prop::Position);
    ease_in.add_key({0.0f, glm::vec2{0.0f, 0.0f}, model::Easing::Linear});
    ease_in.add_key({1.0f, glm::vec2{100.0f, 0.0f}, model::Easing::EaseIn});

    const float mid_linear = std::get<glm::vec2>(linear.sample(0.5f)).x;
    const float mid_ease_in = std::get<glm::vec2>(ease_in.sample(0.5f)).x;
    assert(nearly(mid_linear, 50.0f));
    assert(mid_ease_in < mid_linear); // 缓入在前半段更慢
}

void test_timeline_advance_loop()
{
    model::Timeline timeline;
    timeline.set_duration(2.0f);
    timeline.set_loop(true);
    timeline.play();

    timeline.advance(1.0f);
    assert(nearly(timeline.time(), 1.0f));
    timeline.advance(1.5f); // 2.5 -> 0.5
    assert(nearly(timeline.time(), 0.5f));
}

void test_timeline_no_loop_clamps()
{
    model::Timeline timeline;
    timeline.set_duration(1.0f);
    timeline.set_loop(false);
    timeline.play();

    timeline.advance(2.0f);
    assert(nearly(timeline.time(), 1.0f));
    assert(!timeline.playing()); // 到末尾自动暂停
}

void test_timeline_apply_is_deterministic()
{
    scene::Scene s;
    const auto node = s.create(scene::NodeType::Shape, "node");

    model::Timeline timeline;
    timeline.set_duration(2.0f);
    timeline.set_loop(false);
    auto& track = timeline.add_track(node, model::prop::Position);
    track.add_key({0.0f, glm::vec2{0.0f, 0.0f}, model::Easing::Linear});
    track.add_key({2.0f, glm::vec2{100.0f, 40.0f}, model::Easing::Linear});

    timeline.seek(1.0f);
    timeline.apply(s);
    const auto first = std::get<glm::vec2>(*s.get_property(node, model::prop::Position));
    assert(nearly(first.x, 50.0f));
    assert(nearly(first.y, 20.0f));

    // 再次采样同一时间 结果必须完全一致（确定性 seek）
    timeline.apply(s);
    const auto second = std::get<glm::vec2>(*s.get_property(node, model::prop::Position));
    assert(nearly(second.x, first.x));
    assert(nearly(second.y, first.y));

    // 直接按时间 apply 等价于 seek + apply
    timeline.apply(s, 1.0f);
    const auto third = std::get<glm::vec2>(*s.get_property(node, model::prop::Position));
    assert(nearly(third.x, first.x));
}

// 动画求值 API：不修改基础场景 结果与 track sample / scene apply 一致
void test_evaluate_unified_and_non_mutating()
{
    scene::Scene base;
    const auto node = base.create(scene::NodeType::Shape, "card");
    base.find(node)->transform.position = {10.0f, 20.0f};
    base.find(node)->transform.scale = {2.0f, 3.0f};

    model::Timeline timeline;
    timeline.set_duration(2.0f);
    auto& track = timeline.add_track(node, model::prop::Position);
    track.add_key({0.0f, glm::vec2{120.0f, 150.0f}, model::Easing::Linear});
    track.add_key({2.0f, glm::vec2{220.0f, 190.0f}, model::Easing::Linear});

    const auto sampled =
        model::evaluate_property(base, timeline, node, model::prop::Position, 1.0f);
    assert(sampled.has_value());
    assert(nearly(std::get<glm::vec2>(*sampled).x, 170.0f));
    assert(nearly(std::get<glm::vec2>(*sampled).y, 170.0f));

    // 无轨道属性取基础值
    const auto scale =
        model::evaluate_property(base, timeline, node, model::prop::Scale, 1.0f);
    assert(scale.has_value());
    assert(nearly(std::get<glm::vec2>(*scale).x, 2.0f));

    // 派生场景应用时间轴 基础场景保持不变
    const scene::Scene evaluated = model::evaluate_scene(base, timeline, 1.0f);
    assert(nearly(evaluated.find(node)->transform.position.x, 170.0f));
    assert(nearly(evaluated.find(node)->transform.scale.y, 3.0f));
    assert(nearly(base.find(node)->transform.position.x, 10.0f));
}

void test_timeline_time_scale()
{
    model::Timeline timeline;
    timeline.set_duration(10.0f);
    timeline.set_loop(true);
    timeline.set_time_scale(2.0f);
    timeline.play();

    timeline.advance(1.0f);
    assert(nearly(timeline.time(), 2.0f));
}
} // namespace

int main()
{
    test_lerp_property();
    test_track_sample();
    test_track_easing();
    test_timeline_advance_loop();
    test_timeline_no_loop_clamps();
    test_timeline_apply_is_deterministic();
    test_evaluate_unified_and_non_mutating();
    test_timeline_time_scale();
    std::printf("test_anim_timeline: all passed\n");
    return 0;
}
