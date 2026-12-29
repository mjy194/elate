#include <algorithm>
#include <charconv>
#include <cstddef>
#include <elt/core/color.hpp>
#include <elt/core/geom.hpp>
#include <elt/ui/style/style_engine.hpp>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <variant>

#include "css_parser.hpp"

namespace elt::ui::style {
    namespace {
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
        auto parsed_rules = compile_stylesheet_rules(_sheets);
        std::vector<compiled_rule> next_rules;
        next_rules.reserve(parsed_rules.size());
        for (auto &rule : parsed_rules) {
            compiled_rule compiled;
            compiled._classes = std::move(rule._classes);
            compiled._decls.reserve(rule._decls.size());
            for (auto &decl : rule._decls)
                compiled._decls.push_back({std::move(decl._key), std::move(decl._property), std::move(decl._css),
                                           std::move(decl._raw), std::move(decl._origin), std::move(decl._file),
                                           decl._line, std::move(decl._value)});
            next_rules.push_back(std::move(compiled));
        }
        _rules.swap(next_rules);
    }

    void style_engine::load_stylesheet(std::string source, std::string filename, bool built_in) {
        if (filename.size() > 512)
            throw std::invalid_argument("stylesheet filename is too long");
        auto backup = _sheets;
        const auto existing =
            filename.empty() ? _sheets.end() : std::find_if(_sheets.begin(), _sheets.end(), [&](const auto &sheet) {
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
                                       std::vector<authored_decl> inline_decls, std::vector<authored_decl> attr_decls) {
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
            rows.push_back(
                {"inline/" + decl._property, "inline", "JSX style", decl._property, {}, {}, 0, decl._raw, decl._value});
        for (const auto &decl : node._attrs)
            rows.push_back({"prop/" + decl._property,
                            "attribute",
                            "JSX property",
                            decl._property,
                            {},
                            {},
                            0,
                            decl._raw,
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
                        ",\"value\":" + json_prop_value(row._property, row._value) + ",\"raw\":" + json_quote(row._raw);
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
            set_override(
                "spacing/" + std::string(property),
                override_entry{std::string(property), std::nullopt, group_sig(property), compact_spacing(*edges)});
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
            node._masks.insert_or_assign(key,
                                         mask_entry{op == "delete" ? "deleted" : "disabled", row_sig(row_it->second)});
        }
        ++_revision;
        return true;
    }

}  // namespace elt::ui::style
