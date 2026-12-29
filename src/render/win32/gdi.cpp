#include "gdi.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "../opacity.hpp"

namespace elt::render::gdi {
    namespace {
        struct back_buffer {
                HDC _dc;
                HBITMAP _bitmap = nullptr;
                HGDIOBJ _previous = nullptr;

                back_buffer(HDC destination, int w, int h) : _dc(CreateCompatibleDC(destination)) {
                    if (_dc)
                        _bitmap = CreateCompatibleBitmap(destination, w, h);
                    if (_bitmap)
                        _previous = SelectObject(_dc, _bitmap);
                }

                bool valid() const noexcept {
                    return _previous && _previous != HGDI_ERROR;
                }

                ~back_buffer() {
                    if (valid())
                        SelectObject(_dc, _previous);
                    if (_bitmap)
                        DeleteObject(_bitmap);
                    if (_dc)
                        DeleteDC(_dc);
                }
        };

        int CALLBACK matched_face(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM context) {
            *reinterpret_cast<bool *>(context) = true;
            return 0;
        }

        template <std::size_t length>
        bool installed(HDC dc, const wchar_t (&name)[length]) {
            static_assert(length <= LF_FACESIZE);
            LOGFONTW requested{};
            requested.lfCharSet = DEFAULT_CHARSET;
            std::copy_n(name, length, requested.lfFaceName);
            bool found = false;
            EnumFontFamiliesExW(dc, &requested, matched_face, reinterpret_cast<LPARAM>(&found), 0);
            return found;
        }

        const wchar_t *font_face(HDC dc, gfx::font_family family) {
            switch (family) {
                case gfx::font_family::code: {
                    static const bool available = installed(dc, L"Space Mono");
                    return available ? L"Space Mono" : L"Consolas";
                }
                case gfx::font_family::headline: {
                    static const bool available = installed(dc, L"Space Grotesk");
                    return available ? L"Space Grotesk" : L"Segoe UI";
                }
                case gfx::font_family::label: {
                    static const bool available = installed(dc, L"Ubuntu");
                    return available ? L"Ubuntu" : L"Segoe UI";
                }
                case gfx::font_family::ui:
                    break;
            }
            return L"Segoe UI";
        }

