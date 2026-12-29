#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <memory>
#include <render/x11/painter.hpp>
#include <stdexcept>
#include <string>

namespace elt::test::desktop {

    namespace {

        void expect(bool condition, const char *message) {
            if (!condition)
                throw std::runtime_error(message);
        }

        int count_ink_pixels(XImage *image, elt::rect area, unsigned long bg_pixel) {
            int count = 0;
            for (int y = area._top; y < area._bottom; ++y)
                for (int x = area._left; x < area._right; ++x)
                    if (XGetPixel(image, x, y) != bg_pixel)
                        ++count;
            return count;
        }

        int count_border_leak(XImage *image, elt::rect area, unsigned long bg_pixel) {
            int leaks = 0;
            for (int y = area._top - 2; y < area._bottom + 2; ++y)
                for (int x = area._left - 2; x < area._right + 2; ++x)
                    if (!area.contains({x, y}) && XGetPixel(image, x, y) != bg_pixel)
                        ++leaks;
            return leaks;
        }

    }  // namespace

    int run_x11_draw_text() {
        std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
        expect(display != nullptr, "cannot open X11 display for draw_text test");

        const int screen = DefaultScreen(display.get());
        constexpr int width = 260;
        constexpr int height = 180;
        const ::Window window = XCreateSimpleWindow(display.get(), DefaultRootWindow(display.get()), 0, 0, width,
                                                    height, 0, 0, WhitePixel(display.get(), screen));
        expect(window != None, "cannot create X11 test window");

        struct window_guard {
                Display *_display;
                ::Window _window;

                ~window_guard() {
                    XDestroyWindow(_display, _window);
                }
        } guard{display.get(), window};

        XSelectInput(display.get(), window, StructureNotifyMask);
        XMapWindow(display.get(), window);
        XSync(display.get(), False);
        for (int tries = 0; tries < 64; ++tries) {
            if (!XPending(display.get()))
                break;
            XEvent event{};
            XNextEvent(display.get(), &event);
            if (event.type == MapNotify)
                break;
        }

        elt::render::x11::painter painter(display.get(), window);
        const elt::gfx::color white{255, 255, 255};
        const elt::gfx::color black{0, 0, 0};
        const elt::gfx::color semi_black{0, 0, 0, 140};
        const elt::gfx::font_desc font{14};

        const elt::rect rect_left{20, 16, 80, 44};
        const elt::rect rect_center{20, 52, 80, 80};
        const elt::rect rect_right{20, 88, 80, 116};
        const elt::rect rect_ultra_narrow{120, 16, 126, 44};
        const elt::rect rect_zero{120, 52, 120, 80};
        const elt::rect rect_cjk{120, 88, 190, 116};
        const elt::rect rect_alpha{20, 124, 80, 152};

        const std::string_view long_ascii = "MMMMMMMMMMMMMMMMMMMMMMMM";
        const std::string_view long_cjk =
            "\xe8\xbf\x99\xe6\x98\xaf\xe4\xb8\x80\xe4\xb8\xaa\xe9\x9d\x9e\xe5\xb8\xb8\xe9\x95\xbf\xe7\x9a\x84\xe6\xa0"
            "\x87\xe9\xa2\x98";

        // Verify measure_text remains unelided.
        const auto measured = painter.measure_text(long_ascii, font, 1.0f);
        expect(measured._size._w > rect_left.width(), "measure_text should return full unelided width");

        painter.paint(width, height, [&](elt::render::x11::painter &p) {
            p.fill({0, 0, width, height}, white);
            p.draw_text(rect_left, long_ascii, black, elt::gfx::text_align::left, font);
            p.draw_text(rect_center, long_ascii, black, elt::gfx::text_align::center, font);
            p.draw_text(rect_right, long_ascii, black, elt::gfx::text_align::right, font);
            p.draw_text(rect_ultra_narrow, "OverflowTitle", black, elt::gfx::text_align::center, font);
            p.draw_text(rect_zero, "HiddenText", black, elt::gfx::text_align::center, font);
            p.draw_text(rect_cjk, long_cjk, black, elt::gfx::text_align::center, font);
            p.draw_text(rect_alpha, long_ascii, semi_black, elt::gfx::text_align::right, font);
        });
        XSync(display.get(), False);

        auto destroy_image = [](XImage *img) {
            XDestroyImage(img);
        };
        std::unique_ptr<XImage, decltype(destroy_image)> image(
            XGetImage(display.get(), window, 0, 0, width, height, AllPlanes, ZPixmap), destroy_image);
        expect(image != nullptr, "XGetImage failed for draw_text verification");

        const unsigned long bg_pixel = XGetPixel(image.get(), 0, 0);

        expect(count_ink_pixels(image.get(), rect_left, bg_pixel) > 0, "left-aligned overflow should render ink");
        expect(count_ink_pixels(image.get(), rect_center, bg_pixel) > 0, "center-aligned overflow should render ink");
        expect(count_ink_pixels(image.get(), rect_right, bg_pixel) > 0, "right-aligned overflow should render ink");
        expect(count_ink_pixels(image.get(), rect_ultra_narrow, bg_pixel) > 0,
               "ultra-narrow centered overflow should render clamped ellipsis");
        expect(count_ink_pixels(image.get(), rect_alpha, bg_pixel) > 0,
               "semi-transparent right-aligned overflow should render ink");

        // Verify left-half ink exists for center/right overflow (prefix is preserved rather than shifted off-left).
        const elt::rect center_left_half{rect_center._left, rect_center._top,
                                         rect_center._left + rect_center.width() / 2, rect_center._bottom};
        const elt::rect right_left_half{rect_right._left, rect_right._top, rect_right._left + rect_right.width() / 2,
                                        rect_right._bottom};
        expect(count_ink_pixels(image.get(), center_left_half, bg_pixel) > 0,
               "center-aligned overflow should preserve prefix on the left");
        expect(count_ink_pixels(image.get(), right_left_half, bg_pixel) > 0,
               "right-aligned overflow should preserve prefix on the left");

        // Zero-width rect must draw nothing.
        expect(count_ink_pixels(image.get(), {116, 52, 124, 80}, bg_pixel) == 0,
               "zero-width rect must not render any pixels");

        // No clipping leaks outside any target rect.
        expect(count_border_leak(image.get(), rect_left, bg_pixel) == 0, "left rect leaked pixels outside bounds");
        expect(count_border_leak(image.get(), rect_center, bg_pixel) == 0, "center rect leaked pixels outside bounds");
        expect(count_border_leak(image.get(), rect_right, bg_pixel) == 0, "right rect leaked pixels outside bounds");
        expect(count_border_leak(image.get(), rect_ultra_narrow, bg_pixel) == 0,
               "ultra-narrow rect leaked pixels outside bounds");
        expect(count_border_leak(image.get(), rect_cjk, bg_pixel) == 0, "CJK rect leaked pixels outside bounds");
        expect(count_border_leak(image.get(), rect_alpha, bg_pixel) == 0, "alpha rect leaked pixels outside bounds");

        return 0;
    }

}  // namespace elt::test::desktop
