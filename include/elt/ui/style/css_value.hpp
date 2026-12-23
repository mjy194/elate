#pragma once

#include <elt/core/prop.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace elt::ui::style {

    struct css_value {
            std::string _property;
            core::prop_value _value;
            bool operator==(const css_value &) const = default;
    };

    // Parse one supported Elate CSS property value into its canonical native
    // property name and typed value. Selectors/cascade are resolved separately.
    std::optional<css_value> parse_css_value(std::string_view property, std::string_view value);

}  // namespace elt::ui::style
