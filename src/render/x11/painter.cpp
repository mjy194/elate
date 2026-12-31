#include "painter.hpp"

#include <X11/Xproto.h>
#include <X11/Xutil.h>

#include "../opacity.hpp"
#include "cjk_fallback_cache.hpp"
#include "text_ellipsis.hpp"

#ifdef ELATE_HAS_XFT
#include <X11/Xft/Xft.h>
#include <X11/extensions/Xrender.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <stdexcept>
#include <string>

namespace elt::render::x11 {

    namespace {

        struct pixmap_error_trap {
                Display *_display = nullptr;
                unsigned long _first_serial = 0;
                unsigned long _last_serial = 0;
                bool _failed = false;
                XErrorHandler _previous = nullptr;
        };

        std::mutex &pixmap_trap_mutex() {
            static std::mutex mutex;
            return mutex;
        }

        pixmap_error_trap &active_pixmap_trap() {
            static pixmap_error_trap trap;
            return trap;
        }

        int handle_pixmap_create_error(Display *display, XErrorEvent *error) {
            auto &trap = active_pixmap_trap();
            if (display == trap._display && error->request_code == X_CreatePixmap &&
                error->serial >= trap._first_serial &&
                (trap._last_serial == 0 || error->serial < trap._last_serial)) {
                trap._failed = true;
                return 0;
            }
            if (trap._previous)
                return trap._previous(display, error);
            return 0;
        }

        Pixmap create_pixmap_checked(Display *display, ::Window window, int width, int height, unsigned depth) {
            const std::lock_guard<std::mutex> lock(pixmap_trap_mutex());
            auto &trap = active_pixmap_trap();
            trap._display = display;
            trap._first_serial = NextRequest(display);
            trap._last_serial = 0;
            trap._failed = false;
            trap._previous = XSetErrorHandler(handle_pixmap_create_error);

            struct handler_guard {
                    XErrorHandler _previous;

                    ~handler_guard() {
                        XSetErrorHandler(_previous);
                        auto &state = active_pixmap_trap();
                        state._display = nullptr;
                        state._previous = nullptr;
                    }
            } guard{trap._previous};

            const Pixmap created = XCreatePixmap(display, window, static_cast<unsigned>(width),
                                                 static_cast<unsigned>(height), depth);
            trap._last_serial = NextRequest(display);
            XSync(display, False);
            if (created == None || trap._failed)
                return None;
            return created;
        }

    }  // namespace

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
            cjk_fallback_cache<XftFont *, 4> _cjk_fonts;

            xft_state(Display *display, Visual *visual)
                : _display(display), _visual(visual), _colormap(DefaultColormap(display, DefaultScreen(display))) {
                // Register XRender before Xft initializes this Display: XAddExtension prepends
                // hooks (LIFO), so Xft's close-display hook will run first and release cached
                // glyphsets/pictures while XRender is still registered, avoiding a dangling
                // XRenderExtensionInfo entry if a later XOpenDisplay reuses this Display address.
                int event_base = 0;
                int error_base = 0;
                XRenderQueryExtension(_display, &event_base, &error_base);
            }

            ~xft_state() {
                if (_draw)
                    XftDrawDestroy(_draw);
                for (const auto &entry : _fonts)
                    if (entry._font)
                        XftFontClose(_display, entry._font);
                _cjk_fonts.clear([&](XftFont *font) {
                    XftFontClose(_display, font);
                });
            }

            void bind_buffer(Pixmap buffer) {
                if (_draw) {
                    XftDrawDestroy(_draw);
                    _draw = nullptr;
                }
                if (buffer != None)
                    _draw = XftDrawCreate(_display, buffer, _visual, _colormap);
            }

