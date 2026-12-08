#pragma once

#include <X11/Xlib.h>
#ifdef ELATE_HAS_XFT
#include <X11/Xft/Xft.h>
#endif

#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <string_view>
#include <vector>

namespace elt::render::x11 {

    using rgb = gfx::color;

    class painter final : public gfx::painter {
        public:
            // Basic TrueColor X11 drawing for a window of the display's default visual.
            painter(Display *, ::Window);
            ~painter() override;
            painter(const painter &) = delete;
            painter &operator=(const painter &) = delete;

            void paint(int width, int height, const std::function<void(painter &)> &);
            void fill(elt::rect, rgb) override;
            void stroke_rect(elt::rect, rgb, int width = 1) override;
            void draw_line(elt::pt, elt::pt, rgb, int width = 1) override;
            void draw_text(elt::rect, std::string_view utf8, rgb, gfx::text_align = gfx::text_align::left,
                           gfx::font_desc = {}) override;
            void push_clip(elt::rect) override;
            void pop_clip() noexcept override;
            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc, float scale) const;
            unsigned long pixel(rgb) const noexcept;

        private:
            void apply_clip() const noexcept;
            bool clipped_out() const noexcept;
#ifdef ELATE_HAS_XFT
            struct cached_xft_font {
                    gfx::font_desc _desc;
                    XftFont *_font;
            };

            XftFont *xft_font_for(gfx::font_desc) const;
#endif

            Display *_display;
            ::Window _window;
            Visual *_visual;
            unsigned _depth;
            GC _gc = nullptr;
            XFontStruct *_font = nullptr;
            Pixmap _buffer = None;
            int _width = 0, _height = 0;
            std::vector<elt::rect> _clips;
#ifdef ELATE_HAS_XFT
            Colormap _colormap = None;
            XftDraw *_xft_draw = nullptr;
            mutable std::vector<cached_xft_font> _xft_fonts;
#endif
    };

}  // namespace elt::render::x11
