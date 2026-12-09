#pragma once
#include <algorithm>
#include <cstdint>
#include <elt/core/geom.hpp>
#include <limits>

namespace elt::render {
    // Inputs can come from clipped or saturated transforms. Never allocate an image of the full bounds.
    template <class draw_t>
    void opacity_tiles(rect box, draw_t &&draw) {
        for (int y = box._top; y < box._bottom;) {
            const auto end_y =
                static_cast<int>(std::min<std::int64_t>(static_cast<std::int64_t>(y) + 128, box._bottom));
            for (int x = box._left; x < box._right;) {
                const auto end_x =
                    static_cast<int>(std::min<std::int64_t>(static_cast<std::int64_t>(x) + 256, box._right));
                draw(rect{x, y, end_x, end_y});
                x = end_x;
            }
            y = end_y;
        }
    }

    inline rect line_bounds(pt a, pt b, int width) {
        const auto outset = [](int coordinate, std::int64_t delta) {
            return static_cast<int>(std::clamp<std::int64_t>(coordinate + delta, std::numeric_limits<int>::min(),
                                                             std::numeric_limits<int>::max()));
        };
        const auto pad = static_cast<std::int64_t>(width) / 2 + 2;
        return {outset(std::min(a._x, b._x), -pad), outset(std::min(a._y, b._y), -pad),
                outset(std::max(a._x, b._x), pad), outset(std::max(a._y, b._y), pad)};
    }

    constexpr unsigned long blend_channel(unsigned long backdrop, unsigned long source, unsigned opacity) {
        return static_cast<unsigned long>((static_cast<std::uint64_t>(backdrop) * (255 - opacity) +
                                           static_cast<std::uint64_t>(source) * opacity + 127) /
                                          255);
    }
}  // namespace elt::render
