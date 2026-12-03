#pragma once

#include <chrono>
#include <elt/fund/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <optional>

namespace elt::ui {
    class wnd;
}

namespace elt::core {
    class event_queue;
}

namespace elt::runtime {

    struct desktop_hooks {
            std::function<std::optional<std::chrono::milliseconds>()> _next_task;
            std::function<void()> _run_tasks;
            // Records a new frame after native events and ready tasks. Units are pixels.
            // The painter is borrowed for this call; native repaints only replay the result.
            std::function<void(gfx::painter &, fund::rect)> _paint;
            // Borrowed for the duration of run_desktop; must not be destroyed inside a callback.
            core::event_queue *_events{};
            std::function<bool()> _commit_pending{};
    };

    // Drives one window on its UI thread. Does not take ownership of the window.
    int run_desktop(ui::wnd &, const desktop_hooks & = {});

}  // namespace elt::runtime
