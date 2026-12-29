#include "mock_wnd_backend.hpp"

#include <algorithm>
#include <cmath>
#include <list>
#include <stdexcept>
#include <thread>
#include <utility>

namespace elt::test {

    namespace {
        struct mock_env {
                float _default_scale{1.0f};
                bool _fail_next_create{};
                int _total_created{};
                std::vector<mock_wnd_backend *> _live;
                std::function<void()> _on_wait;

                void reset() {
                    _default_scale = 1.0f;
                    _fail_next_create = false;
                    _total_created = 0;
                    _live.clear();
                    _on_wait = {};
                }
        };

        mock_env &env() {
            static mock_env state;
            return state;
        }

        class mock_uiloop final : public runtime::uiloop_backend {
            public:
                struct source {
                        core::event_target _lifetime;
                        mock_wnd_backend *_window{};

                        bool active() const noexcept {
                            return !_lifetime.expired() && _window && !_window->_closed && !_window->_released;
                        }
                };

                void attach(source entry) {
                    _sources.push_back(std::move(entry));
                }

                runtime::pump_result pump(std::size_t budget) override {
                    std::size_t idle = 0;
                    while (budget && idle < _sources.size()) {
                        const auto &entry = _sources.front();
                        if (!entry.active()) {
                            _sources.pop_front();
                            continue;
                        }
                        _sources.splice(_sources.end(), _sources, _sources.begin());
                        if (!entry._window->pump_one()) {
                            ++idle;
                            continue;
                        }
                        idle = 0;
                        --budget;
                    }
                    return {budget == 0, std::nullopt};
                }

                void wait(runtime::wait_delay delay) override {
                    _sources.remove_if([](const source &entry) {
                        return !entry.active();
                    });
                    if (std::exchange(_woken, false))
                        return;
                    for (const auto &entry : _sources)
                        if (entry._window->has_queued_events())
                            return;
                    if (env()._on_wait) {
                        env()._on_wait();
                        return;
                    }
                    if (delay && delay->count() > 0)
                        std::this_thread::sleep_for(std::min(*delay, std::chrono::milliseconds(5)));
                }

                void wake() override {
                    _woken = true;
                }

            private:
                std::list<source> _sources;
                bool _woken{};
        };
    }  // namespace

    mock_wnd_backend::mock_wnd_backend(ui::wnd_decor decor, elt::szf client_sz, runtime::wnd_backend_hooks hooks,
                                       float scale)
        : _decor(decor), _size(client_sz), _scale(scale), _hooks(std::move(hooks)) {
        ++env()._total_created;
        env()._live.push_back(this);
    }

    mock_wnd_backend::~mock_wnd_backend() {
        std::erase(env()._live, this);
    }

    void mock_wnd_backend::show() {
        if (_closed || _released)
            return;
        _shown = true;
        if (_hooks._damage)
            _hooks._damage();
    }

    void mock_wnd_backend::req_close() {
        if (_closed || _released)
            return;
        ++_req_close_count;
        queue_event(ui::event::wnd::close_req{});
    }

    void mock_wnd_backend::close() {
        if (_closed || _released)
            return;
        _closed = true;
        _shown = false;
        if (_hooks._event)
            _hooks._event(ui::event::wnd::closed{});
    }

    void mock_wnd_backend::release() {
        _released = true;
        _shown = false;
    }

    void mock_wnd_backend::set_owner(wnd_backend *owner) {
        _owner = owner;
    }

    void mock_wnd_backend::title(std::string_view text) {
        _title = std::string(text);
    }

    elt::szf mock_wnd_backend::client_sz() const {
        return _size;
    }

    float mock_wnd_backend::scale() const {
        return _scale;
    }

    ui::wnd_state mock_wnd_backend::state() const {
        return _state;
    }

    ui::wnd_caps mock_wnd_backend::caps() const {
        return _caps;
    }

    bool mock_wnd_backend::minimize() {
        if (_closed || _released || !_caps._minimize)
            return false;
        ++_minimize_count;
        _state = ui::wnd_state::minimized;
        if (_hooks._event)
            _hooks._event(ui::event::wnd::state_changed{});
        return true;
    }

    bool mock_wnd_backend::maximize() {
        if (_closed || _released || !_caps._maximize)
            return false;
        ++_maximize_count;
        _state = ui::wnd_state::maximized;
        if (_hooks._event)
            _hooks._event(ui::event::wnd::state_changed{});
        return true;
    }

    bool mock_wnd_backend::restore() {
        if (_closed || _released || _state == ui::wnd_state::normal)
            return false;
        ++_restore_count;
        _state = ui::wnd_state::normal;
        if (_hooks._event)
            _hooks._event(ui::event::wnd::state_changed{});
        return true;
    }

    bool mock_wnd_backend::can_pick_screen_color() const {
        return !_closed && !_released;
    }

    bool mock_wnd_backend::pick_screen_color(std::uint64_t request) {
        if (_closed || _released || _picking)
            return false;
        _picking = true;
        _pick_request = request;
        return true;
    }

