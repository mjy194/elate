#pragma once

#include "inspection_tree.hpp"
#include <algorithm>
#include <string>
#include <unordered_set>
#include <functional>
#include <elt/ui/ctrl/ctrl.hpp>

namespace elt::viewer {

    struct tree_row {
            inspect_id _id;
            int _depth;
            bool _closing{};
    };

    // Owns the searchable and expandable Elements tree model. Window focus,
    // selection side effects and panel rendering remain with the Viewer.
    class elements_controller final {
        public:
            template <class surface_t>
            bool pointer(ui::ptr_phase phase, elt::pt position, bool inside, bool blocked, surface_t &surface,
                         const std::function<void()> &on_press, const std::function<void()> &on_move,
                         const std::function<void()> &after_dispatch,
                         const std::function<void()> &redraw) {
                if (!_pressed && (!inside || blocked))
                    return false;
                if (phase == ui::ptr_phase::move)
                    on_move();
                if (phase == ui::ptr_phase::down) {
                    _tab_focus = false;
                    _pressed = true;
                    on_press();
                }
                const bool changed = surface.hover(inside ? std::optional{position} : std::nullopt);
                const bool dispatched = _pressed && surface.pointer(phase, position);
                if (phase == ui::ptr_phase::up)
                    _pressed = false;
                after_dispatch();
                if (changed || dispatched || phase != ui::ptr_phase::move)
                    redraw();
                return true;
            }

            bool pressed() const noexcept {
                return _pressed;
            }

            void cancel_press() noexcept {
                _pressed = false;
            }
            bool tab_focus() const noexcept {
                return _tab_focus;
            }

            void set_tab_focus(bool value) noexcept {
                _tab_focus = value;
            }
            bool refresh(const runtime::react_host &host) {
                const bool changed = _tree.refresh(host);
                if (changed)
                    _branches.clear();
                std::erase_if(_branches, [&](const auto &entry) {
                    return !_tree.inspect(entry.first);
                });
                rebuild_rows(host, false);
                return changed;
            }

            void rebuild_rows(const runtime::react_host &host, bool committing) {
                _rows.clear();
                if (committing)
                    return;
                std::unordered_set<inspect_id> shown;
                if (!_search.empty()) {
                    for (const auto &[id, item] : _tree.nodes()) {
                        if (!matches(host, item))
                            continue;
                        for (auto current = std::optional{id}; current && shown.insert(*current).second;) {
                            const auto *node = _tree.inspect(*current);
                            current = node ? node->_parent : std::nullopt;
                        }
                    }
                }
                std::vector<tree_row> pending;
                for (auto it = _tree.roots().rbegin(); it != _tree.roots().rend(); ++it)
                    pending.push_back({*it, 0});
                while (!pending.empty()) {
                    const auto entry = pending.back();
                    pending.pop_back();
                    if (!_search.empty() && !shown.contains(entry._id))
                        continue;
                    const auto &item = _tree.nodes().at(entry._id);
                    _rows.push_back(entry);
                    if (entry._closing || (_search.empty() && !branch_expanded(entry._id, entry._depth)))
                        continue;
                    if (_tree.react() && _search.empty() && !item._children.empty())
                        pending.push_back({entry._id, entry._depth, true});
                    for (auto it = item._children.rbegin(); it != item._children.rend(); ++it)
                        pending.push_back({*it, entry._depth + 1});
                }
            }

            bool branch_expanded(inspect_id id, int depth) const {
                const auto state = _branches.find(id);
                return state != _branches.end() ? state->second : !_tree.react() || depth < 3;
            }

            bool matches(const runtime::react_host &host, const inspect_node &item) const {
                const auto includes = [&](std::string_view value) {
                    std::string folded(value);
                    for (auto &ch : folded)
                        if (ch >= 'A' && ch <= 'Z')
                            ch = static_cast<char>(ch + ('a' - 'A'));
                    return folded.find(_search) != std::string::npos;
                };
                if (includes(item._name))
                    return true;
                for (const auto &prop : item._props)
                    if (includes(prop._name) || includes(prop._value))
                        return true;
                const auto *state = item._native ? host.uitree().inspect(*item._native) : nullptr;
                return state && includes(state->_text);
            }

            void expand_ancestors(inspect_id id) {
                for (auto parent = _tree.inspect(id) ? _tree.inspect(id)->_parent : std::nullopt; parent;) {
                    _branches.insert_or_assign(*parent, true);
                    const auto *node = _tree.inspect(*parent);
                    parent = node ? node->_parent : std::nullopt;
                }
            }

            void toggle(inspect_id id, int depth) {
                _branches.insert_or_assign(id, !branch_expanded(id, depth));
            }

            inspection_tree &tree() noexcept {
                return _tree;
            }

            const inspection_tree &tree() const noexcept {
                return _tree;
            }

            const std::vector<tree_row> &rows() const noexcept {
                return _rows;
            }

            std::vector<tree_row> &rows() noexcept {
                return _rows;
            }

            const std::string &search() const noexcept {
                return _search;
            }

            std::string &search() noexcept {
                return _search;
            }

            void clear() {
                _tree = {};
                _rows.clear();
                _branches.clear();
                _search.clear();
            }

        private:
            inspection_tree _tree;
            std::vector<tree_row> _rows;
            std::unordered_map<inspect_id, bool> _branches;
            std::string _search;
            bool _tab_focus{};
            bool _pressed{};
    };

}  // namespace elt::viewer
