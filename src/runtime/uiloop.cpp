#include "uiloop.hpp"

#include <algorithm>
#include <elt/core/event/queue.hpp>
#include <stdexcept>

namespace elt::runtime {
    int run_uiloop(uiloop_backend &native, const loop_hooks &hooks) {
        static thread_local bool active{};
        if (active)
            throw std::logic_error("nested UI loop");

        struct reset_active {
                bool &_flag;

                ~reset_active() {
                    _flag = false;
                }
        } guard{active};

        active = true;
        if (static_cast<bool>(hooks._next_task) != static_cast<bool>(hooks._run_tasks))
            throw std::invalid_argument("event loop needs both task callbacks or neither");
        const auto alive = [&] {
            return !hooks._alive || hooks._alive();
        };
        const auto next = [&] {
            return hooks._next_task ? hooks._next_task() : std::nullopt;
        };
        const auto due = [](wait_delay delay) {
            return delay && delay->count() <= 0;
        };

        auto *events = hooks._events;
        const auto unbind = [](core::event_queue *queue) {
            queue->unbind_wake();
        };
        std::unique_ptr<core::event_queue, decltype(unbind)> wake_binding(nullptr, unbind);
        if (events) {
            events->bind_wake([&native] {
                native.wake();
            });
            wake_binding.reset(events);
        }

        while (alive()) {
            const auto batch = native.pump(64);
            if (batch._exit_code)
                return *batch._exit_code;
            if (!alive())
                break;
            if (events) {
                const auto budget = std::min<std::size_t>(64, events->pending());
                for (std::size_t i = 0; i < budget && alive(); ++i)
                    if (!events->dispatch_one())
                        break;
            }
            if (!alive())
                break;
            if (due(next()))
                hooks._run_tasks();
            if (!alive())
                break;
            if (hooks._flush_frame)
                hooks._flush_frame();
            if (!alive())
                break;

            const auto delay = next();
            if (!batch._more && !due(delay) && (!events || !events->pending()) &&
                (!hooks._has_frame_work || !hooks._has_frame_work()))
                native.wait(delay);
        }
        return 0;
    }
}  // namespace elt::runtime
