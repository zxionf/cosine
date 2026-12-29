#include "evaluation.hpp"

namespace xel::model
{
bool property_animated(const Timeline& timeline, scene::NodeId node, PropertyId prop)
{
    const Track* track = timeline.find_track(node, prop);
    return track != nullptr && !track->keys().empty();
}

std::optional<PropertyValue> evaluate_property(const scene::Scene& base, const Timeline& timeline,
                                               scene::NodeId node, PropertyId prop, float time)
{
    if (const Track* track = timeline.find_track(node, prop);
        track != nullptr && !track->keys().empty()) {
        return track->sample(time);
    }
    return base.get_property(node, prop);
}

scene::Scene evaluate_scene(const scene::Scene& base, const Timeline& timeline, float time)
{
    scene::Scene result = base;
    timeline.apply(result, time);
    return result;
}
} // namespace xel::model
