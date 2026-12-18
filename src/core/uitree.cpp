#include <algorithm>
#include <cmath>
#include <elt/core/uitree.hpp>
#include <limits>
#include <stdexcept>
#include <utility>

namespace elt::core {

    uitree::~uitree() {
        decltype(_nodes) nodes;
        nodes.swap(_nodes);
        for (auto &[id, node] : nodes) {
            node._control->_revisions = nullptr;
            node._control->_events.close();
        }
    }

    void uitree::bump(dirty_flag impact) noexcept {
        if (has_flag(impact, dirty_flag::layout)) {
            ++_revisions._layout;
            ++_revisions._paint;
        } else if (has_flag(impact, dirty_flag::paint))
            ++_revisions._paint;
    }

    uitree::entry *uitree::find(node_id id) {
        const auto it = _nodes.find(id);
        return it == _nodes.end() ? nullptr : &it->second;
    }

    const uitree::entry *uitree::find(node_id id) const {
        const auto it = _nodes.find(id);
        return it == _nodes.end() ? nullptr : &it->second;
    }

    node_id uitree::create_node(std::unique_ptr<ctrl> object, type_id type) {
        if (!object)
            throw std::invalid_argument("Elate node requires a control");
        if (_last_id == std::numeric_limits<std::uint64_t>::max()) {
            throw std::overflow_error("Elate node ID space exhausted");
        }
        const auto id = node_id{_last_id + 1};
        object->_id = id;
        object->_revisions = &_revisions;
        _nodes.emplace(id, entry{node_state{{}, true, {}, {}}, std::move(object), type});
        ++_last_id;
        bump(dirty_flag::layout);
        return id;
    }

    node_id uitree::create(std::unique_ptr<ctrl> object) {
        return create_node(std::move(object), 0);
    }

    node_id uitree::create(type_id type) {
        if (!_registry)
            throw std::logic_error("Elate uitree has no bound type_registry");
        const auto *desc = _registry->get(type);
        if (!desc)
            throw std::invalid_argument("unknown Elate type_id");
        return create_node(desc->_create(), type);
    }

    std::optional<node_state> uitree::read(node_id id) const {
        const auto *node = find(id);
        return node ? std::optional<node_state>{node->_state} : std::nullopt;
    }

    const node_state *uitree::inspect(node_id id) const {
        const auto *node = find(id);
        return node ? &node->_state : nullptr;
    }

    ctrl *uitree::control(node_id id) {
        auto *node = find(id);
        return node ? node->_control.get() : nullptr;
    }

    const ctrl *uitree::control(node_id id) const {
        const auto *node = find(id);
        return node ? node->_control.get() : nullptr;
    }

    type_id uitree::type_of(node_id id) const noexcept {
        const auto *node = find(id);
        return node ? node->_type : 0;
    }

    std::string_view uitree::type_name(node_id id) const noexcept {
        if (!_registry)
            return {};
        const auto *desc = _registry->get(type_of(id));
        return desc ? desc->_name : std::string_view{};
    }

    bool uitree::insert(node_id parent, node_id child, std::optional<std::size_t> index) {
        auto *parent_entry = find(parent);
        auto *child_entry = find(child);
        if (!parent_entry || !child_entry)
            return false;
        if (!parent_entry->_control->accepts_children())
            return false;

        for (auto ancestor = std::optional<node_id>{parent}; ancestor; ancestor = find(*ancestor)->_state._parent) {
            if (*ancestor == child)
                return false;
        }

        auto &target = parent_entry->_state._children;
        auto &owner = child_entry->_state._parent;
        const bool same_parent = owner == parent;
        const auto size_after_detach = target.size() - (same_parent ? 1 : 0);
        const auto position = index.value_or(size_after_detach);
        if (position > size_after_detach)
            return false;
        if (same_parent) {
            const auto current = std::find(target.begin(), target.end(), child);
            if (current != target.end() && static_cast<std::size_t>(current - target.begin()) == position)
                return true;
        }
        if (!same_parent && target.size() == target.capacity()) {
            // Make room before changing the source list; grow geometrically.
            const auto available = target.max_size() - target.size();
            if (available == 0)
                throw std::length_error("Elate child list is full");
            target.reserve(target.size() + std::min(available, std::max(std::size_t{1}, target.size())));
        }
        if (owner)
            std::erase(find(*owner)->_state._children, child);
        target.insert(target.begin() + static_cast<std::ptrdiff_t>(position), child);
        owner = parent;
        bump(dirty_flag::layout);
        return true;
    }

