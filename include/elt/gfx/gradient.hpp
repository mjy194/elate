#pragma once
#include <array>
#include <elt/core/geom.hpp>

namespace elt::gfx {
    struct color {
            unsigned char _red, _green, _blue, _alpha{255};
            bool operator==(const color &) const = default;
    };

    // An opaque, bounded procedural brush. Stops are evenly spread horizontally;
    // the optional bottom colour interpolates vertically. Transparent stops reveal the checker.
    struct gradient {
            std::array<color, 7> _stops{};
            int _count{1};
            color _bottom{0, 0, 0, 0}, _paper{255, 255, 255}, _check{223, 226, 245};
            int _cell{}, _radius{}, _border_width{};
            color _border{0, 0, 0, 0};
            bool operator==(const gradient &) const = default;
            color pixel_at(elt::rect, int x, int y) const noexcept;
    };
}  // namespace elt::gfx
