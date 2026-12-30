#include "css_parser.hpp"

#include <algorithm>
#include <cstddef>
#include <elt/core/color.hpp>
#include <elt/ui/style/css_value.hpp>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace elt::ui::style {
    namespace {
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

        bool class_name_selector(std::string_view value) {
            if (value.size() < 2 || value.front() != '.' || !ident_start(value[1]))
                return false;
            return std::all_of(value.begin() + 2, value.end(), ident_char);
        }

        std::vector<std::string> split_selectors(std::string_view text) {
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

        std::vector<std::pair<std::string, std::string>> parse_block_decls(std::string_view body, bool variables) {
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

        using var_map = std::map<std::string, std::string, std::less<>>;

        constexpr std::size_t max_resolved_var_length = 64 * 1024;
        constexpr int max_var_depth = 64;

        std::size_t find_matching_paren(std::string_view value, std::size_t open_paren) {
            if (open_paren >= value.size() || value[open_paren] != '(')
                return std::string_view::npos;
            int nesting = 0;
            for (std::size_t i = open_paren; i < value.size(); ++i) {
                if (value[i] == '(')
                    ++nesting;
                else if (value[i] == ')' && --nesting == 0)
                    return i;
            }
            return std::string_view::npos;
        }

        void append_resolved_chunk(std::string &out, std::string_view chunk) {
            if (chunk.size() > max_resolved_var_length - out.size())
                throw std::invalid_argument("Expanded Elate CSS variable exceeds maximum length");
            out.append(chunk);
        }

        std::string resolve_var(std::string_view value, const var_map &vars, var_map &resolved_cache,
                                std::set<std::string, std::less<>> &visiting, int depth = 0) {
            if (depth > max_var_depth)
                throw std::invalid_argument("Excessively nested Elate CSS variable");
            std::string out;
            std::size_t cursor = 0;
            while (cursor < value.size()) {
                const auto start = value.find("var(", cursor);
                if (start == value.npos) {
                    append_resolved_chunk(out, value.substr(cursor));
                    break;
                }
                append_resolved_chunk(out, value.substr(cursor, start - cursor));
                const auto end = find_matching_paren(value, start + 3);
                if (end == value.npos)
                    throw std::invalid_argument("Unterminated Elate CSS variable expression");
                const auto inside = trim(value.substr(start + 4, end - start - 4));
                const auto comma = inside.find(',');
                const auto name = trim(inside.substr(0, comma));
                if (!variable_name(name))
                    throw std::invalid_argument("Invalid Elate CSS variable name");
                const auto found = vars.find(name);
                const auto fallback = comma == inside.npos ? std::string_view{} : trim(inside.substr(comma + 1));
                if (found == vars.end() && fallback.empty())
                    throw std::invalid_argument("Undefined Elate CSS variable: " + std::string(name));
                if (found != vars.end()) {
                    if (const auto cached = resolved_cache.find(name); cached != resolved_cache.end()) {
                        append_resolved_chunk(out, cached->second);
                    } else {
                        if (!visiting.insert(std::string(name)).second)
                            throw std::invalid_argument("Cyclic Elate CSS variable: " + std::string(name));
                        auto replacement = resolve_var(found->second, vars, resolved_cache, visiting, depth + 1);
                        visiting.erase(std::string(name));
                        const auto it = resolved_cache.emplace(std::string(name), std::move(replacement)).first;
                        append_resolved_chunk(out, it->second);
                    }
                } else {
                    if (!visiting.insert(std::string(name)).second)
                        throw std::invalid_argument("Cyclic Elate CSS variable: " + std::string(name));
                    const auto replacement = resolve_var(fallback, vars, resolved_cache, visiting, depth + 1);
                    visiting.erase(std::string(name));
                    append_resolved_chunk(out, replacement);
                }
                cursor = end + 1;
            }
            return out;
        }

        std::string resolve_spacing_vars(std::string_view value, const var_map &vars, var_map &resolved_cache) {
            std::vector<std::string> tokens;
            while (!trim(value).empty()) {
                value = trim(value);
                std::string token;
                if (value.starts_with("var(")) {
                    const auto close = find_matching_paren(value, 3);
                    if (close == std::string_view::npos)
                        throw std::invalid_argument("Malformed Elate CSS spacing variable");
                    const auto end = close + 1;
                    if (end < value.size() && value[end] != ' ' && value[end] != '\t' && value[end] != '\r' &&
                        value[end] != '\n')
                        throw std::invalid_argument("Invalid spacing variable separator");
                    std::set<std::string, std::less<>> visiting;
                    token = resolve_var(value.substr(0, end), vars, resolved_cache, visiting);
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
    }  // namespace

    std::string_view trim(std::string_view value) {
        constexpr std::string_view whitespace = " \t\r\n\f";
        const auto first = value.find_first_not_of(whitespace);
        if (first == value.npos)
            return {};
        return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
    }

    std::string json_quote(std::string_view value) {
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

    std::string json_prop_value(std::string_view property, const core::prop_value &value) {
        if (property == "textAlign") {
            if (const auto *align = std::get_if<int>(&value))
                return json_quote(*align == 0 ? "left" : *align == 1 ? "center" : "right");
        }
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
                    return json_quote(item);
                else if constexpr (std::is_same_v<value_t, elt::color>)
                    return json_quote(core::format_color(item));
                else
                    return json_quote(core::format_spacing(item));
            },
            value);
    }

    std::vector<parsed_rule> compile_stylesheet_rules(const std::vector<stylesheet_input> &sheets) {
        std::map<std::string, std::string, std::less<>> root_vars;
        struct raw_rule {
                std::vector<std::string> _selectors;
                std::vector<std::pair<std::string, std::string>> _decls;
                std::string _filename;
                int _line{};
        };
        std::vector<raw_rule> raw_rules;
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
                const int line = 1 + static_cast<int>(std::count(
                                         clean.begin(), clean.begin() + static_cast<std::ptrdiff_t>(line_offset), '\n'));
                const auto names = split_selectors(selector_text);
                const bool variable_block = std::all_of(names.begin(), names.end(), [](const auto &name) {
                    return name == ":root";
                });
                if (variable_block) {
                    const auto vars = parse_block_decls(std::string_view(clean).substr(open + 1, close - open - 1), true);
                    for (const auto &[key, value] : vars)
                        root_vars.insert_or_assign(key, value);
                } else {
                    for (const auto &name : names)
                        if (!class_name_selector(name))
                            throw std::invalid_argument("Unsupported Elate CSS selector: " + name);
                    raw_rules.push_back({names,
                                         parse_block_decls(std::string_view(clean).substr(open + 1, close - open - 1),
                                                           false),
                                         sheet._filename, line});
                }
                cursor = close + 1;
            }
        }
        std::vector<parsed_rule> compiled_rules;
        compiled_rules.reserve(raw_rules.size());
        var_map resolved_cache;
        for (std::size_t rule_index = 0; rule_index < raw_rules.size(); ++rule_index) {
            const auto &src = raw_rules[rule_index];
            parsed_rule compiled;
            compiled._classes.reserve(src._selectors.size());
            std::string origin;
            for (const auto &sel : src._selectors) {
                compiled._classes.emplace_back(sel.substr(1));
                if (!origin.empty())
                    origin += ", ";
                origin += sel;
            }
            compiled._decls.reserve(src._decls.size());
            for (std::size_t decl_index = 0; decl_index < src._decls.size(); ++decl_index) {
                const auto &[property, raw] = src._decls[decl_index];
                std::set<std::string, std::less<>> visiting;
                const bool is_spacing = property == "padding" || property == "margin" ||
                                        property.starts_with("padding-") || property.starts_with("margin-");
                const auto resolved = is_spacing ? resolve_spacing_vars(raw, root_vars, resolved_cache)
                                                 : resolve_var(raw, root_vars, resolved_cache, visiting);
                const auto parsed = parse_css_value(property, resolved);
                if (!parsed)
                    throw std::invalid_argument("Invalid Elate CSS declaration: " + property + ": " + raw);
                compiled._decls.push_back({"css/" + std::to_string(rule_index) + "/" + std::to_string(decl_index),
                                           parsed->_property, property, raw, origin, src._filename, src._line,
                                           parsed->_value});
            }
            compiled_rules.push_back(std::move(compiled));
        }
        return compiled_rules;
    }

}  // namespace elt::ui::style
