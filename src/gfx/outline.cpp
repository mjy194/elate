#include <algorithm>
#include <array>
#include <cmath>
#include <elt/gfx/painter.hpp>
#include <vector>

namespace elt::gfx {
    namespace {
        struct crossing {
                double _x;
                int _delta;
        };

        unsigned char mix(unsigned char from, unsigned char to, unsigned alpha) {
            return static_cast<unsigned char>((from * (255 - alpha) + to * alpha + 127) / 255);
        }
    }  // namespace

    void draw_outline(painter &target, elt::rect box, std::span<const outline_point> points, color fg, color bg) {
        target.outline(box, points, fg, bg);
    }

    void painter::outline(elt::rect box, std::span<const outline_point> points, color fg, color bg) {
        const auto w = static_cast<std::int64_t>(box._right) - box._left;
        const auto h = static_cast<std::int64_t>(box._bottom) - box._top;
        if (w <= 0 || h <= 0 || w > outline_max_pixels || h > outline_max_pixels || points.size() < 3 ||
            points.size() > outline_max_points || !points.front()._first || !fg._alpha)
            return;
        const int width = static_cast<int>(w), height = static_cast<int>(h);
        // Eight vertical samples; each horizontal span contributes its analytic pixel coverage.
        constexpr int samples = 8;
        std::vector<unsigned char> mask(static_cast<std::size_t>(width * height));
        std::vector<double> coverage(width);
        std::vector<crossing> crossings;
        crossings.reserve(points.size());
        for (int y = 0; y < height; ++y) {
            std::fill(coverage.begin(), coverage.end(), 0.);
            for (int s = 0; s < samples; ++s) {
                const double scan = (y + (s + 0.5) / samples) * outline_extent / height;
                crossings.clear();
                std::size_t first = 0;
                for (std::size_t i = 0; i < points.size(); ++i) {
                    const auto a = points[i];
                    if (a._first)
                        first = i;
                    const auto b = i + 1 < points.size() && !points[i + 1]._first ? points[i + 1] : points[first];
                    if (scan < std::min(a._y, b._y) || scan >= std::max(a._y, b._y))
                        continue;
                    const auto local = a._x + (scan - a._y) * (b._x - a._x) / (b._y - a._y);
                    crossings.push_back({std::clamp(local * width / outline_extent, 0., static_cast<double>(width)),
                                         b._y > a._y ? 1 : -1});
                }
                std::sort(crossings.begin(), crossings.end(), [](const crossing &a, const crossing &b) {
                    return a._x < b._x;
                });
                int winding = 0;
                double start = 0.;
                for (const auto hit : crossings) {
                    if (!winding)
                        start = hit._x;
                    winding += hit._delta;
                    if (winding)
                        continue;
                    for (int x = static_cast<int>(start); x < hit._x; ++x)
                        coverage[x] += std::min<double>(x + 1, hit._x) - std::max<double>(x, start);
                }
            }
            for (int x = 0; x < width; ++x) {
                const auto alpha = std::clamp(std::lround(coverage[x] * fg._alpha / samples), 0L, 255L);
                mask[static_cast<std::size_t>(y * width + x)] = static_cast<unsigned char>(alpha);
            }
        }
        blend_mask(box, mask, fg, bg);
    }

    void painter::fill_round_rect(elt::rect box, color pigment, int radius) {
        round_rect(box, pigment, radius, 0);
    }

    void painter::stroke_round_rect(elt::rect box, color pigment, int radius, int width) {
        if (width <= 0)
            return;
        round_rect(box, pigment, radius, width);
    }

