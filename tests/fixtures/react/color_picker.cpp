#include <elt/gfx/gradient.hpp>
#include <elt/runtime/react_host.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

#include "suite.hpp"

namespace elt::test {
    int run_color_picker(const char *path) {
        try {
            std::ifstream source(path, std::ios::binary);
            if (!source)
                throw std::runtime_error("missing picker fixture");
            runtime::react_host host;
            host.evaluate(std::string{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()});
            auto &scene = host.controls();
            const auto refresh = [&] {
                host.drain_ready_tasks();
                scene.layout({0, 0, 255, 303});
            };
            const auto mount = [&](const char *args) {
                host.evaluate(std::string("mountPicker(") + args + ");");
                refresh();
            };
            const auto deliver = [&](const ui::input_result &r) {
                if (r._click)
                    host.click(*r._click);
                if (r._change)
                    scene.dispatch_value(*r._change);
                refresh();
            };
            const auto key = [&](core::input::key_code code, core::input::key_mods mods = {}) {
                auto r = scene.key({code, core::input::key_phase::down, mods});
                deliver(r);
                return r._handled;
            };
            const auto ptr = [&](core::ptr_phase phase, elt::pt pos) {
                deliver(scene.pointer(phase, pos));
            };
            const auto click = [&](int x, int y) {
                ptr(core::ptr_phase::down, {x, y});
                ptr(core::ptr_phase::up, {x, y});
            };
            const auto expect = [&](std::string_view action) {
                host.evaluate("if(actions.at(-1)!=='" + std::string(action) +
                              "')throw Error(JSON.stringify(actions));");
            };
            const auto check = [](bool v, const char *msg) {
                if (!v)
                    throw std::runtime_error(msg);
            };
            using enum core::input::key_code;
            mount("false");
            const auto count_kind = [&](core::node_kind kind) {
                return std::count_if(scene.frame().begin(), scene.frame().end(), [&](const ui::arranged_ctrl &c) {
                    return host.uitree().inspect(c._id)->_kind == kind;
                });
            };
            check(count_kind(core::node_kind::icon_button) == 1, "sampler icon exposed without a capability");
            check(count_kind(core::node_kind::gradient_field) == 4,
                  "missing spectrum, hue, opacity or circular preview");
            // The common brush samples device coordinates at both DPRs; compositing a half-alpha stop
            // must return different shades on the two checker tiles.
            gfx::gradient brush;
            brush._stops[0] = {255, 0, 0, 128};
            brush._cell = 4;
            check(brush.pixel_at({0, 0, 20, 10}, 0, 0) != brush.pixel_at({0, 0, 20, 10}, 4, 0),
                  "checker discarded partial alpha");
            brush._cell = 0;
            brush._count = 2;
            brush._stops[0] = {255, 255, 255};
            brush._stops[1] = {255, 0, 0};
            brush._bottom = {0, 0, 0};
            for (const int size : {128, 192}) {
                const elt::rect box{0, 0, size, size};
                check(brush.pixel_at(box, 0, 0) == gfx::color{255, 255, 255} &&
                          brush.pixel_at(box, size - 1, 0) == gfx::color{255, 0, 0} &&
                          brush.pixel_at(box, size - 1, size - 1) == gfx::color{0, 0, 0},
                      "nonlinear spectrum corner");
            }
            check(!key(digit_1), "unfocused picker captured a key");
            key(tab);
            for (auto k : {digit_1, digit_2, a, b, e, f})
                check(key(k), "HEX input lost");
            key(enter);
            expect("commit:#12ABEF");
            mount("false, '#884444'");
            click(15, 151);
            host.evaluate("if(typeof sampleResult!=='undefined')throw Error('untrusted sampler installed');");
            // Top-right of the full width plane = pure hue; drag outside to bottom left = black.
            ptr(core::ptr_phase::down, {253, 1});
            expect("preview:#FF0000");
            ptr(core::ptr_phase::move, {-40, 400});
            expect("preview:#000000");
            ptr(core::ptr_phase::up, {-40, 400});
            key(escape);
            expect("cancel");
            mount("true");
            check(count_kind(core::node_kind::icon_button) == 2, "missing injected sampling affordance");
            click(17, 151);
            expect("preview:#13579B");
            // The injected result is live, not committed. The caller owns closing/rollback.
            host.evaluate("if(!pickerRef.current.confirm())throw Error('ref.confirm failed');");
            expect("commit:#13579B");
            mount("'delayed'");
            click(18, 152);
            key(escape);
            expect("cancel");
            mount("false, '#445566'");
            host.evaluate("sampleResult('#FFFFFF')");
            refresh();
            expect("cancel");
            click(234, 186);
            click(195, 241);  // RGB from the overlay menu.
            click(96, 186);
            for (auto k : {digit_2, digit_5, digit_5, space, digit_0, space, digit_0})
                key(k);
            key(enter);
            expect("commit:#FF0000");
            mount("false");
            click(234, 186);
            click(195, 265);  // HSL
            click(96, 186);
            for (auto k : {digit_1, digit_2, digit_0, space, digit_1, digit_0, digit_0, percent, space, digit_5,
                           digit_0, percent})
                key(k);
            key(enter);
            expect("commit:#00FF00");
            host.evaluate(
                "if(formats.at(-1)!=='HSL' || presentation.at(-1)!=='hsl(120deg 100% 50%)')throw "
                "Error(JSON.stringify(presentation));");
            mount("false, '#102030', 'RGB'");
            host.evaluate("if(presentation.at(-1)!=='rgb(16 32 48)')throw Error('initial format lost');");
            mount("false, '#0037B0'");
            click(161, 158);
            expect("preview:#0037B080");
            click(230, 283);
            expect("preview:#000000");  // last cell is really selectable
            mount("false, '#AABBCC55'");
            host.evaluate("if(!pickerRef.current.confirm()) throw Error('alpha reopen failed');");
            expect("commit:#AABBCC55");
            mount("false");
            key(tab);
            key(digit_1);
            key(enter);
            host.evaluate(
                "if(pickerRef.current.confirm()!==false || actions.at(-1)!=='commit:#AABBCC55')throw Error('invalid "
                "draft committed');");
            return 0;
        } catch (const std::exception &error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}  // namespace elt::test
