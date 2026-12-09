#pragma once

#include <windowsx.h>

namespace elt::runtime::win32 {
    // Private to the owning UI thread. Pass coordinates as two signed values, never as a pointer.
    inline constexpr UINT pick_commit = WM_APP + 37, pick_cancel = WM_APP + 38;

    inline LRESULT CALLBACK pick_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) noexcept {
        const auto owner = GetWindow(w, GW_OWNER);
        switch (msg) {
            case WM_MOUSEACTIVATE:
                return MA_NOACTIVATE;
            case WM_LBUTTONDOWN:
            case WM_RBUTTONDOWN:
                SetWindowLongPtrW(w, 0, msg);
                SetCapture(w);
                if (GetCapture() != w)
                    SendMessageW(owner, pick_cancel, 0, 0);
                return 0;
            case WM_LBUTTONUP:
            case WM_RBUTTONUP: {
                const auto down = GetWindowLongPtrW(w, 0);
                POINT pos{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                if (msg == WM_LBUTTONUP && down == WM_LBUTTONDOWN && ClientToScreen(w, &pos))
                    SendMessageW(owner, pick_commit, static_cast<WPARAM>(pos.x), static_cast<LPARAM>(pos.y));
                else if (down)
                    SendMessageW(owner, pick_cancel, 0, 0);
                return 0;
            }
            case WM_CANCELMODE:
            case WM_CAPTURECHANGED:
            case WM_DISPLAYCHANGE:
            case WM_DPICHANGED:
                SendMessageW(owner, pick_cancel, 0, 0);
                return 0;
            case WM_SETCURSOR:
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32515)));
                return TRUE;
            default:
                return DefWindowProcW(w, msg, wp, lp);
        }
    }

    inline HWND make_pick_surface(HWND owner) noexcept {
        constexpr auto class_name = L"ElatePixelPickSurface";
        WNDCLASSW klass{};
        klass.hInstance = GetModuleHandleW(nullptr);
        klass.lpfnWndProc = pick_proc;
        klass.lpszClassName = class_name;
        klass.cbWndExtra = sizeof(LONG_PTR);
        klass.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32515));  // IDC_CROSS
        klass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        if (!RegisterClassW(&klass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return nullptr;
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN), height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        // Win32's mouse messages carry signed 16-bit client coordinates.
        if (width < 1 || height < 1 || width > 32767 || height > 32767)
            return nullptr;
        const auto w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, class_name,
                                       L"", WS_POPUP, x, y, width, height, owner, nullptr, klass.hInstance, nullptr);
        if (!w)
            return nullptr;
        // Zero alpha (or WS_EX_TRANSPARENT) would let the click reach another process.
        // The surface is removed and composition synchronized before reading the real pixel.
        if (!SetLayeredWindowAttributes(w, 0, 1, LWA_ALPHA) ||
            !SetWindowPos(w, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW | SWP_NOACTIVATE)) {
            DestroyWindow(w);
            return nullptr;
        }
        return w;
    }
}  // namespace elt::runtime::win32
