#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <atomic>
#include <limits>
#include <memory>
#include <render/x11/painter.hpp>
#include <stdexcept>
#include <string>
#include <thread>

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

        std::atomic<int> &x11_error_count() {
            static std::atomic<int> count{0};
            return count;
        }

        std::atomic<Display *> &expected_error_display() {
            static std::atomic<Display *> display{nullptr};
            return display;
        }

        std::atomic<int> &expected_display_error_count() {
            static std::atomic<int> count{0};
            return count;
        }

        int record_unexpected_x11_error(Display *display, XErrorEvent *) {
            if (display && display == expected_error_display().load(std::memory_order_acquire)) {
                expected_display_error_count().fetch_add(1, std::memory_order_relaxed);
                return 0;
            }
            x11_error_count().fetch_add(1, std::memory_order_relaxed);
            return 0;
        }

        void verify_concurrent_multi_display_error_isolation() {
            std::unique_ptr<Display, decltype(&XCloseDisplay)> display_a(XOpenDisplay(nullptr), XCloseDisplay);
            std::unique_ptr<Display, decltype(&XCloseDisplay)> display_b(XOpenDisplay(nullptr), XCloseDisplay);
            expect(display_a != nullptr && display_b != nullptr,
                   "cannot open two independent X11 displays for concurrent isolation test");

            const int screen_a = DefaultScreen(display_a.get());
            const ::Window window_a = XCreateSimpleWindow(display_a.get(), DefaultRootWindow(display_a.get()), 0, 0, 64,
                                                          64, 0, 0, WhitePixel(display_a.get(), screen_a));
            expect(window_a != None, "cannot create X11 test window on display A");

            struct window_guard {
                    Display *_display;
                    ::Window _window;

                    ~window_guard() {
                        XDestroyWindow(_display, _window);
                    }
            } guard_a{display_a.get(), window_a};

            XSync(display_a.get(), False);

            elt::render::x11::painter painter_a(display_a.get(), window_a);
            const elt::gfx::color white{255, 255, 255};

            x11_error_count().store(0, std::memory_order_relaxed);
            expected_display_error_count().store(0, std::memory_order_relaxed);
            expected_error_display().store(display_b.get(), std::memory_order_release);

            struct expected_display_reset {
                    ~expected_display_reset() {
                        expected_error_display().store(nullptr, std::memory_order_release);
                    }
            } reset_expected;

            // Verify global Xlib error handler pointer is never swapped or disturbed.
            const auto handler_before = XSetErrorHandler(record_unexpected_x11_error);
            expect(handler_before == record_unexpected_x11_error,
                   "global Xlib error handler must match installed handler before concurrent test");

            constexpr int iterations = 40;
            std::atomic<bool> start{false};
            std::atomic<bool> worker_ok{true};

            std::thread worker([&]() {
                while (!start.load(std::memory_order_acquire))
                    std::this_thread::yield();
                for (int i = 0; i < iterations; ++i) {
                    bool drew_failed = false;
                    painter_a.paint(65535, 65535, [&](elt::render::x11::painter &) {
                        drew_failed = true;
                    });
                    if (drew_failed)
                        worker_ok.store(false, std::memory_order_relaxed);

                    const int size = 32 + (i % 8);
                    bool drew_valid = false;
                    painter_a.paint(size, size, [&](elt::render::x11::painter &p) {
                        drew_valid = true;
                        p.fill({0, 0, size, size}, white);
                    });
                    if (!drew_valid)
                        worker_ok.store(false, std::memory_order_relaxed);
                }
                XSync(display_a.get(), False);
            });

            start.store(true, std::memory_order_release);
            for (int i = 0; i < iterations; ++i) {
                // XFreePixmap(None) reliably produces BadPixmap on display B.
                XFreePixmap(display_b.get(), None);
                XSync(display_b.get(), False);
            }
            worker.join();

            const auto handler_after = XSetErrorHandler(record_unexpected_x11_error);
            expect(handler_after == record_unexpected_x11_error,
                   "create_pixmap_checked must never swap or disturb the process-global Xlib error handler");
            expect(worker_ok.load(std::memory_order_relaxed),
                   "display A worker must skip draw on BadAlloc and succeed on valid pixmap resizes");
            expect(x11_error_count().load(std::memory_order_relaxed) == 0,
                   "display A pixmap failures must not leak errors to the process-global Xlib error handler");
            expect(expected_display_error_count().load(std::memory_order_relaxed) == iterations,
                   "display B X11 errors must never be swallowed or dropped during concurrent display A pixmap ops");
        }

    }  // namespace

    int run_x11_draw_text() {
        expect(XInitThreads() != 0, "XInitThreads failed for draw_text test");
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

        // Verify drawing entry points safely no-op before any offscreen buffer exists.
        x11_error_count().store(0, std::memory_order_relaxed);
        const auto previous_error_handler = XSetErrorHandler(record_unexpected_x11_error);

        struct error_handler_guard {
                XErrorHandler _previous;

                ~error_handler_guard() {
                    XSetErrorHandler(_previous);
                }
        } error_guard{previous_error_handler};

        painter.fill({0, 0, 20, 20}, black);
        painter.stroke_rect({0, 0, 20, 20}, black, 2);
        painter.draw_line({0, 0}, {20, 20}, black, 2);
        painter.draw_text(rect_left, "NoBuffer", black, elt::gfx::text_align::left, font);
        painter.draw_text(rect_alpha, "NoBufferAlpha", semi_black, elt::gfx::text_align::left, font);
        bool drew_empty = false;
        painter.paint(0, height, [&](elt::render::x11::painter &) {
            drew_empty = true;
        });
        painter.paint(width, -1, [&](elt::render::x11::painter &) {
            drew_empty = true;
        });
        painter.paint(70000, height, [&](elt::render::x11::painter &) {
            drew_empty = true;
        });
        expect(!drew_empty, "paint with invalid dimensions should not invoke draw callback");

        // Verify server-side XCreatePixmap failure (BadAlloc) on initial paint is trapped cleanly.
        bool drew_failed_alloc = false;
        painter.paint(65535, 65535, [&](elt::render::x11::painter &) {
            drew_failed_alloc = true;
        });
        expect(!drew_failed_alloc, "server-side XCreatePixmap BadAlloc must skip draw callback");
        painter.fill({0, 0, 20, 20}, black);
        painter.draw_text(rect_left, "AfterFailedAlloc", black, elt::gfx::text_align::left, font);
        XSync(display.get(), False);
        expect(x11_error_count() == 0, "initial XCreatePixmap failure and post-failure draws must not leak X11 errors");

        // Verify server-side XCreatePixmap failure (BadDrawable) on a destroyed window is trapped cleanly.
        {
            const ::Window doomed_window = XCreateSimpleWindow(display.get(), DefaultRootWindow(display.get()), 0, 0,
                                                               32, 32, 0, 0, WhitePixel(display.get(), screen));
            expect(doomed_window != None, "cannot create doomed X11 test window");
            elt::render::x11::painter doomed_painter(display.get(), doomed_window);
            XDestroyWindow(display.get(), doomed_window);
            XSync(display.get(), False);
            bool drew_doomed = false;
            doomed_painter.paint(32, 32, [&](elt::render::x11::painter &) {
                drew_doomed = true;
            });
            expect(!drew_doomed, "server-side XCreatePixmap BadDrawable must skip draw callback");
            doomed_painter.fill({0, 0, 16, 16}, black);
            XSync(display.get(), False);
            expect(x11_error_count() == 0, "destroyed-window XCreatePixmap failure must not leak X11 errors");
        }
        XSync(display.get(), False);
        expect(x11_error_count() == 0, "destroying painter after failed XCreatePixmap must not leak X11 errors");

        // Verify measure_text remains unelided and falls back to scale 1.0 for non-finite/non-positive scales.
        const auto measured = painter.measure_text(long_ascii, font, 1.0f);
        expect(measured._size._w > rect_left.width(), "measure_text should return full unelided width");
        expect(measured._size._h > 0 && measured._ascent > 0, "measure_text should return positive height and ascent");
        const float invalid_scales[] = {
            std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),
            std::numeric_limits<float>::quiet_NaN(),
            0.0f,
            -2.0f,
        };
        for (const float invalid_scale : invalid_scales) {
            const auto fallback_metrics = painter.measure_text(long_ascii, font, invalid_scale);
            expect(fallback_metrics._size == measured._size && fallback_metrics._ascent == measured._ascent,
                   "measure_text should fall back to scale 1.0 for non-finite or non-positive scales");
        }

        // Verify rare/unassigned CJK ideographs do not pollute the fallback cache for subsequent common ideographs.
        const elt::gfx::font_desc cjk_font{17};
        const std::string_view rare_ideograph = "\xe9\xbf\xbf";  // U+9FFF
        const std::string_view mixed_cjk =
            "\xe9\xbf\xbf\xe4\xb8\xad\xe6\x96\x87\xe6\xb5\x8b\xe8\xaf\x95";  // U+9FFF + 中文测试
        const std::string_view common_cjk = "\xe4\xb8\xad\xe6\x96\x87\xe6\xb5\x8b\xe8\xaf\x95";
        const auto rare_metrics = painter.measure_text(rare_ideograph, cjk_font, 1.0f);
        const auto mixed_metrics = painter.measure_text(mixed_cjk, cjk_font, 1.0f);
        const auto after_rare_metrics = painter.measure_text(common_cjk, cjk_font, 1.0f);
        elt::render::x11::painter fresh_painter(display.get(), window);
        const auto fresh_cjk_metrics = fresh_painter.measure_text(common_cjk, cjk_font, 1.0f);
        expect(rare_metrics._size._h > 0 && mixed_metrics._size._w > 0,
               "measure_text should handle rare and mixed CJK text without crashing");
        expect(after_rare_metrics._size == fresh_cjk_metrics._size &&
                   after_rare_metrics._ascent == fresh_cjk_metrics._ascent,
               "rare CJK ideograph must not poison fallback cache for common CJK ideographs");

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

        // Verify controlled server-side XCreatePixmap failure on resize from an existing valid buffer,
        // followed by full recovery on a subsequent valid paint.
        bool drew_failed_resize = false;
        painter.paint(65535, 65535, [&](elt::render::x11::painter &) {
            drew_failed_resize = true;
        });
        expect(!drew_failed_resize, "resize XCreatePixmap BadAlloc must skip draw callback");
        painter.fill({0, 0, width, height}, black);
        painter.draw_text(rect_left, "NoBufferAfterResizeFail", black, elt::gfx::text_align::left, font);
        XSync(display.get(), False);
        expect(x11_error_count() == 0, "resize XCreatePixmap failure must not leak X11 errors");

        const elt::rect recovery_box{10, 10, 50, 50};
        bool drew_recovery = false;
        painter.paint(width, height, [&](elt::render::x11::painter &p) {
            drew_recovery = true;
            p.fill({0, 0, width, height}, white);
            p.fill(recovery_box, black);
        });
        XSync(display.get(), False);
        expect(drew_recovery, "painter must recover and invoke draw callback after a failed resize");
        expect(x11_error_count() == 0, "recovery paint must not trigger any X11 errors");

        std::unique_ptr<XImage, decltype(destroy_image)> recovered_image(
            XGetImage(display.get(), window, 0, 0, width, height, AllPlanes, ZPixmap), destroy_image);
        expect(recovered_image != nullptr, "XGetImage failed for recovery verification");
        const unsigned long recovered_bg = XGetPixel(recovered_image.get(), 0, 0);
        expect(count_ink_pixels(recovered_image.get(), recovery_box, recovered_bg) ==
                   recovery_box.width() * recovery_box.height(),
               "recovery paint should render full recovery box after prior Pixmap failure");

        verify_concurrent_multi_display_error_isolation();

        return 0;
    }

}  // namespace elt::test::desktop
