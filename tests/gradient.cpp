#include <cmath>
#include <elt/gfx/painter.hpp>
#include <iostream>
#include <stdexcept>
#include <vector>

#include "suite.hpp"

using namespace elt;
using namespace elt::gfx;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    class fallback_painter final : public painter {
        public:
            void fill(elt::rect area, color c) override {
                _fills.push_back({area, c});
            }

            void stroke_rect(elt::rect, color, int) override {}

            void draw_line(elt::pt, elt::pt, color, int) override {}

            void draw_text(elt::rect, std::string_view, color, text_align, font_desc) override {}

            void push_clip(elt::rect) override {}

            void pop_clip() noexcept override {}

            struct fill_call {
                    elt::rect _area;
                    color _color;
            };

            std::vector<fill_call> _fills;
    };

    void test_multi_stop_and_checker() {
        gradient g;
        g._stops[0] = color{255, 0, 0, 255};
        g._stops[1] = color{0, 255, 0, 255};
        g._stops[2] = color{0, 0, 255, 255};
        g._count = 3;

        const elt::rect box{0, 0, 101, 11};
        check(g.pixel_at(box, 0, 5) == color{255, 0, 0, 255}, "left edge matches stop 0");
        check(g.pixel_at(box, 50, 5) == color{0, 255, 0, 255}, "midpoint matches stop 1");
        check(g.pixel_at(box, 100, 5) == color{0, 0, 255, 255}, "right edge matches stop 2");

        // Vertical bottom tinting.
        g._bottom = color{0, 0, 0, 255};
        check(g.pixel_at(box, 0, 0) == color{255, 0, 0, 255}, "top row unaffected by bottom tint");
        check(g.pixel_at(box, 0, 10) == color{0, 0, 0, 255}, "bottom row blends fully to opaque bottom");

        // Alpha stop over checkerboard.
        gradient alpha;
        alpha._stops[0] = color{255, 0, 0, 0};
        alpha._count = 1;
        alpha._paper = color{255, 255, 255, 255};
        alpha._check = color{200, 200, 200, 255};
        alpha._cell = 4;
        check(alpha.pixel_at({0, 0, 16, 16}, 0, 0) == alpha._check, "even checker cell uses _check");
        check(alpha.pixel_at({0, 0, 16, 16}, 4, 0) == alpha._paper, "odd checker cell uses _paper");
    }

    void test_rounded_sdf_and_border() {
        gradient g;
        g._stops[0] = color{0, 200, 0, 255};
        g._count = 1;
        g._paper = color{255, 255, 255, 255};
        g._radius = 10;
        g._border_width = 2;
        g._border = color{20, 30, 40, 255};

        const elt::rect box{0, 0, 40, 40};
        // Corner pixel (0, 0) is well outside the r=10 rounded corner, so it blends to _paper.
        check(g.pixel_at(box, 0, 0) == g._paper, "outside rounded corner blends to paper");
        // Center pixel (20, 20) is well inside the interior, so it stays the stop color.
        check(g.pixel_at(box, 20, 20) == color{0, 200, 0, 255}, "interior pixel keeps gradient fill");
        // Top flat edge pixel (20, 0) is inside the 2px border band, so it gets border color.
        check(g.pixel_at(box, 20, 0) == g._border, "top edge pixel within border_width uses border color");

        // Flat border (radius=0, border_width=2) with translucent border.
        gradient flat;
        flat._stops[0] = color{100, 100, 100, 255};
        flat._count = 1;
        flat._border_width = 2;
        flat._border = color{200, 0, 0, 128};
        const auto edge = flat.pixel_at(box, 20, 0);
        check(edge._red > 100 && edge._red < 200 && edge._green < 100,
              "translucent flat border blends over fill");
    }

    void test_fill_gradient_fallback() {
        gradient g;
        g._stops[0] = color{10, 20, 30, 255};
        g._stops[1] = color{210, 220, 230, 255};
        g._count = 2;

        fallback_painter p;
        p.fill_gradient({0, 0, 0, 10}, g);
        check(p._fills.empty(), "empty box emits no fills");

        p.fill_gradient({0, 0, 4, 3}, g);
        check(p._fills.size() == 12, "small 4x3 box emits 12 1x1 pixel fills");
        check(p._fills.front()._color == color{10, 20, 30, 255} && p._fills.back()._color == color{210, 220, 230, 255},
              "fallback fill_gradient evaluates gradient endpoints");

        p._fills.clear();
        p.fill_gradient({0, 0, 1024, 10}, g);
        // dx = (1024 + 511) / 512 = 2 -> 512 horizontal tiles * 10 rows = 5120 fills.
        check(p._fills.size() == 5120 && p._fills[0]._area.width() == 2,
              "large box subsamples horizontally with stride 2");
    }

}  // namespace

int elt::test::run_gradient() {
    try {
        test_multi_stop_and_checker();
        test_rounded_sdf_and_border();
        test_fill_gradient_fallback();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
