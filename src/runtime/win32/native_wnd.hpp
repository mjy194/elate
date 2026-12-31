#pragma once

#include <windows.h>

#include <elt/wnd.hpp>
#include <functional>
#include <memory>
#include <optional>

namespace elt::runtime::win32 {
    using ui::wnd_decor;
    using ui::wnd_hit;

    // Single UI thread. Unhandled messages go to DefWindowProcW.
    class native_wnd {
        public:
            using handler = std::function<std::optional<LRESULT>(HWND, UINT, WPARAM, LPARAM)>;

            using hit_test = std::function<wnd_hit(HWND, int, int)>;
            native_wnd(HINSTANCE module, wnd_decor, int width, int height, handler handler, hit_test hit = {});
            ~native_wnd();
            native_wnd(const native_wnd &) = delete;
            native_wnd &operator=(const native_wnd &) = delete;

            HWND handle() const noexcept {
                return _handle;
            }

            void set_owner(HWND);

            static RECT client(HWND hwnd);

        private:
            static LRESULT CALLBACK procedure(HWND, UINT, WPARAM, LPARAM) noexcept;
            HWND _handle = nullptr;
            HINSTANCE _module;
            handler _handler;
            wnd_decor _decorations;
            hit_test _hit;
            bool _in_size_move{};
            std::shared_ptr<bool> _alive = std::make_shared<bool>(true);
    };

}  // namespace elt::runtime::win32
