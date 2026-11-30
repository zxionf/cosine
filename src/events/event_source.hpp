#pragma once

#include "events/event.hpp"

#include <glm/glm.hpp>

#include <span>

namespace xel::event
{
class EventSource
{
public:
    virtual ~EventSource() = default;

    virtual void poll() = 0;
    virtual std::span<const InputEvent> events() const = 0;

    virtual bool has_pending_viewport() const = 0;
    virtual glm::vec2 take_viewport() = 0;

    virtual bool quit_requested() const = 0;
    virtual void request_quit() = 0;

    virtual bool key_down(KeyCode key) const = 0;
};
} // namespace xel::event
