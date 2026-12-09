#include <algorithm>
#include <cmath>
#include <elt/ui/ctrl/gradient_field.hpp>
#include <stdexcept>
#include <utility>

namespace elt::ui {
    namespace {
        constexpr gfx::color dark{26, 27, 35}, white{255, 255, 255};

        template <int inner>
        auto ring() {
            std::array<gfx::outline_point, 48> pts{};
            for (int i = 0; i < 48; ++i) {
                const double theta = (i % 24) * std::acos(-1.) / 12 * (i < 24 ? 1 : -1);
                const int radius = i < 24 ? 479 : inner;
                pts[i] = {static_cast<short>(480 + std::lround(radius * std::cos(theta))),
                          static_cast<short>(480 + std::lround(radius * std::sin(theta))), i % 24 == 0};
            }
            return pts;
        }
    }  // namespace

    bool gradient_field::stops(std::string_view str) {
        auto brush = _brush;
        brush._count = 0;
        if (str.size() > 128)
            throw std::invalid_argument("gradient stops exceed 128 bytes");
        while (!str.empty()) {
            auto i = str.find(' ');
            auto token = str.substr(0, i);
            if (token.empty() || brush._count >= static_cast<int>(brush._stops.size()))
                throw std::invalid_argument("invalid gradient stops");
            auto c = core::parse_color(token);
            if (!c)
                throw std::invalid_argument("invalid gradient colour");
            brush._stops[brush._count++] = *c;
            if (i == std::string_view::npos)
                break;
            str.remove_prefix(i + 1);
        }
        if (!brush._count)
            throw std::invalid_argument("gradient needs a stop");
        if (_brush == brush)
            return false;
        _brush = brush;
        mark_dirty(core::dirty_flag::paint);
        return true;
    }

    bool gradient_field::bottom(gfx::color value) {
        if (_brush._bottom == value)
            return false;
        _brush._bottom = value;
        mark_dirty(core::dirty_flag::paint);
        return true;
    }

    bool gradient_field::checker(int value) {
        value = std::clamp(value, 0, 256);
        if (_brush._cell == value)
            return false;
        _brush._cell = value;
        mark_dirty(core::dirty_flag::paint);
        return true;
    }

    bool gradient_field::axes(int value) {
        value = std::clamp(value, 0, 2);
        if (_axes == value)
            return false;
        _axes = value;
        _dragging = false;
        _last.reset();
        mark_dirty(core::dirty_flag::layout);
        return true;
    }

    bool gradient_field::position(double value, bool vertical) {
        if (!std::isfinite(value))
            return false;
        value = std::clamp(value, 0., 1.);
        double &v = vertical ? _point._y : _point._x;
        if (v == value)
            return false;
        v = value;
        mark_dirty(core::dirty_flag::paint);
        return true;
    }

    elt::sz gradient_field::measure(core::ctrl_props, layout::constraints room, layout::measure_ctx,
                                    layout::children &) const {
        return room.fit({room._max_w, _axes == 2 ? 128 : 12});
    }

