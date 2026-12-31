#include <cmath>
#include <elt/gfx/painter.hpp>
#include <elt/ui/ctrl/gradient_field.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "suite.hpp"

using namespace elt;
using namespace elt::core::input;
using namespace elt::ui;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    class no_children final : public layout::children {
        public:
            std::size_t count() const noexcept override {
                return 0;
            }

            elt::sz measure(std::size_t, layout::constraints) override {
                throw std::logic_error("unexpected child");
            }

            void arrange(std::size_t, elt::rect) override {
                throw std::logic_error("unexpected child");
            }
    };

    class field_painter final : public gfx::painter {
        public:
            void fill(elt::rect, gfx::color) override {}

            void stroke_rect(elt::rect, gfx::color, int) override {}

            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect, std::string_view, gfx::color, gfx::text_align, gfx::font_desc) override {}

            void push_clip(elt::rect area) override {
                _clips.push_back(area);
                ++_push_count;
            }

            void pop_clip() noexcept override {
                _clips.pop_back();
                ++_pop_count;
            }

            void fill_round_rect(elt::rect area, gfx::color color, int radius) override {
                _round_rects.push_back({area, color, radius});
            }

            void fill_gradient(elt::rect area, const gfx::gradient &brush) override {
                _gradients.push_back({area, brush});
            }

            void outline(elt::rect area, std::span<const gfx::outline_point> pts, gfx::color fill,
                         gfx::color stroke) override {
                _outlines.push_back({area, pts.size(), fill, stroke});
            }

            struct round_rect_call {
                    elt::rect _area;
                    gfx::color _color;
                    int _radius;
            };

            struct gradient_call {
                    elt::rect _area;
                    gfx::gradient _brush;
            };

            struct outline_call {
                    elt::rect _area;
                    std::size_t _points;
                    gfx::color _fill;
                    gfx::color _stroke;
            };

            std::vector<elt::rect> _clips;
            int _push_count{};
            int _pop_count{};
            std::vector<round_rect_call> _round_rects;
            std::vector<gradient_call> _gradients;
            std::vector<outline_call> _outlines;
    };

    void check_throws_invalid(auto &&fn, const char *message) {
        try {
            fn();
        } catch (const std::invalid_argument &) {
            return;
        }
        throw std::runtime_error(message);
    }

    void test_stops_validation() {
        gradient_field field;
        check_throws_invalid(
            [&] {
                field.stops("");
            },
            "empty stops must throw");
        check_throws_invalid(
            [&] {
                field.stops(std::string(129, 'a'));
            },
            "stops exceeding 128 bytes must throw");
        check_throws_invalid(
            [&] {
                field.stops(" #ff0000");
            },
            "leading space must throw");
        check_throws_invalid(
            [&] {
                field.stops("#ff0000  #00ff00");
            },
            "double space must throw");
        check_throws_invalid(
            [&] {
                field.stops("notacolor");
            },
            "invalid color token must throw");
        check_throws_invalid(
            [&] {
                field.stops("#ff0000 #00ff00 #0000ff #ffffff #000000 #111111 #222222 #333333 #444444");
            },
            "more than 8 stops must throw");

        check(field.stops("#ff0000 #00ff00 #0000ff"), "valid multi-stop gradient must succeed");
        check(!field.stops("#ff0000 #00ff00 #0000ff"), "identical stops must return false");
        check(field.stops("#112233"), "single valid stop must update");
        check(field.bottom({10, 20, 30, 128}), "setting bottom color must return true");
        check(!field.bottom({10, 20, 30, 128}), "unchanged bottom color must return false");
        check(field.checker(8), "setting checker must return true");
        check(!field.checker(8), "unchanged checker must return false");
        check(field.checker(999), "checker above 256 must clamp to 256");
        check(!field.checker(256), "checker already clamped at 256");
        check(field.checker(-5), "negative checker must clamp to 0");
        check(!field.checker(0), "checker already clamped at 0");
    }

    void test_axes_position_and_measure() {
        gradient_field field;
        no_children empty;
        check(!field.focusable() && !field.accepts_pointer(), "0-axis gradient_field must be inert");
        check(field.measure({}, {200, 300}, {}, empty) == elt::sz{200, 12}, "0-axis natural height is 12");

        check(field.axes(1) && field.focusable() && field.accepts_pointer(), "1-axis enables input");
        check(!field.axes(1), "unchanged axes returns false");
        check(field.measure({}, {180, 300}, {}, empty) == elt::sz{180, 12}, "1-axis natural height is 12");

        check(field.axes(5), "axes > 2 clamps to 2");
        check(!field.axes(2), "axes already clamped at 2");
        check(field.measure({}, {180, 300}, {}, empty) == elt::sz{180, 128}, "2-axis natural height is 128");

        check(!field.position(std::numeric_limits<double>::quiet_NaN(), false), "NaN position rejected");
        check(!field.position(std::numeric_limits<double>::infinity(), true), "Inf position rejected");
        check(field.position(0.4, false), "valid horizontal position accepted");
        check(!field.position(0.4, false), "unchanged horizontal position returns false");
        check(field.position(2.0, true), "vertical position clamps to 1");
        check(!field.position(1.0, true), "vertical position already clamped at 1");
        check(field.position(-3.0, false), "horizontal position clamps to 0");
        check(!field.position(0.0, false), "horizontal position already clamped at 0");
    }

    void test_paint_branches() {
        gradient_field field;
        field.stops("#ff0000 #0000ff");
        ctrl_style st;
        st._radius = 6;
        st._border_width = 2;
        st._border = gfx::color{12, 34, 56, 255};
        st._background = gfx::color{240, 241, 242, 255};
        field.set_style(st);

        {
            field_painter p;
            field.on_paint(p, {}, {0, 0, 0, 0});
            check(p._gradients.empty(), "empty box must not paint");
        }
        {
            field_painter p;
            field.on_paint(p, {}, {10, 20, 110, 40});
            check(p._gradients.size() == 1 && p._round_rects.empty() && p._outlines.empty(),
                  "0-axis paints only gradient");
            const auto &b = p._gradients[0]._brush;
            check(b._radius == 6 && b._border_width == 2 && b._border == st._border && b._paper == *st._background,
                  "opaque background propagates as paper along with radius and border");
        }
        {
            field.axes(1);
            field.position(0.5, false);
            field_painter p;
            field.on_paint(p, {"", true, false}, {0, 0, 100, 20});
            check(p._gradients.size() == 1 && p._round_rects.size() == 1 && p._outlines.empty(),
                  "unfocused 1-axis draws thumb without focus ring");
            check(p._round_rects[0]._color == gfx::color{0, 117, 255} && p._round_rects[0]._radius == 7,
                  "default 1-axis thumb uses accent color and radius 7");
        }
        {
            st._foreground = gfx::color{200, 10, 20, 255};
            st._background = gfx::color{240, 241, 242, 128};
            field.set_style(st);
            field.checker(4);
            field_painter p;
            field.on_paint(p, {"", true, true}, {0, 0, 100, 20});
            check(p._round_rects.size() == 1 && p._round_rects[0]._color == *st._foreground &&
                      p._round_rects[0]._radius == 4 && p._outlines.size() == 1,
                  "focused 1-axis with checker and foreground uses radius 4, foreground color, and focus ring");
            check(p._gradients[0]._brush._paper != *st._background, "translucent background must not replace paper");
        }
        {
            field.axes(2);
            field.position(0.25, false);
            field.position(0.75, true);
            field_painter p;
            field.on_paint(p, {"", true, true}, {0, 0, 100, 100});
            check(p._push_count == 1 && p._pop_count == 1 && p._clips.empty(), "2-axis clips to box");
            check(p._outlines.size() == 2 && p._outlines[0]._fill == gfx::color{0, 55, 176} &&
                      p._outlines[1]._fill == gfx::color{255, 255, 255},
                  "focused 2-axis draws blue outer ring and white inner ring");
        }
        {
            field_painter p;
            field.on_paint(p, {"", true, false}, {0, 0, 100, 100});
            check(p._outlines.size() == 2 && p._outlines[0]._fill == gfx::color{26, 27, 35},
                  "unfocused 2-axis draws dark outer ring");
        }
    }

    void test_pointer_and_keys() {
        gradient_field field;
        const elt::rect box{0, 0, 101, 101};

        check(!field.on_pointer_input(ptr_phase::down, true, {50, 50}, box)._handled, "0-axis ignores pointer");
        check(!field.on_key({key_code::right, key_phase::down})._handled, "0-axis ignores keys");

        field.axes(2);
        field.position(0.5, false);
        field.position(0.5, true);

        check(!field.on_pointer_input(ptr_phase::down, false, {10, 10}, box)._handled, "outside down ignored");
        const auto down = field.on_pointer_input(ptr_phase::down, true, {25, 75}, box);
        check(down._handled && down._value && down._y && std::abs(*down._value - 0.25) < 1e-6 &&
                  std::abs(*down._y - 0.75) < 1e-6,
              "2-axis pointer down reports normalized coordinates");
        const auto dup = field.on_pointer_input(ptr_phase::move, true, {25, 75}, box);
        check(dup._handled && !dup._value, "duplicate drag position does not emit redundant value");
        const auto up = field.on_pointer_input(ptr_phase::up, true, {50, 50}, box);
        check(up._handled && up._value && std::abs(*up._value - 0.5) < 1e-6, "pointer up emits final value");
        check(!field.on_pointer_input(ptr_phase::move, true, {60, 60}, box)._handled, "move after up ignored");

        field.on_pointer_input(ptr_phase::down, true, {10, 10}, box);
        check(field.on_pointer_input(ptr_phase::cancel, false, {10, 10}, box)._handled, "cancel handled");
        check(!field.on_pointer_input(ptr_phase::move, true, {20, 20}, box)._handled, "cancel stops drag");

        check(!field.on_key({key_code::right, key_phase::down, {._ctrl = true}})._handled, "Ctrl+Right ignored");
        check(!field.on_key({key_code::enter, key_phase::down})._handled, "unknown key ignored");

        const auto right = field.on_key({key_code::right, key_phase::down});
        check(right._handled && right._value && std::abs(*right._value - 0.51) < 1e-6, "Right steps +0.01");
        const auto shift_left = field.on_key({key_code::left, key_phase::down, {._shift = true}});
        check(shift_left._handled && shift_left._value && std::abs(*shift_left._value - 0.4) < 1e-6,
              "Shift+Left steps -0.1");
        const auto up_2d = field.on_key({key_code::up, key_phase::down});
        check(up_2d._handled && up_2d._y && std::abs(*up_2d._y - 0.49) < 1e-6, "2-axis Up steps y -0.01");
        const auto down_2d = field.on_key({key_code::down, key_phase::down, {._shift = true}});
        check(down_2d._handled && down_2d._y && std::abs(*down_2d._y - 0.6) < 1e-6,
              "2-axis Shift+Down steps y +0.1");
        const auto home = field.on_key({key_code::home, key_phase::down});
        check(home._handled && home._value && *home._value == 0.0, "Home sets x to 0");
        const auto end = field.on_key({key_code::end, key_phase::down});
        check(end._handled && end._value && *end._value == 1.0, "End sets x to 1");
        const auto key_up = field.on_key({key_code::right, key_phase::up});
        check(key_up._handled && !key_up._value, "key up handled without emitting value");

        field.axes(1);
        field.position(0.5, false);
        const auto up_1d = field.on_key({key_code::up, key_phase::down});
        check(up_1d._handled && up_1d._value && std::abs(*up_1d._value - 0.51) < 1e-6, "1-axis Up steps x +0.01");
        const auto down_1d = field.on_key({key_code::down, key_phase::down});
        check(down_1d._handled && down_1d._value && std::abs(*down_1d._value - 0.49) < 1e-6,
              "1-axis Down steps x -0.01");
    }

}  // namespace

int elt::test::run_gradient_field() {
    try {
        test_stops_validation();
        test_axes_position_and_measure();
        test_paint_branches();
        test_pointer_and_keys();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