        HFONT create_font(HDC dc, gfx::font_desc font) {
            const int height = std::clamp(font._size_dp, 1, 4096);
            int weight = FW_NORMAL;
            switch (font._weight) {
                case gfx::font_weight::normal:
                    break;
                case gfx::font_weight::medium:
                    weight = FW_MEDIUM;
                    break;
                case gfx::font_weight::semibold:
                    weight = FW_SEMIBOLD;
                    break;
                case gfx::font_weight::bold:
                    weight = FW_BOLD;
                    break;
            }
            const auto pitch =
                font._family == gfx::font_family::code ? FIXED_PITCH | FF_MODERN : DEFAULT_PITCH | FF_DONTCARE;
            return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, pitch, font_face(dc, font._family));
        }
    }  // namespace

    painter::painter(HDC dc) : _dc(dc), _saved(SaveDC(dc)) {
        SelectObject(_dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(_dc, TRANSPARENT);
    }

    painter::~painter() {
        if (_saved)
            RestoreDC(_dc, _saved);
        for (const auto &entry : _fonts)
            if (entry._handle)
                DeleteObject(entry._handle);
    }

    void painter::fill_gradient(elt::rect box, const gfx::gradient &brush) {
        RECT clip{};
        if (_blocked_clips || GetClipBox(_dc, &clip) <= NULLREGION)
            return;
        const auto region = box.intersect({static_cast<int>(clip.left), static_cast<int>(clip.top),
                                           static_cast<int>(clip.right), static_cast<int>(clip.bottom)});
        if (region.empty())
            return;
        // Work in bounded tiles, even on a printer/metafile DC with a huge logical clip.
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biHeight = -1;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        std::array<DWORD, 512> pixels;
        for (int y = region._top; y < region._bottom; ++y)
            for (int x = region._left; x < region._right;) {
                const auto count =
                    static_cast<int>(std::min<long long>(pixels.size(), static_cast<long long>(region._right) - x));
                info.bmiHeader.biWidth = count;
                for (int i = 0; i < count; ++i) {
                    const auto c = brush.pixel_at(box, x + i, y);
                    pixels[i] = static_cast<DWORD>(c._red) << 16 | static_cast<DWORD>(c._green) << 8 | c._blue;
                }
                SetDIBitsToDevice(_dc, x, y, count, 1, 0, 0, 0, 1, pixels.data(), &info, DIB_RGB_COLORS);
                x += count;
            }
    }

    HFONT painter::font_for(gfx::font_desc desc) {
        desc._size_dp = std::clamp(desc._size_dp, 1, 4096);
        for (const auto &entry : _fonts)
            if (entry._desc == desc)
                return entry._handle;
        _fonts.reserve(_fonts.size() + 1);
        HFONT handle = create_font(_dc, desc);
        if (handle)
            _fonts.push_back({desc, handle});
        return handle;
    }

    void painter::blend_mask(elt::rect box, std::span<const unsigned char> mask, gfx::color fg, gfx::color bg) {
        RECT rect{box._left, box._top, box._right, box._bottom};
        if (_blocked_clips || !RectVisible(_dc, &rect))
            return;
        if (bg._alpha == 255) {
            gfx::painter::blend_mask(box, mask, fg, bg);
            return;
        }
        // Coverage already includes the pigment alpha.
        composite(box, fg, {}, mask);
    }

    void painter::composite(elt::rect r, gfx::color c, const std::function<void(painter &)> &paint,
                            std::span<const unsigned char> coverage) {
        RECT clip{};
        const int region = GetClipBox(_dc, &clip);
        if (_blocked_clips || !c._alpha || region == ERROR || region == NULLREGION)
            return;
        const auto solid = (static_cast<DWORD>(c._red) << 16) | (static_cast<DWORD>(c._green) << 8) | c._blue;
        opacity_tiles(r.intersect({clip.left, clip.top, clip.right, clip.bottom}), [&](elt::rect tile) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = tile.width();
            info.bmiHeader.biHeight = -tile.height();
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits{};
            const auto bitmap = CreateDIBSection(_dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bitmap)
                return;
            struct tile_dc {
                    HDC _dc;
                    HBITMAP _bitmap;
                    HGDIOBJ _old;
                    ~tile_dc() {
                        if (_old && _old != HGDI_ERROR)
                            SelectObject(_dc, _old);
                        if (_dc)
                            DeleteDC(_dc);
                        DeleteObject(_bitmap);
                    }
            };
            const auto source = CreateCompatibleDC(_dc);
            const tile_dc surface{source, bitmap, source ? SelectObject(source, bitmap) : nullptr};
            if (!surface._old || surface._old == HGDI_ERROR ||
                !BitBlt(source, 0, 0, tile.width(), tile.height(), _dc, tile._left, tile._top, SRCCOPY))
                return;
            GdiFlush();  // synchronize between GDI drawing and direct DIB access
            auto *pixels = static_cast<DWORD *>(bits);
            const auto count = tile.width() * tile.height();
            std::vector<DWORD> before;
            if (paint) {
                before.assign(pixels, pixels + count);
                if (!SetWindowOrgEx(source, tile._left, tile._top, nullptr))
                    return;
                {
                    painter opaque(source);
                    paint(opaque);
                }
                if (!SetWindowOrgEx(source, 0, 0, nullptr))
                    return;
                GdiFlush();
            }
            for (int i = 0; i < count; ++i) {
                const auto a = paint ? before[i] : pixels[i];
                const auto b = paint ? pixels[i] : solid;
                const auto alpha = coverage.empty() ? c._alpha
                                                    : coverage[(tile._top - r._top + i / tile.width()) * r.width() +
                                                               (tile._left - r._left) + i % tile.width()];
                const auto mix = [&](unsigned shift) {
                    return blend_channel((a >> shift) & 255, (b >> shift) & 255, alpha) << shift;
                };
                pixels[i] = mix(16) | mix(8) | mix(0);
            }
            BitBlt(_dc, tile._left, tile._top, tile.width(), tile.height(), source, 0, 0, SRCCOPY);
        });
    }

    void painter::fill(elt::rect r, gfx::color c) {
        if (_blocked_clips > 0 || r.empty() || !c._alpha)
            return;
        if (c._alpha != 255) {
            composite(r, c);
            return;
        }
        RECT native{r._left, r._top, r._right, r._bottom};
        SetDCBrushColor(_dc, RGB(c._red, c._green, c._blue));
        FillRect(_dc, &native, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void painter::stroke_rect(elt::rect r, gfx::color c, int width) {
        if (_blocked_clips > 0 || width <= 0 || r.empty())
            return;
        if (width >= r.width() - width || width >= r.height() - width) {
            fill(r, c);
            return;
        }
        fill({r._left, r._top, r._right, r._top + width}, c);
        fill({r._left, r._bottom - width, r._right, r._bottom}, c);
        fill({r._left, r._top + width, r._left + width, r._bottom - width}, c);
        fill({r._right - width, r._top + width, r._right, r._bottom - width}, c);
    }

    void painter::draw_line(elt::pt a, elt::pt b, gfx::color c, int width) {
        if (_blocked_clips > 0 || width <= 0 || !c._alpha)
            return;
        if (c._alpha != 255) {
            composite(line_bounds(a, b, width), c, [&](painter &opaque) {
                opaque.draw_line(a, b, {c._red, c._green, c._blue}, width);
            });
            return;
        }
        const COLORREF rgb = RGB(c._red, c._green, c._blue);
        HPEN custom = nullptr;
        HGDIOBJ previous = nullptr;
        if (width == 1) {
            SetDCPenColor(_dc, rgb);
            previous = SelectObject(_dc, GetStockObject(DC_PEN));
        } else {
            custom = CreatePen(PS_SOLID, width, rgb);
            if (!custom)
                return;
            previous = SelectObject(_dc, custom);
        }
        MoveToEx(_dc, a._x, a._y, nullptr);
        LineTo(_dc, b._x, b._y);
        if (previous && previous != HGDI_ERROR)
            SelectObject(_dc, previous);
        if (custom)
            DeleteObject(custom);
    }

    void painter::draw_text(elt::rect r, std::string_view text, gfx::color c, gfx::text_align align,
                            gfx::font_desc font) {
        if (_blocked_clips > 0 || text.empty() || r.empty() || !c._alpha)
            return;
        if (c._alpha != 255) {
            composite(r, c, [&](painter &opaque) {
                opaque.draw_text(r, text, {c._red, c._green, c._blue}, align, font);
            });
            return;
        }
        const auto n = static_cast<int>(text.size());
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, nullptr, 0);
        if (length <= 0)
            return;
        std::wstring label(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, label.data(), length);
        HFONT handle = font_for(font);
        SelectObject(_dc, handle ? static_cast<HGDIOBJ>(handle) : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(_dc, RGB(c._red, c._green, c._blue));
        RECT native{r._left, r._top, r._right, r._bottom};
        UINT flags = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
        switch (align) {
            case gfx::text_align::left:
                flags |= DT_LEFT;
                break;
            case gfx::text_align::center:
                flags |= DT_CENTER;
                break;
            case gfx::text_align::right:
                flags |= DT_RIGHT;
                break;
        }
        DrawTextW(_dc, label.c_str(), length, &native, flags);
    }

    void painter::push_clip(elt::rect r) {
        _clips.reserve(_clips.size() + 1);
        const int saved = SaveDC(_dc);
        bool blocked = !saved;
        if (saved) {
            const int region = r.empty() ? IntersectClipRect(_dc, 0, 0, 0, 0)
                                         : IntersectClipRect(_dc, r._left, r._top, r._right, r._bottom);
            if (region == ERROR)
                blocked = true;
        }
        _clips.push_back({saved, blocked});
        if (blocked)
            ++_blocked_clips;
    }

    void painter::pop_clip() noexcept {
        if (_clips.empty())
            return;
        const auto entry = _clips.back();
        _clips.pop_back();
        if (entry._blocked)
            --_blocked_clips;
        if (entry._saved)
            RestoreDC(_dc, entry._saved);
    }

    gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font, float scale) {
        if (utf8.empty())
            return {};
        const double safe_scale = std::isfinite(scale) && scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const double scaled_size = std::round(static_cast<double>(std::max(1, font._size_dp)) * safe_scale);
        font._size_dp = static_cast<int>(std::clamp(scaled_size, 1.0, 4096.0));
        const auto n = static_cast<int>(utf8.size());
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), n, nullptr, 0);
        if (length <= 0)
            return {};
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), n, wide.data(), length);

        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc)
            return {};
        HFONT handle = create_font(dc, font);
        HGDIOBJ previous = SelectObject(dc, handle ? static_cast<HGDIOBJ>(handle) : GetStockObject(DEFAULT_GUI_FONT));
        SIZE extent{};
        TEXTMETRICW tm{};
        const bool ok = GetTextExtentPoint32W(dc, wide.c_str(), length, &extent) != 0;
        GetTextMetricsW(dc, &tm);
        if (previous && previous != HGDI_ERROR)
            SelectObject(dc, previous);
        if (handle)
            DeleteObject(handle);
        DeleteDC(dc);
        if (!ok)
            return {};
        return {{static_cast<int>(std::ceil(static_cast<double>(extent.cx) / safe_scale)),
                 static_cast<int>(std::ceil(static_cast<double>(extent.cy) / safe_scale))},
                static_cast<int>(std::ceil(static_cast<double>(tm.tmAscent) / safe_scale))};
    }

    void paint_buffered(HDC destination, int w, int h, const std::function<void(HDC)> &draw) {
        if (w <= 0 || h <= 0)
            return;
        const back_buffer buffer(destination, w, h);
        draw(buffer.valid() ? buffer._dc : destination);
        if (buffer.valid())
            BitBlt(destination, 0, 0, w, h, buffer._dc, 0, 0, SRCCOPY);
    }

    void paint_window(HWND window, int width, int height, const std::function<void(HDC)> &draw) {
        PAINTSTRUCT ps{};
        const auto dc = BeginPaint(window, &ps);
        if (!dc)
            return;

        struct paint_scope {
                HWND _window;
                PAINTSTRUCT &_ps;

                ~paint_scope() {
                    EndPaint(_window, &_ps);
                }
        } scope{window, ps};

        paint_buffered(dc, width, height, draw);
    }
}  // namespace elt::render::gdi
