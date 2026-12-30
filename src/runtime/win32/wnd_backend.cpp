#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "wnd_backend.hpp"

#include <dwmapi.h>
#include <windowsx.h>

#include <atomic>
#include <cmath>
#include <cwchar>
#include <elt/core/event/scope.hpp>
#include <memory>
#include <stdexcept>
#include <utility>

#include "render/win32/gdi.hpp"
#include "win32/native_wnd.hpp"
#include "win32/screen_pick.hpp"
#include "win32/uiloop.hpp"

namespace elt::runtime {
    namespace {
        namespace wnd_ev = elt::ui::event::wnd;
        using namespace ui;

        namespace input = core::input;

        std::optional<input::key_code> key_code(WPARAM vk) {
            using enum input::key_code;
            if (vk >= '0' && vk <= '9')
                return static_cast<input::key_code>(static_cast<int>(digit_0) + vk - '0');
            if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)
                return static_cast<input::key_code>(static_cast<int>(digit_0) + vk - VK_NUMPAD0);
            if (vk >= 'A' && vk <= 'Z')
                return input::ascii_letters[static_cast<std::size_t>(vk - 'A')];
            switch (vk) {
                case VK_TAB:
                    return tab;
                case VK_RETURN:
                    return enter;
                case VK_SPACE:
                    return space;
                case VK_ESCAPE:
                    return escape;
                case VK_LEFT:
                    return left;
                case VK_RIGHT:
                    return right;
                case VK_UP:
                    return up;
                case VK_DOWN:
                    return down;
                case VK_HOME:
                    return home;
                case VK_END:
                    return end;
                case VK_PRIOR:
                    return page_up;
                case VK_NEXT:
                    return page_down;
                case VK_BACK:
                    return backspace;
                case VK_DELETE:
                    return del;
                case VK_OEM_COMMA:
                    return comma;
                case VK_OEM_2:
                    return slash;
                case VK_OEM_PERIOD:
                case VK_DECIMAL:
                    return period;
                case VK_OEM_MINUS:
                case VK_SUBTRACT:
                    return minus;
                case VK_F5:
                    return f5;
                case VK_F12:
                    return f12;
                default:
                    return std::nullopt;
            }
        }

        std::optional<input::key_code> symbol_key_code(WPARAM vk, LPARAM lp) {
            BYTE state[256]{};
            if (!GetKeyboardState(state))
                return std::nullopt;
            const bool ctrl = (state[VK_CONTROL] & 0x80) != 0;
            const bool alt = (state[VK_MENU] & 0x80) != 0;
            if (ctrl && !alt)
                return std::nullopt;
            const UINT scan = static_cast<UINT>((static_cast<unsigned long>(lp) >> 16) & 0xFFu);
            wchar_t chars[4]{};
            constexpr UINT preserve_keyboard_state = 0x4u;
            if (ToUnicode(static_cast<UINT>(vk), scan, state, chars, 4, preserve_keyboard_state) != 1)
                return std::nullopt;
            switch (chars[0]) {
                case L'#':
                    return input::key_code::hash;
                case L'%':
                    return input::key_code::percent;
                case L'(':
                    return input::key_code::paren_left;
                case L')':
                    return input::key_code::paren_right;
                default:
                    return std::nullopt;
            }
        }

        std::optional<input::key_code> resolve_key_code(WPARAM vk, LPARAM lp) {
            if (const auto symbol = symbol_key_code(vk, lp))
                return symbol;
            return key_code(vk);
        }

        bool key_down(int vk) {
            return (GetKeyState(vk) & 0x8000) != 0;
        }

#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
        std::atomic<unsigned> test_dpi{0};

        UINT window_dpi(HWND w) noexcept {
            if (const auto dpi = test_dpi.load(std::memory_order_acquire))
                return dpi;
            wchar_t buffer[16]{};
            const DWORD count = GetEnvironmentVariableW(L"ELATE_TEST_DPI", buffer, 16);
            if (count > 0 && count < 16) {
                wchar_t *end = nullptr;
                const unsigned long value = std::wcstoul(buffer, &end, 10);
                if (end && *end == L'\0' && value > 0 && value <= 960)
                    return static_cast<UINT>(value);
            }
            return GetDpiForWindow(w);
        }
#else
        UINT window_dpi(HWND w) noexcept {
            return GetDpiForWindow(w);
        }
#endif