    void mock_wnd_backend::cancel_screen_pick() {
        if (!_picking)
            return;
        _picking = false;
        const auto req = std::exchange(_pick_request, 0);
        if (_hooks._event)
            _hooks._event(ui::event::wnd::screen_pick{ui::event::wnd::pick_status::cancelled, 0, req});
    }

    std::optional<elt::rect> mock_wnd_backend::surface() const {
        if (!_shown || _closed || _released)
            return std::nullopt;
        const auto end = gfx::window_to_physical({_size._w, _size._h}, _scale);
        if (end._x <= 0 || end._y <= 0)
            return std::nullopt;
        return elt::rect{0, 0, end._x, end._y};
    }

    void mock_wnd_backend::present() {
        const auto area = surface();
        if (!area)
            return;
        ++_present_count;
        _painter.clear();
        if (_hooks._replay)
            _hooks._replay(_painter, *area);
    }

    gfx::text_metrics mock_wnd_backend::measure_text(std::string_view utf8, gfx::font_desc, float scale) const {
        const int width = static_cast<int>(std::lround(static_cast<double>(utf8.size()) * 8.0 * scale));
        const int height = std::max(1, static_cast<int>(std::lround(16.0 * scale)));
        const int ascent = std::max(1, static_cast<int>(std::lround(13.0 * scale)));
        return {{width, height}, ascent};
    }

    void mock_wnd_backend::dispatch_event(const ui::wnd_event &event) {
        if (!_closed && !_released && _hooks._event)
            _hooks._event(event);
    }

    void mock_wnd_backend::queue_event(ui::wnd_event event) {
        _events.push_back(std::move(event));
    }

    bool mock_wnd_backend::pump_one() {
        if (_events.empty())
            return false;
        const auto event = std::move(_events.front());
        _events.pop_front();
        dispatch_event(event);
        return true;
    }

    bool mock_wnd_backend::has_queued_events() const noexcept {
        return !_events.empty();
    }

    ui::wnd_hit mock_wnd_backend::query_hit(elt::ptf pos) const {
        return _hooks._hit ? _hooks._hit(pos) : ui::wnd_hit::client;
    }

    void mock_wnd_backend::set_scale(float scale, bool notify) {
        _scale = scale;
        if (notify && _hooks._event)
            _hooks._event(ui::event::wnd::metrics_changed{});
    }

    void mock_wnd_backend::set_client_sz(elt::szf size, bool notify) {
        _size = size;
        if (notify && _hooks._event)
            _hooks._event(ui::event::wnd::metrics_changed{});
    }

    void mock_wnd_backend::set_caps(ui::wnd_caps caps, bool notify) {
        _caps = caps;
        if (notify && _hooks._event)
            _hooks._event(ui::event::wnd::state_changed{});
    }

    void mock_wnd_backend::set_state(ui::wnd_state state, bool notify) {
        _state = state;
        if (notify && _hooks._event)
            _hooks._event(ui::event::wnd::state_changed{});
    }

    void mock_wnd_backend::trigger_damage() {
        if (_hooks._damage)
            _hooks._damage();
    }

    mock_backend_scope::mock_backend_scope() {
        env().reset();
    }

    mock_backend_scope::~mock_backend_scope() {
        env().reset();
    }

    void mock_backend_scope::set_default_scale(float scale) {
        env()._default_scale = scale;
    }

    void mock_backend_scope::fail_next_create(bool fail) {
        env()._fail_next_create = fail;
    }

    void mock_backend_scope::set_on_wait(std::function<void()> callback) {
        env()._on_wait = std::move(callback);
    }

    const std::vector<mock_wnd_backend *> &mock_backend_scope::live_windows() const {
        return env()._live;
    }

    mock_wnd_backend *mock_backend_scope::last_window() const {
        return env()._live.empty() ? nullptr : env()._live.back();
    }

    int mock_backend_scope::total_created() const {
        return env()._total_created;
    }

}  // namespace elt::test

namespace elt::runtime {

    std::unique_ptr<wnd_backend> make_wnd_backend(ui::wnd_decor decor, elt::szf client_sz, wnd_backend_hooks hooks) {
        if (std::exchange(test::env()._fail_next_create, false))
            throw std::runtime_error("simulated mock backend creation failure");
        return std::make_unique<test::mock_wnd_backend>(decor, client_sz, std::move(hooks),
                                                        test::env()._default_scale);
    }

    std::unique_ptr<uiloop_backend> make_app_loop() {
        return std::make_unique<test::mock_uiloop>();
    }

    void attach_window(uiloop_backend &loop, wnd_backend &window, core::event_target lifetime) {
        if (lifetime.expired())
            return;
        auto &backend = static_cast<test::mock_wnd_backend &>(window);
        static_cast<test::mock_uiloop &>(loop).attach({std::move(lifetime), &backend});
    }

}  // namespace elt::runtime
