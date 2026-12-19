#include <algorithm>
#include <cmath>
#include <elt/ui/ctrl/btn.hpp>
#include <elt/wnd.hpp>
#include <iostream>
#include <stdexcept>

#include "counter_test.hpp"
#include "driver.hpp"

namespace {
    using namespace elt;
    namespace ev = ui::event::wnd;
    namespace driver = test::desktop;
    using core::input::key_code;

    void require(bool pass, const char *message) {
        if (!pass)
            throw std::runtime_error(message);
    }

    void verify_default_close(std::string_view bundle) {
        auto wnd = elt::wnd::create(bundle);
        int closed = 0;
        auto sub = wnd.on<ev::closed>([&](const auto &) {
            ++closed;
        });
        auto policy = wnd.on<ev::close_req>([](const auto &) {
            throw std::runtime_error("an unsubscribed close policy was called");
        });
        policy.reset();
        wnd.show();
        wnd.req_close();
        require(elt::run(wnd) == 0 && closed == 1, "default close with unrelated listener failed");
        wnd.close();
        require(closed == 1, "closed was delivered twice");
    }

    void verify_window_config() {
        auto wnd = elt::wnd::create(R"(
            elt.window.configure('Elate Initial Size', 'none', 320, 200);
            const host = globalThis.__elateReactHost;
            const col = host.create('column');
            const btn = host.create('button');
            host.move(host.root, col);
            host.move(col, btn);
            host.onClick(btn, () => elt.window.configure('Elate Dynamic Title', 'none', 320, 200));
        )");
        const gfx::font_desc code_font{11, gfx::font_weight::normal, gfx::font_family::code};
        for (const float scale : {1.0f, 1.5f}) {
            const auto narrow = wnd.measure_text("iiiiiiii", code_font, scale);
            const auto wide = wnd.measure_text("WWWWWWWW", code_font, scale);
            require(narrow._size._w > 0 && narrow._size._w == wide._size._w,
                    "native measurement discarded the monospace face");
        }
        require(wnd.title() == "Elate Initial Size" && wnd.client_sz() == elt::szf{320, 200},
                "create(bundle) ignored initial window size or title");
        const float dev = wnd.scale();
        wnd.set_ui_scale(0.5f);
        require(std::fabs(wnd.effective_scale() - dev * 0.5f) < 0.001f, "effective_scale did not combine scales");
        require(wnd.to_physical({100.0f, 50.0f}) ==
                    elt::pt{static_cast<int>(std::lround(100.0f * dev)), static_cast<int>(std::lround(50.0f * dev))},
                "to_physical did not use device scale");
        require(wnd.to_ui({100.0f, 50.0f}) == elt::pt{200, 100}, "to_ui did not inverse-map ui_scale");
        for (const float ui_scale : {1.0f, 1.25f, 0.75f}) {
            wnd.set_ui_scale(ui_scale);
            const int top_px = std::max(20, static_cast<int>(std::lround(32.0f * dev)));
            require(wnd.to_ui({24.0f, static_cast<float>(top_px) / dev}, {0, top_px})._y == 0,
                    "to_ui with custom titlebar offset did not map content top to Y=0");
            require(wnd.to_ui({24.0f, static_cast<float>(top_px - 1) / dev}, {0, top_px})._y == -1,
                    "to_ui with custom titlebar offset did not exclude titlebar pixel");
        }
        wnd.set_ui_scale(1.0f);
        int step = 0;
        auto redraw = wnd.on<ev::redraw>([&](const auto &) {
            if (step == 0) {
                step = 1;
                driver::key("Elate Initial Size", key_code::tab, true);
                driver::key("Elate Initial Size", key_code::tab, false);
                driver::key("Elate Initial Size", key_code::enter, true);
                driver::key("Elate Initial Size", key_code::enter, false);
            } else if (wnd.title() == "Elate Dynamic Title")
                wnd.close();
        });
        wnd.show();
        require(elt::run(wnd) == 0 && wnd.title() == "Elate Dynamic Title",
                "dynamic JS title update did not reach native window");
    }

    void verify_x11_dpi() {
        driver::dpi_override dpi;
        if (!dpi.active())
            return;
        dpi.set_dpi(144);
        auto wnd = elt::wnd::create(R"(
            let clicks = 0;
            elt.window.configure('Elate DPI Test', 'none', 320, 200);
            const host = globalThis.__elateReactHost;
            const col = host.create('column');
            const btn = host.create('button');
            host.move(host.root, col);
            host.move(col, btn);
            host.onClick(btn, () => {
                clicks += 1;
                elt.window.configure(clicks === 1 ? 'Elate DPI 1.5x' : 'Elate DPI 2.0x', 'none', 320, 200);
            });
        )");
        require(std::fabs(wnd.scale() - 1.5f) < 0.001f, "X11 backend did not read initial Xft.dpi");
        require(std::fabs(wnd.client_sz()._w - 320.0f) < 1.0f && std::fabs(wnd.client_sz()._h - 200.0f) < 1.0f,
                "X11 backend did not preserve logical client size at 1.5x");
        int step = 0;
        bool dpi_updated = false;
        auto redraw = wnd.on<ev::redraw>([&](const auto &) {
            if (step == 0) {
                step = 1;
                // Physical y=50 is inside the 1.5x button but outside an unscaled 1.0x button.
                driver::button("Elate DPI Test", true, 36, 50);
                driver::button("Elate DPI Test", false, 36, 50);
            } else if (step == 1 && wnd.title() == "Elate DPI 1.5x") {
                step = 2;
                dpi.set_dpi(192);
            } else if (step == 3) {
                step = 4;
                // Physical y=70 is inside the 2.0x button but outside both 1.0x and 1.5x buttons.
                driver::button("Elate DPI 1.5x", true, 48, 70);
                driver::button("Elate DPI 1.5x", false, 48, 70);
            } else if (step == 4 && wnd.title() == "Elate DPI 2.0x")
                wnd.close();
        });
        auto metrics = wnd.on<ev::metrics_changed>([&](const auto &) {
            if (step == 2 && std::fabs(wnd.scale() - 2.0f) < 0.001f) {
                require(std::fabs(wnd.client_sz()._w - 240.0f) < 1.0f && std::fabs(wnd.client_sz()._h - 150.0f) < 1.0f,
                        "X11 backend did not recompute logical size after dynamic DPI change");
                dpi_updated = true;
                step = 3;
            }
        });
        wnd.show();
        require(elt::run(wnd) == 0 && wnd.title() == "Elate DPI 2.0x" && dpi_updated,
                "X11 DPI scaling or dynamic RESOURCE_MANAGER update failed");
    }
}  // namespace

