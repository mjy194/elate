#include <algorithm>
#include <cmath>
#include <elt/gfx/painter.hpp>

namespace elt::gfx {
    namespace {
        color mix(color a, color b, double t) {
            const auto lerp = [t](int from, int to) {
                return static_cast<unsigned char>(std::lround(from + (to - from) * t));
            };
            return {lerp(a._red, b._red), lerp(a._green, b._green), lerp(a._blue, b._blue), 255};
        }

        color over(color a, color bg) {
            return a._alpha == 255 ? a : mix(bg, a, a._alpha / 255.0);
        }
    }  // namespace

    color gradient::pixel_at(elt::rect box, int x, int y) const noexcept {
        const double w = static_cast<double>(box._right) - box._left, h = static_cast<double>(box._bottom) - box._top;
        const double dx = static_cast<double>(x) - box._left, dy = static_cast<double>(y) - box._top;
        const int count = std::clamp(_count, 1, static_cast<int>(_stops.size()));
        const double sx = std::clamp(dx / std::max(1.0, w - 1), 0.0, 1.0) * (count - 1);
        const int ix = static_cast<int>(sx);
        auto paper = _paper;
        if (_cell > 0 && (static_cast<long long>(dx) / _cell + static_cast<long long>(dy) / _cell) % 2 == 0)
            paper = _check;
        auto c = mix(over(_stops[ix], paper), over(_stops[std::min(ix + 1, count - 1)], paper), sx - ix);
        if (_bottom._alpha)
            c = mix(c, _bottom, std::clamp(dy / std::max(h - 1, 1.0), 0.0, 1.0) * (_bottom._alpha / 255.0));
        const double r = std::min({std::max(0.0, static_cast<double>(_radius)), w * .5, h * .5});
        if (r > 0 || _border_width > 0) {
            // Signed distance to the outer boundary covers both the flat and rounded parts.
            const double qx = std::abs(dx + .5 - w * .5) - (w * .5 - r), qy = std::abs(dy + .5 - h * .5) - (h * .5 - r);
            const double dist = std::hypot(std::max(qx, 0.), std::max(qy, 0.)) + std::min(std::max(qx, qy), 0.) - r;
            if (_border_width > 0 && _border._alpha)
                c = mix(c, _border, std::clamp(dist + _border_width + .5, 0.0, 1.0) * (_border._alpha / 255.));
            c = mix(_paper, c, std::clamp(.5 - dist, 0., 1.));
        }
        return c;
    }

    void painter::fill_gradient(elt::rect box, const gradient &brush) {
        if (box.empty())
            return;
        // Fallback for test/third-party painters; real backends rasterize only the device clip.
        const auto w = static_cast<long long>(box._right) - box._left,
                   h = static_cast<long long>(box._bottom) - box._top;
        const auto dx = (w + 511) / 512, dy = (h + 511) / 512;
        for (long long y = box._top; y < box._bottom; y += dy)
            for (long long x = box._left; x < box._right; x += dx)
                fill({static_cast<int>(x), static_cast<int>(y),
                      static_cast<int>(std::min<long long>(box._right, x + dx)),
                      static_cast<int>(std::min<long long>(box._bottom, y + dy))},
                     brush.pixel_at(box, static_cast<int>(x), static_cast<int>(y)));
    }
}  // namespace elt::gfx
