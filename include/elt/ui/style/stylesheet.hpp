#pragma once

#include <elt/core/prop.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace elt::ui::style {

    struct stylesheet_input {
            std::string _source;
            std::string _filename;
            bool _built_in{};
    };

    // Parse the supported Elate CSS subset and emit an Inspector-compatible
    // rule/declaration snapshot. Selector matching and declaration cascade are
    // deliberately separate from stylesheet syntax parsing.
    std::string compile_stylesheets(const std::vector<stylesheet_input> &sheets);
    std::string compile_stylesheet(std::string_view source, std::string_view filename);

    struct resolved_declarations {
            std::vector<std::pair<std::string, core::prop_value>> _values;
            std::vector<std::pair<std::string, std::string>> _winners;
    };

    // Resolve canonical declarations in source order while honoring source-key
    // masks. Spacing shorthands/longhands use the same side-winner semantics as
    // native layout application.
    resolved_declarations resolve_declarations(
        const std::vector<std::tuple<std::string, std::string, core::prop_value>> &declarations,
        const std::vector<std::string> &masked_keys);

}  // namespace elt::ui::style
