#include <algorithm>
#include <elt/ui/ctrl/btn.hpp>
#include <limits>
#include <utility>

namespace elt::ui {

    elt::sz btn::measure(core::ctrl_props props, layout::constraints room, layout::measure_ctx ctx,
                         layout::children &) const {
        const auto metrics = props._text.empty() ? gfx::text_metrics{} : ctx.measure_text(props._text, style().font());
        const int text_w = std::clamp(metrics._size._w, 0, std::numeric_limits<int>::max() - 24);
        const int text_h = std::clamp(metrics._size._h, 0, std::numeric_limits<int>::max() - 16);
        return room.fit({std::max(120, text_w + 24), std::max(38, text_h + 16)});
    }

    std::optional<gfx::color> btn::default_background(core::ctrl_props props) const noexcept {
        if (_flat)
            return std::nullopt;
        return !props._enabled           ? gfx::color{204, 210, 222}
               : (_pressed || _key_held) ? gfx::color{23, 53, 124}
                                         : normal_fill;
    }

    void btn::on_paint(gfx::painter &painter, core::ctrl_props props, elt::rect bounds) const {
        if (props._focused && props._enabled) {
            const auto line = std::min(2, std::min(bounds.width(), bounds.height()) / 3);
            if (line > 0)
                painter.stroke_rect(bounds, {243, 195, 61}, line);
        }
        const int padding = _flat ? 0 : std::min(12, bounds.width() / 2);
        bounds._left += padding;
        bounds._right -= padding;
        if (bounds.width() > 0 && !props._text.empty()) {
            const auto color =
                style()._foreground.value_or(props._enabled ? gfx::color{255, 255, 255} : gfx::color{23, 33, 52});
            painter.draw_text(bounds, props._text, color, style().align(), style().font());
        }
    }

    void btn::on_focus(bool active) noexcept {
        if (!active)
            _key_held = false;
    }

    core::key_result btn::on_key(const core::input::key_event &event) noexcept {
        using namespace core::input;
        const bool plain = !event._mods._ctrl && !event._mods._alt && !event._mods._super;
        if (event._code == key_code::enter) {
            return {plain, plain && event._phase == key_phase::down && !event._repeat};
        }
        if (event._code != key_code::space)
            return {};
        if (event._phase == key_phase::down) {
            if (plain && !event._repeat)
                _key_held = true;
            return {plain, false};
        }
        const bool held = std::exchange(_key_held, false);
        return {held || plain, held && plain};
    }

    bool btn::on_pointer(core::ptr_phase phase, bool inside) noexcept {
        using core::ptr_phase;
        switch (phase) {
            case ptr_phase::down:
                _held = _pressed = inside;
                return false;
            case ptr_phase::move:
                _pressed = _held && inside;
                return false;
            case ptr_phase::up: {
                const bool clicked = _held && inside;
                _held = _pressed = false;
                return clicked;
            }
            case ptr_phase::cancel:
                _held = _pressed = false;
                return false;
        }
        return false;
    }

}  // namespace elt::ui
