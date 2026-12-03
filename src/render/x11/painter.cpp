#include <bit>
#include <elt/render/x11.hpp>
#include <stdexcept>

namespace elt::render::x11 {

    painter::painter(Display *display, ::Window window)
        : _display(display),
          _window(window),
          _visual(DefaultVisual(display, DefaultScreen(display))),
          _depth(DefaultDepth(display, DefaultScreen(display))) {
        if (_visual->c_class != TrueColor)
            throw std::runtime_error("Elate requires a TrueColor X11 visual");
        _gc = XCreateGC(_display, _window, 0, nullptr);
        if (!_gc)
            throw std::runtime_error("Could not create the X11 drawing context");
        XSetGraphicsExposures(_display, _gc, False);
        _font = XLoadQueryFont(_display, "fixed");
        if (!_font) {
            XFreeGC(_display, _gc);
            throw std::runtime_error("X11 core font 'fixed' not found");
        }
        XSetFont(_display, _gc, _font->fid);
    }

    painter::~painter() {
        if (_buffer)
            XFreePixmap(_display, _buffer);
        XFreeFont(_display, _font);
        XFreeGC(_display, _gc);
    }

    unsigned long painter::pixel(rgb rgb) const noexcept {
        const auto component = [](unsigned long mask, unsigned char value) {
            const auto shift = std::countr_zero(mask);
            return (((mask >> shift) * value + 127) / 255) << shift;
        };
        return component(_visual->red_mask, rgb._red) | component(_visual->green_mask, rgb._green) |
               component(_visual->blue_mask, rgb._blue);
    }

    void painter::paint(int width, int height, const std::function<void(painter &)> &draw) {
        if (width <= 0 || height <= 0)
            return;
        if (!_buffer || width != _width || height != _height) {
            if (_buffer)
                XFreePixmap(_display, _buffer);
            _buffer = XCreatePixmap(_display, _window, width, height, _depth);
            _width = width;
            _height = height;
        }
        draw(*this);
        XCopyArea(_display, _buffer, _window, _gc, 0, 0, width, height, 0, 0);
        XFlush(_display);
    }

    void painter::fill(fund::rect r, rgb rgb) {
        const auto x = r._left, y = r._top, width = r.width(), height = r.height();
        if (width <= 0 || height <= 0)
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        XFillRectangle(_display, _buffer, _gc, x, y, width, height);
    }

    void painter::text_centered(fund::rect r, std::string_view ascii, rgb rgb) {
        const auto x = r._left, y = r._top, width = r.width(), height = r.height();
        if (width <= 0 || height <= 0 || ascii.empty())
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        const auto count = static_cast<int>(ascii.size());
        const auto center_x = x + (width - XTextWidth(_font, ascii.data(), count)) / 2;
        const auto baseline = y + (height + _font->ascent - _font->descent) / 2;
        XRectangle clip{static_cast<short>(x), static_cast<short>(y), static_cast<unsigned short>(width),
                        static_cast<unsigned short>(height)};
        XSetClipRectangles(_display, _gc, 0, 0, &clip, 1, Unsorted);
        XDrawString(_display, _buffer, _gc, center_x, baseline, ascii.data(), count);
        XSetClipMask(_display, _gc, None);
    }

}  // namespace elt::render::x11
