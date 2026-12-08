#include "wnd_backend.hpp"

#include <X11/XKBlib.h>
#include <X11/keysym.h>

#include <algorithm>
#include <bitset>
#include <cmath>
#include <utility>

#include "render/x11/painter.hpp"
#include "x11/native_wnd.hpp"
#include "x11/uiloop.hpp"

namespace elt::runtime {
    namespace {
        namespace wnd_ev = elt::ui::event::wnd;
        using namespace ui;

        namespace input = core::input;

        constexpr int max_x11_extent = 32767;

        int clamp_x11_dim(double value) noexcept {
            if (!std::isfinite(value))
                return 1;
            return static_cast<int>(std::clamp(std::round(value), 1.0, static_cast<double>(max_x11_extent)));
        }

        std::optional<input::key_code> key_code(KeySym symbol) {
            using enum input::key_code;
            if (symbol >= XK_0 && symbol <= XK_9)
                return static_cast<input::key_code>(static_cast<int>(digit_0) + symbol - XK_0);
            if (symbol >= XK_KP_0 && symbol <= XK_KP_9)
                return static_cast<input::key_code>(static_cast<int>(digit_0) + symbol - XK_KP_0);
            switch (symbol) {
                case XK_Tab:
                case XK_ISO_Left_Tab:
                    return tab;
                case XK_Return:
                case XK_KP_Enter:
                    return enter;
                case XK_space:
                case XK_KP_Space:
                    return space;
                case XK_Escape:
                    return escape;
                case XK_Left:
                case XK_KP_Left:
                    return left;
                case XK_Right:
                case XK_KP_Right:
                    return right;
                case XK_Up:
                case XK_KP_Up:
                    return up;
                case XK_Down:
                case XK_KP_Down:
                    return down;
                case XK_Home:
                case XK_KP_Home:
                    return home;
                case XK_End:
                case XK_KP_End:
                    return end;
                case XK_Page_Up:
                case XK_KP_Page_Up:
                    return page_up;
                case XK_Page_Down:
                case XK_KP_Page_Down:
                    return page_down;
                case XK_BackSpace:
                    return backspace;
                case XK_Delete:
                case XK_KP_Delete:
                    return del;
                case XK_F5:
                    return f5;
                case XK_c:
                case XK_C:
                    return c;
                case XK_F12:
                    return f12;
                default:
                    return std::nullopt;
            }
        }

        class x11_wnd_backend final : public wnd_backend {
            public:
                x11_wnd_backend(wnd_decor decor, elt::szf client_sz, wnd_backend_hooks hooks)
                    : _hooks(std::move(hooks)),
                      _decor(decor),
                      _phys_w(clamp_x11_dim(client_sz._w)),
                      _phys_h(clamp_x11_dim(client_sz._h)),
                      _size{static_cast<float>(_phys_w), static_cast<float>(_phys_h)},
                      _native(decor, _phys_w, _phys_h) {
                    _scale = _native.query_scale();
                    const int scaled_w = clamp_x11_dim(static_cast<double>(client_sz._w) * _scale);
                    const int scaled_h = clamp_x11_dim(static_cast<double>(client_sz._h) * _scale);
                    if (scaled_w != _phys_w || scaled_h != _phys_h) {
                        _phys_w = scaled_w;
                        _phys_h = scaled_h;
                        _native.resize(_phys_w, _phys_h);
                    }
                    _size = {static_cast<float>(_phys_w) / _scale, static_cast<float>(_phys_h) / _scale};
                    Bool supported = False;
                    _detectable_repeat = XkbSetDetectableAutoRepeat(_native.display(), True, &supported) && supported;
                }

                void show() override {
                    if (_native.alive())
                        _native.show();
                }

                void req_close() override {
                    if (_native.alive())
                        _native.req_close();
                }

                void close() override {
                    if (!_native.alive() || _closing)
                        return;
                    _closing = true;
                    cancel();
                    _painter.reset();
                    _native.close();
                    _hooks._event(wnd_ev::closed{});
                }

                void title(std::string_view title) override {
                    if (_native.alive())
                        _native.set_title(title);
                }

                elt::szf client_sz() const override {
                    return _size;
                }

                float scale() const override {
                    return _scale;
                }

                wnd_state state() const override {
                    return _state;
                }

                wnd_caps caps() const override {
                    return _caps;
                }

