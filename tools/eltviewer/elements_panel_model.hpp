#pragma once

#include <algorithm>
#include <cstdint>
#include <elt/runtime/react_host.hpp>
#include <functional>
#include <map>
#include <optional>
#include <string>

#include "elements_controller.hpp"
#include "source_text.hpp"
#include "source_view_controller.hpp"

namespace elt::viewer {

    class elements_panel_model final {
        public:
            using source_location = std::function<const runtime::react_source_location *()>;
            using source_rows = std::function<int()>;
            using indent_fn = std::function<int(const tree_row &)>;
            using visible_fn = std::function<int()>;
            using measure_fn = std::function<int(std::string_view)>;

            std::string build(const elements_controller &elements, const source_view_controller &source_view,
                              std::optional<inspect_id> selected, std::uint64_t epoch, int width, int height,
                              bool search_focus, bool pick, int scroll, bool committing, runtime::react_host *host,
                              std::optional<inspect_id> hover, source_location location, source_rows rows,
                              indent_fn indent, visible_fn visible, measure_fn measure) const {
                const auto num = [](auto value) {
                    return std::to_string(value);
                };
                const auto yes = [](bool value) {
                    return value ? "true" : "false";
                };
                const auto search = elements.search();
                const auto &tree = elements.tree();
                std::string out = "{\"width\":" + num(width) + ",\"height\":" + num(height) +
                                  ",\"epoch\":" + quote(num(epoch)) +
                                  ",\"selected\":" + quote(selected ? num(static_cast<std::uint64_t>(*selected)) : "") +
                                  ",\"search\":" + quote(search) + ",\"searchFocus\":" + yes(search_focus) +
                                  ",\"react\":" + yes(tree.react()) + ",\"pick\":" + yes(pick);
                const auto *loc = location();
                const auto *file = loc && host ? host->inspection_source(loc->_file) : nullptr;
                if (file) {
                    out += ",\"file\":" + quote(file->_path + ":" + num(loc->_line) + ":" + num(loc->_column));
                    if (source_view.node() && source_view.node() == selected) {
                        const int count = rows();
                        const int max_first = std::max(1, static_cast<int>(file->_starts.size()) - count + 1);
                        const int first = std::clamp(source_view.first(), 1, max_first);
                        out += ",\"source\":true,\"line\":" + num(loc->_line) + ",\"lines\":[";
                        for (int line = first; line < first + count && line <= static_cast<int>(file->_starts.size());
                             ++line) {
                            if (line != first)
                                out += ',';
                            const auto columns = std::clamp(width / 4 + 20, 32, 1024);
                            const auto slice = source_slice(file->line(line), source_view.column(), columns);
                            out += '[' + num(line) + ',' + quote(slice) + ']';
                        }
                        return out + "]}";
                    }
                }
                const auto &items = elements.rows();
                const int count = static_cast<int>(items.size()), visible_rows = visible();
                const int track = std::min(visible_rows, 256) * 24;
                const int thumb = visible_rows > 0 && visible_rows < count
                                      ? std::max(12, static_cast<int>(1LL * track * visible_rows / count))
                                      : 0;
                const int top = thumb ? static_cast<int>(1LL * (track - thumb) * scroll / (count - visible_rows)) : 0;
                out += ",\"track\":" + num(track) + ",\"thumb\":" + num(thumb) + ",\"thumbTop\":" + num(top) +
                       ",\"rows\":[";
                std::map<std::string, int, std::less<>> widths;
                const auto measured = [&](std::string_view text) {
                    if (!widths.contains(text))
                        widths.emplace(std::string{text}, measure(text));
                };
                for (const auto *text : {"<", ">", " />", "=", " …", "…", "== $0"})
                    measured(text);
                if (host && !committing) {
                    for (int i = scroll; i < count && i < scroll + std::min(256, visible_rows); ++i) {
                        const auto &row = items[i];
                        const auto &node = tree.nodes().at(row._id);
                        const auto *native = node._native ? host->uitree().inspect(*node._native) : nullptr;
                        const auto text = native ? std::string(native->_text.substr(0, 256)) : std::string{};
                        if (i != scroll)
                            out += ',';
                        out += "{\"id\":" + quote(num(static_cast<std::uint64_t>(row._id))) +
                               ",\"name\":" + quote(node._name) + ",\"text\":" + quote(text) +
                               ",\"indent\":" + num(indent(row)) + ",\"end\":" + yes(row._closing) +
                               ",\"hot\":" + yes(!row._closing && hover == row._id) +
                               ",\"sel\":" + yes(!row._closing && selected == row._id) +
                               ",\"native\":" + yes(native != nullptr) +
                               ",\"enabled\":" + yes(native && native->_enabled) +
                               ",\"branch\":" + yes(!node._children.empty()) +
                               ",\"open\":" + yes(search.size() || elements.branch_expanded(row._id, row._depth)) +
                               ",\"props\":[";
                        measured(node._name);
                        measured("</" + node._name + ">");
                        measured(text);
                        bool first = true;
                        for (const auto &prop : node._props) {
                            if (!first)
                                out += ',';
                            first = false;
                            out += '[' + quote(prop._name) + ',' + quote(prop._value) + ']';
                            measured(" " + prop._name);
                            measured(prop._value);
                        }
                        out += "]}";
                    }
                }
                out += "],\"widths\":{";
                bool first = true;
                for (const auto &[key, value] : widths) {
                    if (!first)
                        out += ',';
                    first = false;
                    out += quote(key) + ':' + num(value);
                }
                return out + "}}";
            }

        private:
            static std::string quote(std::string_view value) {
                std::string result{"\""};
                for (const unsigned char byte : value) {
                    if (byte == '"' || byte == '\\') {
                        result += '\\';
                        result += static_cast<char>(byte);
                    } else if (byte < 32)
                        result += ' ';
                    else
                        result += static_cast<char>(byte);
                }
                result += '"';
                return result;
            }
    };

}  // namespace elt::viewer
