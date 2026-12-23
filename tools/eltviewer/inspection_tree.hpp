#pragma once

#include <elt/core/node_id.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/runtime/react_source.hpp>
#include <elt/core/uitree.hpp>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace elt::viewer {

    enum class inspect_id : std::uint64_t {};

    struct inspect_node {
            std::optional<inspect_id> _parent;
            std::optional<core::node_id> _native;
            std::string _name;
            std::vector<inspect_id> _children;
            std::vector<runtime::react_inspect_prop> _props;
            std::optional<runtime::react_source_location> _source{};
    };

    // Owns the normalized tree used by Elements and style inspection. It maps
    // either React Fiber snapshots or the legacy native tree into one model.
    class inspection_tree final {
        public:
            bool refresh(const runtime::react_host &host) {
                const bool react = host.has_inspection_tree();
                const bool changed = react != _react;
                _react = react;
                _roots.clear();
                _nodes.clear();
                _native_nodes.clear();
                const auto &native_tree = host.uitree();
                if (_react) {
                    for (const auto &item : host.inspection_tree()) {
                        const auto id = static_cast<inspect_id>(item._id);
                        const auto parent =
                            item._parent ? std::optional{static_cast<inspect_id>(item._parent)} : std::nullopt;
                        add(id, parent, item._native, item._name, item._props, item._source);
                    }
                } else {
                    std::vector<core::node_id> pending{host.root()};
                    while (!pending.empty()) {
                        const auto id = pending.back();
                        pending.pop_back();
                        const auto *state = native_tree.inspect(id);
                        if (!state)
                            continue;
                        const auto parent = state->_parent
                                                ? std::optional{static_cast<inspect_id>(*state->_parent)}
                                                : std::nullopt;
                        const auto name = native_tree.type_name(id);
                        add(static_cast<inspect_id>(id), parent, id,
                            parent ? (name.empty() ? "control" : std::string(name)) : "window");
                        pending.insert(pending.end(), state->_children.rbegin(), state->_children.rend());
                    }
                }
                return changed;
            }

            const inspect_node *inspect(inspect_id id) const {
                const auto it = _nodes.find(id);
                return it == _nodes.end() ? nullptr : &it->second;
            }

            std::optional<core::node_id> native_id(inspect_id id) const {
                const auto *item = inspect(id);
                return item ? item->_native : std::nullopt;
            }

            const auto &roots() const noexcept {
                return _roots;
            }

            const auto &nodes() const noexcept {
                return _nodes;
            }

            const auto &native_nodes() const noexcept {
                return _native_nodes;
            }

            bool react() const noexcept {
                return _react;
            }

        private:
            void add(inspect_id id, std::optional<inspect_id> parent, std::optional<core::node_id> native,
                     std::string name, std::vector<runtime::react_inspect_prop> props = {},
                     std::optional<runtime::react_source_location> source = {}) {
                _nodes.emplace(id, inspect_node{parent, native, std::move(name), {}, std::move(props), source});
                if (native)
                    _native_nodes.emplace(*native, id);
                if (parent)
                    _nodes.at(*parent)._children.push_back(id);
                else
                    _roots.push_back(id);
            }

            bool _react{};
            std::vector<inspect_id> _roots;
            std::unordered_map<inspect_id, inspect_node> _nodes;
            std::unordered_map<core::node_id, inspect_id> _native_nodes;
    };

}  // namespace elt::viewer