                bool minimize() override {
                    return _native.alive() && _caps._minimize && _native.minimize();
                }

                bool maximize() override {
                    return _native.alive() && _caps._maximize && _native.maximize(true);
                }

                bool restore() override {
                    if (!_native.alive())
                        return false;
                    if (_state == wnd_state::minimized)
                        return _native.restore_minimized();
                    return _state == wnd_state::maximized && _native.maximize(false);
                }

                std::optional<elt::rect> surface() const override {
                    if (!_native.alive() || !_native.mapped() || _closing || _phys_w <= 0 || _phys_h <= 0)
                        return std::nullopt;
                    return elt::rect{0, 0, _phys_w, _phys_h};
                }

                void present() override {
                    const auto area = surface();
                    if (!area)
                        return;
                    if (!_painter)
                        _painter = std::make_unique<render::x11::painter>(_native.display(), _native.handle());
                    _painter->paint(area->width(), area->height(), [&](gfx::painter &painter) {
                        _hooks._replay(painter, *area);
                    });
                }

                gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) const override {
                    if (!_native.alive() || _closing)
                        return {};
                    if (!_painter)
                        _painter = std::make_unique<render::x11::painter>(_native.display(), _native.handle());
                    return _painter->measure_text(utf8, font, scale);
                }

                std::unique_ptr<uiloop_backend> make_uiloop() override {
                    return std::make_unique<x11::uiloop>(_native.display(), [this](const XEvent &event) {
                        _native.dispatch(event, [this](const XEvent &routed) {
                            dispatch(routed);
                        });
                        return _native.alive();
                    });
                }

            private:
                elt::ptf logical(int x, int y) const noexcept {
                    return {static_cast<float>(x) / _scale, static_cast<float>(y) / _scale};
                }

                void refresh() {
                    const auto cap = _native.capabilities();
                    const auto state = _native.minimized()   ? wnd_state::minimized
                                       : _native.maximized() ? wnd_state::maximized
                                                             : wnd_state::normal;
                    if (cap == _caps && state == _state)
                        return;
                    _caps = cap;
                    _state = state;
                    _hooks._event(wnd_ev::state_changed{});
                }

                static unsigned mask(wnd_ev::btn btn) {
                    return 1u << static_cast<unsigned>(btn);
                }

