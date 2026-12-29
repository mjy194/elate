#pragma once

#include <elt/core/prop.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace elt::ui::style {

    struct parsed_decl {
            std::string _key;
            std::string _property;
            std::string _css;
            std::string _raw;
            std::string _origin;
            std::string _file;
            int _line{};
            core::prop_value _value;
    };

    struct parsed_rule {
            std::vector<std::string> _classes;
            std::vector<parsed_decl> _decls;
    };

    std::string_view trim(std::string_view value);
    std::vector<parsed_rule> compile_stylesheet_rules(const std::vector<stylesheet_input> &sheets);
    std::string json_quote(std::string_view value);
    std::string json_prop_value(std::string_view property, const core::prop_value &value);

}  // namespace elt::ui::style
