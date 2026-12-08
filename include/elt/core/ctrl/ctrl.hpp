#pragma once

#include <cstdint>
#include <elt/core/event/scope.hpp>
#include <elt/core/geom.hpp>
#include <elt/core/input/key.hpp>
#include <elt/core/node_id.hpp>
#include <elt/core/prop.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/ui/layout/constraints.hpp>
#include <optional>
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
            std::optional<double> _value{};
    };

    // Common control protocol only; concrete sizing, input and painting live in UI in logical pixels (dp).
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

            virtual elt::sz measure(ctrl_props, ui::layout::constraints, ui::layout::measure_ctx,
                                    ui::layout::children &) const = 0;

            virtual void arrange(elt::rect, ui::layout::children &) const {}

            virtual void on_paint(gfx::painter &, ctrl_props, elt::rect) const {}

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

            // Coordinate-aware controls return a typed value intent; no callbacks run inside the virtual method.
            virtual key_result on_pointer_input(ptr_phase phase, bool inside, elt::pt, elt::rect) noexcept {
                return {true, on_pointer(phase, inside)};
            }

        protected:
            void mark_dirty(dirty_flag impact = dirty_flag::layout | dirty_flag::paint) noexcept {
                if (!_revisions)
                    return;
                if (has_flag(impact, dirty_flag::layout)) {
                    ++_revisions->_layout;
                    ++_revisions->_paint;
                } else if (has_flag(impact, dirty_flag::paint))
                    ++_revisions->_paint;
            }

        private:
            friend class uitree;
            event_scope _events;
            node_id _id{};
            tree_revisions *_revisions{};
    };

}  // namespace elt::core