        class win32_wnd_backend final : public wnd_backend {
            public:
                win32_wnd_backend(wnd_decor decor, elt::szf client_sz, wnd_backend_hooks hooks)
                    : _hooks(std::move(hooks)), _decor(decor) {
                    win32::dpi_scope dpi;
                    _native = std::make_unique<win32::native_wnd>(
                        GetModuleHandleW(nullptr), decor, static_cast<int>(std::lround(client_sz._w)),
                        static_cast<int>(std::lround(client_sz._h)),
                        [this](HWND w, UINT msg, WPARAM wp, LPARAM lp) {
                            return message(w, msg, wp, lp);
                        },
                        [this](HWND, int x, int y) {
                            if (!_ready)
                                return wnd_hit::client;
                            const std::weak_ptr<bool> alive = _alive;
                            const auto hit = _hooks._hit(logical(x, y));
                            if (alive.expired())
                                return wnd_hit::client;
                            return (hit == wnd_hit::drag ? _caps._move : _caps._resize) ? hit : wnd_hit::client;
                        });
                    const auto w = handle();
                    const auto client = win32::native_wnd::client(w);
                    RECT outer{};
                    const auto dpi_value = window_dpi(w);
                    _scale = dpi_value ? dpi_value / 96.0f : 1.0f;
                    if (!GetWindowRect(w, &outer) ||
                        !SetWindowPos(w, nullptr, 0, 0,
                                      static_cast<int>(std::lround(client_sz._w * _scale)) +
                                          (outer.right - outer.left) - client.right,
                                      static_cast<int>(std::lround(client_sz._h * _scale)) +
                                          (outer.bottom - outer.top) - client.bottom,
                                      SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
                        throw std::runtime_error("could not set window client size");
                    refresh(w);
                    _ready = true;
                }

                ~win32_wnd_backend() override {
                    _ready = false;
                    _alive.reset();
                    drop_pick_surface();
                    _native.reset();
                }

                void show() override {
                    if (const auto w = handle())
                        ShowWindow(w, SW_SHOWNORMAL);
                    win32::rethrow_callback_error();
                }

                void req_close() override {
                    if (const auto w = handle()) {
                        if (!PostMessageW(w, WM_CLOSE, 0, 0))
                            throw std::runtime_error("could not queue close");
                    }
                }

                void close() override {
                    const auto w = handle();
                    if (!w || _closing)
                        return;
                    const std::weak_ptr<bool> alive = _alive;
                    _closing = true;
                    cancel_screen_pick();
                    if (alive.expired())
                        return;
                    cancel(w);
                    if (alive.expired())
                        return;
                    if (!DestroyWindow(w)) {
                        if (!alive.expired())
                            _closing = false;
                        win32::rethrow_callback_error();
                        throw std::runtime_error("could not close Win32 window");
                    }
                    win32::rethrow_callback_error();
                }

                void release() override {
                    const auto w = handle();
                    if (!w)
                        return;
                    const std::weak_ptr<bool> alive = _alive;
                    _release = true;
                    _closing = true;
                    cancel_screen_pick();
                    if (alive.expired())
                        return;
                    cancel(w);
                    if (alive.expired())
                        return;
                    if (!DestroyWindow(w)) {
                        win32::rethrow_callback_error();
                        throw std::runtime_error("could not release Win32 window presentation");
                    }
                    win32::rethrow_callback_error();
                }

                void set_owner(wnd_backend *owner) override {
                    auto *native_owner = dynamic_cast<win32_wnd_backend *>(owner);
                    _native->set_owner(native_owner ? native_owner->handle() : nullptr);
                }

                void title(std::string_view title) override {
                    const auto w = handle();
                    if (!w)
                        return;
                    const auto count = static_cast<int>(title.size());
                    const int length =
                        count ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(), count, nullptr, 0) : 0;
                    if (count && length <= 0)
                        throw std::runtime_error("could not convert window title");
                    std::wstring utf16(static_cast<std::size_t>(length), L'\0');
                    if (length)
                        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, title.data(), count, utf16.data(), length);
                    if (!SetWindowTextW(w, utf16.c_str()))
                        throw std::runtime_error("could not update window title");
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
                    return action(_caps._minimize, SW_MINIMIZE);
                }

                bool maximize() override {
                    return action(_caps._maximize, SW_MAXIMIZE);
                }

                bool restore() override {
                    return action(_state != wnd_state::normal, SW_RESTORE);
                }

                bool can_pick_screen_color() const override {
                    return handle() && !_closing;
                }

