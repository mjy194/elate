#pragma once

#include <algorithm>

namespace elt {

    template <class t>
    struct basic_pt {
            t _x{}, _y{};
            constexpr bool operator==(const basic_pt &) const = default;
    };

    template <class t>
    struct basic_sz {
            t _w{}, _h{};
            constexpr bool operator==(const basic_sz &) const = default;
    };

    using pt = basic_pt<int>;
    using sz = basic_sz<int>;
    using ptf = basic_pt<float>;
    using szf = basic_sz<float>;

    // Four logical edge lengths, in CSS clockwise order.
    struct insets {
            int _top{}, _right{}, _bottom{}, _left{};
            constexpr bool operator==(const insets &) const = default;

            static constexpr insets uniform(int n) noexcept {
                return {n, n, n, n};
            }
    };

    // Edges are half-open: [left, right) × [top, bottom).
    struct rect {
            int _left{}, _top{}, _right{}, _bottom{};
            constexpr bool operator==(const rect &) const = default;

            constexpr int width() const noexcept {
                return _right - _left;
            }

            constexpr int height() const noexcept {
                return _bottom - _top;
            }

            constexpr bool empty() const noexcept {
                return _left >= _right || _top >= _bottom;
            }

            constexpr bool contains(pt pos) const noexcept {
                return pos._x >= _left && pos._x < _right && pos._y >= _top && pos._y < _bottom;
            }

            constexpr rect intersect(rect other) const noexcept {
                const rect overlap{std::max(_left, other._left), std::max(_top, other._top),
                                   std::min(_right, other._right), std::min(_bottom, other._bottom)};
                return overlap.empty() ? rect{} : overlap;
            }
    };

}  // namespace elt
