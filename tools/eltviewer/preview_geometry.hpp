#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <elt/core/geom.hpp>
#include <elt/gfx/painter.hpp>
#include <span>

namespace elt::viewer {

    // Pure geometry for the device preview card. It has no window or React
    // dependency, so hit testing, painting and overlay code share one mapping.
    class preview_geometry final {
        public:
            static float render_scale(std::size_t dpi_index, std::span<const float> dpis) {
                return dpis[dpi_index];
            }

            static elt::sz render_extent(elt::rect viewport, float render_scale) {
                return {gfx::scale_coord(viewport.width(), render_scale),
                        gfx::scale_coord(viewport.height(), render_scale)};
            }

            static elt::pt origin_px(elt::rect preview, elt::rect viewport, float render_scale, float window_scale,
                                     elt::pt pan, int header_height, int gutter) {
                const auto size = render_extent(viewport, render_scale);
                const int available = gfx::scale_coord(preview.width(), window_scale);
                const int border = std::max(1, gfx::scale_coord(1, window_scale));
                const int left = available - size._w >= 2 * border ? (available - size._w) / 2
                                                                   : gfx::scale_coord(gutter, window_scale);
                return {left + gfx::scale_coord(pan._x, window_scale),
                        gfx::scale_coord(44 + gutter + header_height + pan._y, window_scale)};
            }

            static void clamp_pan(elt::rect preview, elt::rect viewport, float render_scale, float window_scale,
                                  int header_height, int gutter, elt::pt &pan) {
                const auto size = render_extent(viewport, render_scale);
                const int width = gfx::unscale_coord(size._w, window_scale);
                const int height = gfx::unscale_coord(size._h, window_scale);
                const int pan_x = width + 2 <= preview.width() ? 0 : std::max(0, width - preview.width() + gutter * 2);
                const int pan_y = std::max(0, height - preview.height() + 2 * gutter + header_height + 1);
                pan._x = std::clamp(pan._x, -pan_x, 0);
                pan._y = std::clamp(pan._y, -pan_y, 0);
            }

            static elt::rect viewport_px(elt::rect preview, elt::rect viewport, float render_scale, float window_scale,
                                         elt::pt pan, int header_height, int gutter) {
                const auto origin =
                    origin_px(preview, viewport, render_scale, window_scale, pan, header_height, gutter);
                const auto size = render_extent(viewport, render_scale);
                return {origin._x, origin._y, origin._x + size._w, origin._y + size._h};
            }

            static elt::rect preview_card_px(elt::rect body, float window_scale, int header_height) {
                const int border = std::max(1, gfx::scale_coord(1, window_scale));
                return {body._left - border, body._top - gfx::scale_coord(header_height, window_scale),
                        body._right + border, body._bottom + border};
            }

            static elt::pt view_pos(elt::pt pixel, elt::rect body, float render_scale, float window_scale,
                                    int header_height, int radius) {
                if (body.contains(pixel)) {
                    const int border = std::max(1, gfx::scale_coord(1, window_scale));
                    const auto card = preview_card_px(body, window_scale, header_height);
                    const elt::rect inner{card._left + border, card._top + border, card._right - border,
                                          card._bottom - border};
                    const int pad = rounded_inset(inner, gfx::scale_coord(radius, window_scale) - border, pixel._y);
                    if (pixel._x < inner._left + pad || pixel._x >= inner._right - pad)
                        return {-1, -1};
                }
                return {gfx::unscale_coord(pixel._x, render_scale, body._left),
                        gfx::unscale_coord(pixel._y, render_scale, body._top)};
            }

            static elt::rect workbench_rect(elt::rect area, elt::rect preview, elt::rect viewport, float render_scale,
                                            float window_scale, elt::pt pan, int header_height, int gutter) {
                const auto origin =
                    origin_px(preview, viewport, render_scale, window_scale, pan, header_height, gutter);
                const auto convert = [&](int dp, int offset) {
                    return gfx::unscale_coord(gfx::scale_coord(dp, render_scale, offset), window_scale);
                };
                return {convert(area._left, origin._x), convert(area._top, origin._y), convert(area._right, origin._x),
                        convert(area._bottom, origin._y)};
            }

        private:
            static int rounded_inset(elt::rect box, int radius, int y) {
                const int r = std::clamp(radius, 0, std::min(box.width(), box.height()) / 2);
                const int edge = std::min(y - box._top, box._bottom - 1 - y);
                if (edge >= r)
                    return 0;
                const double dy = r - edge - 0.5;
                return r - static_cast<int>(std::sqrt(static_cast<double>(r) * r - dy * dy) + 0.5);
            }
    };

}  // namespace elt::viewer
