#pragma once

#include <X11/Xlib.h>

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
            // X11 core font: sufficient for the ASCII counter, not a Unicode text engine.
            void draw_text(elt::rect, std::string_view ascii, rgb,
                           gfx::text_align = gfx::text_align::left) override;
            void push_clip(elt::rect) override;
            void pop_clip() override;
            unsigned long pixel(rgb) const noexcept;

        private:
            void apply_clip() const;
            bool clipped_out() const noexcept;

            Display *_display;
            ::Window _window;
            Visual *_visual;
            unsigned _depth;
            GC _gc = nullptr;
            XFontStruct *_font = nullptr;
            Pixmap _buffer = None;
            int _width = 0, _height = 0;
            std::vector<elt::rect> _clips;
    };

}  // namespace elt::render::x11
