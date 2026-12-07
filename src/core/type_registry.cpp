#include <algorithm>
#include <cmath>
#include <elt/core/type_registry.hpp>
#include <limits>
#include <set>
#include <stdexcept>

namespace elt::core {

    type_id type_registry::register_type(type_desc desc) {
        if (desc._name.empty())
            throw std::invalid_argument("Elate type name cannot be empty");
        if (!desc._create)
            throw std::invalid_argument("Elate type requires a factory");
        if (_by_name.find(desc._name) != _by_name.end())
            throw std::invalid_argument("duplicate Elate type name");
        if (_entries.size() >= std::numeric_limits<type_id>::max())
            throw std::overflow_error("Elate type ID space exhausted");

        std::set<std::string_view> seen;
        for (const auto &prop : desc._props) {
            if (prop._name.empty())
                throw std::invalid_argument("Elate property name cannot be empty");
            if (!prop._apply)
                throw std::invalid_argument("Elate property requires an apply callback");
            if (std::isnan(prop._min) || std::isnan(prop._max) || prop._min > prop._max)
                throw std::invalid_argument("invalid Elate property range");
            if (!seen.insert(prop._name).second)
                throw std::invalid_argument("duplicate Elate property name");
        }

        auto &stored = _entries.emplace_back();
        try {
            stored._name = std::string(desc._name);
            stored._props.reserve(desc._props.size());
            for (const auto &prop : desc._props) {
                const auto &owned_name = stored._prop_names.emplace_back(prop._name);
                stored._props.push_back({owned_name, prop._kind, prop._impact, prop._apply, prop._min, prop._max});
            }
            stored._desc = {stored._name, desc._create, stored._props};
            const auto id = static_cast<type_id>(_entries.size());
            _by_name.emplace(stored._desc._name, id);
            return id;
        } catch (...) {
            _entries.pop_back();
            throw;
        }
    }

    std::optional<type_id> type_registry::find(std::string_view name) const noexcept {
        const auto it = _by_name.find(name);
        return it == _by_name.end() ? std::nullopt : std::optional<type_id>{it->second};
    }

    const type_desc *type_registry::get(type_id id) const noexcept {
        if (id == 0 || id > _entries.size())
            return nullptr;
        return &_entries[id - 1]._desc;
    }

    const prop_desc *type_registry::find_prop(type_id id, std::string_view prop) const noexcept {
        const auto *desc = get(id);
        if (!desc)
            return nullptr;
        const auto it = std::find_if(desc->_props.begin(), desc->_props.end(), [&](const prop_desc &item) {
            return item._name == prop;
        });
        return it == desc->_props.end() ? nullptr : &*it;
    }

}  // namespace elt::core
