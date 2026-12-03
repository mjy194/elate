#include <deque>
#include <elt/core/event/queue.hpp>
#include <mutex>
#include <optional>
#include <stdexcept>

namespace elt::core {
    namespace event_detail {

        struct queued_event {
                event_target _target;
                std::type_index _type;
                std::shared_ptr<const void> _payload;
        };

        struct queue_state {
                std::mutex _mutex;
                bool _open{true};
                std::deque<queued_event> _pending;
                std::function<void()> _wake;
        };

    }  // namespace event_detail

    bool event_poster::enqueue(event_target target, std::type_index type, std::shared_ptr<const void> payload) const {
        const auto queue = _queue.lock();
        if (!queue || target.expired())
            return false;
        std::lock_guard lock(queue->_mutex);
        if (!queue->_open)
            return false;
        const bool need_wake = queue->_pending.empty();
        queue->_pending.push_back({std::move(target), type, payload});
        try {
            // The only callback here is Runtime's native pump wake primitive.
            // Holding the mutex serializes it with detaching/destroying the pump.
            if (need_wake && queue->_wake)
                queue->_wake();
        } catch (...) {
            queue->_pending.pop_back();
            throw;
        }
        return true;
    }

    event_queue::event_queue() : _state(std::make_shared<event_detail::queue_state>()) {}

    event_queue::~event_queue() {
        std::deque<event_detail::queued_event> pending;
        {
            std::lock_guard lock(_state->_mutex);
            _state->_open = false;
            pending.swap(_state->_pending);
            _state->_wake = {};
        }
    }

    std::size_t event_queue::pending() const {
        std::lock_guard lock(_state->_mutex);
        return _state->_pending.size();
    }

    bool event_queue::dispatch_one() {
        std::optional<event_detail::queued_event> event;
        {
            std::lock_guard lock(_state->_mutex);
            if (_state->_pending.empty())
                return false;
            event.emplace(std::move(_state->_pending.front()));
            _state->_pending.pop_front();
        }
        event->_target.dispatch(event->_type, event->_payload.get());
        return true;
    }

    void event_queue::bind_wake(std::function<void()> callback) {
        std::lock_guard lock(_state->_mutex);
        if (_state->_wake)
            throw std::logic_error("event queue is already attached to a pump");
        _state->_wake = std::move(callback);
    }

    void event_queue::unbind_wake() noexcept {
        std::lock_guard lock(_state->_mutex);
        _state->_wake = {};
    }

}  // namespace elt::core
