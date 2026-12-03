#include <elt/render/gdi.hpp>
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

    void painter::fill(fund::rect r, gfx::color c) {
        RECT native{r._left, r._top, r._right, r._bottom};
        SetDCBrushColor(_dc, RGB(c._red, c._green, c._blue));
        FillRect(_dc, &native, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }

    void painter::text_centered(fund::rect r, std::string_view text, gfx::color c) {
        if (text.empty() || r.width() <= 0 || r.height() <= 0)
            return;
        const auto n = static_cast<int>(text.size());
        const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, nullptr, 0);
        if (length <= 0)
            return;
        std::wstring label(static_cast<std::size_t>(length), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), n, label.data(), length);
        SetTextColor(_dc, RGB(c._red, c._green, c._blue));
        RECT native{r._left, r._top, r._right, r._bottom};
        DrawTextW(_dc, label.c_str(), length, &native,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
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
