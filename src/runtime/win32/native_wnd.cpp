#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#endif
#include <windowsx.h>

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <utility>
#include <win32/native_wnd.hpp>
#include <win32/uiloop.hpp>

namespace elt::runtime::win32 {
    namespace {
        constexpr wchar_t class_name[] = L"ElateNativeWindow";
    }

    RECT native_wnd::client(HWND hwnd) {
        RECT result{};
        GetClientRect(hwnd, &result);
        return result;
    }

    native_wnd::native_wnd(HINSTANCE module, wnd_decor decor, int width, int height, handler handler, hit_test hit)
        : _module(module), _handler(std::move(handler)), _decorations(decor), _hit(std::move(hit)) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = procedure;
        wc.hInstance = _module;
        wc.lpszClassName = class_name;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            throw std::runtime_error("RegisterClassW failed");
        // The custom chrome owns the caption. Keep native resize and window actions,
        // but never create a Win32 caption as well.
        const DWORD style = _decorations == wnd_decor::system   ? WS_OVERLAPPEDWINDOW
                            : _decorations == wnd_decor::custom ? (WS_OVERLAPPEDWINDOW & ~WS_CAPTION)
                                                                : WS_POPUP;
        _handle = CreateWindowExW(0, class_name, L"", style, CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr,
                                  nullptr, _module, this);
        if (!_handle) {
            rethrow_callback_error();
            throw std::runtime_error("CreateWindowExW failed");
        }
        // Creation can add WS_CAPTION to an overlapped window. Remove it before recalculating the client area.
        if (_decorations == wnd_decor::custom &&
            (!SetWindowLongPtrW(_handle, GWL_STYLE, GetWindowLongPtrW(_handle, GWL_STYLE) & ~WS_CAPTION) ||
             !SetWindowPos(_handle, nullptr, 0, 0, 0, 0,
                           SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED))) {
            DestroyWindow(_handle);
            rethrow_callback_error();
            throw std::runtime_error("Could not apply the custom window frame");
        }
        if (has_callback_error()) {
            DestroyWindow(_handle);
            rethrow_callback_error();
        }
    }

    native_wnd::~native_wnd() {
        if (_handle)
            DestroyWindow(_handle);
    }

    void native_wnd::set_owner(HWND owner) {
        if (!_handle || GetWindow(_handle, GW_OWNER) == owner)
            return;
        SetLastError(ERROR_SUCCESS);
        SetWindowLongPtrW(_handle, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
        if (GetWindow(_handle, GW_OWNER) != owner)
            throw std::runtime_error("could not set Win32 owned window owner");
    }

    LRESULT CALLBACK native_wnd::procedure(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept {
        auto *self = reinterpret_cast<native_wnd *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<native_wnd *>(reinterpret_cast<const CREATESTRUCTW *>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        if (!self)
            return DefWindowProcW(hwnd, msg, wp, lp);
        const std::weak_ptr<bool> alive = self->_alive;
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->_handle = nullptr;
            self->_in_size_move = false;
            const auto callback = self->_handler;
            const auto result = DefWindowProcW(hwnd, msg, wp, lp);
            try {
                if (!has_callback_error() && callback)
                    callback(hwnd, msg, wp, lp);
            } catch (...) {
                capture_callback_error(std::current_exception());
            }
            return result;
        }
        if (msg == WM_ENTERSIZEMOVE)
            self->_in_size_move = true;
        else if (msg == WM_EXITSIZEMOVE)
            self->_in_size_move = false;
        if (has_callback_error())
            return DefWindowProcW(hwnd, msg, wp, lp);
        try {
            if (self->_decorations == wnd_decor::custom) {
                if (msg == WM_NCCALCSIZE) {
                    if (IsZoomed(hwnd)) {
                        MONITORINFO info{sizeof(info)};
                        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info))
                            (wp ? reinterpret_cast<NCCALCSIZE_PARAMS *>(lp)->rgrc[0] : *reinterpret_cast<RECT *>(lp)) =
                                info.rcWork;
                    }
                    return 0;
                }
                if (msg == WM_NCHITTEST && self->_hit) {
                    const auto hit_callback = self->_hit;
                    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                    ScreenToClient(hwnd, &p);
                    switch (hit_callback(hwnd, p.x, p.y)) {
                        case wnd_hit::drag:
                            return HTCAPTION;
                        case wnd_hit::left:
                            return HTLEFT;
                        case wnd_hit::right:
                            return HTRIGHT;
                        case wnd_hit::top:
                            return HTTOP;
                        case wnd_hit::bottom:
                            return HTBOTTOM;
                        case wnd_hit::top_left:
                            return HTTOPLEFT;
                        case wnd_hit::top_right:
                            return HTTOPRIGHT;
                        case wnd_hit::bottom_left:
                            return HTBOTTOMLEFT;
                        case wnd_hit::bottom_right:
                            return HTBOTTOMRIGHT;
                        case wnd_hit::client:
                            return HTCLIENT;
                    }
                }
            }
            if (msg == WM_DPICHANGED) {
                const auto &r = *reinterpret_cast<const RECT *>(lp);
                SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                if (alive.expired())
                    return 0;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            if (const auto callback = self->_handler) {
                if (auto result = callback(hwnd, msg, wp, lp))
                    return *result;
                if (alive.expired())
                    return 0;
            }
        } catch (...) {
            capture_callback_error(std::current_exception());
            if (!alive.expired() && self->_in_size_move && msg != WM_CANCELMODE)
                SendMessageW(hwnd, WM_CANCELMODE, 0, 0);
            return msg == WM_CREATE ? -1 : 0;
        }
        return msg == WM_DPICHANGED ? 0 : DefWindowProcW(hwnd, msg, wp, lp);
    }

}  // namespace elt::runtime::win32
