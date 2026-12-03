#pragma once

#include <chrono>
#include <cstddef>
#include <functional>
#include <optional>

namespace elt::core {
    class event_queue;
}

namespace elt::runtime {
    using wait_delay = std::optional<std::chrono::milliseconds>;  // null = no deadline

    struct pump_result {
            bool _more{};
            std::optional<int> _exit_code;
    };

    // Private runtime interface. Only wake() may be called by another thread;
    // the caller must ensure the pump remains alive through that call.
    struct uiloop_backend {
            virtual ~uiloop_backend() = default;
            virtual pump_result pump(std::size_t budget) = 0;
            virtual void wait(wait_delay) = 0;
            virtual void wake() = 0;
    };

    struct loop_hooks {
            std::function<bool()> _alive;
            std::function<wait_delay()> _next_task;
            std::function<void()> _run_tasks;
            std::function<void()> _flush_frame;       // Caller coalesces redraw requests.
            std::function<bool()> _has_frame_work{};  // Another visible frame was queued during flush.
            core::event_queue *_events{};
    };

    int run_uiloop(uiloop_backend &, const loop_hooks &);
}  // namespace elt::runtime