                bool pick_screen_color(std::uint64_t request) override {
                    const auto w = handle();
                    if (!w || _closing || _pick_surface || _buttons || GetCapture() || GetForegroundWindow() != w ||
                        GetFocus() != w)
                        return false;
                    _pick_request = request;
                    _pick_surface = win32::make_pick_surface(w);
                    return _pick_surface != nullptr;
                }

                void cancel_screen_pick() override {
                    if (drop_pick_surface())
                        _hooks._event(
                            wnd_ev::screen_pick{wnd_ev::pick_status::cancelled, 0, std::exchange(_pick_request, 0)});
                }

                std::optional<elt::rect> surface() const override {
                    const auto w = handle();
                    if (!w || _closing || !IsWindowVisible(w) || IsIconic(w))
                        return std::nullopt;
                    const auto area = win32::native_wnd::client(w);
                    if (area.right <= 0 || area.bottom <= 0)
                        return std::nullopt;
                    return elt::rect{0, 0, area.right, area.bottom};
                }

                void present() override {
                    if (const auto w = handle(); w && !_closing) {
                        InvalidateRect(w, nullptr, FALSE);
                        UpdateWindow(w);
                        win32::rethrow_callback_error();
                    }
                }

                gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) const override {
                    return render::gdi::measure_text(utf8, font, scale);
                }

                void check_events() const override {
                    check();
                }

            private:
                bool drop_pick_surface() noexcept {
                    const auto surface = std::exchange(_pick_surface, nullptr);
                    if (!surface)
                        return false;
                    if (GetCapture() == surface)
                        ReleaseCapture();
                    DestroyWindow(surface);
                    return true;
                }

                void finish_screen_pick(int x, int y) {
                    const auto request = _pick_request;
                    if (!drop_pick_surface())
                        return;
                    _pick_request = 0;
                    COLORREF color = CLR_INVALID;
                    // Both the input event and the screen DC use physical coordinates in the
                    // per-monitor-aware UI loop; virtual desktop origins may be negative.
                    if (MonitorFromPoint({x, y}, MONITOR_DEFAULTTONULL) && SUCCEEDED(DwmFlush())) {
                        if (const auto dc = GetDC(nullptr)) {
                            color = GetPixel(dc, x, y);
                            ReleaseDC(nullptr, dc);
                        }
                    }
                    if (color == CLR_INVALID) {
                        _hooks._event(wnd_ev::screen_pick{wnd_ev::pick_status::unavailable, 0, request});
                        return;
                    }
                    const auto rgb = (std::uint32_t(GetRValue(color)) << 16) | (std::uint32_t(GetGValue(color)) << 8) |
                                     std::uint32_t(GetBValue(color));
                    _hooks._event(wnd_ev::screen_pick{wnd_ev::pick_status::selected, rgb, request});
                }

                HWND handle() const noexcept {
                    return _native ? _native->handle() : nullptr;
                }

                void check() const {
                    win32::rethrow_callback_error();
                }

                bool action(bool allowed, int command) {
                    const auto w = handle();
                    if (!allowed || !w || _closing)
                        return false;
                    ShowWindow(w, command);
                    win32::rethrow_callback_error();
                    return true;
                }

                elt::ptf logical(int x, int y) const noexcept {
                    return {x / _scale, y / _scale};
                }

                void refresh(HWND w, bool size_minimized = false) {
                    const bool minimized = size_minimized || IsIconic(w) != FALSE;
                    const wnd_state next_state = minimized     ? wnd_state::minimized
                                                 : IsZoomed(w) ? wnd_state::maximized
                                                               : wnd_state::normal;
                    float next_scale = _scale;
                    elt::szf next_sz = _size;
                    if (!minimized) {
                        const auto pixels = win32::native_wnd::client(w);
                        const auto dpi = window_dpi(w);
                        next_scale = dpi ? dpi / 96.0f : 1.0f;
                        next_sz = {pixels.right / next_scale, pixels.bottom / next_scale};
                    }
                    const auto style = GetWindowLongPtrW(w, GWL_STYLE);
                    const wnd_caps next_caps{(style & WS_MINIMIZEBOX) != 0, (style & WS_MAXIMIZEBOX) != 0,
                                             _decor != wnd_decor::none, (style & WS_THICKFRAME) != 0};
                    const bool metrics_changed = next_sz != _size || next_scale != _scale;
                    const bool state_changed = next_state != _state || next_caps != _caps;
                    _size = next_sz;
                    _scale = next_scale;
                    _state = next_state;
                    _caps = next_caps;
                    if (!_ready)
                        return;
                    const std::weak_ptr<bool> alive = _alive;
                    if (metrics_changed) {
                        _hooks._event(wnd_ev::metrics_changed{});
                        if (alive.expired())
                            return;
                    }
                    if (handle() && state_changed)
                        _hooks._event(wnd_ev::state_changed{});
                }

