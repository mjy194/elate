#pragma once

#include <X11/Xlib.h>

#include <elt/fund/geometry.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <string_view>

namespace elt::render::x11 {

    using rgb = gfx::color;

    class painter final : public gfx::painter {
        public:
            // Basic TrueColor X11 drawing for a window of the display's default visual.
            painter(Display *, ::Window);
            ~painter();
            painter(const painter &) = delete;
            painter &operator=(const painter &) = delete;

            void paint(int width, int height, const std::function<void(painter &)> &);
            void fill(fund::rect, rgb) override;
            // X11 core font: sufficient for the ASCII counter, not a Unicode text engine.
            void text_centered(fund::rect, std::string_view ascii, rgb) override;
            unsigned long pixel(rgb) const noexcept;

        private:
            Display *_display;
            ::Window _window;
            Visual *_visual;
            unsigned _depth;
            GC _gc = nullptr;
            XFontStruct *_font = nullptr;
            Pixmap _buffer = None;
            int _width = 0, _height = 0;
    };

}  // namespace elt::render::x11
