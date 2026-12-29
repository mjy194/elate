#include <algorithm>
#include <charconv>
#include <elt/ui/style/css_value.hpp>

namespace elt::ui::style {
    namespace {
        std::string_view trim(std::string_view value) {
            constexpr std::string_view whitespace = " \t\r\n\f";
            const auto first = value.find_first_not_of(whitespace);
            if (first == value.npos)
                return {};
            const auto last = value.find_last_not_of(whitespace);
            return value.substr(first, last - first + 1);
        }

        std::optional<int> integer(std::string_view value, int maximum, bool unit) {
            if (unit && (value.ends_with("px") || value.ends_with("dp")))
                value.remove_suffix(2);
            int result{};
            const auto *end = value.data() + value.size();
            const auto [parsed, error] = std::from_chars(value.data(), end, result);
            if (value.empty() || error != std::errc{} || parsed != end || result < 0 || result > maximum)
                return std::nullopt;
            return result;
        }

        std::optional<css_value> length(std::string_view native, std::string_view value, int maximum) {
            if (const auto parsed = integer(value, maximum, true))
                return css_value{std::string(native), *parsed};
            return std::nullopt;
        }

        std::optional<css_value> spacing(std::string_view property, std::string_view value) {
            const auto edges = core::parse_spacing(value);
            if (!edges)
                return std::nullopt;
            const std::string_view prefix = property.starts_with("padding") ? "padding" : "margin";
            const auto suffix = property.substr(prefix.size());
            if (suffix.empty()) {
                if (*edges == elt::insets::uniform(edges->_top))
                    return css_value{std::string(prefix), edges->_top};
                return css_value{std::string(prefix), *edges};
            }
            if (std::string_view(value).find_first_of(" \t\r\n") != std::string_view::npos)
                return std::nullopt;
            const auto side = suffix == "-top"      ? "Top"
                              : suffix == "-right"  ? "Right"
                              : suffix == "-bottom" ? "Bottom"
                              : suffix == "-left"   ? "Left"
                                                    : nullptr;
            if (!side)
                return std::nullopt;
            const auto native = std::string(prefix) + side;
            if (const auto parsed = integer(value, 32767, true))
                return css_value{native, *parsed};
            return std::nullopt;
        }
    }  // namespace

    std::optional<css_value> parse_css_value(std::string_view property, std::string_view value) {
        if (property == "width")
            return length("width", value, 32767);
        if (property == "height")
            return length("height", value, 32767);
        if (property == "gap")
            return length("gap", value, 32767);
        if (property == "flex-grow") {
            if (const auto parsed = integer(value, 256, false))
                return css_value{"grow", *parsed};
            return std::nullopt;
        }
        if (property == "padding" || property == "margin" || property.starts_with("padding-") ||
            property.starts_with("margin-"))
            return spacing(property, value);
        if (property == "grid-template-columns") {
            auto input = trim(value);
            if (!input.starts_with("repeat(") || !input.ends_with(')'))
                return std::nullopt;
            input.remove_prefix(7);
            input.remove_suffix(1);
            const auto comma = input.find(',');
            if (comma == input.npos || trim(input.substr(comma + 1)) != "1fr")
                return std::nullopt;
            if (const auto parsed = integer(trim(input.substr(0, comma)), 256, false); parsed && *parsed > 0)
                return css_value{"columns", *parsed};
            return std::nullopt;
        }
        if (property == "background-color" || property == "color" || property == "border-color" ||
            property == "-elate-hover-border-color") {
            const auto color = core::parse_color(value);
            if (!color)
                return std::nullopt;
            const auto native = property == "background-color"            ? "backgroundColor"
                                : property == "border-color"              ? "borderColor"
                                : property == "-elate-hover-border-color" ? "hoverBorderColor"
                                                                          : "color";
            return css_value{native, *color};
        }
        if (property == "box-sizing") {
            if (value == "border-box" || value == "-elate-overlay")
                return css_value{"boxSizing", std::string(value)};
            return std::nullopt;
        }
        if (property == "border-width")
            return length("borderWidth", value, 256);
        if (property == "border-radius")
            return length("borderRadius", value, 256);
        if (property == "font-size")
            return length("fontSize", value, 256);
        if (property == "font-family") {
            if (value.size() >= 2 &&
                ((value.front() == '\'' && value.back() == '\'') || (value.front() == '"' && value.back() == '"')))
                value = value.substr(1, value.size() - 2);
            if (value == "system-ui" || value == "Space Mono" || value == "Space Grotesk" || value == "Ubuntu")
                return css_value{"fontFamily", std::string(value)};
            return std::nullopt;
        }
        if (property == "font-weight") {
            if (value == "normal")
                return css_value{"fontWeight", 400};
            if (value == "bold")
                return css_value{"fontWeight", 700};
            if (const auto parsed = integer(value, 700, false);
                parsed && (*parsed == 400 || *parsed == 500 || *parsed == 600 || *parsed == 700))
                return css_value{"fontWeight", *parsed};
            return std::nullopt;
        }
        if (property == "text-align") {
            if (value == "left")
                return css_value{"textAlign", 0};
            if (value == "center")
                return css_value{"textAlign", 1};
            if (value == "right")
                return css_value{"textAlign", 2};
            return std::nullopt;
        }
        return std::nullopt;
    }

}  // namespace elt::ui::style
