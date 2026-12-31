#include <array>
#include <iostream>
#include <stdexcept>

#include "preview_geometry.hpp"
#include "suite.hpp"

using namespace elt;
using namespace elt::viewer;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    void test_scale_and_extent() {
        constexpr std::array<float, 3> dpis{1.0f, 1.5f, 2.0f};
        check(preview_geometry::render_scale(1, dpis) == 1.5f, "render_scale selects dpi entry");
        const auto ext = preview_geometry::render_extent({0, 0, 200, 100}, 1.5f);
        check(ext == elt::sz{300, 150}, "render_extent scales viewport dimensions");
    }

    void test_origin_and_pan_clamping() {
        const elt::rect preview{0, 0, 400, 300};
        const elt::rect small_view{0, 0, 200, 100};
        // Centered horizontally when viewport fits in preview.
        const auto centered = preview_geometry::origin_px(preview, small_view, 1.0f, 1.0f, {0, 0}, 28, 16);
        check(centered._x == 100 && centered._y == 44 + 16 + 28, "fitting viewport is centered horizontally");

        elt::pt pan{-50, -50};
        preview_geometry::clamp_pan(preview, small_view, 1.0f, 1.0f, 28, 16, pan);
        check(pan._x == 0 && pan._y == 0, "fitting viewport clamps pan to zero");

        // Overflowing viewport uses gutter and allows negative pan.
        const elt::rect large_view{0, 0, 600, 400};
        const auto overflow = preview_geometry::origin_px(preview, large_view, 1.0f, 1.0f, {-20, -10}, 28, 16);
        check(overflow._x == 16 - 20 && overflow._y == 44 + 16 + 28 - 10,
              "overflowing viewport aligns to gutter plus pan");

        elt::pt big_pan{-1000, -1000};
        preview_geometry::clamp_pan(preview, large_view, 1.0f, 1.0f, 28, 16, big_pan);
        check(big_pan._x == -(600 - 400 + 32) && big_pan._y == -(400 - 300 + 32 + 28 + 1),
              "overflowing viewport clamps negative pan to overflow extent");

        elt::pt pos_pan{50, 50};
        preview_geometry::clamp_pan(preview, large_view, 1.0f, 1.0f, 28, 16, pos_pan);
        check(pos_pan._x == 0 && pos_pan._y == 0, "positive pan clamps to zero");
    }

    void test_card_view_pos_and_workbench_rect() {
        const elt::rect preview{0, 0, 400, 300};
        const elt::rect viewport{0, 0, 200, 100};
        const auto body = preview_geometry::viewport_px(preview, viewport, 2.0f, 1.0f, {0, 0}, 24, 16);
        check(body.width() == 400 && body.height() == 200, "viewport_px uses render_scale");

        const auto card = preview_geometry::preview_card_px(body, 1.0f, 24);
        check(card._left == body._left - 1 && card._top == body._top - 24 && card._right == body._right + 1 &&
                  card._bottom == body._bottom + 1,
              "preview_card_px wraps body with 1px border and header height");

        // Interior point maps back to logical coordinates.
        const auto center = preview_geometry::view_pos({body._left + 20, body._top + 40}, body, 2.0f, 1.0f, 24, 12);
        check(center == elt::pt{10, 20}, "view_pos unscales interior pixel");

        // Bottom-left rounded corner pixel inside body but clipped by card corner radius returns {-1, -1}.
        const auto corner = preview_geometry::view_pos({body._left, body._bottom - 1}, body, 2.0f, 1.0f, 24, 12);
        check(corner == elt::pt{-1, -1}, "rounded corner pixel is excluded");

        const auto wb = preview_geometry::workbench_rect({10, 20, 50, 60}, preview, viewport, 1.5f, 1.5f, {0, 0}, 24,
                                                         16);
        const auto origin = preview_geometry::origin_px(preview, viewport, 1.5f, 1.5f, {0, 0}, 24, 16);
        const int expected_left = gfx::unscale_coord(gfx::scale_coord(10, 1.5f, origin._x), 1.5f);
        const int expected_right = gfx::unscale_coord(gfx::scale_coord(50, 1.5f, origin._x), 1.5f);
        check(wb._left == expected_left && wb._right == expected_right,
              "workbench_rect maps logical rect through render_scale and window_scale");
    }

}  // namespace

int elt::test::run_viewer_geometry() {
    try {
        test_scale_and_extent();
        test_origin_and_pan_clamping();
        test_card_view_pos_and_workbench_rect();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
