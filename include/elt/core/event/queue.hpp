#pragma once

#include <elt/core/event/scope.hpp>

namespace elt::runtime {
    struct uiloop_backend;
    struct loop_hooks;
    int run_uiloop(uiloop_backend &, const loop_hooks &);
}  // namespace elt::runtime

namespace elt::core {
    namespace event_detail {
        struct queue_state;
    }

    // The worker side can outlive the UI queue. Posting copies/moves the event
    // value, not the listeners. Use events whose members also own their data.
    class event_poster {
        public:
            event_poster() = default;

            template <class event_t>
            bool post(event_target target, event_t &&event) const {
                using payload = std::remove_cvref_t<event_t>;
                if (_queue.expired() || target.expired())
                    return false;
                return enqueue(std::move(target), typeid(payload),
                               std::make_shared<const payload>(std::forward<event_t>(event)));
            }

        private:
            friend class event_queue;

            explicit event_poster(const std::shared_ptr<event_detail::queue_state> &state) : _queue(state) {}

            bool enqueue(event_target, std::type_index, std::shared_ptr<const void>) const;
            std::weak_ptr<event_detail::queue_state> _queue;
    };

    // Queue lifetime/consumption belong to the UI thread; only event_poster is
    // intended for worker threads. An expired target is silently discarded.
    class event_queue {
        public:
            event_queue();
            ~event_queue();
            event_queue(const event_queue &) = delete;
            event_queue &operator=(const event_queue &) = delete;

            event_poster poster() const noexcept {
                return event_poster(_state);
            }

            std::size_t pending() const;
            bool dispatch_one();

            template <class event_t>
            bool post(event_target target, event_t &&event) const {
                return poster().post(std::move(target), std::forward<event_t>(event));
            }

        private:
            friend int runtime::run_uiloop(runtime::uiloop_backend &, const runtime::loop_hooks &);
            void bind_wake(std::function<void()>);
            void unbind_wake() noexcept;
            std::shared_ptr<event_detail::queue_state> _state;
    };

}  // namespace elt::core