                void cancel(HWND w) {
                    if (!_buttons)
                        return;
                    const std::weak_ptr<bool> alive = _alive;
                    const auto buttons = std::exchange(_buttons, 0u);
                    const auto pos = _last_pos;
                    if (GetCapture() == w) {
                        ReleaseCapture();
                        if (alive.expired())
                            return;
                    }
                    for (auto btn : {wnd_ev::btn::left, wnd_ev::btn::middle, wnd_ev::btn::right}) {
                        if (buttons & mask(btn)) {
                            _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::cancel, pos, btn});
                            if (alive.expired())
                                return;
                        }
                    }
                }

                static unsigned mask(wnd_ev::btn btn) {
                    return 1u << static_cast<unsigned>(btn);
                }

                void pointer(HWND w, UINT msg, LPARAM lp) {
                    _last_pos = logical(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
                    if (msg == WM_MOUSEMOVE) {
                        _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::move, _last_pos, wnd_ev::btn::none});
                        return;
                    }
                    const auto btn = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP   ? wnd_ev::btn::left
                                     : msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP ? wnd_ev::btn::middle
                                                                                    : wnd_ev::btn::right;
                    const bool down = msg == WM_LBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_RBUTTONDOWN;
                    const auto bit = mask(btn);
                    const std::weak_ptr<bool> alive = _alive;
                    const auto pos = _last_pos;
                    if (down) {
                        if (_buttons & bit)
                            return;
                        bool captured = GetCapture() == w;
                        if (!_buttons) {
                            SetCapture(w);
                            if (alive.expired())
                                return;
                            captured = GetCapture() == w;
                        }
                        _buttons |= bit;
                        _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::down, pos, btn});
                        if (alive.expired())
                            return;
                        if (captured && _buttons && GetCapture() != w)
                            cancel(w);
                    } else if (_buttons & bit) {
                        _buttons &= ~bit;
                        if (!_buttons && GetCapture() == w) {
                            ReleaseCapture();
                            if (alive.expired())
                                return;
                        }
                        _hooks._event(wnd_ev::ptr{wnd_ev::ptr_phase::up, pos, btn});
                    }
                }

                std::optional<LRESULT> message(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
                    if (!_ready)
                        return std::nullopt;
                    const std::weak_ptr<bool> alive = _alive;
                    if (msg == WM_NCDESTROY) {
                        _closing = true;
                        cancel_screen_pick();
                        if (alive.expired())
                            return 0;
                        cancel(w);
                        if (alive.expired())
                            return 0;
                        if (!_release)
                            _hooks._event(wnd_ev::closed{});
                        return 0;
                    }
                    if (_closing)
                        return std::nullopt;
                    if (_pick_surface) {
                        if (msg == win32::pick_commit) {
                            if (GetCapture() == _pick_surface && GetWindowLongPtrW(_pick_surface, 0) == WM_LBUTTONDOWN)
                                finish_screen_pick(static_cast<int>(wp), static_cast<int>(lp));
                            else
                                cancel_screen_pick();
                            return 0;
                        }
                        if (msg == win32::pick_cancel || msg == WM_CANCELMODE || msg == WM_DISPLAYCHANGE ||
                            msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp)) {
                            cancel_screen_pick();
                            if (alive.expired() || _closing)
                                return std::nullopt;
                        }
                        if (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) {
                            if (msg == WM_KEYDOWN && wp == VK_ESCAPE)
                                cancel_screen_pick();
                            return 0;
                        }
                    }
                    switch (msg) {
                        case WM_CLOSE:
                            _hooks._event(wnd_ev::close_req{});
                            return 0;
                        case WM_SIZE:
                            refresh(w, wp == SIZE_MINIMIZED);
                            return std::nullopt;
                        case WM_STYLECHANGED:
                        case WM_DPICHANGED:
                            refresh(w);
                            return std::nullopt;
#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
                        case win32::test_dpi_changed: {
                            RECT rect{};
                            if (GetWindowRect(w, &rect))
                                SendMessageW(w, WM_DPICHANGED, wp, reinterpret_cast<LPARAM>(&rect));
                            return 0;
                        }
#endif
                        case WM_SETFOCUS:
                            _hooks._event(wnd_ev::focus{true});
                            return std::nullopt;
                        case WM_KILLFOCUS:
                            cancel(w);
                            if (alive.expired() || _closing)
                                return std::nullopt;
                            if (handle())
                                _hooks._event(wnd_ev::focus{false});
                            return std::nullopt;
                        case WM_CANCELMODE:
                        case WM_CAPTURECHANGED:
                            cancel(w);
                            return std::nullopt;
                        case WM_MOUSEWHEEL: {
                            POINT pos{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                            if (ScreenToClient(w, &pos))
                                _hooks._event(
                                    wnd_ev::wheel{logical(pos.x, pos.y),
                                                  static_cast<float>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA});
                            return 0;
                        }
                        case WM_MOUSELEAVE:
                            _tracking_pointer = false;
                            _hooks._event(wnd_ev::ptr_leave{});
                            return 0;
                        case WM_MOUSEMOVE:
                            if (!_tracking_pointer) {
                                TRACKMOUSEEVENT tracking{sizeof(TRACKMOUSEEVENT), TME_LEAVE, w, 0};
                                _tracking_pointer = TrackMouseEvent(&tracking) != 0;
                            }
                            pointer(w, msg, lp);
                            return 0;
                        case WM_LBUTTONDOWN:
                        case WM_MBUTTONDOWN:
                        case WM_RBUTTONDOWN:
                        case WM_LBUTTONUP:
                        case WM_MBUTTONUP:
                        case WM_RBUTTONUP:
                            pointer(w, msg, lp);
                            return 0;
                        case WM_KEYDOWN:
                        case WM_KEYUP:
                            if (const auto key = resolve_key_code(wp, lp)) {
                                const bool down = msg == WM_KEYDOWN;
                                _hooks._event(
                                    wnd_ev::key{{*key,
                                                 down ? input::key_phase::down : input::key_phase::up,
                                                 {key_down(VK_SHIFT), key_down(VK_CONTROL), key_down(VK_MENU),
                                                  key_down(VK_LWIN) || key_down(VK_RWIN)},
                                                 down && (static_cast<unsigned long>(lp) & (1ul << 30)) != 0}});
                                return 0;
                            }
                            return std::nullopt;
                        case WM_ERASEBKGND:
                            return 1;
                        case WM_PAINT: {
                            const auto area = win32::native_wnd::client(w);
                            render::gdi::paint_window(w, area.right, area.bottom, [&](HDC dc) {
                                render::gdi::painter painter(dc);
                                _hooks._replay(painter, {0, 0, area.right, area.bottom});
                            });
                            return 0;
                        }
                        case WM_PRINTCLIENT: {
                            const auto area = win32::native_wnd::client(w);
                            render::gdi::painter painter(reinterpret_cast<HDC>(wp));
                            _hooks._replay(painter, {0, 0, area.right, area.bottom});
                            return 0;
                        }
                        default:
                            return std::nullopt;
                    }
                }

                wnd_backend_hooks _hooks;
                wnd_decor _decor;
                elt::szf _size{};
                wnd_caps _caps{};
                wnd_state _state{wnd_state::normal};
                float _scale{1};
                bool _ready{}, _closing{};
                bool _release{};
                elt::ptf _last_pos{};
                unsigned _buttons{};
                bool _tracking_pointer{};
                std::uint64_t _pick_request{};
                HWND _pick_surface{};
                std::shared_ptr<bool> _alive = std::make_shared<bool>(true);
                std::unique_ptr<win32::native_wnd> _native;
        };

    }  // namespace

    std::unique_ptr<uiloop_backend> make_app_loop() {
        return std::make_unique<win32::uiloop>();
    }

    void attach_window(uiloop_backend &, wnd_backend &, core::event_target) {
        // PeekMessageW(nullptr) already covers every HWND on this UI thread.
    }

    std::unique_ptr<wnd_backend> make_wnd_backend(ui::wnd_decor decor, elt::szf client_sz, wnd_backend_hooks hooks) {
        return std::make_unique<win32_wnd_backend>(decor, client_sz, std::move(hooks));
    }

#ifdef ELATE_ENABLE_WIN32_TEST_DPI_HOOK
    namespace win32 {
        unsigned test_dpi_override() noexcept {
            return test_dpi.load(std::memory_order_acquire);
        }

        void set_test_dpi_override(unsigned dpi) noexcept {
            test_dpi.store(dpi, std::memory_order_release);
        }
    }  // namespace win32
#endif
}  // namespace elt::runtime
