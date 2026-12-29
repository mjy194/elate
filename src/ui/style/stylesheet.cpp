#include <array>
#include <cstddef>
#include <elt/core/geom.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <variant>
#include <vector>

#include "css_parser.hpp"

namespace elt::ui::style {

    std::string compile_stylesheets(const std::vector<stylesheet_input> &sheets) {
        const auto rules = compile_stylesheet_rules(sheets);
        std::string out{"["};
        bool first_rule = true;
        for (const auto &rule : rules) {
            if (!first_rule)
                out += ',';
            first_rule = false;
            out += "{\"classes\":[";
            for (std::size_t i = 0; i < rule._classes.size(); ++i) {
                if (i)
                    out += ',';
                out += json_quote(rule._classes[i]);
            }
            out += "],\"declarations\":[";
            bool first_decl = true;
            for (const auto &decl : rule._decls) {
                if (!first_decl)
                    out += ',';
                first_decl = false;
                out += "{\"key\":" + json_quote(decl._key) + ",\"property\":" + json_quote(decl._property) +
                       ",\"value\":" + json_prop_value(decl._property, decl._value) +
                       ",\"raw\":" + json_quote(decl._raw) + ",\"css\":" + json_quote(decl._css) +
                       ",\"kind\":\"rule\",\"origin\":" + json_quote(decl._origin) +
                       ",\"file\":" + json_quote(decl._file) + ",\"line\":" + std::to_string(decl._line) + "}";
            }
            out += "]}";
        }
        return out + "]";
    }

    std::string compile_stylesheet(std::string_view source, std::string_view filename) {
        return compile_stylesheets({stylesheet_input{std::string(source), std::string(filename)}});
    }

    resolved_declarations resolve_declarations(
        const std::vector<std::tuple<std::string, std::string, core::prop_value>> &declarations,
        const std::vector<std::string> &masked_keys) {
        std::set<std::string, std::less<>> masked(masked_keys.begin(), masked_keys.end());
        std::map<std::string, core::prop_value, std::less<>> values;
        std::map<std::string, std::string, std::less<>> winners;
        std::map<std::string, std::array<int, 4>, std::less<>> spacing;
        for (const auto &[key, property, raw] : declarations) {
            if (masked.contains(key))
                continue;
            std::string group;
            int side = -1;
            if (property == "padding" || property == "margin")
                group = property;
            else {
                constexpr std::string_view suffixes[]{"Top", "Right", "Bottom", "Left"};
                for (const auto prefix : {std::string_view("padding"), std::string_view("margin")})
                    for (int index = 0; index < 4; ++index)
                        if (property == std::string(prefix) + std::string(suffixes[index])) {
                            group = std::string(prefix);
                            side = index;
                        }
            }
            if (!group.empty()) {
                const auto *edges = std::get_if<elt::insets>(&raw);
                const int scalar = std::holds_alternative<int>(raw) ? std::get<int>(raw) : 0;
                if (!edges && !std::holds_alternative<int>(raw))
                    throw std::invalid_argument("Spacing declaration requires integer or insets value");
                if (side >= 0 && edges)
                    throw std::invalid_argument("Spacing longhand requires a single edge length");
                auto &current = spacing.try_emplace(group, std::array<int, 4>{}).first->second;
                const int incoming[]{edges ? edges->_top : scalar, edges ? edges->_right : scalar,
                                     edges ? edges->_bottom : scalar, edges ? edges->_left : scalar};
                for (int index = 0; index < 4; ++index)
                    if (side < 0 || side == index) {
                        current[index] = incoming[index];
                        winners.insert_or_assign(group + std::to_string(index), key);
                    }
            } else {
                values.insert_or_assign(property, raw);
                winners.insert_or_assign(property, key);
            }
        }
        for (const auto &[name, edges] : spacing) {
            const elt::insets value{edges[0], edges[1], edges[2], edges[3]};
            if (value == elt::insets::uniform(value._top))
                values.insert_or_assign(name, value._top);
            else
                values.insert_or_assign(name, value);
        }
        resolved_declarations result;
        result._values.reserve(values.size());
        result._winners.reserve(winners.size());
        for (auto &[name, value] : values)
            result._values.emplace_back(name, std::move(value));
        for (auto &[name, key] : winners)
            result._winners.emplace_back(name, std::move(key));
        return result;
    }

}  // namespace elt::ui::style
