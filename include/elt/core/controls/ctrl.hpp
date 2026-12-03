#pragma once

#include <elt/core/event/scope.hpp>
#include <elt/core/input/key.hpp>
#include <elt/core/node_id.hpp>
#include <elt/fund/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/ui/layout/constraints.hpp>
#include <string_view>

namespace elt::core {

    enum class ptr_phase { down, move, up, cancel };

    struct ctrl_props {
            std::string_view _text;
            bool _enabled;
            bool _focused{};
    };

    struct key_result {
            bool _handled{}, _click{};
    };

    // Common control protocol only; concrete sizing, input and painting live in UI.
    class ctrl {
        public:
            virtual ~ctrl() = default;

            event_target events() const noexcept {
                return _events.target();
            }

            template <class event_t, class handler_t>
            [[nodiscard]] subscription on(handler_t &&handler) const {
                return _events.on<event_t>(std::forward<handler_t>(handler));
            }

            template <class event_t>
            std::size_t emit(const event_t &event) const {
                return _events.emit(event);
            }

            virtual bool accepts_children() const noexcept {
                return false;
            }

            virtual fund::sz measure(ctrl_props, ui::layout::constraints, unsigned dpi,
                                     ui::layout::children &) const = 0;

            virtual void arrange(fund::rect, unsigned dpi, ui::layout::children &) const {}

            virtual void on_paint(gfx::painter &, ctrl_props, fund::rect, unsigned dpi) const {}

            virtual bool focusable() const noexcept {
                return false;
            }

            virtual void on_focus(bool) noexcept {}

            // Returns intent; the caller emits after returning to allow a handler to delete this node.
            virtual key_result on_key(const input::key_event &) noexcept {
                return {};
            }

            virtual bool accepts_pointer() const noexcept {
                return false;
            }

            // Returns a click intent. Commit it only after returning, since the handler may delete this ctrl.
            virtual bool on_pointer(ptr_phase, bool /*inside*/) noexcept {
                return false;
            }

        private:
            friend class uitree;
            event_scope _events;
            node_id _id{};
    };

}  // namespace elt::core
