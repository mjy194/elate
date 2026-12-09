#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/keysym.h>

#include <cstdlib>
#include <elt/runtime/desktop.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "driver.hpp"

namespace elt::test::desktop {
    namespace {
        namespace ev = ui::event::wnd;

        void check(bool ok, const char *label) {
            if (!ok)
                throw std::runtime_error(label);
        }
    }  // namespace

    int run_screen_pick() {
        try {
            // Run only on the test X server. The second connection is an independent client.
            dpi_override dpi;
            dpi.set_dpi(144);
            std::unique_ptr<Display, decltype(&XCloseDisplay)> peer(XOpenDisplay(nullptr), XCloseDisplay);
            check(static_cast<bool>(peer), "test display");
            auto *d = peer.get();
            const auto root = DefaultRootWindow(d);
            const auto target = XCreateSimpleWindow(d, root, 320, 64, 120, 80, 0, 0, 0x2468ac);
            const auto child = XCreateSimpleWindow(d, target, 40, 20, 30, 30, 0, 0, 0xf08132);
            XSelectInput(d, target, ButtonPressMask | ButtonReleaseMask);
            XSelectInput(d, child, ButtonPressMask | ButtonReleaseMask);
            XMapWindow(d, child);
            XMapWindow(d, target);
            XSync(d, False);
            wnd window(ui::wnd_decor::none, {}, {110, 80});
            auto click = [&](int x, int y, unsigned button) {
                XTestFakeMotionEvent(d, DefaultScreen(d), x, y, CurrentTime);
                XTestFakeButtonEvent(d, button, True, CurrentTime);
                XTestFakeButtonEvent(d, button, False, CurrentTime);
                XSync(d, False);
            };
            std::uint64_t request = 100;
            auto arm = [&] {
                check(window.pick_screen_color(++request), "failed to arm");
                check(!window.pick_screen_color(request + 1000), "duplicate arm");
                check(XGrabPointer(d, target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                                   CurrentTime) == AlreadyGrabbed,
                      "target could take picker capture");
            };
            auto no_click_through = [&] {
                XSync(d, False);
                XEvent event{};
                check(!XCheckMaskEvent(d, ButtonPressMask | ButtonReleaseMask, &event), "click leaked into target");
            };
            // Simulate another application's keyboard grab: a failed second grab must
            // also release the pointer acquired in the first half of the operation.
            auto check_fail_closed = [&] {
                check(XGrabKeyboard(d, target, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess,
                      "setup external keyboard capture");
                check(!window.pick_screen_color(), "should not claim to have armed");
                check(XGrabPointer(d, target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                                   CurrentTime) == GrabSuccess,
                      "partial grab leaked");
                XUngrabPointer(d, CurrentTime);
                XUngrabKeyboard(d, CurrentTime);
                XSync(d, False);
                // This is a disposable Xvfb test process with an explicitly defined session type.
                setenv("XDG_SESSION_TYPE", "wayland", 1);
                check(!window.can_pick_screen_color() && !window.pick_screen_color(),
                      "XWayland is not a whole-desktop sampler");
                setenv("XDG_SESSION_TYPE", "x11", 1);
            };
            bool started{};
            int stage{};
            auto sub = window.on<ev::screen_pick>([&](const ev::screen_pick &result) {
                no_click_through();
                check(result._request == request, "stale sample or rejected arm changed request identity");
                switch (++stage) {
                    case 1:
                        check(result._status == ev::pick_status::selected && result._rgb == 0x2468ac, "target RGB");
                        arm();
                        click(367, 88, 1);
                        break;
                    case 2: {
                        check(result._status == ev::pick_status::selected && result._rgb == 0xf08132, "foreground RGB");
                        arm();
                        const auto esc = XKeysymToKeycode(d, XK_Escape);
                        XTestFakeKeyEvent(d, esc, True, CurrentTime);
                        XTestFakeKeyEvent(d, esc, False, CurrentTime);
                        XSync(d, False);
                        break;
                    }
                    case 3:
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "Esc did not cancel");
                        arm();
                        click(367, 88, 3);
                        break;
                    case 4:
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "right-click cancellation");
                        arm();
                        window.cancel_screen_pick();
                        break;
                    case 5: {
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "explicit cancellation");
                        check(XGrabPointer(d, target, False, ButtonPressMask, GrabModeAsync, GrabModeAsync, None, None,
                                           CurrentTime) == GrabSuccess,
                              "pointer not released");
                        XUngrabPointer(d, CurrentTime);
                        check(XGrabKeyboard(d, target, False, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess,
                              "keyboard not released");
                        XUngrabKeyboard(d, CurrentTime);
                        XSync(d, False);
                        click(367, 88, 1);
                        XEvent event{};
                        check(XCheckMaskEvent(d, ButtonPressMask, &event) &&
                                  XCheckMaskEvent(d, ButtonReleaseMask, &event),
                              "independent window did not regain input");
                        window.close();
                        break;
                    }
                    default:
                        throw std::runtime_error("duplicate result");
                }
            });
            window.show();
            const int ret = runtime::run_desktop(window, {{}, {}, [&](gfx::painter &, elt::rect) {
                                                              if (!started) {
                                                                  started = true;
                                                                  check(window.scale() == 1.5f, "expected 144 DPI");
                                                                  check_fail_closed();
                                                                  arm();
                                                                  click(330, 78, 1);
                                                              }
                                                          }});
            return stage == 5 ? ret : 1;
        } catch (const std::exception &e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
}  // namespace elt::test::desktop
