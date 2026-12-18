#pragma once

#include <cstdint>
#include <elt/core/color.hpp>
#include <elt/core/geom.hpp>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace elt::core {

    class ctrl;

    enum class prop_kind : std::uint8_t { boolean, integer, number, text, color, spacing };

    enum class dirty_flag : std::uint8_t {
        none = 0,
        paint = 1U << 0U,
        layout = 1U << 1U,
    };

    constexpr dirty_flag operator|(dirty_flag lhs, dirty_flag rhs) noexcept {
        return static_cast<dirty_flag>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
    }

    constexpr dirty_flag operator&(dirty_flag lhs, dirty_flag rhs) noexcept {
        return static_cast<dirty_flag>(static_cast<std::uint8_t>(lhs) & static_cast<std::uint8_t>(rhs));
    }

    constexpr bool has_flag(dirty_flag value, dirty_flag mask) noexcept {
        return (value & mask) != dirty_flag::none;
    }

    struct tree_revisions {
            std::uint64_t _layout{};
            std::uint64_t _paint{};
            bool operator==(const tree_revisions &) const = default;
    };

    using prop_value = std::variant<bool, int, double, std::string, elt::color, elt::insets>;

    // CSS hex uses straight RGBA, with alpha last. Accept #RGB[A], #RRGGBB[AA] and transparent at the JS/editor
    // boundary.
    std::optional<elt::color> parse_color(std::string_view);

    std::string format_color(elt::color);

    std::optional<insets> parse_spacing(std::string_view);
    std::string format_spacing(insets);

    constexpr bool prop_matches(prop_kind kind, const prop_value &value) noexcept {
        switch (kind) {
            case prop_kind::boolean:
                return std::holds_alternative<bool>(value);
            case prop_kind::integer:
                return std::holds_alternative<int>(value);
            case prop_kind::number:
                return std::holds_alternative<double>(value);
            case prop_kind::text:
                return std::holds_alternative<std::string>(value);
            case prop_kind::spacing:
                return std::holds_alternative<int>(value) || std::holds_alternative<insets>(value);
            case prop_kind::color:
                return std::holds_alternative<elt::color>(value);
        }
        return false;
    }

    struct prop_desc {
            std::string_view _name;
            prop_kind _kind;
            dirty_flag _impact{dirty_flag::paint};
            bool (*_apply)(ctrl &, const prop_value &){};
            double _min{-std::numeric_limits<double>::infinity()};
            double _max{std::numeric_limits<double>::infinity()};
            prop_value (*_read)(const ctrl &){};
            std::optional<prop_value> _default{};
            bool _style{};
            // Clear optional styles to their native fallback (not the color transparent).
            void (*_unset)(ctrl &){};
    };

    constexpr bool prop_in_range(const prop_desc &prop, double value) noexcept {
        return value >= prop._min && value <= prop._max;
    }

}  // namespace elt::core
