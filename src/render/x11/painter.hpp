#pragma once

#include <X11/Xlib.h>

#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <functional>
#include <memory>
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
            void fill_gradient(elt::rect, const gfx::gradient &) override;
            void stroke_rect(elt::rect, rgb, int width = 1) override;
            void draw_line(elt::pt, elt::pt, rgb, int width = 1) override;
            void draw_text(elt::rect, std::string_view utf8, rgb, gfx::text_align = gfx::text_align::left,
                           gfx::font_desc = {}) override;
            void push_clip(elt::rect) override;
            void pop_clip() noexcept override;
            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc, float scale) const;
            unsigned long pixel(rgb) const noexcept;

        private:
            void blend_mask(elt::rect, std::span<const unsigned char>, gfx::color, gfx::color) override;
            void composite(elt::rect, rgb, const std::function<void()> &paint = {});
            struct xft_state;

            struct core_font {
                    int _size{};
                    XFontStruct *_font{};
                    bool _owned{};
            };

            void apply_clip() const noexcept;
            bool clipped_out() const noexcept;
            XFontStruct *core_font_for(int size) const;

            Display *_display;
            ::Window _window;
            Visual *_visual;
            unsigned _depth;
            GC _gc = nullptr;
            XFontStruct *_font = nullptr;
            Pixmap _buffer = None;
            int _width = 0, _height = 0;
            std::vector<elt::rect> _clips;
            mutable std::vector<core_font> _core_fonts;
            std::unique_ptr<xft_state> _xft;
    };

}  // namespace elt::render::x11
