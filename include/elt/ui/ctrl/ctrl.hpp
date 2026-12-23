#pragma once

#include <algorithm>
#include <elt/core/color.hpp>
#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/geom.hpp>
#include <elt/core/input/key.hpp>
#include <elt/gfx/font.hpp>
#include <elt/ui/layout/constraints.hpp>
#include <optional>
#include <string_view>

namespace elt::gfx {
    class painter;
}

namespace elt::ui {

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

            // Canonical invalidation classification for a resolved style change.
            // Layout-affecting fields also require repainting the newly arranged boxes.
            core::dirty_flag impact_to(const ctrl_style &next) const noexcept {
                if (*this == next)
                    return core::dirty_flag::none;
                const bool layout = _width != next._width || _height != next._height || _grow != next._grow ||
                                    font() != next.font() || layout_border() != next.layout_border() ||
                                    _padding != next._padding || _margin != next._margin;
                return layout ? core::dirty_flag::layout | core::dirty_flag::paint : core::dirty_flag::paint;
            }
    };

    // Visual control base: styling, logical-pixel (dp) sizing, painting, and input intent.
    class ctrl : public core::ctrl {
        public:
            const ctrl_style &style() const noexcept {
                return _style;
            }

            bool set_style(ctrl_style style) noexcept {
                const auto impact = _style.impact_to(style);
                if (impact == core::dirty_flag::none)
                    return false;
                _style = style;
                mark_dirty(impact);
                return true;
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

            virtual elt::sz measure(ctrl_props, layout::constraints, layout::measure_ctx,
                                    layout::children &) const = 0;

            virtual void arrange(elt::rect, layout::children &) const {}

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
            virtual key_result on_key(const core::input::key_event &) noexcept {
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

        private:
            ctrl_style _style;
    };

    inline ctrl *as_ui_ctrl(core::ctrl *object) noexcept {
        return dynamic_cast<ctrl *>(object);
    }

    inline const ctrl *as_ui_ctrl(const core::ctrl *object) noexcept {
        return dynamic_cast<const ctrl *>(object);
    }

}  // namespace elt::ui
