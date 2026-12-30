#include <algorithm>
#include <cmath>
#include <elt/app.hpp>
#include <elt/gfx/display_list.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/wnd.hpp>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include "wnd_impl.hpp"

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

    wnd::impl::impl(wnd_decor decor, wnd_hooks hooks, elt::szf client_sz) : _hooks(std::move(hooks)) {
        create_backend(decor, client_sz);
    }

    void wnd::impl::create_backend(wnd_decor decor, elt::szf client_sz, runtime::wnd_backend *owner) {
        if (!_presentation)
            _presentation = std::make_unique<core::event_scope>();
        if (!std::isfinite(client_sz._w) || !std::isfinite(client_sz._h) || client_sz._w < 1 || client_sz._h < 1 ||
            client_sz._w > 16383 || client_sz._h > 16383)
            throw std::invalid_argument("window size must be 1–16383 logical units");
        _backend = runtime::make_wnd_backend(decor, client_sz,
                                             {[this](const wnd_event &event) {
                                                  if (!route_input(event))
                                                      dispatch(event);
                                              },
                                              [this](elt::ptf pt) {
                                                  if (_backend && hit(gfx::window_to_physical(pt, scale())) != this)
                                                      return wnd_hit::client;
                                                  return _hooks._hit_test ? _hooks._hit_test(pt) : wnd_hit::client;
                                              },
                                              [this](gfx::painter &painter, elt::rect area) {
                                                  replay(painter, area);
                                              },
                                              [this] {
                                                  _present_pending = true;
                                              }});
        _backend->title(_title);
        if (owner)
            _backend->set_owner(owner);
    }

    void wnd::impl::dispatch(const wnd_event &event) {
        if (_closed)
            return;
        if (_closing && std::holds_alternative<wnd_ev::closed>(event))
            return;
        const auto lifetime = _subscriptions.target();
        if (std::holds_alternative<wnd_ev::closed>(event)) {
            _closing = true;
            close_children(true);
            if (lifetime.expired())
                return;
            release_input(true);
            if (lifetime.expired())
                return;
            if (_presentation)
                _presentation->close();
            if (_backend) {
                retire_backend();
            }
            _closed = true;
            if (_parent)
                _parent->invalidate();
        }
        if (std::holds_alternative<wnd_ev::metrics_changed>(event)) {
            update_metrics();
            if (lifetime.expired() || _closed)
                return;
        }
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
                        core::event_target _lifetime;

                        ~reset_request() {
                            if (_lifetime.expired())
                                return;
                            _state._asking_close = false;
                            _state._close_after_request = false;
                        }
                } guard{*this, lifetime};

                _asking_close = true;
                if (const auto on_event = _hooks._on_event) {
                    on_event(event);
                    if (lifetime.expired())
                        return;
                }
                const auto handled = _subscriptions.emit(std::get<wnd_ev::close_req>(event));
                if (lifetime.expired())
                    return;
                close_requested = _close_after_request || (!handled && !_hooks._on_event);
            }
            if (close_requested)
                request_close_now();
            return;
        }
        if (const auto route_event = _route_event) {
            route_event(event);
            if (lifetime.expired())
                return;
        }
        if (const auto on_event = _hooks._on_event) {
            on_event(event);
            if (lifetime.expired())
                return;
        }
        std::visit(
            [this](const auto &value) {
                _subscriptions.emit(value);
            },
            event);
    }

    void wnd::impl::replay(gfx::painter &painter, elt::rect area) const {
        // Win32 may ask for paint inside a native resize loop before Runtime can
        // prepare new geometry. Reuse and clip the old content to the current surface.
        if (_frame_area != area)
            painter.fill(area, {255, 255, 255});
        if (_frame_area)
            _frame.replay(painter);
    }

    void wnd::impl::request_close_now() {
        if (_closed || _closing)
            return;
        if (_asking_close)
            _close_after_request = true;
        else if (_recording)
            _close_after_record = true;
        else if (_backend) {
            _backend->close();
            if (_closed && _backend)
                _backend.reset();
        } else
            dispatch(wnd_ev::closed{});
    }

    bool wnd::impl::can_record(const runtime::wnd_tasks &tasks) const {
        return !tasks._commit_pending || !tasks._commit_pending();
    }

    bool wnd::impl::has_frame_work(const runtime::wnd_tasks &tasks) const {
        return !_closed && ((_record_pending && can_record(tasks)) || _present_pending) &&
               _backend->surface().has_value();
    }

    void wnd::impl::flush_frame(const runtime::wnd_tasks &tasks) {
        const auto area = _backend->surface();
        if (_closed || !area)
            return;
        const auto lifetime = _subscriptions.target();
        record(tasks, *area);
        if (lifetime.expired() || _closed)
            return;
        if (std::exchange(_present_pending, false) && _backend)
            _backend->present();
    }

    void wnd::impl::record(const runtime::wnd_tasks &tasks, elt::rect area) {
        if (_record_pending || _frame_area != area) {
            if (!can_record(tasks)) {
                _waiting_for_commit = _parent != nullptr;
                return;
            }
            const auto lifetime = _subscriptions.target();
            _waiting_for_commit = false;
            _record_pending = false;
            const auto dpi_scale = scale();
            const auto bounds = _bounds;
            const auto changed = [&] {
                return scale() != dpi_scale || (_backend ? _backend->surface() != area : _bounds != bounds);
            };
            dispatch(wnd_ev::redraw{});
            if (lifetime.expired() || _closed)
                return;
            if (changed()) {
                invalidate();
                return;
            }
            gfx::display_list next;
            next.fill(area, {255, 255, 255});
            {
                struct end_record {
                        impl &_state;
                        core::event_target _lifetime;

                        ~end_record() {
                            if (_lifetime.expired())
                                return;
                            _state._recording = false;
                        }
                } guard{*this, lifetime};

                _recording = true;
                if (const auto paint = tasks._paint) {
                    paint(next, area);
                    if (lifetime.expired())
                        return;
                }
                if (!_close_after_record && !_closed)
                    compose(next, area);
            }
            if (lifetime.expired())
                return;
            if (std::exchange(_close_after_record, false)) {
                request_close_now();
                return;
            }
            if (_closed)
                return;
            // Do not publish geometry recorded for a different surface/DPI.
            if (changed()) {
                invalidate();
                return;
            }
            _frame = std::move(next);
            _frame_area = area;
            _present_pending = _backend != nullptr;
        }
    }

    wnd::wnd(wnd_decor decor, wnd_hooks hooks, elt::szf client_sz)
        : _impl(std::make_unique<impl>(decor, std::move(hooks), client_sz)) {}

    wnd::wnd(elt::app &owner, wnd_decor decor, wnd_hooks hooks, elt::szf client_sz)
        : wnd(owner, runtime::wnd_tasks{}, decor, std::move(hooks), client_sz) {}

    wnd::wnd(elt::app &owner, runtime::wnd_tasks tasks, wnd_decor decor, wnd_hooks hooks, elt::szf client_sz)
        : wnd(decor, std::move(hooks), client_sz) {
        _impl->_tasks = std::move(tasks);
        attach(owner);
    }

    void wnd::attach(elt::app &owner) {
        owner.attach(*this, _impl->_tasks);
    }

    wnd::~wnd() = default;

    void wnd::show() {
        if (_impl->_closed)
            return;
        if (_impl->_backend)
            _impl->_backend->show();
        else if (!std::exchange(_impl->_shown, true))
            _impl->invalidate();
        _impl->_shown = true;
    }

    void wnd::hide() {
        if (_impl->_backend)
            throw std::logic_error("hide requires an embedded window");
        if (_impl->_closed || !_impl->_shown)
            return;
        const auto lifetime = _impl->_subscriptions.target();
        _impl->release_input(true);
        if (lifetime.expired() || _impl->_closed)
            return;
        _impl->_shown = false;
        if (_impl->_parent)
            _impl->_parent->invalidate();
    }

    void wnd::req_close() {
        if (_impl->_closed)
            return;
        if (_impl->_backend)
            _impl->_backend->req_close();
        else
            ++_impl->_close_requests;
    }

    void wnd::close() {
        _impl->request_close_now();
    }

    void wnd::set_title(std::string_view title) {
        if (_impl->_closed)
            return;
        runtime::validate_wnd_title(title);
        std::string next(title);
        if (_impl->_backend)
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

    void wnd::bind_tasks(runtime::wnd_tasks hooks, std::function<void(const wnd_event &)> route_event) {
        _impl->_tasks = std::move(hooks);
        _impl->_route_event = std::move(route_event);
    }

    gfx::text_metrics wnd::measure_text(std::string_view utf8, gfx::font_desc font, float scale) const {
        if (_impl->_closed)
            return {};
        return _impl->root()._backend->measure_text(utf8, font, scale);
    }

    elt::szf wnd::client_sz() const {
        if (!_impl->_backend)
            return {static_cast<float>(_impl->_bounds.width()), static_cast<float>(_impl->_bounds.height())};
        return _impl->_backend->client_sz();
    }

    float wnd::scale() const {
        return _impl->scale();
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
        return _impl->_backend ? _impl->_backend->state() : wnd_state::normal;
    }

    wnd_caps wnd::caps() const {
        return _impl->_backend ? _impl->_backend->caps() : wnd_caps{};
    }

    bool wnd::req_minimize() {
        return !_impl->_closed && _impl->_backend && _impl->_backend->minimize();
    }

    bool wnd::req_maximize() {
        return !_impl->_closed && _impl->_backend && _impl->_backend->maximize();
    }

    bool wnd::req_restore() {
        return !_impl->_closed && _impl->_backend && _impl->_backend->restore();
    }

    bool wnd::can_pick_screen_color() const {
        return !_impl->_closed && _impl->_backend && _impl->_backend->can_pick_screen_color();
    }

    bool wnd::pick_screen_color(std::uint64_t request) {
        return !_impl->_closed && _impl->_backend && _impl->_backend->pick_screen_color(request);
    }

    void wnd::cancel_screen_pick() {
        if (!_impl->_closed && _impl->_backend)
            _impl->_backend->cancel_screen_pick();
    }

    void wnd::req_redraw() {
        if (!_impl->_closed)
            _impl->invalidate();
    }

}  // namespace elt::ui

