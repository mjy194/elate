#include <elt/gfx/painter.hpp>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "suite.hpp"
#include "ui/style/paint_style.hpp"

using namespace elt;
using namespace elt::gfx;
using namespace elt::ui;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    class style_painter final : public painter {
        public:
            void fill(elt::rect, color) override {}

            void stroke_rect(elt::rect area, color c, int width) override {
                _stroke_rects.push_back({area, c, width});
            }

            void fill_round_rect(elt::rect area, color c, int radius) override {
                _fill_round_rects.push_back({area, c, radius});
            }

            void stroke_round_rect(elt::rect area, color c, int radius, int width) override {
                _stroke_round_rects.push_back({area, c, radius, width});
            }

            void draw_line(elt::pt, elt::pt, color, int) override {}

            void draw_text(elt::rect, std::string_view, color, text_align, font_desc) override {}

            void push_clip(elt::rect) override {}

            void pop_clip() noexcept override {}

            struct fill_round_call {
                    elt::rect _area;
                    color _color;
                    int _radius;
            };

            struct stroke_round_call {
                    elt::rect _area;
                    color _color;
                    int _radius;
                    int _width;
            };

            struct stroke_rect_call {
                    elt::rect _area;
                    color _color;
                    int _width;
            };

            std::vector<fill_round_call> _fill_round_rects;
            std::vector<stroke_round_call> _stroke_round_rects;
            std::vector<stroke_rect_call> _stroke_rects;
    };

    void test_empty_box() {
        style_painter p;
        ctrl_style st;
        st._background = color{10, 20, 30, 255};
        st._border_width = 2;
        st._border = color{40, 50, 60, 255};
        paint_style(p, {0, 0, 0, 10}, st);
        check(p._fill_round_rects.empty() && p._stroke_round_rects.empty() && p._stroke_rects.empty(),
              "empty box must not paint");
    }

    void test_collapsed_border_branch() {
        // Branch 1: layout_border() > 0 && inset_box(box, layout_border()).empty()
        ctrl_style st;
        st._border_box = true;
        st._border_width = 4;
        st._radius = 2;
        st._background = color{10, 20, 30, 255};
        st._border = color{200, 100, 50, 128};

        {
            style_painter p;
            paint_style(p, {0, 0, 6, 6}, st);
            check(p._fill_round_rects.size() == 2 && p._fill_round_rects[0]._color == *st._background &&
                      p._fill_round_rects[1]._color == st._border,
                  "collapsed box with translucent border paints background then border");
        }
        {
            st._border._alpha = 255;
            style_painter p;
            paint_style(p, {0, 0, 6, 6}, st);
            check(p._fill_round_rects.size() == 1 && p._fill_round_rects[0]._color == st._border,
                  "collapsed box with opaque border paints border only");
        }
        {
            st._border._alpha = 0;
            style_painter p;
            paint_style(p, {0, 0, 6, 6}, st);
            check(p._fill_round_rects.size() == 1 && p._fill_round_rects[0]._color == *st._background,
                  "collapsed box with transparent border paints background only");
        }
    }

    void test_two_opaque_layers_branch() {
        // Branch 2: opaque border + opaque background -> outer fill_round_rect + inset fill_round_rect
        ctrl_style st;
        st._border_width = 3;
        st._radius = 8;
        st._border = color{1, 2, 3, 255};
        st._background = color{100, 110, 120, 255};

        style_painter p;
        paint_style(p, {10, 20, 110, 70}, st);
        check(p._fill_round_rects.size() == 2 && p._stroke_round_rects.empty() && p._stroke_rects.empty(),
              "opaque border + opaque background draws two nested fill_round_rects");
        check(p._fill_round_rects[0]._area == elt::rect{10, 20, 110, 70} &&
                  p._fill_round_rects[0]._color == st._border && p._fill_round_rects[0]._radius == 8,
              "outer fill uses full box, border color, and full radius");
        check(p._fill_round_rects[1]._area == elt::rect{13, 23, 107, 67} &&
                  p._fill_round_rects[1]._color == *st._background && p._fill_round_rects[1]._radius == 5,
              "inner fill uses inset box, background color, and radius - border");
    }

    void test_translucent_and_stroke_branches() {
        // Branch 3: radius > 0 with translucent background + border -> fill_round_rect + stroke_round_rect
        {
            ctrl_style st;
            st._border_width = 2;
            st._radius = 6;
            st._border = color{10, 20, 30, 200};
            st._background = color{255, 255, 255, 128};

            style_painter p;
            paint_style(p, {0, 0, 50, 30}, st);
            check(p._fill_round_rects.size() == 1 && p._stroke_round_rects.size() == 1 && p._stroke_rects.empty(),
                  "rounded translucent style uses fill_round_rect + stroke_round_rect");
            check(p._stroke_round_rects[0]._radius == 6 && p._stroke_round_rects[0]._width == 2,
                  "stroke_round_rect receives radius and border width");
        }
        // Branch 4: radius == 0 with border only -> stroke_rect
        {
            ctrl_style st;
            st._border_width = 2;
            st._radius = 0;
            st._border = color{10, 20, 30, 255};

            style_painter p;
            paint_style(p, {0, 0, 50, 30}, st);
            check(p._fill_round_rects.empty() && p._stroke_round_rects.empty() && p._stroke_rects.size() == 1,
                  "square border-only style uses stroke_rect");
            check(p._stroke_rects[0]._width == 2 && p._stroke_rects[0]._color == st._border,
                  "stroke_rect receives border width and color");
        }
        // Background only (transparent border) -> early return after background fill.
        {
            ctrl_style st;
            st._border_width = 2;
            st._border = color{10, 20, 30, 0};
            st._background = color{50, 60, 70, 255};

            style_painter p;
            paint_style(p, {0, 0, 50, 30}, st);
            check(p._fill_round_rects.size() == 1 && p._stroke_round_rects.empty() && p._stroke_rects.empty(),
                  "transparent border skips stroke");
        }
    }

}  // namespace

int elt::test::run_paint_style() {
    try {
        test_empty_box();
        test_collapsed_border_branch();
        test_two_opaque_layers_branch();
        test_translucent_and_stroke_branches();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
