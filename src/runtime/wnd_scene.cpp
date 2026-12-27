#include "wnd_scene.hpp"

#include <algorithm>
#include <cmath>

namespace elt::runtime {

    namespace wnd_ev = ui::event::wnd;
    using ui::ptr_phase;

    wnd_scene::wnd_scene(ui::wnd &window, ui::ctrl_scene &scene, ui::input_router &input, ui::wnd_decor decor)
        : _wnd(window), _scene(scene), _input(input), _decor(decor) {}

    void wnd_scene::set_ui_scale(float scale) {
        _wnd.set_ui_scale(scale);
    }

    std::optional<elt::rect> wnd_scene::control_bounds(core::node_id id) const {
        const auto area = bounds();
        const int top_px = content_top_px(area);
        const float eff = effective_scale();
        const float device = _wnd.scale();
        const auto x = [&](int value) {
            return gfx::unscale_coord(area._left + gfx::scale_coord(value, eff), device);
        };
        const auto y = [&](int value) {
            return gfx::unscale_coord(area._top + top_px + gfx::scale_coord(value, eff), device);
        };
        for (const auto &item : _scene.frame())
            if (item._id == id) {
                const elt::rect result{x(item._bounds._left), y(item._bounds._top), x(item._bounds._right),
                                       y(item._bounds._bottom)};
                return result.empty() ? std::nullopt : std::optional{result};
            }
        return std::nullopt;
    }

    elt::pt wnd_scene::pixels(elt::ptf pos) const {
        return _wnd.to_physical(pos);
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
        return _wnd.effective_scale();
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
        const window_text_measurer text_metrics(_wnd, eff);
        _scene.layout(viewport, &text_metrics);
        _input.reconcile();
        _layout_area = viewport;
        _layout_scale = eff;
        _layout_rev = current_rev;
    }

    void wnd_scene::layout_current() {
        layout(bounds());
    }

    void wnd_scene::paint(gfx::painter &target, elt::rect area) {
        layout(area);
        const int top_px = content_top_px(area);
        const elt::rect content{area._left, area._top + top_px, area._right, area._bottom};
        {
            const gfx::clip_guard clip(target, content);
            gfx::scaled_painter scaled(target, effective_scale(), {area._left, area._top + top_px});
            _scene.paint(scaled, _input.visuals());
        }
        if (custom())
            make_frame(area).paint(target, _wnd.title(), _armed);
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
            if (_input.dispatch(_input.pointer(ptr_phase::cancel)))
                _wnd.req_redraw();
            if (had_frame_action)
                _wnd.req_redraw();
            return;
        }
        const auto area = bounds();
        if (event._phase == wnd_ev::ptr_phase::down && custom()) {
            _armed = make_frame(area).action_at(pos._x, pos._y);
            if (_armed) {
                _input.hover(std::nullopt);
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
        const elt::rect content{area._left, area._top + top_px, area._right, area._bottom};
        const elt::pt logical_pos = _wnd.to_ui(event._pos, {content._left, content._top});
        if (_input.hover(content.contains(pos) ? std::optional{logical_pos} : std::nullopt))
            _wnd.req_redraw();
        if (phase == ptr_phase::down && !content.contains(pos))
            return;
        if (_input.dispatch(_input.pointer(phase, logical_pos)))
            _wnd.req_redraw();
    }

    void wnd_scene::route(const ui::wnd_event &event) {
        if (const auto *mouse = std::get_if<wnd_ev::ptr>(&event))
            pointer(*mouse);
        else if (std::holds_alternative<wnd_ev::ptr_leave>(event)) {
            if (_input.hover(std::nullopt))
                _wnd.req_redraw();
        } else if (const auto *key = std::get_if<wnd_ev::key>(&event)) {
            layout(bounds());
            if (_input.dispatch(_input.key(key->_input)))
                _wnd.req_redraw();
        } else if (const auto *focus = std::get_if<wnd_ev::focus>(&event)) {
            if (_input.focus(focus->_focused))
                _wnd.req_redraw();
        }
    }

}  // namespace elt::runtime