namespace elt {
    struct app::impl {
            // A registration borrows the window and hooks. The weak target identifies this
            // particular instance even if a callback constructs another wnd at the same address.
            struct entry {
                    ui::wnd::impl *_state;
                    const runtime::wnd_tasks *_tasks;
                    core::event_target _lifetime;
                    std::uint64_t _generation;

                    bool live() const noexcept {
                        return !_lifetime.expired() && !_state->_closed &&
                               _generation == _state->_attachment_generation;
                    }
            };

            explicit impl(core::event_queue *events)
                : _owned_queue(events ? nullptr : std::make_unique<core::event_queue>()),
                  _events(events ? *events : *_owned_queue) {}

            const std::thread::id _thread = std::this_thread::get_id();
            std::unique_ptr<core::event_queue> _owned_queue;
            core::event_queue &_events;
            runtime::uiloop_backend *_pump{};
            std::vector<entry> _windows;
            std::vector<entry> _due;
            std::vector<std::unique_ptr<runtime::wnd_backend>> _retired_backends;

            void check_thread() const {
                if (std::this_thread::get_id() != _thread)
                    throw std::logic_error("app must run on its UI thread");
            }

            void clear_retired() {
                const auto retired = std::move(_retired_backends);
                for (const auto &backend : retired)
                    if (backend)
                        backend->check_events();
            }

