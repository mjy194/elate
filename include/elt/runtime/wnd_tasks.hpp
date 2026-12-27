#pragma once

#include <chrono>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <optional>

namespace elt::core {
    class event_queue;
}

namespace elt::runtime {
    struct wnd_tasks {
            // Queries must be read-only. Register each task source once, with both callbacks.
            std::function<std::optional<std::chrono::milliseconds>()> _next_task;
            std::function<void()> _run_tasks;
            // Records a new frame in pixels. The painter is borrowed for this call only.
            std::function<void(gfx::painter &, elt::rect)> _paint;
            // Leave null to use the app queue. Standalone windows may supply a borrowed queue.
            core::event_queue *_events{};
            std::function<bool()> _commit_pending{};
    };
}  // namespace elt::runtime
