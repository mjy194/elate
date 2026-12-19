#include <cmath>
#include <elt/gfx/display_list.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/wnd.hpp>
#include <stdexcept>
#include <utility>

#include "wnd_backend.hpp"

namespace elt::runtime {
    void validate_wnd_title(std::string_view text) {
        if (text.size() > 32767 || text.find('\0') != text.npos)
            throw std::invalid_argument("invalid window title length");
        // One UTF-8 policy on Win32 and X11, including titles assigned after creation.
        for (std::size_t i = 0; i < text.size();) {
            const auto first = static_cast<unsigned char>(text[i++]);
            if (first < 0x80)
                continue;
            int rest{};
            unsigned code{}, minimum{};
            if (first >= 0xc2 && first <= 0xdf) {
                rest = 1;
                code = first & 31u;
                minimum = 0x80;
            } else if (first >= 0xe0 && first <= 0xef) {
                rest = 2;
                code = first & 15u;
                minimum = 0x800;
            } else if (first >= 0xf0 && first <= 0xf4) {
                rest = 3;
                code = first & 7u;
                minimum = 0x10000;
            } else
                throw std::invalid_argument("invalid UTF-8 window title");
            if (text.size() - i < static_cast<std::size_t>(rest))
                throw std::invalid_argument("invalid UTF-8 window title");
            for (int j = 0; j < rest; ++j) {
                const auto byte = static_cast<unsigned char>(text[i++]);
                if ((byte & 0xc0) != 0x80)
                    throw std::invalid_argument("invalid UTF-8 window title");
                code = (code << 6) | (byte & 63u);
            }
            if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
                throw std::invalid_argument("invalid UTF-8 window title");
        }
    }
}  // namespace elt::runtime

namespace elt::ui {
    namespace wnd_ev = elt::ui::event::wnd;

    struct wnd::impl {
            wnd_hooks _hooks;
            std::string _title{"Elate"};
            core::event_scope _subscriptions;
            runtime::desktop_hooks _bound_desktop;
            std::function<void(const wnd_event &)> _route_event;
            const runtime::desktop_hooks *_desktop{};
            bool _closed{};
            bool _record_pending{true};
            bool _present_pending{};
            bool _recording{};
            bool _close_after_record{};
            bool _asking_close{};
            bool _close_after_request{};
            float _ui_scale{1.0f};
            gfx::display_list _frame;
            std::optional<elt::rect> _frame_area;
            // Destroy the backend first: native teardown may still reach its private adapter.
            std::unique_ptr<runtime::wnd_backend> _backend;

            impl(wnd_decor decor, wnd_hooks hooks, elt::szf client_sz) : _hooks(std::move(hooks)) {
                if (!std::isfinite(client_sz._w) || !std::isfinite(client_sz._h) || client_sz._w < 1 ||
                    client_sz._h < 1 || client_sz._w > 16383 || client_sz._h > 16383)
                    throw std::invalid_argument("window size must be 1–16383 logical units");
                _backend =
                    runtime::make_wnd_backend(decor, client_sz,
                                              {[this](const wnd_event &event) {
                                                   dispatch(event);
                                               },
                                               [this](elt::ptf pt) {
                                                   return _hooks._hit_test ? _hooks._hit_test(pt) : wnd_hit::client;
                                               },
                                               [this](gfx::painter &painter, elt::rect area) {
                                                   replay(painter, area);
                                               },
                                               [this] {
                                                   _present_pending = true;
                                               }});
                _backend->title(_title);
            }

            void dispatch(const wnd_event &event) {
                if (_closed)
                    return;
                if (std::holds_alternative<wnd_ev::closed>(event))
                    _closed = true;
                if (std::holds_alternative<wnd_ev::metrics_changed>(event) ||
                    std::holds_alternative<wnd_ev::state_changed>(event))
                    _record_pending = true;
                if (std::holds_alternative<wnd_ev::close_req>(event)) {
                    if (_asking_close)
                        return;
                    bool close_requested = false;
                    {
                        struct reset_request {
                                impl &_state;

                                ~reset_request() {
                                    _state._asking_close = false;
                                    _state._close_after_request = false;
                                }
                        } guard{*this};

                        _asking_close = true;
                        if (_hooks._on_event)
                            _hooks._on_event(event);
                        const auto handled = _subscriptions.emit(std::get<wnd_ev::close_req>(event));
                        close_requested = _close_after_request || (!handled && !_hooks._on_event);
                    }
                    if (close_requested)
                        request_close_now();
                    return;
                }
                if (_route_event)
                    _route_event(event);
                if (_hooks._on_event)
                    _hooks._on_event(event);
                std::visit(
                    [this](const auto &value) {
                        _subscriptions.emit(value);
                    },
                    event);
            }

            void replay(gfx::painter &painter, elt::rect area) const {
                // Win32 may ask for paint inside a native resize loop before Runtime can
                // prepare new geometry. Reuse and clip the old content to the current surface.
                if (_frame_area != area)
                    painter.fill(area, {255, 255, 255});
                if (_frame_area)
                    _frame.replay(painter);
            }

            void request_close_now() {
                if (_closed)
                    return;
                if (_asking_close)
                    _close_after_request = true;
                else if (_recording)
                    _close_after_record = true;
                else
                    _backend->close();
            }

            bool can_record() const {
                return !_desktop->_commit_pending || !_desktop->_commit_pending();
            }

            bool has_frame_work() const {
                return !_closed && ((_record_pending && can_record()) || _present_pending) &&
                       _backend->surface().has_value();
            }

