#pragma once

#include <cstdint>
#include <elt/core/color.hpp>
#include <elt/core/geom.hpp>
#include <span>

namespace elt::gfx {
    class painter;

    // A filled icon silhouette in a 960 × 960, top-down view box. Each contour starts at _first
    // and is implicitly closed. Winding, not contour order, determines holes.
    struct outline_point {
            std::int16_t _x{}, _y{};
            bool _first{};
    };

    inline constexpr int outline_extent = 960;
    inline constexpr int outline_max_points = 512;
    inline constexpr int outline_max_pixels = 256;

    // bg is an optional known-opaque, uniform backdrop. Pass transparent black when not known.
    void draw_outline(painter &, elt::rect box, std::span<const outline_point>, color fg, color bg);
}  // namespace elt::gfx
