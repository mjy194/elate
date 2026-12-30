#include <cstdint>
#include <elt/runtime/desktop.hpp>
#include <elt/wnd.hpp>
#include <iostream>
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
            dpi_override dpi;
            dpi.set_dpi(144);
            color_swatch_target target({320, 64, 440, 144}, {0x24, 0x68, 0xac}, {40, 20, 70, 50}, {0xf0, 0x81, 0x32});
            wnd window(ui::wnd_decor::none, {}, {110, 80});
            std::uint64_t request = 100;
            auto arm = [&] {
                check(window.pick_screen_color(++request), "failed to arm");
                check(!window.pick_screen_color(request + 1000), "duplicate arm");
                check(target.input_captured(), "target could take picker capture");
            };
            auto no_click_through = [&] {
                check(!target.click_leaked(), "click leaked into target");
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
                        target.click(367, 88, mouse_button::left);
                        break;
                    case 2:
                        check(result._status == ev::pick_status::selected && result._rgb == 0xf08132, "foreground RGB");
                        arm();
                        target.press_escape();
                        break;
                    case 3:
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "Esc did not cancel");
                        arm();
                        target.click(367, 88, mouse_button::right);
                        break;
                    case 4:
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "right-click cancellation");
                        arm();
                        window.cancel_screen_pick();
                        break;
                    case 5:
                        check(result._status == ev::pick_status::cancelled && !result._rgb, "explicit cancellation");
                        check(target.capture_released(), "picker capture not released");
                        target.click(367, 88, mouse_button::left);
                        check(target.received_click(), "independent window did not regain input");
                        window.close();
                        break;
                    default:
                        throw std::runtime_error("duplicate result");
                }
            });
            window.show();
            const int ret = runtime::run_desktop(window, {{}, {}, [&](gfx::painter &, elt::rect) {
                                                              if (!started) {
                                                                  started = true;
                                                                  check(window.scale() == 1.5f, "expected 144 DPI");
                                                                  target.verify_fail_closed(window);
                                                                  arm();
                                                                  target.click(330, 78, mouse_button::left);
                                                              }
                                                          }});
            return stage == 5 ? ret : 1;
        } catch (const std::exception &e) {
            std::cerr << e.what() << '\n';
            return 1;
        }
    }
}  // namespace elt::test::desktop
