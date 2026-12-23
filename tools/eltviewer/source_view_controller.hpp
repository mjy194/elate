#pragma once

#include "inspection_tree.hpp"
#include <algorithm>
#include <array>

namespace elt::viewer {

    // Owns the source file/caret viewport used by the Elements panel.
    class source_view_controller final {
        public:
            const runtime::react_source_location *location(const inspection_tree &tree,
                                                            std::optional<inspect_id> selected) const {
                const auto *node = selected ? tree.inspect(*selected) : nullptr;
                return node && node->_source ? &*node->_source : nullptr;
            }

            std::optional<inspect_id> node() const noexcept {
                return _node;
            }

            void close() noexcept {
                _node.reset();
            }

            int first() const noexcept {
                return _first;
            }

            void set_first(int line) noexcept {
                _first = line;
            }

            int column() const noexcept {
                return _column;
            }

            void set_column(int column) noexcept {
                _column = column;
            }

            int rows(int tree_height) const {
                return std::clamp((tree_height - 32) / 20, 1, 256);
            }

            bool open(const inspection_tree &tree, const runtime::react_host &host, inspect_id id,
                      std::optional<inspect_id> selected, int tree_width, int tree_height) {
                const auto *loc = location(tree, selected);
                if (!selected || id != *selected || !loc)
                    return false;
                _node = id;
                _site = {loc->_file, loc->_line, loc->_column};
                _first = loc->_line - rows(tree_height) / 3;
                _column = std::max(0, loc->_column - 1 - std::max(4, (tree_width - 55) / 14));
                move(tree, host, selected, 0, 0, tree_height);
                return true;
            }

            void move(const inspection_tree &tree, const runtime::react_host &host,
                      std::optional<inspect_id> selected, int lines, int columns, int tree_height) {
                const auto *loc = location(tree, selected);
                const auto *file = loc ? host.inspection_source(loc->_file) : nullptr;
                if (!file) {
                    close();
                    return;
                }
                _first = std::clamp(_first + lines, 1,
                                    std::max(1, static_cast<int>(file->_starts.size()) - rows(tree_height) + 1));
                _column = std::clamp(_column + columns, 0, static_cast<int>(file->_text.size()));
            }

            void validate(const inspection_tree &tree, const runtime::react_host &host,
                          std::optional<inspect_id> selected, int tree_width, int tree_height) {
                if (!_node)
                    return;
                const auto *loc = location(tree, selected);
                if (!loc) {
                    close();
                    return;
                }
                if (_site != std::array{loc->_file, loc->_line, loc->_column})
                    open(tree, host, *_node, selected, tree_width, tree_height);
            }

            const auto &site() const noexcept {
                return _site;
            }

        private:
            std::optional<inspect_id> _node;
            std::array<int, 3> _site{};
            int _first{1}, _column{};
    };

}  // namespace elt::viewer