int test_counter_wnd(std::string_view bundle, std::string_view mode) {
    using ui::wnd_decor;
    const auto decor = mode == "--system" ? wnd_decor::system : mode == "--none" ? wnd_decor::none : wnd_decor::custom;
    std::string source = decor == wnd_decor::system ? "globalThis.elateDemoDecorations='system';\n"
                         : decor == wnd_decor::none ? "globalThis.elateDemoDecorations='none';\n"
                                                    : "";
    source.append(bundle);
    auto wnd = elt::wnd::create(source);
    require(wnd.title() == "Elate | React Counter", "create(bundle) ignored JSX title");
    constexpr std::string_view title = "Elate window API test";
    wnd.set_title(title);
    const auto pixel = [&](int value) {
        return static_cast<int>(std::lround(value * wnd.scale()));
    };
    const auto bar = [&] {
        return decor == wnd_decor::custom ? std::max(20, pixel(32)) : 0;
    };
    const auto x = [&] {
        return pixel(24);
    };
    const auto first = [&] {
        return bar() + pixel(24);
    };
    const auto second = [&] {
        return first() + pixel(38) + pixel(8);
    };
    const auto original = wnd.client_sz();
    int stage = 0, closes = 0, closed = 0, second_listener = 0;
    auto redraw = wnd.on<ev::redraw>([&](const auto &) {
        if (stage == 0) {
            stage = 1;
            driver::verify_decor(title, decor);
            driver::key(title, key_code::tab, true);
            driver::key(title, key_code::tab, false);
            driver::button(title, true, x(), second());
            driver::button(title, false, 0, 0);
            driver::button(title, true, x(), second());
            driver::button(title, false, x(), second());
        } else if (stage == 1) {
            stage = 2;
            driver::key(title, key_code::enter, true);
            driver::key(title, key_code::enter, true, true);
            driver::key(title, key_code::enter, false);
        } else if (stage == 3) {
            stage = 4;
            driver::key(title, key_code::space, false);
        } else if (stage == 6) {
            stage = 7;
            if (decor == wnd_decor::custom) {
                const auto close_x = pixel(static_cast<int>(wnd.client_sz()._w)) - pixel(12);
                driver::button(title, true, close_x, pixel(12));
                driver::button(title, false, close_x, pixel(12));
            } else
                driver::close(title);
        }
    });
    auto key = wnd.on<ev::key>([&](const auto &event) {
        if (stage == 4 && event._input._code == key_code::space && event._input._phase == core::input::key_phase::up) {
            require(driver::pixel(title, x(), second(), ui::btn::normal_fill),
                    "keyboard did not activate the same React handler exactly once");
            driver::resize(title, pixel(520), pixel(380));
            return;
        }
        if (stage != 2 || event._input._code != key_code::enter || event._input._phase != core::input::key_phase::up)
            return;
        require(driver::pixel(title, x(), first(), ui::btn::normal_fill) &&
                    !driver::pixel(title, x(), second(), ui::btn::normal_fill),
                "React button did not move after a single click");
        stage = 3;
    });
    auto metrics = wnd.on<ev::metrics_changed>([&](const auto &) {
        if (stage != 4)
            return;
        require(wnd.client_sz() != original, "metrics notification had old dimensions");
        stage = 5;
        driver::close(title);
    });
    auto closing = wnd.on<ev::close_req>([&](const auto &) {
        ++closes;
        require(stage == (closes == 1 ? 5 : 7), "unexpected close request");
        if (closes == 1) {
            stage = 6;
            wnd.req_redraw();
        } else
            wnd.close();
    });
    auto also_closing = wnd.on<ev::close_req>([&](const auto &) {
        require(!closed, "closed arrived before close_req handlers finished");
        ++second_listener;
    });
    auto closed_sub = wnd.on<ev::closed>([&](const auto &) {
        ++closed;
        wnd.close();
    });
    wnd.show();
    require(elt::run(wnd) == 0 && closes == 2 && second_listener == 2 && closed == 1,
            "close refusal or final notification failed");
    verify_default_close(bundle);
    verify_window_config();
    verify_x11_dpi();
    std::cout << "Window API: create/show/run, input, close refusal, default close and subscriptions passed\n";
    return 0;
}