    bool uitree::remove(node_id id) {
        const auto *root = find(id);
        if (!root)
            return false;
        std::vector<node_id> pending{id};
        for (std::size_t i = 0; i < pending.size(); ++i) {
            const auto &children = find(pending[i])->_state._children;
            for (const auto child : children)
                pending.push_back(child);
        }
        std::vector<std::shared_ptr<ctrl>> retired;
        retired.reserve(pending.size());
        if (root->_state._parent)
            std::erase(find(*root->_state._parent)->_state._children, id);
        for (auto it = pending.rbegin(); it != pending.rend(); ++it)
            retired.push_back(std::move(_nodes.extract(*it).mapped()._control));
        for (const auto &control : retired) {
            control->_revisions = nullptr;
            control->_events.close();
        }
        bump(dirty_flag::layout);
        return true;
    }

    bool uitree::set_text(node_id id, std::string text) {
        auto *node = find(id);
        if (!node)
            return false;
        if (node->_state._text != text) {
            node->_state._text = std::move(text);
            bump(dirty_flag::layout);
        }
        return true;
    }

    bool uitree::set_enabled(node_id id, bool enabled) {
        auto *node = find(id);
        if (!node)
            return false;
        if (node->_state._enabled != enabled) {
            node->_state._enabled = enabled;
            bump(dirty_flag::layout);
        }
        return true;
    }

    bool uitree::set_prop(node_id id, std::string_view name, const prop_value &value) {
        auto *node = find(id);
        if (!node)
            return false;
        const auto *prop = _registry ? _registry->find_prop(node->_type, name) : nullptr;
        if (!prop)
            throw std::invalid_argument("unsupported Elate property: " + std::string(name));
        if (!prop_matches(prop->_kind, value))
            throw std::invalid_argument("Elate property value type mismatch");
        if (prop->_kind == prop_kind::integer) {
            if (!prop_in_range(*prop, static_cast<double>(std::get<int>(value))))
                throw std::invalid_argument("Elate property value out of range");
        } else if (prop->_kind == prop_kind::spacing) {
            const auto *edges = std::get_if<insets>(&value);
            const auto e = edges ? *edges : insets::uniform(std::get<int>(value));
            for (int side : {e._top, e._right, e._bottom, e._left})
                if (!prop_in_range(*prop, side))
                    throw std::invalid_argument("Elate spacing out of range");
        } else if (prop->_kind == prop_kind::number) {
            const double raw = std::get<double>(value);
            if (!std::isfinite(raw) || !prop_in_range(*prop, raw))
                throw std::invalid_argument("Elate property value out of range");
        }
        const auto before = _revisions;
        if (prop->_apply(*node->_control, value)) {
            if (has_flag(prop->_impact, dirty_flag::layout)) {
                if (_revisions._layout == before._layout)
                    ++_revisions._layout;
                if (_revisions._paint == before._paint)
                    ++_revisions._paint;
            } else if (has_flag(prop->_impact, dirty_flag::paint) && _revisions._paint == before._paint)
                ++_revisions._paint;
        }
        return true;
    }

    std::weak_ptr<ctrl> uitree::weak_control(node_id id) const noexcept {
        const auto *node = find(id);
        return node ? std::weak_ptr<ctrl>{node->_control} : std::weak_ptr<ctrl>{};
    }

    std::optional<node_id> uitree::id_of(const ctrl &object) const noexcept {
        return control(object._id) == &object ? std::optional{object._id} : std::nullopt;
    }

    bool uitree::attached(node_id root, node_id id) const {
        for (auto current = std::optional{id}; current;) {
            const auto *node = find(*current);
            if (!node)
                return false;
            if (*current == root)
                return true;
            current = node->_state._parent;
        }
        return false;
    }

    bool uitree::accepts_input(node_id root, node_id id) const {
        for (auto current = std::optional{id}; current;) {
            const auto *node = find(*current);
            if (!node || !node->_state._enabled)
                return false;
            if (*current == root)
                return true;
            current = node->_state._parent;
        }
        return false;
    }

}  // namespace elt::core
