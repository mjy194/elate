#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <typeindex>
#include <utility>

namespace elt::core {
    namespace event_detail {
        struct scope_state;
    }
    class event_queue;
    class event_poster;

    class subscription {
        public:
            subscription() = default;

            ~subscription() {
                reset();
            }

            subscription(subscription &&) noexcept;
            subscription &operator=(subscription &&) noexcept;
            subscription(const subscription &) = delete;
            subscription &operator=(const subscription &) = delete;

            void reset() noexcept;
            explicit operator bool() const noexcept;

        private:
            friend class event_target;
            subscription(const std::shared_ptr<event_detail::scope_state> &, std::type_index, std::uint64_t);
            std::weak_ptr<event_detail::scope_state> _state;
            std::type_index _type{typeid(void)};
            std::uint64_t _id{};
    };

    // A non-owning handle to one control or application scope. Subscription and
    // synchronous dispatch are confined to the scope's UI thread.
    class event_target {
        public:
            event_target() = default;

            template <class event_t, class handler_t>
            [[nodiscard]] subscription on(handler_t &&handler) const {
                using payload = std::remove_cvref_t<event_t>;
                std::function<void(const payload &)> typed(std::forward<handler_t>(handler));
                if (!typed)
                    return {};
                return listen(typeid(payload), [typed = std::move(typed)](const void *value) {
                    typed(*static_cast<const payload *>(value));
                });
            }

            template <class event_t>
            std::size_t emit(const event_t &event) const {
                using payload = std::remove_cvref_t<event_t>;
                return dispatch(typeid(payload), std::addressof(event));
            }

            bool expired() const noexcept {
                return _state.expired();
            }

        private:
            friend class event_scope;
            friend class event_queue;

            explicit event_target(const std::shared_ptr<event_detail::scope_state> &state) : _state(state) {}

            subscription listen(std::type_index, std::function<void(const void *)>) const;
            std::size_t dispatch(std::type_index, const void *) const;
            std::weak_ptr<event_detail::scope_state> _state;
    };

    // Own one in a workspace (broadcast) or on one control (direct).
    // No global registry or implicit propagation to parents.
    class event_scope {
        public:
            event_scope();
            ~event_scope();
            event_scope(const event_scope &) = delete;
            event_scope &operator=(const event_scope &) = delete;

            void close() noexcept;

            event_target target() const noexcept {
                return event_target(_state);
            }

            template <class event_t, class handler_t>
            [[nodiscard]] subscription on(handler_t &&handler) const {
                return target().on<event_t>(std::forward<handler_t>(handler));
            }

            template <class event_t>
            std::size_t emit(const event_t &event) const {
                return target().emit(event);
            }

        private:
            std::shared_ptr<event_detail::scope_state> _state;
    };

}  // namespace elt::core
