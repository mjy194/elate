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
            void fill_gradient(elt::rect, const gfx::gradient &) override;
            void stroke_rect(elt::rect, gfx::color, int width = 1) override;
            void draw_line(elt::pt, elt::pt, gfx::color, int width = 1) override;
            void draw_text(elt::rect, std::string_view, gfx::color, gfx::text_align = gfx::text_align::left,
                           gfx::font_desc = {}) override;
            void push_clip(elt::rect) override;
            void pop_clip() noexcept override;

        private:
            void blend_mask(elt::rect, std::span<const unsigned char>, gfx::color, gfx::color) override;

            void composite(elt::rect, gfx::color, const std::function<void(painter &)> &paint = {},
                           std::span<const unsigned char> coverage = {});

            struct clip_state {
                    int _saved;
                    bool _blocked;
            };

            struct cached_font {
                    gfx::font_desc _desc;
                    HFONT _handle;
            };

            HFONT font_for(gfx::font_desc);

            HDC _dc;
            int _saved;
            std::vector<clip_state> _clips;
            std::vector<cached_font> _fonts;
            int _blocked_clips = 0;
    };

    gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale);

    // Run the client's drawing on a temporary back buffer if one is available.
    void paint_buffered(HDC destination, int width, int height, const std::function<void(HDC)> &draw);
    // GDI paint transaction for an already-dispatched WM_PAINT. No message pumping.
    void paint_window(HWND, int width, int height, const std::function<void(HDC)> &draw);
}  // namespace elt::render::gdi
