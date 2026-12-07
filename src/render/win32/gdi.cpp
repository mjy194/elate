#include "gdi.hpp"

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
    }  // namespace

    painter::painter(HDC dc) : _dc(dc), _saved(SaveDC(dc)) {
        SelectObject(_dc, GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(_dc, TRANSPARENT);
    }

    painter::~painter() {
        if (_saved)
            RestoreDC(_dc, _saved);
    }

    void painter::fill(elt::rect r, gfx::color c) {
        if (r.empty())
            return;
        RECT native{r._left, r._top, r._right, r._bottom};
        SetDCBrushColor(_dc, RGB(c._red, c._green, c._blue));
        FillRect(_dc, &native, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void painter::stroke_rect(elt::rect r, gfx::color c, int width) {
        if (width <= 0 || r.empty())
            return;
        if (width * 2 >= r.width() || width * 2 >= r.height()) {
            fill(r, c);
            return;
        }
        fill({r._left, r._top, r._right, r._top + width}, c);
        fill({r._left, r._bottom - width, r._right, r._bottom}, c);
        fill({r._left, r._top + width, r._left + width, r._bottom - width}, c);
        fill({r._right - width, r._top + width, r._right, r._bottom - width}, c);
    }

    void painter::draw_line(elt::pt a, elt::pt b, gfx::color c, int width) {
        if (width <= 0)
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

    void painter::draw_text(elt::rect r, std::string_view text, gfx::color c, gfx::text_align align) {
        if (text.empty() || r.empty())
            return;
        const auto n = static_cast<int>(text.size());
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, nullptr, 0);
        if (length <= 0)
            return;
        std::wstring label(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, label.data(), length);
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
        const int saved = SaveDC(_dc);
        _clips.push_back(saved);
        if (!saved)
            return;
        if (r.empty())
            IntersectClipRect(_dc, 0, 0, 0, 0);
        else
            IntersectClipRect(_dc, r._left, r._top, r._right, r._bottom);
    }

    void painter::pop_clip() {
        if (_clips.empty())
            return;
        const int saved = _clips.back();
        _clips.pop_back();
        if (saved)
            RestoreDC(_dc, saved);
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