            bool alive() {
                std::erase_if(_windows, [](const entry &item) {
                    if (item._lifetime.expired())
                        return true;
                    if (item._state->_backend)
                        item._state->_backend->check_events();
                    return item._state->_closed;
                });
                clear_retired();
                return !_windows.empty();
            }

            void collect_tasks(const entry &item, runtime::wait_delay &earliest) {
                if (!item.live())
                    return;
                // An embedded scene may have replayed its last frame while its parent committed.
                if (item._state->_waiting_for_commit && item._state->can_record(*item._tasks)) {
                    item._state->_waiting_for_commit = false;
                    item._state->invalidate();
                }
                if (item._state->_close_requests) {
                    earliest = std::chrono::milliseconds::zero();
                    _due.push_back(item);
                } else if (item._tasks->_next_task) {
                    const auto delay = item._tasks->_next_task();
                    if (delay && (!earliest || *delay < *earliest))
                        earliest = delay;
                    if (delay && delay->count() <= 0)
                        _due.push_back(item);
                }
                for (const auto &link : item._state->_children)
                    if (auto *child = link.get(); child && !(child->_backend && child->_owned))
                        collect_tasks({child, &child->_tasks, link._lifetime, child->_attachment_generation}, earliest);
            }

            runtime::wait_delay next_task() {
                _due.clear();
                runtime::wait_delay earliest;
                for (const auto &item : _windows)
                    collect_tasks(item, earliest);
                return earliest;
            }