            void flush_frame() {
                const auto area = _backend->surface();
                if (_closed || !area)
                    return;
                if ((_record_pending || _frame_area != area) && can_record()) {
                    _record_pending = false;
                    const auto scale = _backend->scale();
                    dispatch(wnd_ev::redraw{});
                    if (_closed)
                        return;
                    if (_backend->surface() != area || _backend->scale() != scale) {
                        _record_pending = true;
                        return;
                    }
                    gfx::display_list next;
                    next.fill(*area, {255, 255, 255});
                    if (_desktop->_paint) {
                        struct end_record {
                                bool &_flag;

                                ~end_record() {
                                    _flag = false;
                                }
                        } guard{_recording};

                        _recording = true;
                        _desktop->_paint(next, *area);
                    }
                    if (std::exchange(_close_after_record, false)) {
                        request_close_now();
                        return;
                    }
                    if (_closed)
                        return;
                    // Do not publish geometry recorded for a different surface/DPI.
                    if (_backend->surface() != area || _backend->scale() != scale) {
                        _record_pending = true;
                        return;
                    }
                    _frame = std::move(next);
                    _frame_area = area;
                    _present_pending = true;
                }
                if (std::exchange(_present_pending, false))
                    _backend->present();
            }
    };

    wnd::wnd(wnd_decor decor, wnd_hooks hooks, elt::szf client_sz)
        : _impl(std::make_unique<impl>(decor, std::move(hooks), client_sz)) {}

    wnd::~wnd() = default;

    void wnd::show() {
        if (!_impl->_closed)
            _impl->_backend->show();
    }

    void wnd::req_close() {
        if (!_impl->_closed)
            _impl->_backend->req_close();
    }

    void wnd::close() {
        _impl->request_close_now();
    }

    void wnd::set_title(std::string_view title) {
        if (_impl->_closed)
            return;
        runtime::validate_wnd_title(title);
        std::string next(title);
        _impl->_backend->title(next);
        _impl->_title = std::move(next);
        req_redraw();
    }

    std::string_view wnd::title() const noexcept {
        return _impl->_title;
    }

    core::event_target wnd::event_target() const noexcept {
        return _impl->_subscriptions.target();
    }

    void wnd::bind_desktop(runtime::desktop_hooks hooks, std::function<void(const wnd_event &)> route_event) {
        _impl->_bound_desktop = std::move(hooks);
        _impl->_route_event = std::move(route_event);
    }

    gfx::text_metrics wnd::measure_text(std::string_view utf8, gfx::font_desc font, float scale) const {
        if (_impl->_closed || !_impl->_backend)
            return {};
        return _impl->_backend->measure_text(utf8, font, scale);
    }

    elt::szf wnd::client_sz() const {
        return _impl->_backend->client_sz();
    }

    float wnd::scale() const {
        return _impl->_backend->scale();
    }

    float wnd::ui_scale() const noexcept {
        return _impl->_ui_scale;
    }

    void wnd::set_ui_scale(float scale) {
        if (!std::isfinite(scale))
            return;
        const float next = std::clamp(scale, 0.5f, 3.0f);
        if (_impl->_ui_scale == next)
            return;
        _impl->_ui_scale = next;
        req_redraw();
    }

    float wnd::effective_scale() const {
        const float sys = scale();
        return (std::isfinite(sys) && sys > 0.0f ? sys : 1.0f) * _impl->_ui_scale;
    }

    elt::pt wnd::to_physical(elt::ptf pos) const {
        return gfx::window_to_physical(pos, scale());
    }

    elt::pt wnd::to_ui(elt::ptf pos, elt::pt offset_px) const {
        return gfx::window_to_ui(pos, scale(), _impl->_ui_scale, offset_px);
    }

    wnd_state wnd::state() const {
        return _impl->_backend->state();
    }

    wnd_caps wnd::caps() const {
        return _impl->_backend->caps();
    }

    bool wnd::req_minimize() {
        return !_impl->_closed && _impl->_backend->minimize();
    }

    bool wnd::req_maximize() {
        return !_impl->_closed && _impl->_backend->maximize();
    }

    bool wnd::req_restore() {
        return !_impl->_closed && _impl->_backend->restore();
    }

    bool wnd::can_pick_screen_color() const {
        return !_impl->_closed && _impl->_backend->can_pick_screen_color();
    }

    bool wnd::pick_screen_color(std::uint64_t request) {
        return !_impl->_closed && _impl->_backend->pick_screen_color(request);
    }

    void wnd::cancel_screen_pick() {
        if (!_impl->_closed)
            _impl->_backend->cancel_screen_pick();
    }

    void wnd::req_redraw() {
        if (!_impl->_closed)
            _impl->_record_pending = true;
    }

}  // namespace elt::ui

namespace elt::runtime {
    int run_desktop(ui::wnd &window, const desktop_hooks &hooks) {
        auto &state = *window._impl;
        if (state._desktop)
            throw std::logic_error("nested desktop loop");

        struct reset_hooks {
                const desktop_hooks *&_target;

                ~reset_hooks() {
                    _target = nullptr;
                }
        } guard{state._desktop};

        state._desktop = &hooks;
        state._record_pending = true;
        if (state._closed)
            return 0;
        auto native = state._backend->make_uiloop();
        const int result = run_uiloop(*native, {[&state] {
                                                    state._backend->check_events();
                                                    return !state._closed;
                                                },
                                                hooks._next_task, hooks._run_tasks,
                                                [&state] {
                                                    state.flush_frame();
                                                },
                                                [&state] {
                                                    return state.has_frame_work();
                                                },
                                                hooks._events});
        state._backend->check_events();
        return result;
    }
}  // namespace elt::runtime

namespace elt {
    int run(wnd &window) {
        return runtime::run_desktop(window, window._impl->_bound_desktop);
    }
}  // namespace elt
