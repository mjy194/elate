#include "painter.hpp"

#ifdef ELATE_HAS_XFT
#include <X11/Xft/Xft.h>
#endif

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

namespace elt::render::x11 {

    struct painter::xft_state {
#ifdef ELATE_HAS_XFT
            struct cached_font {
                    gfx::font_desc _desc;
                    XftFont *_font;
            };

            Display *_display;
            Visual *_visual;
            Colormap _colormap;
            XftDraw *_draw = nullptr;
            std::vector<cached_font> _fonts;

            xft_state(Display *display, Visual *visual)
                : _display(display), _visual(visual), _colormap(DefaultColormap(display, DefaultScreen(display))) {}

            ~xft_state() {
                if (_draw)
                    XftDrawDestroy(_draw);
                for (const auto &entry : _fonts)
                    if (entry._font)
                        XftFontClose(_display, entry._font);
            }

            void bind_buffer(Pixmap buffer) {
                if (_draw) {
                    XftDrawDestroy(_draw);
                    _draw = nullptr;
                }
                if (buffer != None)
                    _draw = XftDrawCreate(_display, buffer, _visual, _colormap);
            }

            XftFont *font_for(gfx::font_desc desc) {
                desc._size_dp = std::clamp(desc._size_dp, 1, 4096);
                for (const auto &entry : _fonts)
                    if (entry._desc == desc)
                        return entry._font;
                _fonts.reserve(_fonts.size() + 1);
                std::string spec = "sans-serif:pixelsize=" + std::to_string(desc._size_dp);
                if (desc._weight == gfx::font_weight::bold)
                    spec += ":weight=bold";
                XftFont *loaded = XftFontOpenName(_display, DefaultScreen(_display), spec.c_str());
                if (loaded)
                    _fonts.push_back({desc, loaded});
                return loaded;
            }
#endif
    };

    painter::painter(Display *display, ::Window window)
        : _display(display),
          _window(window),
          _visual(DefaultVisual(display, DefaultScreen(display))),
          _depth(DefaultDepth(display, DefaultScreen(display))) {
        if (_visual->c_class != TrueColor)
            throw std::runtime_error("Elate requires a TrueColor X11 visual");
#ifdef ELATE_HAS_XFT
        _xft = std::make_unique<xft_state>(_display, _visual);
#endif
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
        _xft.reset();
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
#ifdef ELATE_HAS_XFT
            if (_xft)
                _xft->bind_buffer(None);
#endif
            if (_buffer)
                XFreePixmap(_display, _buffer);
            _buffer = XCreatePixmap(_display, _window, width, height, _depth);
#ifdef ELATE_HAS_XFT
            if (_xft)
                _xft->bind_buffer(_buffer);
#endif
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

    void painter::draw_text(elt::rect r, std::string_view utf8, rgb rgb, gfx::text_align align, gfx::font_desc font) {
        if (clipped_out() || r.empty() || utf8.empty())
            return;
        elt::rect clip_rect = r;
        if (_width > 0 && _height > 0)
            clip_rect = clip_rect.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            clip_rect = clip_rect.intersect(_clips.back());
        if (clip_rect.empty())
            return;
        const auto count = static_cast<int>(utf8.size());
        XRectangle clip{static_cast<short>(clip_rect._left), static_cast<short>(clip_rect._top),
                        static_cast<unsigned short>(clip_rect.width()),
                        static_cast<unsigned short>(clip_rect.height())};
#ifdef ELATE_HAS_XFT
        if (_xft && _xft->_draw) {
            if (XftFont *xft = _xft->font_for(font)) {
                XGlyphInfo extents{};
                XftTextExtentsUtf8(_display, xft, reinterpret_cast<const FcChar8 *>(utf8.data()), count, &extents);
                int text_x = r._left;
                if (align == gfx::text_align::center)
                    text_x = r._left + (r.width() - static_cast<int>(extents.xOff)) / 2;
                else if (align == gfx::text_align::right)
                    text_x = r._right - static_cast<int>(extents.xOff);
                const int baseline = r._top + (r.height() + xft->ascent - xft->descent) / 2;
                XRenderColor render_color{static_cast<unsigned short>(rgb._red * 257u),
                                          static_cast<unsigned short>(rgb._green * 257u),
                                          static_cast<unsigned short>(rgb._blue * 257u), 0xffffu};
                XftColor color{};
                if (XftColorAllocValue(_display, _visual, _xft->_colormap, &render_color, &color)) {
                    XftDrawSetClipRectangles(_xft->_draw, 0, 0, &clip, 1);
                    XftDrawStringUtf8(_xft->_draw, &color, xft, text_x, baseline,
                                      reinterpret_cast<const FcChar8 *>(utf8.data()), count);
                    XftDrawSetClip(_xft->_draw, nullptr);
                    XftColorFree(_display, _visual, _xft->_colormap, &color);
                    return;
                }
            }
        }
#else
        static_cast<void>(font);
#endif
        XSetForeground(_display, _gc, pixel(rgb));
        const auto text_width = XTextWidth(_font, utf8.data(), count);
        int text_x = r._left;
        if (align == gfx::text_align::center)
            text_x = r._left + (r.width() - text_width) / 2;
        else if (align == gfx::text_align::right)
            text_x = r._right - text_width;
        const auto baseline = r._top + (r.height() + _font->ascent - _font->descent) / 2;
        XSetClipRectangles(_display, _gc, 0, 0, &clip, 1, Unsorted);
        XDrawString(_display, _buffer, _gc, text_x, baseline, utf8.data(), count);
        apply_clip();
    }

    gfx::text_metrics painter::measure_text(std::string_view utf8, gfx::font_desc font, float scale) const {
        if (utf8.empty())
            return {};
        const double safe_scale = std::isfinite(scale) && scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const auto count = static_cast<int>(utf8.size());
#ifdef ELATE_HAS_XFT
        const double scaled_size = std::round(static_cast<double>(std::max(1, font._size_dp)) * safe_scale);
        const int phys_size = static_cast<int>(std::clamp(scaled_size, 1.0, 4096.0));
        if (_xft) {
            if (XftFont *xft = _xft->font_for({phys_size, font._weight})) {
                XGlyphInfo extents{};
                XftTextExtentsUtf8(_display, xft, reinterpret_cast<const FcChar8 *>(utf8.data()), count, &extents);
                const int phys_w = std::max(0, static_cast<int>(extents.xOff));
                const int phys_h = std::max(1, xft->ascent + xft->descent);
                return {{static_cast<int>(std::ceil(static_cast<double>(phys_w) / safe_scale)),
                         static_cast<int>(std::ceil(static_cast<double>(phys_h) / safe_scale))},
                        static_cast<int>(std::ceil(static_cast<double>(xft->ascent) / safe_scale))};
            }
        }
#else
        static_cast<void>(font);
#endif
        const int phys_w = std::max(0, XTextWidth(_font, utf8.data(), count));
        const int phys_h = std::max(1, _font->ascent + _font->descent);
        return {{static_cast<int>(std::ceil(static_cast<double>(phys_w) / safe_scale)),
                 static_cast<int>(std::ceil(static_cast<double>(phys_h) / safe_scale))},
                static_cast<int>(std::ceil(static_cast<double>(_font->ascent) / safe_scale))};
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
