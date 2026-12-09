#pragma once

#include <cstddef>
#include <cstdint>
#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/event/ctrl.hpp>
#include <elt/core/event/scope.hpp>
#include <elt/core/node_id.hpp>
#include <elt/core/prop.hpp>
#include <elt/core/type_registry.hpp>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace elt::core {

    enum class node_kind { view, text, button, column, row, grid, slider, icon, gradient_field, icon_button, stack };

    struct node_state {
            node_kind _kind;
            std::string _text;
            bool _enabled = true;
            std::optional<node_id> _parent;
            std::vector<node_id> _children;
    };

    // Single-threaded; IDs are scoped to a tree and never reused in that tree.
    class uitree {
        public:
            uitree() = default;

            // The registry must outlive this tree; temporary registries are rejected.
            explicit uitree(const type_registry &registry) noexcept : _registry(&registry) {}

            uitree(const type_registry &&) = delete;
            ~uitree();
            uitree(const uitree &) = delete;
            uitree &operator=(const uitree &) = delete;

            // Requires a non-null control. The new node starts detached.
            node_id create(node_kind kind, std::unique_ptr<ctrl> object);
            // Creates a registered node from this tree's bound type_registry.
            node_id create(type_id type, node_kind kind);
            std::optional<node_state> read(node_id id) const;  // Copy; no borrowed state.

            // Borrowed until node removal. Use read() for an independent snapshot.
            const node_state *inspect(node_id id) const;
            ctrl *control(node_id id);
            const ctrl *control(node_id id) const;
            type_id type_of(node_id id) const noexcept;

            // Reparent or reorder. Index is measured after removing child from its old parent.
            // Omit index to append. Invalid IDs, indices and cycles leave the tree unchanged.
            bool insert(node_id parent, node_id child, std::optional<std::size_t> index = {});
            bool remove(node_id id);  // Destroys the entire subtree and invalidates its IDs.
            bool set_text(node_id id, std::string text);
            bool set_enabled(node_id id, bool enabled);
            bool set_prop(node_id id, std::string_view name, const prop_value &value);
            std::weak_ptr<ctrl> weak_control(node_id id) const noexcept;
            std::optional<node_id> id_of(const ctrl &object) const noexcept;
            bool attached(node_id root, node_id id) const;
            bool accepts_input(node_id root, node_id id) const;

            std::size_t size() const noexcept {
                return _nodes.size();
            }

            std::uint64_t revision() const noexcept {
                return _revisions._paint;
            }

            tree_revisions revisions() const noexcept {
                return _revisions;
            }

        private:
            struct entry {
                    node_state _state;
                    std::shared_ptr<ctrl> _control;
                    type_id _type{};
            };

            node_id create_node(node_kind kind, std::unique_ptr<ctrl> object, type_id type);
            void bump(dirty_flag impact) noexcept;
            entry *find(node_id id);
            const entry *find(node_id id) const;
            const type_registry *_registry{};
            std::map<node_id, entry> _nodes;
            std::uint64_t _last_id = 0;
            tree_revisions _revisions{};
    };

}  // namespace elt::core
