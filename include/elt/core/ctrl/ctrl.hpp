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
            std::optional<double> _value{}, _y{};
    };

    // Native box and text styling. Negative sizes leave the parent's constraints in charge.
    struct ctrl_style {
            int _width{-1}, _height{-1}, _grow{}, _radius{}, _border_width{}, _font_size{}, _align{-1};
            bool _bold{}, _border_box{};
            gfx::font_family _font_family{gfx::font_family::ui};
            std::optional<gfx::font_weight> _font_weight;
            std::optional<gfx::color> _background, _foreground, _hover_border;
            gfx::color _border{0, 0, 0, 0};
            // Unset retains the native control's virtual padding, even though an explicit zero overrides it.
            std::optional<insets> _padding;
            insets _margin{};
            bool operator==(const ctrl_style &) const = default;

            // Old native styles use an overlay stroke. CSS border-box explicitly reserves it.
            int layout_border() const noexcept {
                return _border_box ? std::max(0, _border_width) : 0;
            }

            gfx::font_desc font() const noexcept {
                return {_font_size > 0 ? _font_size : gfx::font_desc{}._size_dp,
                        _font_weight.value_or(_bold ? gfx::font_weight::bold : gfx::font_weight::normal), _font_family};
            }

            gfx::text_align align() const noexcept {
                return _align < 0 ? gfx::text_align::center : static_cast<gfx::text_align>(_align);
            }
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

            const ctrl_style &style() const noexcept {
                return _style;
            }

            bool set_style(ctrl_style style) noexcept {
                if (_style == style)
                    return false;
                const bool layout = _style._width != style._width || _style._height != style._height ||
                                    _style._grow != style._grow || _style.font() != style.font() ||
                                    _style.layout_border() != style.layout_border() ||
                                    _style._padding != style._padding || _style._margin != style._margin;
                _style = style;
                mark_dirty(layout ? dirty_flag::layout : dirty_flag::paint);
                return true;
            }

            virtual bool accepts_children() const noexcept {
                return false;
            }

            // Legacy native layout: the control measures/arranges its own inset against the padding box.
            // The scene clips its descendants and exposes its used padding. An authored style overrides it.
            virtual int padding() const noexcept {
                return _style._padding ? _style._padding->_top : 0;
            }

            bool set_padding(int n) noexcept {
                n = std::max(0, n);
                if (!_style._padding && !n && padding() <= 0)
                    return false;
                auto next = _style;
                next._padding = insets::uniform(n);
                return set_style(next);
            }

            virtual elt::sz measure(ctrl_props, ui::layout::constraints, ui::layout::measure_ctx,
                                    ui::layout::children &) const = 0;

            virtual void arrange(elt::rect, ui::layout::children &) const {}

            // A native fallback is distinct from an explicitly transparent author color.
            virtual std::optional<gfx::color> default_background(ctrl_props) const noexcept {
                return std::nullopt;
            }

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
            ctrl_style _style;
            event_scope _events;
            node_id _id{};
            tree_revisions *_revisions{};
    };

}  // namespace elt::core
