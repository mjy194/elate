#include <elt/ui/controls/btn.hpp>
#include <utility>

namespace elt::ui {

    fund::sz btn::measure(core::ctrl_props, layout::constraints room, unsigned dpi, layout::children &) const {
        return room.fit({layout::scaled(120, dpi), layout::scaled(38, dpi)});
    }

    void btn::on_paint(gfx::painter &painter, core::ctrl_props props, fund::rect bounds, unsigned dpi) const {
        auto fill = bounds;
        if (props._focused && props._enabled) {
            const auto line = std::min(layout::scaled(2, dpi), std::min(bounds.width(), bounds.height()) / 3);
            if (line > 0) {
                painter.fill(bounds, {243, 195, 61});
                fill = {bounds._left + line, bounds._top + line, bounds._right - line, bounds._bottom - line};
            }
        }
        painter.fill(fill, !props._enabled           ? gfx::color{204, 210, 222}
                           : (_pressed || _key_held) ? gfx::color{23, 53, 124}
                                                     : normal_fill);
        const int padding = std::min(layout::scaled(12, dpi), bounds.width() / 2);
        bounds._left += padding;
        bounds._right -= padding;
        if (bounds.width() > 0 && !props._text.empty()) {
            painter.text_centered(bounds, props._text,
                                  props._enabled ? gfx::color{255, 255, 255} : gfx::color{23, 33, 52});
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
