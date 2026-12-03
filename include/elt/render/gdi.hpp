#pragma once

#include <windows.h>

#include <elt/fund/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>

namespace elt::render::gdi {
    class painter final : public gfx::painter {
        public:
            explicit painter(HDC);
            ~painter() override;
            painter(const painter &) = delete;
            painter &operator=(const painter &) = delete;
            void fill(fund::rect, gfx::color) override;
            void text_centered(fund::rect, std::string_view, gfx::color) override;

        private:
            HDC _dc;
            int _saved;
    };

    // Run the client's drawing on a temporary back buffer if one is available.
    void paint_buffered(HDC destination, int width, int height, const std::function<void(HDC)> &draw);
    // GDI paint transaction for an already-dispatched WM_PAINT. No message pumping.
    void paint_window(HWND, int width, int height, const std::function<void(HDC)> &draw);
}  // namespace elt::render::gdi