            XftFont *font_for(gfx::font_desc desc, FcChar32 ideograph = 0) {
                const bool cjk = ideograph != 0;
                desc._size_dp = std::clamp(desc._size_dp, 1, 4096);
                const auto open = [&](std::string_view family) {
                    std::string spec(family);
                    spec += ":pixelsize=" + std::to_string(desc._size_dp);
                    switch (desc._weight) {
                        case gfx::font_weight::normal:
                            break;
                        case gfx::font_weight::medium:
                            spec += ":weight=medium";
                            break;
                        case gfx::font_weight::semibold:
                            spec += ":weight=semibold";
                            break;
                        case gfx::font_weight::bold:
                            spec += ":weight=bold";
                            break;
                    }
                    return XftFontOpenName(_display, DefaultScreen(_display), spec.c_str());
                };
                if (!cjk) {
                    for (const auto &entry : _fonts)
                        if (entry._desc == desc)
                            return entry._font;
                    _fonts.reserve(_fonts.size() + 1);
                    std::string_view family = "sans-serif";
                    switch (desc._family) {
                        case gfx::font_family::ui:
                            break;
                        case gfx::font_family::headline:
                            family = "Space Grotesk,sans-serif";
                            break;
                        case gfx::font_family::code:
                            family = "Space Mono,monospace";
                            break;
                        case gfx::font_family::label:
                            family = "Ubuntu,sans-serif";
                            break;
                    }
                    auto *loaded = open(family);
                    _fonts.push_back({desc, loaded});
                    return loaded;
                }
                constexpr std::array<std::string_view, 4> fallbacks{
                    "Noto Sans CJK SC",
                    "Source Han Sans SC",
                    "WenQuanYi Zen Hei",
                    "sans-serif:lang=zh-cn",
                };
                return _cjk_fonts.resolve(
                    desc, static_cast<std::uint32_t>(ideograph),
                    [&](std::size_t index) {
                        return open(fallbacks[index]);
                    },
                    [&](XftFont *font, std::uint32_t codepoint) {
                        return XftCharExists(_display, font, static_cast<FcChar32>(codepoint)) != 0;
                    });
            }

            struct text_run {
                    std::string_view _bytes;
                    XftFont *_font{};
                    int _advance{};
            };

            struct measured_runs {
                    text_run _first;
                    std::vector<text_run> _remaining;
                    int _advance{}, _ascent{}, _descent{};
            };

            // Keep the selected face for Latin and punctuation. A fallback for an
            // ideograph changes only that run, not the metrics of the whole label.
            measured_runs measure_runs(std::string_view text, gfx::font_desc desc) {
                const auto *bytes = reinterpret_cast<const FcChar8 *>(text.data());
                auto *primary = font_for(desc);
                if (!primary)
                    return {};
                measured_runs result;
                const auto append = [&](XftFont *font, std::size_t first, std::size_t length) {
                    if (!length)
                        return;
                    XGlyphInfo extents{};
                    XftTextExtentsUtf8(_display, font, bytes + first, static_cast<int>(length), &extents);
                    const text_run run{text.substr(first, length), font, extents.xOff};
                    if (result._first._bytes.empty())
                        result._first = run;
                    else
                        result._remaining.push_back(run);
                    result._advance += run._advance;
                    result._ascent = std::max(result._ascent, font->ascent);
                    result._descent = std::max(result._descent, font->descent);
                };
                auto *active = primary;
                std::size_t start = 0;
                for (std::size_t i = 0; i < text.size();) {
                    int length = 1;
                    auto *chosen = primary;
                    if ((bytes[i] & 0xf0u) == 0xe0u && i + 2 < text.size() && (bytes[i + 1] & 0xc0u) == 0x80u &&
                        (bytes[i + 2] & 0xc0u) == 0x80u) {
                        // These BMP ideographs are exactly the three-byte UTF-8 range the
                        // existing Xft fallback supports; do not split a code point at a run edge.
                        length = 3;
                        const FcChar32 code =
                            ((bytes[i] & 15u) << 12) | ((bytes[i + 1] & 63u) << 6) | (bytes[i + 2] & 63u);
                        if (code >= 0x3400 && code <= 0x9fff && !XftCharExists(_display, primary, code)) {
                            if (auto *fallback = font_for(desc, code))
                                chosen = fallback;
                        }
                    }
                    if (chosen != active) {
                        append(active, start, i - start);
                        start = i;
                        active = chosen;
                    }
                    i += static_cast<std::size_t>(length);
                }
                append(active, start, text.size() - start);
                return result;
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
        for (const auto &entry : _core_fonts)
            if (entry._owned && entry._font)
                XFreeFont(_display, entry._font);
        if (_buffer)
            XFreePixmap(_display, _buffer);
        XFreeFont(_display, _font);
        XFreeGC(_display, _gc);
    }

