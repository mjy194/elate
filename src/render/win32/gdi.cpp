#include "gdi.hpp"

#include <algorithm>
#include <cmath>
#include <string>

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

        HFONT create_font(gfx::font_desc font) {
            const int height = std::clamp(font._size_dp, 1, 4096);
            const int weight = font._weight == gfx::font_weight::bold ? FW_BOLD : FW_NORMAL;
            return CreateFontW(-height, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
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

    HFONT painter::font_for(gfx::font_desc desc) {
        desc._size_dp = std::clamp(desc._size_dp, 1, 4096);
        for (const auto &entry : _fonts)
            if (entry._desc == desc)
                return entry._handle;
        _fonts.reserve(_fonts.size() + 1);
        HFONT handle = create_font(desc);
        if (handle)
            _fonts.push_back({desc, handle});
        return handle;
    }

    void painter::fill(elt::rect r, gfx::color c) {
        if (_blocked_clips > 0 || r.empty())
            return;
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
        if (_blocked_clips > 0 || width <= 0)
            return;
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
        if (_blocked_clips > 0 || text.empty() || r.empty())
            return;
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
        const double safe_scale = scale > 0.0f ? static_cast<double>(scale) : 1.0;
        const double scaled_size = std::round(static_cast<double>(std::max(1, font._size_dp)) * safe_scale);
        const int phys_size = static_cast<int>(std::clamp(scaled_size, 1.0, 4096.0));
        const auto n = static_cast<int>(utf8.size());
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), n, nullptr, 0);
        if (length <= 0)
            return {};
        std::wstring wide(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), n, wide.data(), length);

        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc)
            return {};
        HFONT handle = create_font({phys_size, font._weight});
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
