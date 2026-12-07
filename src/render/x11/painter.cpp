#include "painter.hpp"

#include <bit>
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

    bool painter::clipped_out() const noexcept {
        return !_clips.empty() && _clips.back().empty();
    }

    void painter::apply_clip() const noexcept {
        if (_clips.empty()) {
            XSetClipMask(_display, _gc, None);
            return;
        }
        const auto &top = _clips.back();
        if (top.empty()) {
            XSetClipRectangles(_display, _gc, 0, 0, nullptr, 0, Unsorted);
            return;
        }
        XRectangle clip{static_cast<short>(top._left), static_cast<short>(top._top),
                        static_cast<unsigned short>(top.width()), static_cast<unsigned short>(top.height())};
        XSetClipRectangles(_display, _gc, 0, 0, &clip, 1, Unsorted);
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
        _clips.clear();
        XSetClipMask(_display, _gc, None);
        draw(*this);
        _clips.clear();
        XSetClipMask(_display, _gc, None);
        XCopyArea(_display, _buffer, _window, _gc, 0, 0, width, height, 0, 0);
        XFlush(_display);
    }

    void painter::fill(elt::rect r, rgb rgb) {
        if (clipped_out() || r.empty())
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        XFillRectangle(_display, _buffer, _gc, r._left, r._top, static_cast<unsigned>(r.width()),
                       static_cast<unsigned>(r.height()));
    }

    void painter::stroke_rect(elt::rect r, rgb rgb, int width) {
        if (clipped_out() || width <= 0 || r.empty())
            return;
        if (width >= r.width() - width || width >= r.height() - width) {
            fill(r, rgb);
            return;
        }
        fill({r._left, r._top, r._right, r._top + width}, rgb);
        fill({r._left, r._bottom - width, r._right, r._bottom}, rgb);
        fill({r._left, r._top + width, r._left + width, r._bottom - width}, rgb);
        fill({r._right - width, r._top + width, r._right, r._bottom - width}, rgb);
    }

    void painter::draw_line(elt::pt a, elt::pt b, rgb rgb, int width) {
        if (clipped_out() || width <= 0)
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        XSetLineAttributes(_display, _gc, static_cast<unsigned>(width), LineSolid, CapButt, JoinMiter);
        XDrawLine(_display, _buffer, _gc, a._x, a._y, b._x, b._y);
    }

    void painter::draw_text(elt::rect r, std::string_view ascii, rgb rgb, gfx::text_align align) {
        if (clipped_out() || r.empty() || ascii.empty())
            return;
        elt::rect clip_rect = r;
        if (_width > 0 && _height > 0)
            clip_rect = clip_rect.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            clip_rect = clip_rect.intersect(_clips.back());
        if (clip_rect.empty())
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        const auto count = static_cast<int>(ascii.size());
        const auto text_width = XTextWidth(_font, ascii.data(), count);
        int text_x = r._left;
        if (align == gfx::text_align::center)
            text_x = r._left + (r.width() - text_width) / 2;
        else if (align == gfx::text_align::right)
            text_x = r._right - text_width;
        const auto baseline = r._top + (r.height() + _font->ascent - _font->descent) / 2;
        XRectangle clip{static_cast<short>(clip_rect._left), static_cast<short>(clip_rect._top),
                        static_cast<unsigned short>(clip_rect.width()),
                        static_cast<unsigned short>(clip_rect.height())};
        XSetClipRectangles(_display, _gc, 0, 0, &clip, 1, Unsorted);
        XDrawString(_display, _buffer, _gc, text_x, baseline, ascii.data(), count);
        apply_clip();
    }

    void painter::push_clip(elt::rect area) {
        elt::rect effective = area;
        if (_width > 0 && _height > 0)
            effective = effective.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            effective = _clips.back().intersect(effective);
        _clips.push_back(effective);
        apply_clip();
    }

    void painter::pop_clip() noexcept {
        if (_clips.empty())
            return;
        _clips.pop_back();
        apply_clip();
    }

}  // namespace elt::render::x11