    void gradient_field::on_paint(gfx::painter &p, core::ctrl_props props, elt::rect box) const {
        if (box.empty())
            return;
        auto brush = _brush;
        brush._radius = style()._radius;
        brush._border_width = style()._border_width;
        brush._border = style()._border;
        const std::optional<gfx::color> paper = style()._background;
        if (paper && paper->_alpha == 255)
            brush._paper = *paper;
        p.fill_gradient(box, brush);
        if (!_axes)
            return;
        const int w = static_cast<int>(
            std::min<long long>(std::numeric_limits<int>::max(), static_cast<long long>(box._right) - box._left));
        const int h = static_cast<int>(
            std::min<long long>(std::numeric_limits<int>::max(), static_cast<long long>(box._bottom) - box._top));
        const int radius = _axes == 2 ? 7 : std::min(brush._cell ? 4 : 7, w / 2);
        if (!radius)
            return;
        const int inset = _axes == 2 ? 0 : radius;
        const int x = box._left + inset + static_cast<int>(std::lround(std::max(0, w - 1 - inset * 2) * _point._x));
        const int y = box._top + (_axes == 2 ? static_cast<int>(std::lround((h - 1) * _point._y)) : h / 2);
        const auto edge = [](int at, int delta) {
            return static_cast<int>(std::clamp<long long>(
                static_cast<long long>(at) + delta, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()));
        };
        const auto thumb = [&](int r) {
            return elt::rect{edge(x, -r), edge(y, -r), edge(x, r), edge(y, r)};
        };
        if (_axes == 1) {
            const std::optional<gfx::color> ink = style()._foreground;
            const auto accent = ink && ink->_alpha ? *ink : gfx::color{0, 117, 255};
            p.fill_round_rect(thumb(radius), accent, radius);
            static const auto focus_ring = ring<375>();
            if (props._focused && radius > 2)
                p.outline(thumb(radius), focus_ring, white, {0, 0, 0, 0});
            return;
        }
        gfx::clip_guard clip(p, box);
        static const auto outer = ring<330>(), inner = ring<300>();
        const auto pigment = props._focused ? gfx::color{0, 55, 176} : dark;
        p.outline(thumb(radius), outer, pigment, {0, 0, 0, 0});
        if (radius > 1)
            p.outline(thumb(radius - 1), inner, white, {0, 0, 0, 0});
    }

    bool gradient_field::on_pointer(core::ptr_phase phase, bool) noexcept {
        if (phase == core::ptr_phase::cancel) {
            _dragging = false;
            _last.reset();
        }
        return false;
    }

    core::key_result gradient_field::on_pointer_input(core::ptr_phase phase, bool inside, elt::pt pos,
                                                      elt::rect box) noexcept {
        if (!_axes)
            return {};
        if (phase == core::ptr_phase::cancel) {
            on_pointer(phase, false);
            return {true};
        }
        if (phase == core::ptr_phase::down) {
            _dragging = inside;
            _last.reset();
        }
        if (!_dragging || box.empty())
            return {};
        auto norm = [](int x, int left, int right) {
            return std::clamp((static_cast<double>(x) - left) / std::max(1., static_cast<double>(right) - left - 1), 0.,
                              1.);
        };
        const int inset = _axes == 1 ? static_cast<int>(std::min<long long>(
                                           _brush._cell ? 4 : 7, (static_cast<long long>(box._right) - box._left) / 2))
                                     : 0;
        elt::basic_pt<double> next{norm(pos._x, box._left + inset, box._right - inset),
                                   _axes == 2 ? norm(pos._y, box._top, box._bottom) : _point._y};
        const bool fresh = next != _last.value_or(_point);
        _last = next;
        if (phase == core::ptr_phase::up)
            on_pointer(core::ptr_phase::cancel, false);
        return fresh ? core::key_result{true, false, next._x, next._y} : core::key_result{true};
    }

    core::key_result gradient_field::on_key(const core::input::key_event &event) noexcept {
        using enum core::input::key_code;
        if (!_axes || event._mods._alt || event._mods._ctrl || event._mods._super)
            return {};
        auto next = _point;
        const double step = event._mods._shift ? .1 : .01;
        switch (event._code) {
            case left:
                next._x -= step;
                break;
            case right:
                next._x += step;
                break;
            case up:
                if (_axes == 2)
                    next._y -= step;
                else
                    next._x += step;
                break;
            case down:
                if (_axes == 2)
                    next._y += step;
                else
                    next._x -= step;
                break;
            case home:
                next._x = 0;
                break;
            case end:
                next._x = 1;
                break;
            default:
                return {};
        }
        next._x = std::clamp(next._x, 0., 1.);
        next._y = std::clamp(next._y, 0., 1.);
        if (event._phase != core::input::key_phase::down || next == _point)
            return {true};
        return {true, false, next._x, next._y};
    }
}  // namespace elt::ui
