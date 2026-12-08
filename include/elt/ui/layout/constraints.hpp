#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <elt/core/geom.hpp>
#include <elt/gfx/font.hpp>
#include <limits>
#include <string_view>

namespace elt::ui::layout {

    // The parent supplies upper bounds, in logical pixels (dp) for the current pass.
    struct constraints {
            int _max_w{}, _max_h{};

            elt::sz fit(elt::sz desired) const noexcept {
                return {std::clamp(desired._w, 0, std::max(0, _max_w)), std::clamp(desired._h, 0, std::max(0, _max_h))};
            }
    };

    inline int scaled(int value, unsigned dpi) noexcept {
        return static_cast<int>(
            std::clamp<std::int64_t>((static_cast<std::int64_t>(value) * std::clamp(dpi, 48u, 768u) + 48) / 96, 0,
                                     std::numeric_limits<int>::max()));
    }

    // Deterministic fallback metrics when no platform text_measurer is attached.
    inline gfx::text_metrics estimate_text(std::string_view utf8, gfx::font_desc font = {}) noexcept {
        if (utf8.empty())
            return {};
        const std::int64_t height = std::clamp<std::int64_t>(font._size_dp, 1, 4096);
        std::int64_t glyphs = 0;
        for (const unsigned char byte : utf8) {
            if ((byte & 0xc0u) != 0x80u)
                ++glyphs;
        }
        const std::int64_t char_w = std::max<std::int64_t>(1, (height * 6 + 5) / 10);
        const std::int64_t max_int = std::numeric_limits<int>::max();
        const int width = static_cast<int>(std::min(max_int, glyphs * char_w));
        return {{width, static_cast<int>(height)}, static_cast<int>((height * 4) / 5)};
    }

    struct measure_ctx {
            const gfx::text_measurer *_measurer{};

            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc font = {}) const {
                return _measurer ? _measurer->measure_text(utf8, font) : estimate_text(utf8, font);
            }
    };

    // The container can measure or place its immediate children without knowing tree storage.
    class children {
        public:
            virtual ~children() = default;
            virtual std::size_t count() const noexcept = 0;
            virtual elt::sz measure(std::size_t index, constraints room) = 0;
            virtual void arrange(std::size_t index, elt::rect bounds) = 0;
    };

}  // namespace elt::ui::layout
