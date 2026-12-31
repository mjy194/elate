#include <cmath>
#include <elt/gfx/painter.hpp>
#include <elt/ui/ctrl/slider.hpp>
#include <iostream>
#include <limits>
#include <stdexcept>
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

    class slider_painter final : public gfx::painter {
        public:
            void fill(elt::rect area, gfx::color color) override {
                _fills.push_back({area, color});
            }

            void stroke_rect(elt::rect area, gfx::color color, int width) override {
                _strokes.push_back({area, color, width});
            }

            void fill_round_rect(elt::rect area, gfx::color color, int radius) override {
                _round_rects.push_back({area, color, radius});
            }

            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect, std::string_view, gfx::color, gfx::text_align, gfx::font_desc) override {}

            void push_clip(elt::rect) override {}

            void pop_clip() noexcept override {}

            struct fill_call {
                    elt::rect _area;
                    gfx::color _color;
            };

            struct stroke_call {
                    elt::rect _area;
                    gfx::color _color;
                    int _width;
            };

            struct round_rect_call {
                    elt::rect _area;
                    gfx::color _color;
                    int _radius;
            };

            std::vector<fill_call> _fills;
            std::vector<stroke_call> _strokes;
            std::vector<round_rect_call> _round_rects;
    };

    void test_value_and_measure() {
        slider s;
        no_children empty;
        check(s.focusable() && s.accepts_pointer(), "slider accepts focus and pointer");
        check(s.value() == 0.0, "default value is 0");
        check(!s.set_value(std::numeric_limits<double>::quiet_NaN()), "NaN rejected");
        check(!s.set_value(std::numeric_limits<double>::infinity()), "Inf rejected");
        check(s.set_value(0.42) && std::abs(s.value() - 0.42) < 1e-9, "valid value stored");
        check(!s.set_value(0.42), "unchanged value returns false");
        check(s.set_value(2.5) && s.value() == 1.0, "value clamps to 1");
        check(s.set_value(-1.0) && s.value() == 0.0, "value clamps to 0");
        check(s.set_track_only(true) && !s.set_track_only(true), "set_track_only is idempotent");
        check(s.measure({}, {160, 100}, {}, empty) == elt::sz{160, 24}, "natural height is 24");
    }

    void test_paint_branches() {
        slider s;
        s.set_value(0.5);
        {
            slider_painter p;
            s.on_paint(p, {"", true, true}, {0, 0, 0, 0});
            check(p._fills.empty() && p._strokes.empty() && p._round_rects.empty(), "empty box paints nothing");
        }
        {
            slider_painter p;
            s.on_paint(p, {"", true, true}, {0, 0, 100, 24});
            check(p._fills.size() == 3 && p._strokes.size() == 1,
                  "default focused slider draws inactive track, active track, thumb, and focus stroke");
            check(p._strokes[0]._color == gfx::color{0, 55, 176}, "default active accent color");
        }
        {
            slider_painter p;
            s.on_paint(p, {"", false, true}, {0, 0, 100, 24});
            check(p._fills.size() == 3 && p._strokes.empty(), "disabled slider omits focus stroke");
            check(p._fills[2]._color == gfx::color{132, 139, 158}, "disabled slider uses muted color");
        }
        {
            // Narrow height (3px) triggers half > radius branch in default slider paint.
            slider_painter p;
            s.on_paint(p, {"", true, false}, {0, 0, 4, 5});
            check(p._fills.size() >= 3, "narrow slider paints track and thumb without crash");
        }
        {
            s.set_track_only(true);
            slider_painter p;
            s.on_paint(p, {"", true, true}, {0, 0, 100, 10});
            check(p._round_rects.size() == 2 && p._strokes.size() == 1,
                  "track_only without authored background paints default track, fill, and focus ring");
            check(p._round_rects[1]._area.width() == 50, "track_only fill reflects 50% value");
        }
        {
            ctrl_style st;
            st._background = gfx::color{20, 20, 20, 255};
            st._foreground = gfx::color{250, 100, 0, 255};
            s.set_style(st);
            slider_painter p;
            s.on_paint(p, {"", true, false}, {0, 0, 100, 10});
            check(p._round_rects.size() == 1 && p._round_rects[0]._color == *st._foreground && p._strokes.empty(),
                  "track_only with authored background skips default track and uses foreground");
        }
    }

    void test_pointer_and_keys() {
        slider s;
        const elt::rect box{0, 0, 113, 24};  // radius=6 -> first=6, last=106 -> span=100

        check(!s.on_pointer_input(ptr_phase::down, false, {56, 12}, box)._handled, "outside down ignored");
        const auto d1 = s.on_pointer_input(ptr_phase::down, true, {56, 12}, box);
        check(d1._handled && d1._value && std::abs(*d1._value - 0.5) < 1e-6 && std::abs(s.value() - 0.5) < 1e-6,
              "uncontrolled pointer down updates value");
        const auto dup = s.on_pointer_input(ptr_phase::move, true, {56, 12}, box);
        check(dup._handled && !dup._value, "duplicate sample emits no proposal");
        const auto up = s.on_pointer_input(ptr_phase::up, true, {106, 12}, box);
        check(up._handled && up._value && std::abs(*up._value - 1.0) < 1e-6 && s.value() == 1.0,
              "pointer up updates to end of track");
        check(!s.on_pointer_input(ptr_phase::move, true, {20, 12}, box)._handled, "move after up ignored");

        // Controlled mode proposes without mutating _value.
        s.set_controlled(true);
        s.set_value(0.5);
        const auto cd = s.on_pointer_input(ptr_phase::down, true, {26, 12}, box);
        check(cd._handled && cd._value && std::abs(*cd._value - 0.2) < 1e-6 && std::abs(s.value() - 0.5) < 1e-6,
              "controlled drag proposes without mutating committed value");
        const auto cm = s.on_pointer_input(ptr_phase::move, true, {56, 12}, box);
        check(cm._handled && cm._value && std::abs(*cm._value - 0.5) < 1e-6,
              "controlled drag emits proposal even when returning to committed value");
        check(s.on_pointer_input(ptr_phase::cancel, false, {56, 12}, box)._handled, "cancel handled");
        check(!s.on_pointer_input(ptr_phase::move, true, {66, 12}, box)._handled, "cancel stops drag");

        // Keyboard navigation.
        check(!s.on_key({key_code::right, key_phase::down, {._ctrl = true}})._handled, "Ctrl+Right ignored");
        check(!s.on_key({key_code::enter, key_phase::down})._handled, "Enter ignored");
        const auto kr = s.on_key({key_code::right, key_phase::down});
        check(kr._handled && kr._value && std::abs(*kr._value - 0.55) < 1e-6 && std::abs(s.value() - 0.5) < 1e-6,
              "controlled Right proposes +0.05 without mutating");
        const auto ku = s.on_key({key_code::right, key_phase::up});
        check(ku._handled && !ku._value, "key up handled with no proposal");

        s.set_controlled(false);
        check(s.on_key({key_code::left, key_phase::down})._value && std::abs(s.value() - 0.45) < 1e-6,
              "uncontrolled Left steps -0.05");
        check(s.on_key({key_code::down, key_phase::down})._value && std::abs(s.value() - 0.40) < 1e-6,
              "uncontrolled Down steps -0.05");
        check(s.on_key({key_code::up, key_phase::down})._value && std::abs(s.value() - 0.45) < 1e-6,
              "uncontrolled Up steps +0.05");
        check(s.on_key({key_code::home, key_phase::down})._value && s.value() == 0.0, "Home sets 0");
        check(!s.on_key({key_code::home, key_phase::down})._value, "Home at 0 emits no change");
        check(s.on_key({key_code::end, key_phase::down})._value && s.value() == 1.0, "End sets 1");
    }

}  // namespace

int elt::test::run_slider() {
    try {
        test_value_and_measure();
        test_paint_branches();
        test_pointer_and_keys();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