            void run_tasks() {
                for (const auto &item : _due) {
                    if (!item.live())
                        continue;
                    if (item._state->_close_requests) {
                        --item._state->_close_requests;
                        item._state->dispatch(ui::event::wnd::close_req{});
                    } else
                        item._tasks->_run_tasks();
                }
                _due.clear();
                clear_retired();
            }

            void flush() {
                // Painting may append or demote windows. Visit only this batch snapshot.
                const auto batch = _windows;
                for (const auto &item : batch) {
                    if (item.live() && item._state->has_frame_work(*item._tasks))
                        item._state->flush_frame(*item._tasks);
                }
                clear_retired();
            }

            bool pending() const {
                return std::any_of(_windows.begin(), _windows.end(), [](const entry &item) {
                    return item.live() && item._state->has_frame_work(*item._tasks);
                });
            }
    };

    void wnd::impl::retire_backend() {
        if (auto owner = _app.lock())
            owner->_retired_backends.push_back(std::move(_backend));
        else
            _backend.reset();
    }

    app::app() : _impl(std::make_shared<impl>(nullptr)) {}

    app::app(core::event_queue &events) : _impl(std::make_shared<impl>(&events)) {}

    app::~app() = default;

    core::event_queue &app::events() noexcept {
        return _impl->_events;
    }

    void app::attach(ui::wnd &window, const runtime::wnd_tasks &tasks) {
        _impl->check_thread();
        auto &state = *window._impl;
        if (!state._backend)
            throw std::logic_error("embedded windows use their parent's loop");
        if (!state._app.expired())
            throw std::logic_error("window already belongs to an app");
        if (static_cast<bool>(tasks._next_task) != static_cast<bool>(tasks._run_tasks))
            throw std::invalid_argument("window needs both task callbacks or neither");
        if (tasks._events && tasks._events != &events())
            throw std::invalid_argument("windows must share the app event queue");
        if (state._closed)
            return;
        const auto lifetime = window.event_target();
        _impl->_windows.push_back({&state, &tasks, lifetime, state._attachment_generation});
        try {
            if (_impl->_pump)
                runtime::attach_window(*_impl->_pump, *state._backend, state._presentation->target());
        } catch (...) {
            _impl->_windows.pop_back();
            throw;
        }
        state._app = _impl;
        state._app_owner = this;
        state._record_pending = true;
    }

    void app::promote(ui::wnd &window) {
        _impl->check_thread();
        auto &state = *window._impl;
        if (state._closed || !state._parent || !state._backend || !state._owned)
            throw std::logic_error("only a live embedded window can become owned");
        if (state._app.lock().get() != _impl.get())
            throw std::logic_error("owned window and owner must belong to the same app");
        _impl->_windows.push_back({&state, &state._tasks, window.event_target(), state._attachment_generation});
        try {
            if (_impl->_pump)
                runtime::attach_window(*_impl->_pump, *state._backend, state._presentation->target());
        } catch (...) {
            _impl->_windows.pop_back();
            throw;
        }
    }

    void app::demote(ui::wnd &window) {
        _impl->check_thread();
        std::erase_if(_impl->_windows, [&](const impl::entry &item) {
            return item._state == window._impl.get();
        });
    }

    int app::run() {
        auto &state = *_impl;
        state.check_thread();
        if (state._pump)
            throw std::logic_error("nested app loop");
        if (!state.alive())
            return 0;
        auto pump = runtime::make_app_loop();
        for (const auto &item : state._windows)
            runtime::attach_window(*pump, *item._state->_backend, item._state->_presentation->target());

        struct detach {
                impl &_state;

                ~detach() {
                    _state._pump = nullptr;
                    _state._due.clear();
                }
        } guard{state};

        state._pump = pump.get();
        const int result = runtime::run_uiloop(*pump, {[&] {
                                                           return state.alive();
                                                       },
                                                       [&] {
                                                           return state.next_task();
                                                       },
                                                       [&] {
                                                           state.run_tasks();
                                                       },
                                                       [&] {
                                                           state.flush();
                                                       },
                                                       [&] {
                                                           return state.pending();
                                                       },
                                                       &state._events});
        state.alive();  // Propagate errors captured by a native window procedure even on WM_QUIT.
        return result;
    }

    int runtime::run_desktop(ui::wnd &window, const wnd_tasks &hooks) {
        auto session = hooks._events ? app(*hooks._events) : app();
        session.attach(window, hooks);
        return session.run();
    }

    int run(wnd &window) {
        return runtime::run_desktop(window, window._impl->_tasks);
    }
}  // namespace elt