    void painter::round_rect(elt::rect box, color pigment, int radius, int border) {
        const auto w = static_cast<std::int64_t>(box._right) - box._left;
        const auto h = static_cast<std::int64_t>(box._bottom) - box._top;
        if (w <= 0 || h <= 0 || w > std::numeric_limits<int>::max() || h > std::numeric_limits<int>::max() ||
            !pigment._alpha)
            return;
        const int r = std::clamp(radius, 0, static_cast<int>(std::min(w, h) / 2));
        if (!r) {
            if (border)
                stroke_rect(box, pigment, border);
            else
                fill(box, pigment);
            return;
        }
        const bool ring = border > 0 && 2LL * border < std::min(w, h);
        const auto hole =
            ring ? elt::rect{box._left + border, box._top + border, box._right - border, box._bottom - border}
                 : elt::rect{};
        const auto solid = [&](elt::rect area) {
            if (!area.empty())
                fill(area, pigment);
        };
        const auto interior = [&](elt::rect area) {
            const auto cut = area.intersect(hole);
            if (cut.empty()) {
                solid(area);
                return;
            }
            solid({area._left, area._top, area._right, cut._top});
            solid({area._left, cut._bottom, area._right, area._bottom});
            solid({area._left, cut._top, cut._left, cut._bottom});
            solid({cut._right, cut._top, area._right, cut._bottom});
        };
        interior({box._left, box._top + r, box._right, box._bottom - r});
        const double radius_sq = static_cast<double>(r) * r;
        const auto pad_at = [&](double y) {
            const double dy = r - y;
            return r - std::sqrt(std::max(0., radius_sq - dy * dy));
        };
        const auto inner_pad = [&](double y) {
            const double rr = std::max(0, r - border);
            const double dy = std::max(0., r - y);
            return r >= border ? r - std::sqrt(std::max(0., rr * rr - dy * dy)) : static_cast<double>(border);
        };
        // Bound scratch bytes and work for extreme transforms. Preserve the requested arc
        // with at most this many solid scan bands, rather than allocating a full mask.
        constexpr int max_corner = 256;
        if (r > max_corner) {
            int top = 0;
            for (int i = 1; i <= max_corner; ++i) {
                const int next = static_cast<int>(static_cast<std::int64_t>(r) * i / max_corner);
                const auto band = [&](int y, int end) {
                    if (end <= y)
                        return;
                    const double mid = y + (end - y) / 2.;
                    const int pad = static_cast<int>(std::lround(pad_at(mid)));
                    const auto rows = [&](int left, int right) {
                        solid({left, box._top + y, right, box._top + end});
                        solid({left, box._bottom - end, right, box._bottom - y});
                    };
                    if (ring && y >= border) {
                        const int inside = static_cast<int>(std::lround(inner_pad(mid)));
                        rows(box._left + pad, box._left + inside);
                        rows(box._right - inside, box._right - pad);
                    } else
                        rows(box._left + pad, box._right - pad);
                };
                const int split = std::clamp(border, top, next);
                band(top, split);
                band(split, next);
                top = next;
            }
            return;
        }
        interior({box._left + r, box._top, box._right - r, box._top + r});
        interior({box._left + r, box._bottom - r, box._right - r, box._bottom});
        // The middle uses solid fills regardless of its size. Reuse a single bounded
        // corner mask; horizontal coverage is analytic at each vertical subsample.
        constexpr int samples = 8;
        std::vector<unsigned char> coverage(static_cast<std::size_t>(r * r));
        for (int y = 0; y < r; ++y) {
            std::array<double, samples> starts{}, ends{};
            for (int sample = 0; sample < samples; ++sample) {
                const auto sy = y + (sample + 0.5) / samples;
                starts[sample] = pad_at(sy);
                ends[sample] = (ring && sy >= border) ? inner_pad(sy) : r;
            }
            for (int x = 0; x < r; ++x) {
                double area = 0.;
                for (int s = 0; s < samples; ++s)
                    area += std::max(0., std::min(x + 1., ends[s]) - std::max<double>(x, starts[s]));
                coverage[static_cast<std::size_t>(y * r + x)] =
                    static_cast<unsigned char>(std::lround(area * pigment._alpha / samples));
            }
        }
        constexpr color transparent{0, 0, 0, 0};
        const auto corner = [&](int x, int y) {
            blend_mask({x, y, x + r, y + r}, coverage, pigment, transparent);
        };
        const auto flip_rows = [&] {
            for (int y = 0; y < r; ++y)
                std::reverse(coverage.begin() + y * r, coverage.begin() + (y + 1) * r);
        };
        corner(box._left, box._top);
        flip_rows();
        corner(box._right - r, box._top);
        for (int y = 0; y < r / 2; ++y)
            std::swap_ranges(coverage.begin() + y * r, coverage.begin() + (y + 1) * r,
                             coverage.begin() + (r - y - 1) * r);
        corner(box._right - r, box._bottom - r);
        flip_rows();
        corner(box._left, box._bottom - r);
    }

    void painter::blend_mask(elt::rect box, std::span<const unsigned char> mask, color fg, color bg) {
        // Preserve completely uncovered pixels, even when a backdrop hint is provided.
        for (int y = 0; y < box.height(); ++y) {
            const auto row = mask.subspan(static_cast<std::size_t>(y * box.width()), box.width());
            for (int x = 0; x < box.width();) {
                const int start = x;
                const auto alpha = row[x++];
                while (x < box.width() && row[x] == alpha)
                    ++x;
                if (!alpha)
                    continue;
                const color pigment = bg._alpha == 255
                                          ? color{mix(bg._red, fg._red, alpha), mix(bg._green, fg._green, alpha),
                                                  mix(bg._blue, fg._blue, alpha), 255}
                                          : color{fg._red, fg._green, fg._blue, alpha};
                fill({box._left + start, box._top + y, box._left + x, box._top + y + 1}, pigment);
            }
        }
    }
}  // namespace elt::gfx