    XFontStruct *painter::core_font_for(int size) const {
        const int safe_size = std::clamp(size, 1, 4096);
        for (const auto &entry : _core_fonts)
            if (entry._size == safe_size)
                return entry._font;

        const auto pattern = "-misc-fixed-*-*-*-*-" + std::to_string(safe_size) + "-*-*-*-*-*-*-*";
        auto *font = XLoadQueryFont(_display, pattern.c_str());
        const bool owned = font != nullptr;
        if (!font)
            font = _font;
        _core_fonts.push_back({safe_size, font, owned});
        return font;
    }

    unsigned long painter::pixel(rgb rgb) const noexcept {
        const auto component = [](unsigned long mask, unsigned char value) {
            const auto shift = std::countr_zero(mask);
            return (((mask >> shift) * value + 127) / 255) << shift;
        };
        return component(_visual->red_mask, rgb._red) | component(_visual->green_mask, rgb._green) |
               component(_visual->blue_mask, rgb._blue);
    }

    void painter::fill_gradient(elt::rect box, const gfx::gradient &brush) {
        auto region = box.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            region = region.intersect(_clips.back());
        if (region.empty() || !_buffer)
            return;
        // One clipped scanline is reused, not an X request or allocation per pixel.
        auto *image = XCreateImage(_display, _visual, _depth, ZPixmap, 0, nullptr, region.width(), 1, 32, 0);
        if (!image)
            return;
        image->data = static_cast<char *>(std::calloc(1, static_cast<std::size_t>(image->bytes_per_line)));
        if (image->data) {
            for (int y = region._top; y < region._bottom; ++y) {
                for (int x = region._left; x < region._right; ++x)
                    XPutPixel(image, x - region._left, 0, pixel(brush.pixel_at(box, x, y)));
                XPutImage(_display, _buffer, _gc, image, 0, 0, region._left, y, region.width(), 1);
            }
        }
        XDestroyImage(image);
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
        if (width <= 0 || height <= 0 || width > 0xffff || height > 0xffff)
            return;
        if (!_buffer || width != _width || height != _height) {
#ifdef ELATE_HAS_XFT
            if (_xft)
                _xft->bind_buffer(None);
#endif
            if (_buffer) {
                XFreePixmap(_display, _buffer);
                _buffer = None;
            }
            _width = 0;
            _height = 0;
            _buffer = create_pixmap_checked(_display, _window, width, height, _depth);
            if (_buffer == None)
                return;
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

    void painter::blend_mask(elt::rect box, std::span<const unsigned char> mask, rgb fg, rgb bg) {
        auto region = box.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            region = region.intersect(_clips.back());
        if (region.empty() || !_buffer)
            return;
        if (bg._alpha == 255) {
            gfx::painter::blend_mask(box, mask, fg, bg);
            return;
        }
        // A single bounded readback handles arbitrary existing pixels, also on Xlib-only builds.
        auto *image = XGetImage(_display, _buffer, region._left, region._top, region.width(), region.height(),
                                AllPlanes, ZPixmap);
        if (!image)
            return;
        const auto channel = [](unsigned long pixel, unsigned long mask, unsigned char fg, unsigned alpha) {
            const auto shift = std::countr_zero(mask);
            const auto maximum = mask >> shift;
            const auto value = (pixel & mask) >> shift;
            const auto target = (maximum * fg + 127) / 255;
            return ((value * (255 - alpha) + target * alpha + 127) / 255) << shift;
        };
        for (int y = 0; y < region.height(); ++y) {
            for (int x = 0; x < region.width(); ++x) {
                const auto i = (region._top - box._top + y) * box.width() + (region._left - box._left) + x;
                const auto alpha = mask[i];
                if (!alpha)
                    continue;
                const auto pixel_value = XGetPixel(image, x, y);
                XPutPixel(image, x, y,
                          channel(pixel_value, _visual->red_mask, fg._red, alpha) |
                              channel(pixel_value, _visual->green_mask, fg._green, alpha) |
                              channel(pixel_value, _visual->blue_mask, fg._blue, alpha));
            }
        }
        XPutImage(_display, _buffer, _gc, image, 0, 0, region._left, region._top, region.width(), region.height());
        XDestroyImage(image);
    }

    void painter::composite(elt::rect r, rgb c, const std::function<void()> &paint) {
        auto clip = r.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            clip = clip.intersect(_clips.back());
        if (clip.empty() || !_buffer || !c._alpha)
            return;
        const auto solid = pixel(c);
        const auto mix = [&](unsigned long a, unsigned long b, unsigned long mask) {
            const auto shift = std::countr_zero(mask);
            return blend_channel((a & mask) >> shift, (b & mask) >> shift, c._alpha) << shift;
        };
        opacity_tiles(clip, [&](elt::rect tile) {
            auto release = [](XImage *image) {
                XDestroyImage(image);
            };
            using image_ptr = std::unique_ptr<XImage, decltype(release)>;
            const auto read = [&]() {
                return image_ptr(XGetImage(_display, _buffer, tile._left, tile._top, tile.width(), tile.height(),
                                           AllPlanes, ZPixmap),
                                 release);
            };
            auto before = read();
            if (!before)
                return;
            const auto write = [&]() {
                XPutImage(_display, _buffer, _gc, before.get(), 0, 0, tile._left, tile._top, tile.width(),
                          tile.height());
            };
            image_ptr after(nullptr, release);
            if (paint) {
                // Measure/render through the existing Xft or core-font path. The effective glyph
                // coverage and clipped line ends come from that backend, not a second rasterizer.
                const gfx::clip_guard scope(*this, tile);
                paint();
                after = read();
                if (!after) {
                    write();  // never leave an opaque fallback when readback failed
                    return;
                }
            }
            for (int y = 0; y < tile.height(); ++y) {
                for (int x = 0; x < tile.width(); ++x) {
                    const auto a = XGetPixel(before.get(), x, y);
                    const auto b = after ? XGetPixel(after.get(), x, y) : solid;
                    if (a != b)
                        XPutPixel(before.get(), x, y,
                                  mix(a, b, _visual->red_mask) | mix(a, b, _visual->green_mask) |
                                      mix(a, b, _visual->blue_mask));
                }
            }
            write();
        });
    }

    void painter::fill(elt::rect r, rgb rgb) {
        if (!_buffer || clipped_out() || r.empty() || !rgb._alpha)
            return;
        if (rgb._alpha != 255) {
            composite(r, rgb);
            return;
        }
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
        if (!_buffer || clipped_out() || width <= 0 || !rgb._alpha)
            return;
        if (rgb._alpha != 255) {
            composite(line_bounds(a, b, width), rgb, [&] {
                draw_line(a, b, {rgb._red, rgb._green, rgb._blue}, width);
            });
            return;
        }
        XSetForeground(_display, _gc, pixel(rgb));
        XSetLineAttributes(_display, _gc, static_cast<unsigned>(width), LineSolid, CapButt, JoinMiter);
        XDrawLine(_display, _buffer, _gc, a._x, a._y, b._x, b._y);
    }

    void painter::draw_text(elt::rect r, std::string_view utf8, rgb rgb, gfx::text_align align, gfx::font_desc font) {
        if (!_buffer || clipped_out() || r.empty() || utf8.empty() || !rgb._alpha)
            return;
        if (rgb._alpha != 255) {
            composite(r, rgb, [&] {
                draw_text(r, utf8, {rgb._red, rgb._green, rgb._blue}, align, font);
            });
            return;
        }
        elt::rect clip_rect = r;
        if (_width > 0 && _height > 0)
            clip_rect = clip_rect.intersect({0, 0, _width, _height});
        if (!_clips.empty())
            clip_rect = clip_rect.intersect(_clips.back());
        if (clip_rect.empty())
            return;
        XRectangle clip{static_cast<short>(clip_rect._left), static_cast<short>(clip_rect._top),
                        static_cast<unsigned short>(clip_rect.width()),
                        static_cast<unsigned short>(clip_rect.height())};
#ifdef ELATE_HAS_XFT
        if (_xft && _xft->_draw) {
            std::string elided;
            auto runs = _xft->measure_runs(utf8, font);
            if (runs._first._font) {
                if (runs._advance > r.width()) {
                    elided = elide_utf8_end(utf8, r.width(), [&](std::string_view candidate) {
                        return _xft->measure_runs(candidate, font)._advance;
                    });
                    runs = _xft->measure_runs(elided, font);
                }
                if (runs._first._font) {
                    int text_x = align_text_x(r, runs._advance, align);
                    const int baseline = r._top + (r.height() + runs._ascent - runs._descent) / 2;
                    XRenderColor render_color{static_cast<unsigned short>(rgb._red * 257u),
                                              static_cast<unsigned short>(rgb._green * 257u),
                                              static_cast<unsigned short>(rgb._blue * 257u), 0xffffu};
                    XftColor color{};
                    if (XftColorAllocValue(_display, _visual, _xft->_colormap, &render_color, &color)) {
                        XftDrawSetClipRectangles(_xft->_draw, 0, 0, &clip, 1);
                        const auto draw_run = [&](const xft_state::text_run &run) {
                            XftDrawStringUtf8(_xft->_draw, &color, run._font, text_x, baseline,
                                              reinterpret_cast<const FcChar8 *>(run._bytes.data()),
                                              static_cast<int>(run._bytes.size()));
                            text_x += run._advance;
                        };
                        draw_run(runs._first);
                        for (const auto &run : runs._remaining)
                            draw_run(run);
                        XftDrawSetClip(_xft->_draw, nullptr);
                        XftColorFree(_display, _visual, _xft->_colormap, &color);
                        return;
                    }
                }
            }
        }
#else
        static_cast<void>(font);
#endif
        auto *const core = core_font_for(font._size_dp);
        if (!core)
            return;
        XSetForeground(_display, _gc, pixel(rgb));
        XSetFont(_display, _gc, core->fid);
        std::string elided;
        std::string_view drawn = utf8;
        auto text_width = XTextWidth(core, drawn.data(), static_cast<int>(drawn.size()));
        if (text_width > r.width()) {
            elided = elide_utf8_end(utf8, r.width(), [&](std::string_view candidate) {
                return XTextWidth(core, candidate.data(), static_cast<int>(candidate.size()));
            });
            drawn = elided;
            text_width = XTextWidth(core, drawn.data(), static_cast<int>(drawn.size()));
        }
        const int text_x = align_text_x(r, text_width, align);
        const auto baseline = r._top + (r.height() + core->ascent - core->descent) / 2;
        XSetClipRectangles(_display, _gc, 0, 0, &clip, 1, Unsorted);
        XDrawString(_display, _buffer, _gc, text_x, baseline, drawn.data(), static_cast<int>(drawn.size()));
        apply_clip();
    }

    gfx::text_metrics painter::measure_text(std::string_view utf8, gfx::font_desc font, float scale) const {
        if (utf8.empty())
            return {};
        const double safe_scale = std::isfinite(scale) && scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const auto count = static_cast<int>(utf8.size());
        const double scaled_size = std::round(static_cast<double>(std::max(1, font._size_dp)) * safe_scale);
        font._size_dp = static_cast<int>(std::clamp(scaled_size, 1.0, 4096.0));
#ifdef ELATE_HAS_XFT
        if (_xft) {
            const auto runs = _xft->measure_runs(utf8, font);
            if (runs._first._font) {
                const int phys_w = std::max(0, runs._advance);
                const int phys_h = std::max(1, runs._ascent + runs._descent);
                return {{static_cast<int>(std::ceil(static_cast<double>(phys_w) / safe_scale)),
                         static_cast<int>(std::ceil(static_cast<double>(phys_h) / safe_scale))},
                        static_cast<int>(std::ceil(static_cast<double>(runs._ascent) / safe_scale))};
            }
        }
#else
        static_cast<void>(font);
#endif
        auto *const core = core_font_for(font._size_dp);
        if (!core)
            return {};
        const int phys_w = std::max(0, XTextWidth(core, utf8.data(), count));
        const int phys_h = std::max(1, core->ascent + core->descent);
        return {{static_cast<int>(std::ceil(static_cast<double>(phys_w) / safe_scale)),
                 static_cast<int>(std::ceil(static_cast<double>(phys_h) / safe_scale))},
                static_cast<int>(std::ceil(static_cast<double>(core->ascent) / safe_scale))};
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
