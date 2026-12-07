#pragma once

#include <windows.h>

#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <vector>

namespace elt::render::gdi {
    class painter final : public gfx::painter {
        public:
            explicit painter(HDC);
            ~painter() override;
            painter(const painter &) = delete;
            painter &operator=(const painter &) = delete;
            void fill(elt::rect, gfx::color) override;
            void stroke_rect(elt::rect, gfx::color, int width = 1) override;
            void draw_line(elt::pt, elt::pt, gfx::color, int width = 1) override;
            void draw_text(elt::rect, std::string_view, gfx::color, gfx::text_align = gfx::text_align::left) override;
            void push_clip(elt::rect) override;
            void pop_clip() noexcept override;

        private:
            struct clip_state {
                    int _saved;
                    bool _blocked;
            };

            HDC _dc;
            int _saved;
            std::vector<clip_state> _clips;
            int _blocked_clips = 0;
    };

    // Run the client's drawing on a temporary back buffer if one is available.
    void paint_buffered(HDC destination, int width, int height, const std::function<void(HDC)> &draw);
    // GDI paint transaction for an already-dispatched WM_PAINT. No message pumping.
    void paint_window(HWND, int width, int height, const std::function<void(HDC)> &draw);
}  // namespace elt::render::gdi
