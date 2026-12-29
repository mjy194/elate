#pragma once

#include <algorithm>
#include <cstddef>
#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace elt::render::x11 {

    inline std::size_t utf8_char_length(std::string_view utf8, std::size_t pos) noexcept {
        if (pos >= utf8.size())
            return 0;
        const auto lead = static_cast<unsigned char>(utf8[pos]);
        if (lead < 0x80u)
            return 1;
        const auto is_cont = [&](std::size_t index) noexcept {
            return index < utf8.size() && (static_cast<unsigned char>(utf8[index]) & 0xc0u) == 0x80u;
        };
        if (lead >= 0xc2u && lead <= 0xdfu) {
            if (is_cont(pos + 1))
                return 2;
            return 1;
        }
        if ((lead & 0xf0u) == 0xe0u) {
            if (is_cont(pos + 1) && is_cont(pos + 2))
                return 3;
            return 1;
        }
        if (lead >= 0xf0u && lead <= 0xf4u) {
            if (is_cont(pos + 1) && is_cont(pos + 2) && is_cont(pos + 3))
                return 4;
            return 1;
        }
        return 1;
    }

    template <class measure_fn>
    std::string elide_utf8_end(std::string_view utf8, int max_width, measure_fn &&measure) {
        if (utf8.empty())
            return {};
        if (max_width <= 0)
            return "...";
        if (measure(utf8) <= max_width)
            return std::string(utf8);

        constexpr std::string_view ellipsis = "...";
        if (measure(ellipsis) > max_width)
            return std::string(ellipsis);

        std::vector<std::size_t> boundaries;
        boundaries.reserve(utf8.size() + 1);
        boundaries.push_back(0);
        for (std::size_t pos = 0; pos < utf8.size();) {
            pos += utf8_char_length(utf8, pos);
            boundaries.push_back(pos);
        }

        std::size_t low = 0;
        std::size_t high = boundaries.size() - 1;
        std::string candidate;
        candidate.reserve(utf8.size() + ellipsis.size());
        while (low + 1 < high) {
            const std::size_t mid = low + (high - low) / 2;
            candidate.assign(utf8.substr(0, boundaries[mid]));
            candidate.append(ellipsis);
            if (measure(std::string_view(candidate)) <= max_width)
                low = mid;
            else
                high = mid;
        }
        candidate.assign(utf8.substr(0, boundaries[low]));
        candidate.append(ellipsis);
        return candidate;
    }

    inline int align_text_x(elt::rect r, int text_width, gfx::text_align align) noexcept {
        if (text_width >= r.width())
            return r._left;
        switch (align) {
            case gfx::text_align::left:
                return r._left;
            case gfx::text_align::center:
                return std::max(r._left, r._left + (r.width() - text_width) / 2);
            case gfx::text_align::right:
                return std::max(r._left, r._right - text_width);
        }
        return r._left;
    }

}  // namespace elt::render::x11
