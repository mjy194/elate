#include "wnd_scene.hpp"

#include <algorithm>
#include <cmath>

namespace elt::runtime {

    namespace wnd_ev = ui::event::wnd;
    using core::ptr_phase;

    class wnd_scene::measurer final : public gfx::text_measurer {
        public:
            measurer(const ui::wnd &window, float scale) noexcept : _wnd(window), _scale(scale) {}

            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font) const override {
                return _wnd.measure_text(utf8, font, _scale);
            }

        private:
            const ui::wnd &_wnd;
            float _scale;
    };

    wnd_scene::wnd_scene(ui::wnd &window, ui::ctrl_scene &scene, ui::wnd_decor decor)
        : _wnd(window), _scene(scene), _decor(decor) {}

    void wnd_scene::set_zoom(float zoom) {
        if (!std::isfinite(zoom))
            return;
        const float clamped = std::clamp(zoom, 0.5f, 3.0f);
        if (_zoom == clamped)
            return;
        _zoom = clamped;
        _wnd.req_redraw();
    }

    elt::pt wnd_scene::pixels(elt::ptf pos) const {
        const auto scale = _wnd.scale();
        return {static_cast<int>(std::lround(pos._x * scale)), static_cast<int>(std::lround(pos._y * scale))};
    }

    elt::rect wnd_scene::bounds() const {
        const auto size = _wnd.client_sz();
        const auto end = pixels({size._w, size._h});
        return {0, 0, end._x, end._y};
    }

    unsigned wnd_scene::dpi() const {
        return static_cast<unsigned>(std::lround(_wnd.scale() * 96));
    }

    float wnd_scene::effective_scale() const {
        const float sys = _wnd.scale();
        return (sys > 0.0f ? sys : 1.0f) * _zoom;
    }

    int wnd_scene::content_top_px(elt::rect area) const {
        return custom() ? make_frame(area).content_top() : 0;
    }

    ui::frame wnd_scene::make_frame(elt::rect area) const {
        return {area.width(), area.height(), ui::layout::scaled(32, dpi()), _wnd.caps(),
                _wnd.state() == ui::wnd_state::maximized};
    }

    ui::wnd_hit wnd_scene::hit(elt::ptf pos) const {
        if (!custom())
            return ui::wnd_hit::client;
        const auto point = pixels(pos);
        return make_frame(bounds()).hit(point._x, point._y);
    }

    void wnd_scene::layout(elt::rect area) {
        const int top_px = content_top_px(area);
        const float eff = effective_scale();
        const int logical_w = static_cast<int>(std::floor(static_cast<double>(std::max(0, area.width())) / eff));
        const int logical_h =
            static_cast<int>(std::floor(static_cast<double>(std::max(0, area.height() - top_px)) / eff));
        const elt::rect viewport{0, 0, logical_w, logical_h};
        const std::uint64_t current_rev = _scene.uitree().revisions()._layout;
        if (_layout_area == viewport && _layout_scale == eff && _layout_rev == current_rev)
            return;
        const measurer text_metrics(_wnd, eff);
        _scene.layout(viewport, &text_metrics);
        _layout_area = viewport;
        _layout_scale = eff;
        _layout_rev = current_rev;
    }

    void wnd_scene::paint(gfx::painter &target, elt::rect area) {
        layout(area);
        const int top_px = content_top_px(area);
        const elt::rect content{area._left, area._top + top_px, area._right, area._bottom};
        {
            const gfx::clip_guard clip(target, content);
            gfx::scaled_painter scaled(target, effective_scale(), {area._left, area._top + top_px});
            _scene.paint(scaled);
        }
        if (custom())
            make_frame(area).paint(target, _wnd.title(), _armed);
    }

    void wnd_scene::apply(ui::input_result result) {
        if (result._click)
            _scene.dispatch_click(*result._click);
        if (result._change)
            _scene.dispatch_value(*result._change);
        if (result._handled)
            _wnd.req_redraw();
    }

    void wnd_scene::act(ui::wnd_action action) {
        using ui::wnd_action;
        switch (action) {
            case wnd_action::close:
                _wnd.req_close();
                break;
            case wnd_action::minimize:
                static_cast<void>(_wnd.req_minimize());
                break;
            case wnd_action::maximize_restore:
                if (_wnd.state() == ui::wnd_state::maximized)
                    static_cast<void>(_wnd.req_restore());
                else
                    static_cast<void>(_wnd.req_maximize());
                break;
        }
    }

    void wnd_scene::pointer(const wnd_ev::ptr &event) {
        if (event._btn != wnd_ev::btn::none && event._btn != wnd_ev::btn::left)
            return;
        const auto pos = pixels(event._pos);
        if (event._phase == wnd_ev::ptr_phase::cancel) {
            const auto had_frame_action = _armed.has_value();
            _armed.reset();
            apply(_scene.pointer(ptr_phase::cancel));
            if (had_frame_action)
                _wnd.req_redraw();
            return;
        }
        const auto area = bounds();
        if (event._phase == wnd_ev::ptr_phase::down && custom()) {
            _armed = make_frame(area).action_at(pos._x, pos._y);
            if (_armed) {
                _scene.hover(std::nullopt);
                _wnd.req_redraw();
                return;
            }
        }
        if (_armed) {
            if (event._phase != wnd_ev::ptr_phase::up)
                return;
            const auto action = *std::exchange(_armed, std::nullopt);
            if (make_frame(area).action_at(pos._x, pos._y) == action)
                act(action);
            _wnd.req_redraw();
            return;
        }
        layout(area);
        const auto phase = event._phase == wnd_ev::ptr_phase::down ? ptr_phase::down
                           : event._phase == wnd_ev::ptr_phase::up ? ptr_phase::up
                                                                   : ptr_phase::move;
        const int top_px = content_top_px(area);
        const float eff = effective_scale();
        const elt::pt logical_pos{gfx::unscale_coord(pos._x, eff), gfx::unscale_coord(pos._y, eff, top_px)};
        if (_scene.hover(area.contains(pos) ? std::optional{logical_pos} : std::nullopt))
            _wnd.req_redraw();
        apply(_scene.pointer(phase, logical_pos));
    }

    void wnd_scene::route(const ui::wnd_event &event) {
        if (const auto *mouse = std::get_if<wnd_ev::ptr>(&event))
            pointer(*mouse);
        else if (std::holds_alternative<wnd_ev::ptr_leave>(event)) {
            if (_scene.hover(std::nullopt))
                _wnd.req_redraw();
        } else if (const auto *key = std::get_if<wnd_ev::key>(&event)) {
            layout(bounds());
            apply(_scene.key(key->_input));
        } else if (const auto *focus = std::get_if<wnd_ev::focus>(&event)) {
            if (_scene.window_focus(focus->_focused))
                _wnd.req_redraw();
        }
    }

}  // namespace elt::runtime
