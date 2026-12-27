#include <windows.h>

#include <stdexcept>
#include <string>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        HWND find(std::string_view title) {
            const std::string name(title);
            const auto window = FindWindowA("ElateNativeWindow", name.c_str());
            if (!window)
                throw std::runtime_error("Win32 test window not found");
            return window;
        }
    }  // namespace

    struct dpi_override::state {};

    dpi_override::dpi_override() = default;

    dpi_override::~dpi_override() = default;

    bool dpi_override::active() const noexcept {
        return false;
    }

    void dpi_override::set_dpi(int) {}

    void verify_decor(std::string_view title, ui::wnd_decor decor) {
        const auto window = find(title);
        const auto style = GetWindowLongPtrW(window, GWL_STYLE);
        if (((style & WS_CAPTION) == WS_CAPTION) != (decor == ui::wnd_decor::system))
            throw std::runtime_error("Win32 caption does not match the requested decorations");
        if (decor == ui::wnd_decor::custom) {
            RECT outer{};
            POINT origin{};
            if (!GetWindowRect(window, &outer) || !ClientToScreen(window, &origin) || origin.y != outer.top)
                throw std::runtime_error("Win32 reserved space for a second caption");
        }
    }

    void button(std::string_view title, bool down, int x, int y) {
        if (!PostMessageW(find(title), down ? WM_LBUTTONDOWN : WM_LBUTTONUP, down ? MK_LBUTTON : 0, MAKELPARAM(x, y)))
            throw std::runtime_error("failed to send Win32 test input");
    }

    void key(std::string_view title, core::input::key_code key, bool down, bool repeat) {
        using core::input::key_code;
        const WPARAM vk = key == key_code::tab ? VK_TAB : key == key_code::enter ? VK_RETURN : VK_SPACE;
        const auto scan = MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC);
        const auto flags = 1ul | (scan << 16) | (repeat || !down ? 1ul << 30 : 0) | (!down ? 1ul << 31 : 0);
        if (!PostMessageW(find(title), down ? WM_KEYDOWN : WM_KEYUP, vk, static_cast<LPARAM>(flags)))
            throw std::runtime_error("could not request Win32 key event");
    }

    void damage(std::string_view title) {
        if (!RedrawWindow(find(title), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_NOERASE))
            throw std::runtime_error("could not request Win32 exposure repaint");
    }

    void resize(std::string_view title, int width, int height) {
        const auto window = find(title);
        RECT outer{}, client{};
        if (!GetWindowRect(window, &outer) || !GetClientRect(window, &client) ||
            !SetWindowPos(window, nullptr, 0, 0, width + outer.right - outer.left - client.right,
                          height + outer.bottom - outer.top - client.bottom,
                          SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
            throw std::runtime_error("failed to resize the Win32 test window");
    }

    void close(std::string_view title) {
        // Post the same close message as the system caption.
        if (!PostMessageW(find(title), WM_CLOSE, 0, 0))
            throw std::runtime_error("failed to request native Win32 close");
    }

    bool viewable(std::string_view title) {
        try {
            return IsWindowVisible(find(title)) != FALSE;
        } catch (const std::runtime_error &) {
            return false;
        }
    }

    bool pixel(std::string_view title, int x, int y, gfx::color expected) {
        const auto window = find(title);
        RECT area{};
        GetClientRect(window, &area);
        const auto screen = GetDC(window);
        if (!screen)
            return false;
        const auto dc = CreateCompatibleDC(screen);
        const auto bitmap = dc ? CreateCompatibleBitmap(screen, area.right, area.bottom) : nullptr;
        const auto previous = bitmap ? SelectObject(dc, bitmap) : nullptr;
        COLORREF color = CLR_INVALID;
        if (previous && previous != HGDI_ERROR) {
            SendMessageW(window, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            color = GetPixel(dc, x, y);
            SelectObject(dc, previous);
        }
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        ReleaseDC(window, screen);
        return color == RGB(expected._red, expected._green, expected._blue);
    }

}  // namespace elt::test::desktop
