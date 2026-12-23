#include <algorithm>
#include <array>
#include <charconv>
#include <elt/ui/style/css_value.hpp>
#include <elt/ui/style/style_engine.hpp>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace elt::ui::style {
    namespace {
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

        bool class_name_selector(std::string_view value) {
            if (value.size() < 2 || value.front() != '.' || !ident_start(value[1]))
                return false;
            return std::all_of(value.begin() + 2, value.end(), ident_char);
        }

        std::vector<std::string> split_classes(std::string_view text) {
            std::vector<std::string> out;
            while (!text.empty()) {
                text = trim(text);
                if (text.empty())
                    break;
                const auto end = text.find_first_of(" \t\r\n\f");
                out.emplace_back(text.substr(0, end));
                text = end == text.npos ? std::string_view{} : text.substr(end + 1);
            }
            return out;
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

        std::string resolve_var(std::string_view value, const std::map<std::string, std::string, std::less<>> &vars,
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
            const auto replacement =
                resolve_var(found == vars.end() ? fallback : std::string_view(found->second), vars, visiting, depth + 1);
            visiting.erase(std::string(name));
            return resolve_var(std::string(value.substr(0, start)) + replacement + std::string(value.substr(end + 1)),
                               vars, visiting, depth + 1);
        }

        std::string resolve_spacing_vars(std::string_view value,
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
                    if (end < value.size() && value[end] != ' ' && value[end] != '\t' && value[end] != '\r' &&
                        value[end] != '\n')
                        throw std::invalid_argument("Invalid spacing variable separator");
                    std::set<std::string, std::less<>> visiting;
                    token = resolve_var(value.substr(0, end), vars, visiting);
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

        struct edge_info {
                std::string_view _group;
                int _side{-1};  // -1 = shorthand, 0..3 = Top/Right/Bottom/Left
        };

        std::optional<edge_info> edge_of(std::string_view property) {
            if (property == "padding" || property == "margin")
                return edge_info{property, -1};
            constexpr std::string_view suffixes[]{"Top", "Right", "Bottom", "Left"};
            for (const auto prefix : {std::string_view("padding"), std::string_view("margin")}) {
                if (!property.starts_with(prefix))
                    continue;
                const auto rest = property.substr(prefix.size());
                for (int i = 0; i < 4; ++i)
                    if (rest == suffixes[i])
                        return edge_info{prefix, i};
            }
            return std::nullopt;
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

        std::string format_prop_raw(const core::prop_value &value) {
            return std::visit(
                [](const auto &item) -> std::string {
                    using t = std::remove_cvref_t<decltype(item)>;
                    if constexpr (std::is_same_v<t, bool>)
                        return item ? "true" : "false";
                    else if constexpr (std::is_same_v<t, int>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<t, double>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<t, std::string>)
                        return item;
                    else if constexpr (std::is_same_v<t, elt::color>)
                        return core::format_color(item);
                    else
                        return core::format_spacing(item);
                },
                value);
        }

        std::string json_prop_value(std::string_view property, const core::prop_value &value) {
            if (property == "textAlign") {
                if (const auto *align = std::get_if<int>(&value))
                    return json_quote(*align == 0 ? "left" : *align == 1 ? "center" : "right");
            }
            return std::visit(
                [](const auto &item) -> std::string {
                    using t = std::remove_cvref_t<decltype(item)>;
                    if constexpr (std::is_same_v<t, bool>)
                        return item ? "true" : "false";
                    else if constexpr (std::is_same_v<t, int>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<t, double>)
                        return std::to_string(item);
                    else if constexpr (std::is_same_v<t, std::string>)
                        return json_quote(item);
                    else if constexpr (std::is_same_v<t, elt::color>)
                        return json_quote(core::format_color(item));
                    else
                        return json_quote(core::format_spacing(item));
                },
                value);
        }

        std::optional<int> parse_single_edge(std::string_view raw) {
            raw = trim(raw);
            if (raw.ends_with("px") || raw.ends_with("dp"))
                raw.remove_suffix(2);
            if (raw.empty() || raw.front() < '0' || raw.front() > '9')
                return std::nullopt;
            int value{};
            const auto *end = raw.data() + raw.size();
            const auto [stop, err] = std::from_chars(raw.data(), end, value);
            if (err != std::errc{} || stop != end || value < 0 || value > 32767)
                return std::nullopt;
            return value;
        }

        core::prop_value compact_spacing(elt::insets edges) {
            if (edges == elt::insets::uniform(edges._top))
                return edges._top;
            return edges;
        }
    }  // namespace

    void style_engine::recompile() {
        std::map<std::string, std::string, std::less<>> root_vars;
        struct raw_rule {
                std::vector<std::string> _selectors;
                std::vector<std::pair<std::string, std::string>> _decls;
                std::string _filename;
                int _line{};
        };
        std::vector<raw_rule> parsed_rules;
        for (const auto &sheet : _sheets) {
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
                    parsed_rules.push_back({names,
                                            parse_block_decls(std::string_view(clean).substr(open + 1, close - open - 1),
                                                              false),
                                            sheet._filename, line});
                }
                cursor = close + 1;
            }
        }
        std::vector<compiled_rule> next_rules;
        next_rules.reserve(parsed_rules.size());
        for (std::size_t rule_index = 0; rule_index < parsed_rules.size(); ++rule_index) {
            const auto &src = parsed_rules[rule_index];
            compiled_rule compiled;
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
                const auto resolved =
                    is_spacing ? resolve_spacing_vars(raw, root_vars) : resolve_var(raw, root_vars, visiting);
                const auto parsed = parse_css_value(property, resolved);
                if (!parsed)
                    throw std::invalid_argument("Invalid Elate CSS declaration: " + property + ": " + raw);
                compiled._decls.push_back({"css/" + std::to_string(rule_index) + "/" + std::to_string(decl_index),
                                           parsed->_property, property, raw, origin, src._filename, src._line,
                                           parsed->_value});
            }
            next_rules.push_back(std::move(compiled));
        }
        _rules.swap(next_rules);
    }

    void style_engine::load_stylesheet(std::string source, std::string filename, bool built_in) {
        if (filename.size() > 512)
            throw std::invalid_argument("stylesheet filename is too long");
        auto backup = _sheets;
        const auto existing = filename.empty()
                                  ? _sheets.end()
                                  : std::find_if(_sheets.begin(), _sheets.end(), [&](const auto &sheet) {
                                        return sheet._filename == filename && sheet._built_in == built_in;
                                    });
        if (existing != _sheets.end())
            existing->_source = std::move(source);
        else
            _sheets.push_back({std::move(source), std::move(filename), built_in});
        try {
            recompile();
        } catch (...) {
            _sheets.swap(backup);
            throw;
        }
        ++_revision;
    }

    void style_engine::replace_stylesheets(std::vector<stylesheet_input> sheets) {
        std::vector<stylesheet_input> next;
        for (const auto &sheet : _sheets)
            if (sheet._built_in)
                next.push_back(sheet);
        for (const auto &sheet : sheets)
            if (sheet._filename.size() > 512)
                throw std::invalid_argument("stylesheet filename is too long");
        std::set<std::string, std::less<>> filenames;
        for (const auto &sheet : sheets)
            if (sheet._built_in || (!sheet._filename.empty() && !filenames.insert(sheet._filename).second))
                throw std::invalid_argument("stylesheet replacement contains duplicate filenames");
        auto backup = _sheets;
        next.insert(next.end(), std::make_move_iterator(sheets.begin()), std::make_move_iterator(sheets.end()));
        _sheets = std::move(next);
        try {
            recompile();
        } catch (...) {
            _sheets.swap(backup);
            throw;
        }
        ++_revision;
    }

    void style_engine::clear_stylesheets() {
        std::vector<stylesheet_input> builtins;
        for (const auto &sheet : _sheets)
            if (sheet._built_in)
                builtins.push_back(sheet);
        _sheets.swap(builtins);
        recompile();
        ++_revision;
    }

    void style_engine::set_node_styles(core::node_id id, std::string class_name,
                                       std::vector<authored_decl> inline_decls,
                                       std::vector<authored_decl> attr_decls) {
        if (class_name.size() > 4096)
            throw std::invalid_argument("className is too long");
        auto &record = _nodes[id];
        record._class_name = std::move(class_name);
        record._classes = split_classes(record._class_name);
        record._inline_decls = std::move(inline_decls);
        record._attrs = std::move(attr_decls);
        ++_revision;
    }

    void style_engine::remove_node(core::node_id id) {
        _nodes.erase(id);
    }

    std::vector<core::node_id> style_engine::class_nodes() const {
        std::vector<core::node_id> ids;
        for (const auto &[id, node] : _nodes)
            if (!node._classes.empty())
                ids.push_back(id);
        return ids;
    }

    std::vector<core::node_id> style_engine::node_ids() const {
        std::vector<core::node_id> ids;
        ids.reserve(_nodes.size());
        for (const auto &[id, _] : _nodes)
            ids.push_back(id);
        return ids;
    }

    bool style_engine::has_node(core::node_id id) const noexcept {
        return _nodes.contains(id);
    }

    std::vector<style_engine::trace_row> style_engine::build_authored_rows(const node_record &node) const {
        std::vector<trace_row> rows;
        if (!node._classes.empty()) {
            for (const auto &rule : _rules) {
                const bool matched = std::any_of(rule._classes.begin(), rule._classes.end(), [&](const auto &cls) {
                    return std::find(node._classes.begin(), node._classes.end(), cls) != node._classes.end();
                });
                if (!matched)
                    continue;
                for (const auto &decl : rule._decls)
                    rows.push_back({decl._key, "rule", decl._origin, decl._property, decl._css, decl._file, decl._line,
                                    decl._raw, decl._value});
            }
        }
        for (const auto &decl : node._inline_decls)
            rows.push_back({"inline/" + decl._property, "inline", "JSX style", decl._property, {}, {}, 0, decl._raw,
                            decl._value});
        for (const auto &decl : node._attrs)
            rows.push_back({"prop/" + decl._property, "attribute", "JSX property", decl._property, {}, {}, 0, decl._raw,
                            decl._value});
        return rows;
    }

    void style_engine::prune_and_append_overrides(node_record &node, std::vector<trace_row> &rows) const {
        const auto row_sig = [](const trace_row &row) {
            return "[" + json_quote(row._property) + "," + json_quote(row._origin) + "," +
                   (row._file.empty() ? "null" : json_quote(row._file)) + "," + json_quote(row._raw) + "]";
        };
        const auto group_sig = [&](std::string_view group) {
            std::string sig{"["};
            bool first = true;
            for (const auto &row : rows) {
                const auto edge = edge_of(row._property);
                if (!edge || edge->_group != group)
                    continue;
                if (!first)
                    sig += ',';
                first = false;
                sig += "[" + json_quote(row._key) + "," + row_sig(row) + "]";
            }
            return sig + "]";
        };

        std::map<std::string, trace_row, std::less<>> live;
        for (const auto &row : rows)
            live.insert_or_assign(row._key, row);

        const auto authored_count = rows.size();
        const auto authored_group_sig = [&](std::string_view group) {
            std::string sig{"["};
            bool first = true;
            for (std::size_t i = 0; i < authored_count; ++i) {
                const auto &row = rows[i];
                const auto edge = edge_of(row._property);
                if (!edge || edge->_group != group)
                    continue;
                if (!first)
                    sig += ',';
                first = false;
                sig += "[" + json_quote(row._key) + "," + row_sig(row) + "]";
            }
            return sig + "]";
        };
        static_cast<void>(group_sig);

        std::vector<std::pair<std::string, override_entry>> kept;
        kept.reserve(node._overrides.size());
        for (auto &[key, entry] : node._overrides) {
            std::optional<trace_row> base;
            std::string current_sig;
            if (entry._from) {
                const auto it = live.find(*entry._from);
                if (it == live.end())
                    continue;
                base = it->second;
                current_sig = row_sig(*base);
            } else {
                current_sig = authored_group_sig(entry._property);
            }
            if (current_sig != entry._signature)
                continue;
            trace_row row = base.value_or(trace_row{});
            row._key = key;
            row._property = entry._property;
            row._kind = "spacingOverride";
            row._origin = "Inspector overrides";
            row._raw = format_prop_raw(entry._value);
            row._value = entry._value;
            live.insert_or_assign(key, row);
            rows.push_back(std::move(row));
            kept.emplace_back(std::move(key), std::move(entry));
        }
        node._overrides.swap(kept);

        std::erase_if(node._masks, [&](const auto &item) {
            const auto it = live.find(item.first);
            return it == live.end() || row_sig(it->second) != item.second._signature;
        });
    }

    resolved_node_style style_engine::resolve(core::node_id id, bool with_trace) {
        resolved_node_style result;
        const auto it = _nodes.find(id);
        if (it == _nodes.end()) {
            if (with_trace)
                result._trace_json = "[]";
            return result;
        }
        auto &node = it->second;
        auto rows = build_authored_rows(node);
        prune_and_append_overrides(node, rows);

        std::vector<std::tuple<std::string, std::string, core::prop_value>> decls;
        decls.reserve(rows.size());
        for (const auto &row : rows)
            decls.emplace_back(row._key, row._property, row._value);
        std::vector<std::string> masked_keys;
        masked_keys.reserve(node._masks.size());
        for (const auto &[key, _] : node._masks)
            masked_keys.push_back(key);

        const auto resolved = resolve_declarations(decls, masked_keys);
        for (const auto &[prop, val] : resolved._values)
            result._values.insert_or_assign(prop, val);

        if (with_trace) {
            std::map<std::string, std::string, std::less<>> winners;
            for (const auto &[k, v] : resolved._winners)
                winners.insert_or_assign(k, v);
            std::string json{"["};
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (i)
                    json += ',';
                const auto &row = rows[i];
                const auto edge = edge_of(row._property);
                int total_keys = 1;
                int active_keys = 0;
                if (!edge) {
                    const auto w = winners.find(row._property);
                    active_keys = w != winners.end() && w->second == row._key ? 1 : 0;
                } else if (edge->_side < 0) {
                    total_keys = 4;
                    for (int s = 0; s < 4; ++s) {
                        const auto w = winners.find(std::string(edge->_group) + std::to_string(s));
                        if (w != winners.end() && w->second == row._key)
                            ++active_keys;
                    }
                } else {
                    const auto w = winners.find(std::string(edge->_group) + std::to_string(edge->_side));
                    active_keys = w != winners.end() && w->second == row._key ? 1 : 0;
                }
                std::string_view state_str;
                if (const auto m = node._masks.find(row._key); m != node._masks.end())
                    state_str = m->second._mode;
                else if (active_keys == total_keys)
                    state_str = "active";
                else if (active_keys > 0)
                    state_str = "partial";
                else
                    state_str = "overridden";

                json += "{\"key\":" + json_quote(row._key) + ",\"property\":" + json_quote(row._property) +
                        ",\"value\":" + json_prop_value(row._property, row._value) +
                        ",\"raw\":" + json_quote(row._raw);
                if (!row._css.empty())
                    json += ",\"css\":" + json_quote(row._css);
                json += ",\"kind\":" + json_quote(row._kind) + ",\"origin\":" + json_quote(row._origin);
                if (!row._file.empty())
                    json += ",\"file\":" + json_quote(row._file) + ",\"line\":" + std::to_string(row._line);
                if (edge)
                    json += ",\"group\":" + json_quote(edge->_group) + ",\"side\":" + std::to_string(edge->_side);
                json += ",\"state\":" + json_quote(state_str) + "}";
            }
            json += "]";
            result._trace_json = std::move(json);
        }
        return result;
    }

    bool style_engine::apply_command(core::node_id id, std::string_view command) {
        const auto it = _nodes.find(id);
        if (it == _nodes.end())
            return false;
        auto &node = it->second;
        auto authored = build_authored_rows(node);
        auto rows = authored;
        prune_and_append_overrides(node, rows);

        const auto row_sig = [](const trace_row &row) {
            return "[" + json_quote(row._property) + "," + json_quote(row._origin) + "," +
                   (row._file.empty() ? "null" : json_quote(row._file)) + "," + json_quote(row._raw) + "]";
        };
        const auto group_sig = [&](std::string_view group) {
            std::string sig{"["};
            bool first = true;
            for (const auto &row : authored) {
                const auto edge = edge_of(row._property);
                if (!edge || edge->_group != group)
                    continue;
                if (!first)
                    sig += ',';
                first = false;
                sig += "[" + json_quote(row._key) + "," + row_sig(row) + "]";
            }
            return sig + "]";
        };
        std::map<std::string, trace_row, std::less<>> live;
        for (const auto &row : rows)
            live.insert_or_assign(row._key, row);

        const auto set_override = [&](std::string key, override_entry entry) {
            std::erase_if(node._overrides, [&](const auto &pair) {
                return pair.first == key;
            });
            node._overrides.emplace_back(key, std::move(entry));
            node._masks.erase(key);
        };

        if (command == "reset") {
            if (node._masks.empty() && node._overrides.empty())
                return false;
            node._masks.clear();
            node._overrides.clear();
            ++_revision;
            return true;
        }
        if (command.starts_with("spacing:")) {
            const auto split = command.find('\n', 8);
            if (split == command.npos)
                return false;
            const auto property = command.substr(8, split - 8);
            if (property != "padding" && property != "margin")
                return false;
            const auto edges = core::parse_spacing(command.substr(split + 1));
            if (!edges)
                return false;
            set_override("spacing/" + std::string(property),
                         override_entry{std::string(property), std::nullopt, group_sig(property),
                                        compact_spacing(*edges)});
            ++_revision;
            return true;
        }
        if (command.starts_with("edge:")) {
            const auto split = command.find('\n', 5);
            if (split == command.npos)
                return false;
            const auto key = std::string(command.substr(5, split - 5));
            const auto row_it = live.find(key);
            if (row_it == live.end())
                return false;
            const auto edge = edge_of(row_it->second._property);
            const auto value = parse_single_edge(command.substr(split + 1));
            if (!edge || edge->_side < 0 || !value)
                return false;
            std::string from = key;
            for (const auto &[ov_key, ov] : node._overrides)
                if (ov_key == key && ov._from) {
                    from = *ov._from;
                    break;
                }
            const auto base_it = live.find(from);
            if (base_it == live.end())
                return false;
            set_override("edge/" + row_it->second._property,
                         override_entry{row_it->second._property, from, row_sig(base_it->second), *value});
            ++_revision;
            return true;
        }
        const auto sep = command.find(':');
        if (sep == command.npos)
            return false;
        const auto op = command.substr(0, sep);
        const auto key = std::string(command.substr(sep + 1));
        const auto row_it = live.find(key);
        if (row_it == live.end() || (op != "toggle" && op != "delete"))
            return false;
        const auto ov_it = std::find_if(node._overrides.begin(), node._overrides.end(), [&](const auto &pair) {
            return pair.first == key;
        });
        if (op == "delete" && ov_it != node._overrides.end()) {
            node._overrides.erase(ov_it);
            node._masks.erase(key);
        } else if (op == "toggle" && node._masks.contains(key)) {
            node._masks.erase(key);
        } else {
            node._masks.insert_or_assign(
                key, mask_entry{op == "delete" ? "deleted" : "disabled", row_sig(row_it->second)});
        }
        ++_revision;
        return true;
    }

}  // namespace elt::ui::style