                void cancel() {
                    const auto buttons = std::exchange(_buttons, 0u);
                    for (auto btn : {wnd_ev::btn::left, wnd_ev::btn::middle, wnd_ev::btn::right})
                        if (buttons & mask(btn))
                            _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::cancel, _last_pos, btn});
                }

                void button(const XButtonEvent &event, bool down) {
                    _last_pos = logical(event.x, event.y);
                    if (event.button == Button4 || event.button == Button5) {
                        if (down)
                            _hooks._event(wnd_ev::wheel{_last_pos, event.button == Button4 ? 1.0f : -1.0f});
                        return;
                    }
                    const auto btn = event.button == Button1   ? wnd_ev::btn::left
                                     : event.button == Button2 ? wnd_ev::btn::middle
                                     : event.button == Button3 ? wnd_ev::btn::right
                                                               : wnd_ev::btn::none;
                    if (btn == wnd_ev::btn::none)
                        return;
                    const auto bit = mask(btn);
                    if (down) {
                        if (_buttons & bit)
                            return;
                        if (!_buttons && btn == wnd_ev::btn::left && _decor == wnd_decor::custom) {
                            const auto hit = _hooks._hit(_last_pos);
                            const bool allowed =
                                hit == wnd_hit::drag ? _caps._move : hit != wnd_hit::client && _caps._resize;
                            if (allowed && _native.begin_interaction(hit, event))
                                return;
                        }
                        // X11 delivers release outside the window through its implicit button grab.
                        _buttons |= bit;
                        _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::down, _last_pos, btn});
                    } else if (_buttons & bit) {
                        _buttons &= ~bit;
                        _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::up, _last_pos, btn});
                    }
                }

                void keyboard(const XKeyEvent &event, bool down) {
                    if (event.keycode >= _keys.size())
                        return;
                    const auto display = _native.display();
                    if (!down && !_detectable_repeat && XPending(display)) {
                        // Old X servers synthesize a release immediately before a repeat press.
                        XEvent next{};
                        XPeekEvent(display, &next);
                        if (next.type == KeyPress && next.xkey.window == event.window &&
                            next.xkey.keycode == event.keycode && next.xkey.time == event.time)
                            return;
                    }

                    const bool repeated = down && _keys.test(event.keycode);
                    _keys.set(event.keycode, down);
                    KeySym symbol{};
                    unsigned consumed{};
                    if (!XkbLookupKeySym(display, static_cast<KeyCode>(event.keycode), event.state, &consumed,
                                         &symbol)) {
                        auto copy = event;
                        symbol = XLookupKeysym(&copy, 0);
                    }
                    const auto key = key_code(symbol);
                    if (!key)
                        return;
                    _hooks._event(wnd_ev::key{{*key,
                                               down ? input::key_phase::down : input::key_phase::up,
                                               {(event.state & ShiftMask) != 0, (event.state & ControlMask) != 0,
                                                (event.state & Mod1Mask) != 0, (event.state & Mod4Mask) != 0},
                                               repeated}});
                }

                void dispatch(const XEvent &event) {
                    if (_native.is_dpi_changed(event)) {
                        const float next_scale = _native.query_scale();
                        if (next_scale != _scale) {
                            _scale = next_scale;
                            _size = {static_cast<float>(_phys_w) / _scale, static_cast<float>(_phys_h) / _scale};
                            _hooks._event(wnd_ev::metrics_changed{});
                            if (_native.alive() && !_closing)
                                _hooks._damage();
                        }
                        return;
                    }
                    if (event.type == DestroyNotify) {
                        _closing = true;
                        cancel();
                        _painter.reset();
                        _hooks._event(wnd_ev::closed{});
                        return;
                    }
                    if (_native.is_close_req(event)) {
                        _hooks._event(wnd_ev::close_req{});
                        return;
                    }
                    if (_native.window_state_changed(event))
                        refresh();
                    if (!_native.alive())
                        return;
                    switch (event.type) {
                        case MapNotify:
                            _hooks._damage();
                            break;
                        case Expose:
                            if (event.xexpose.count == 0)
                                _hooks._damage();
                            break;
                        case ConfigureNotify: {
                            if (event.xconfigure.width != _phys_w || event.xconfigure.height != _phys_h) {
                                _phys_w = event.xconfigure.width;
                                _phys_h = event.xconfigure.height;
                                const elt::szf next{static_cast<float>(_phys_w) / _scale,
                                                    static_cast<float>(_phys_h) / _scale};
                                if (next != _size) {
                                    _size = next;
                                    _hooks._event(wnd_ev::metrics_changed{});
                                }
                            }
                            break;
                        }
                        case FocusIn:
                            if (event.xfocus.mode == NotifyNormal)
                                _hooks._event(wnd_ev::focus{true});
                            break;
                        case FocusOut:
                            if (event.xfocus.mode == NotifyNormal || event.xfocus.mode == NotifyWhileGrabbed) {
                                _keys.reset();
                                cancel();
                                if (_native.alive())
                                    _hooks._event(wnd_ev::focus{false});
                            }
                            break;
                        case UnmapNotify:
                            _keys.reset();
                            cancel();
                            break;
                        case KeyPress:
                            keyboard(event.xkey, true);
                            break;
                        case KeyRelease:
                            keyboard(event.xkey, false);
                            break;
                        case ButtonPress:
                            button(event.xbutton, true);
                            break;
                        case ButtonRelease:
                            button(event.xbutton, false);
                            break;
                        case MotionNotify:
                            _last_pos = logical(event.xmotion.x, event.xmotion.y);
                            _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::move, _last_pos, wnd_ev::btn::none});
                            break;
                        default:
                            break;
                    }
                }

                wnd_backend_hooks _hooks;
                wnd_decor _decor;
                int _phys_w{}, _phys_h{};
                elt::szf _size;
                float _scale{1.0f};
                wnd_caps _caps{};
                wnd_state _state{wnd_state::normal};
                bool _closing{}, _detectable_repeat{};
                std::bitset<256> _keys;
                elt::ptf _last_pos{};
                unsigned _buttons{};
                x11::native_wnd _native;
                mutable std::unique_ptr<render::x11::painter> _painter;
        };

    }  // namespace

    std::unique_ptr<wnd_backend> make_wnd_backend(ui::wnd_decor decor, elt::szf client_sz, wnd_backend_hooks hooks) {
        return std::make_unique<x11_wnd_backend>(decor, client_sz, std::move(hooks));
    }
}  // namespace elt::runtime
