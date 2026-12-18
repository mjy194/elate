#pragma once

#include <elt/core/geom.hpp>
#include <string_view>

namespace elt::gfx {

    enum class text_align { left, center, right };

    enum class font_weight { normal, bold, medium, semibold };
    // Native font roles, not embedded assets: code prefers Space Mono, headline Space Grotesk and label Ubuntu.
    // Backends fall back to the system monospace or UI face when the preferred family is unavailable.
    enum class font_family { ui, code, headline, label };

    // Logical font description in 96-DPI pixels (dp).
    struct font_desc {
            int _size_dp = 14;
            font_weight _weight = font_weight::normal;
            font_family _family = font_family::ui;

            bool operator==(const font_desc &) const = default;
    };

    // Measured text box in logical pixels (dp), rounded up so text fits without clipping.
    struct text_metrics {
            elt::sz _size{};
            int _ascent{};
    };

    class text_measurer {
        public:
            virtual ~text_measurer() = default;
            virtual text_metrics measure_text(std::string_view utf8, font_desc = {}) const = 0;
    };

}  // namespace elt::gfx
