#include <cmath>
#include <elt/ui/ctrl/slider.hpp>

namespace elt::ui {
    namespace {
        struct track {
                int _first, _last, _radius;
        };

        track track_of(elt::rect box) noexcept {
            const int radius = std::min({6, (box.width() - 1) / 2, (box.height() - 1) / 2});
            const int edge = std::max(0, radius);
            return {box._left + edge, box._right - edge - 1, edge};
        }
    }  // namespace

    bool slider::set_value(double value) noexcept {
        if (!std::isfinite(value))
            return false;
        value = std::clamp(value, 0.0, 1.0);
        if (_value == value)
            return false;
        _value = value;
        mark_dirty(core::dirty_flag::paint);
        return true;
    }

    void slider::set_controlled(bool controlled) noexcept {
        if (_controlled != controlled) {
            _controlled = controlled;
            _drag_value.reset();
        }
    }

    std::optional<double> slider::propose(double value) noexcept {
        value = std::clamp(value, 0.0, 1.0);
        if (_controlled)
            return value != _value ? std::optional{value} : std::nullopt;
        return set_value(value) ? std::optional{_value} : std::nullopt;
    }

    elt::sz slider::measure(core::ctrl_props, layout::constraints room, layout::measure_ctx, layout::children &) const {
        return room.fit({room._max_w, 24});
    }

    void slider::on_paint(gfx::painter &p, core::ctrl_props props, elt::rect box) const {
        if (box.empty())
            return;
        if (_track_only) {
            const auto active =
                !props._enabled ? gfx::color{132, 139, 158} : style()._foreground.value_or(gfx::color{0, 55, 176});
            // An authored track background was already painted by ctrl_scene.
            if (!style()._background)
                p.fill_round_rect(box, {226, 225, 237}, box.height() / 2);
            auto fill = box;
            fill._right = box._left + static_cast<int>(std::lround(box.width() * _value));
            p.fill_round_rect(fill, active, box.height() / 2);
            if (props._focused && props._enabled)
                p.stroke_rect(box, active);
            return;
        }
        const auto t = track_of(box);
        const int mid = box._top + box.height() / 2;
        const int x = t._first + static_cast<int>(std::lround((t._last - t._first) * _value));
        const int half = std::min(2, (box.height() - 1) / 2);
        const gfx::color inactive{206, 211, 225};
        const gfx::color active =
            !props._enabled ? gfx::color{132, 139, 158} : style()._foreground.value_or(gfx::color{0, 55, 176});
        p.fill({t._first, mid - half, t._last + 1, mid + half + 1}, inactive);
        const int radius = std::min(t._radius, mid - box._top);
        const elt::rect thumb{x - radius, mid - radius, x + radius + 1, std::min(box._bottom, mid + radius + 1)};
        p.fill({t._first, mid - half, thumb._left, mid + half + 1}, active);
        if (half > radius) {
            p.fill({std::max(t._first, thumb._left), mid - half, x + 1, thumb._top}, active);
            p.fill({std::max(t._first, thumb._left), thumb._bottom, x + 1, mid + half + 1}, active);
        }
        p.fill(thumb, active);
        if (props._focused && props._enabled)
            p.stroke_rect(box, active);
    }

    bool slider::on_pointer(core::ptr_phase phase, bool) noexcept {
        if (phase == core::ptr_phase::cancel) {
            _dragging = false;
            _drag_value.reset();
        }
        return false;
    }

    core::key_result slider::on_pointer_input(core::ptr_phase phase, bool inside, elt::pt pos, elt::rect box) noexcept {
        using core::ptr_phase;
        if (phase == ptr_phase::cancel) {
            on_pointer(phase, false);
            return {true, false};
        }
        if (phase == ptr_phase::down) {
            _dragging = inside;
            _drag_value.reset();
        }
        if (!_dragging)
            return {};
        std::optional<double> proposal;
        if (!box.empty()) {
            const auto t = _track_only ? track{box._left, box._right - 1, 0} : track_of(box);
            if (t._first != t._last) {
                const int x = std::clamp(pos._x, t._first, t._last);
                const double value = static_cast<double>(x - t._first) / (t._last - t._first);
                // Compare samples, not the rendered value, which React can clamp between events.
                if (_drag_value != value) {
                    proposal = _controlled && _drag_value ? std::optional{value} : propose(value);
                    _drag_value = value;
                }
            }
        }
        if (phase == ptr_phase::up)
            on_pointer(ptr_phase::cancel, false);
        return {true, false, proposal};
    }

    core::key_result slider::on_key(const core::input::key_event &event) noexcept {
        using enum core::input::key_code;
        if (event._mods._ctrl || event._mods._alt || event._mods._super)
            return {};
        double next = _value;
        switch (event._code) {
            case left:
            case down:
                next -= 0.05;
                break;
            case right:
            case up:
                next += 0.05;
                break;
            case home:
                next = 0;
                break;
            case end:
                next = 1;
                break;
            default:
                return {};
        }
        return {true, false, event._phase == core::input::key_phase::down ? propose(next) : std::nullopt};
    }
}  // namespace elt::ui
