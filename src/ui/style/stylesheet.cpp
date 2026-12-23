#include <algorithm>
#include <array>
#include <cctype>
#include <elt/ui/style/css_value.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace elt::ui::style {
    namespace {
        struct declaration {
                std::string _property;
                std::string _raw;
                std::string _native;
                core::prop_value _value;
                int _line{};
        };
        struct rule {
                std::vector<std::string> _classes;
                std::vector<declaration> _declarations;
                int _line{};
        };

        std::string_view trim(std::string_view value) {
            constexpr std::string_view whitespace = " \t\r\n\f";
            const auto first = value.find_first_not_of(whitespace);
            if (first == value.npos)
                return {};
            return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
        }

        bool ident_start(char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        }

        bool ident_char(char c) {
            return ident_start(c) || (c >= '0' && c <= '9') || c == '-';
        }

        bool variable_name(std::string_view value) {
            if (value.size() < 3 || value.substr(0, 2) != "--" || !ident_start(value[2]))
                return false;
            return std::all_of(value.begin() + 3, value.end(), ident_char);
        }

        bool class_name(std::string_view value) {
            if (value.size() < 2 || value.front() != '.' || !ident_start(value[1]))
                return false;
            return std::all_of(value.begin() + 2, value.end(), ident_char);
        }

        std::string json(std::string_view value) {
            static constexpr char hex[] = "0123456789abcdef";
            std::string out{"\""};
            for (const unsigned char c : value) {
                if (c == '"' || c == '\\') {
                    out += '\\';
                    out += static_cast<char>(c);
                } else if (c < 32) {
                    out += "\\u00";
                    out += hex[c >> 4];
                    out += hex[c & 15];
                } else
                    out += static_cast<char>(c);
            }
            out += '"';
            return out;
        }

        std::string json_value(const core::prop_value &value) {
            return std::visit(
                [](const auto &item) -> std::string {
                    using value_t = std::remove_cvref_t<decltype(item)>;
                    if constexpr (std::is_same_v<value_t, bool>)
                        return item ? "true" : "false";
                    else if constexpr (std::is_same_v<value_t, int>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<value_t, double>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<value_t, std::string>)
                        return json(item);
                    else if constexpr (std::is_same_v<value_t, elt::color>)
                        return json(core::format_color(item));
                    else
                        return json(core::format_spacing(item));
                },
                value);
        }

        std::string wire_value(const css_value &value) {
            if (value._property == "textAlign") {
                const int align = std::get<int>(value._value);
                return json(align == 0 ? "left" : align == 1 ? "center" : "right");
            }
            return json_value(value._value);
        }

        std::vector<std::pair<std::string, std::string>> declarations(std::string_view body, bool variables) {
            std::vector<std::pair<std::string, std::string>> result;
            while (!trim(body).empty()) {
                body = trim(body);
                const auto semi = body.find(';');
                const auto item = trim(body.substr(0, semi));
                body = semi == body.npos ? std::string_view{} : body.substr(semi + 1);
                if (item.empty())
                    continue;
                const auto colon = item.find(':');
                if (colon == item.npos)
                    throw std::invalid_argument("Invalid Elate CSS declaration: " + std::string(item));
                const auto name = trim(item.substr(0, colon));
                const auto value = trim(item.substr(colon + 1));
                if (name.empty() || value.empty() || (variables ? !variable_name(name) : name.starts_with("--")))
                    throw std::invalid_argument("Unsupported or empty Elate CSS declaration: " + std::string(name));
                result.emplace_back(std::string(name), std::string(value));
            }
            return result;
        }

        std::string resolve(std::string_view value, const std::map<std::string, std::string, std::less<>> &vars,
                            std::set<std::string, std::less<>> &visiting, int depth = 0) {
            if (depth > 64)
                throw std::invalid_argument("Excessively nested Elate CSS variable");
            const auto start = value.find("var(");
            if (start == value.npos)
                return std::string(value);
            const auto end = value.find(')', start + 4);
            if (end == value.npos || value.find("var(", start + 4) < end)
                throw std::invalid_argument("Unsupported nested Elate CSS variable expression");
            const auto inside = trim(value.substr(start + 4, end - start - 4));
            const auto comma = inside.find(',');
            const auto name = trim(inside.substr(0, comma));
            if (!variable_name(name))
                throw std::invalid_argument("Invalid Elate CSS variable name");
            const auto found = vars.find(name);
            const auto fallback = comma == inside.npos ? std::string_view{} : trim(inside.substr(comma + 1));
            if (found == vars.end() && fallback.empty())
                throw std::invalid_argument("Undefined Elate CSS variable: " + std::string(name));
            if (!visiting.insert(std::string(name)).second)
                throw std::invalid_argument("Cyclic Elate CSS variable: " + std::string(name));
            const auto replacement = resolve(found == vars.end() ? fallback : std::string_view(found->second), vars,
                                             visiting, depth + 1);
            visiting.erase(std::string(name));
            return resolve(std::string(value.substr(0, start)) + replacement + std::string(value.substr(end + 1)),
                           vars, visiting, depth + 1);
        }

        std::string resolve_spacing(std::string_view value,
                                    const std::map<std::string, std::string, std::less<>> &vars) {
            std::vector<std::string> tokens;
            while (!trim(value).empty()) {
                value = trim(value);
                std::string token;
                if (value.starts_with("var(")) {
                    int nesting = 0;
                    std::size_t end = 0;
                    for (; end < value.size(); ++end) {
                        if (value[end] == '(')
                            ++nesting;
                        else if (value[end] == ')' && --nesting == 0) {
                            ++end;
                            break;
                        }
                    }
                    if (!end || nesting != 0)
                        throw std::invalid_argument("Malformed Elate CSS spacing variable");
                    std::set<std::string, std::less<>> visiting;
                    token = resolve(value.substr(0, end), vars, visiting);
                    value.remove_prefix(end);
                } else {
                    const auto end = value.find_first_of(" \t\r\n");
                    token = std::string(value.substr(0, end));
                    value = end == value.npos ? std::string_view{} : value.substr(end);
                }
                std::string_view rest(token);
                while (!rest.empty()) {
                    const auto split = rest.find_first_of(" \t\r\n");
                    const auto part = trim(rest.substr(0, split));
                    if (!part.empty())
                        tokens.emplace_back(part);
                    rest = split == rest.npos ? std::string_view{} : rest.substr(split + 1);
                }
                if (tokens.size() > 4)
                    throw std::invalid_argument("Elate CSS spacing accepts at most four values");
            }
            std::string joined;
            for (const auto &token : tokens) {
                if (!joined.empty())
                    joined += ' ';
                joined += token;
            }
            return joined;
        }

        std::vector<std::string> selectors(std::string_view text) {
            std::vector<std::string> result;
            while (!trim(text).empty()) {
                text = trim(text);
                const auto comma = text.find(',');
                const auto selector = trim(text.substr(0, comma));
                if (selector.empty())
                    throw std::invalid_argument("Empty Elate CSS selector");
                result.emplace_back(selector);
                text = comma == text.npos ? std::string_view{} : text.substr(comma + 1);
            }
            return result;
        }
    }  // namespace

    std::string compile_stylesheets(const std::vector<stylesheet_input> &sheets) {
        std::map<std::string, std::string, std::less<>> root_vars;
        struct raw_rule {
                std::vector<std::string> _selectors;
                std::vector<std::pair<std::string, std::string>> _decls;
                std::string _filename;
                int _line{};
        };
        std::vector<raw_rule> rules;
        for (const auto &sheet : sheets) {
        std::string clean(sheet._source);
        for (std::size_t start = 0; (start = clean.find("/*", start)) != std::string::npos;) {
            const auto end = clean.find("*/", start + 2);
            if (end == std::string::npos)
                throw std::invalid_argument("Unterminated Elate CSS comment");
            for (auto i = start; i < end + 2; ++i)
                if (clean[i] != '\n')
                    clean[i] = ' ';
            start = end + 2;
        }
        std::size_t cursor = 0;
        while (true) {
            const auto open = clean.find('{', cursor);
            if (open == std::string::npos) {
                if (!trim(std::string_view(clean).substr(cursor)).empty())
                    throw std::invalid_argument("Malformed Elate CSS block");
                break;
            }
            if (clean.find('}', cursor) < open)
                throw std::invalid_argument("Malformed Elate CSS block");
            const auto close = clean.find('}', open + 1);
            if (close == std::string::npos || clean.find('{', open + 1) < close)
                throw std::invalid_argument("Malformed Elate CSS block");
            const auto selector_region = std::string_view(clean).substr(cursor, open - cursor);
            const auto first_selector = selector_region.find_first_not_of(" \t\r\n\f");
            const auto selector_text = trim(selector_region);
            const auto line_offset = cursor + (first_selector == selector_region.npos ? 0 : first_selector);
            const int line = 1 + static_cast<int>(std::count(clean.begin(), clean.begin() +
                                                                   static_cast<std::ptrdiff_t>(line_offset), '\n'));
            const auto names = selectors(selector_text);
            const bool variable_block = std::all_of(names.begin(), names.end(), [](const auto &name) {
                return name == ":root";
            });
            if (variable_block) {
                const auto vars = declarations(std::string_view(clean).substr(open + 1, close - open - 1), true);
                for (const auto &[key, value] : vars)
                    root_vars.insert_or_assign(key, value);
            } else {
                for (const auto &name : names)
                    if (!class_name(name))
                        throw std::invalid_argument("Unsupported Elate CSS selector: " + name);
                rules.push_back({names, declarations(std::string_view(clean).substr(open + 1, close - open - 1), false),
                                 sheet._filename, line});
            }
            cursor = close + 1;
        }
        }
        std::string out{"["};
        bool first_rule = true;
        std::size_t rule_index = 0;
        for (const auto &rule : rules) {
            if (!first_rule)
                out += ',';
            first_rule = false;
            out += "{\"classes\":[";
            for (std::size_t i = 0; i < rule._selectors.size(); ++i) {
                if (i)
                    out += ',';
                out += json(std::string_view(rule._selectors[i]).substr(1));
            }
            out += "],\"declarations\":[";
            bool first_decl = true;
            std::size_t declaration_index = 0;
            std::string origin;
            for (const auto &selector : rule._selectors) {
                if (!origin.empty())
                    origin += ", ";
                origin += selector;
            }
            for (const auto &[property, raw] : rule._decls) {
                std::set<std::string, std::less<>> visiting;
                const auto resolved = property == "padding" || property == "margin" ||
                                              property.starts_with("padding-") || property.starts_with("margin-")
                                          ? resolve_spacing(raw, root_vars)
                                          : resolve(raw, root_vars, visiting);
                const auto parsed = parse_css_value(property, resolved);
                if (!parsed)
                    throw std::invalid_argument("Invalid Elate CSS declaration: " + property + ": " + raw);
                if (!first_decl)
                    out += ',';
                first_decl = false;
                out += "{\"key\":" + json("css/" + std::to_string(rule_index) + "/" +
                                             std::to_string(declaration_index++)) +
                       ",\"property\":" + json(parsed->_property) + ",\"value\":" + wire_value(*parsed) +
                       ",\"raw\":" + json(raw) + ",\"css\":" + json(property) +
                        ",\"kind\":\"rule\",\"origin\":" + json(origin) + ",\"file\":" + json(rule._filename) +
                       ",\"line\":" + std::to_string(rule._line) + "}";
            }
            out += "]}";
            ++rule_index;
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
