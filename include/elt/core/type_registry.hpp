#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <elt/core/prop.hpp>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace elt::core {

    using type_id = std::uint32_t;

    struct type_desc {
            std::string_view _name;
            std::unique_ptr<ctrl> (*_create)(){};
            std::span<const prop_desc> _props;
    };

    class type_registry final {
        public:
            type_registry() = default;
            type_registry(const type_registry &) = delete;
            type_registry &operator=(const type_registry &) = delete;

            type_id register_type(type_desc desc);
            std::optional<type_id> find(std::string_view name) const noexcept;
            const type_desc *get(type_id id) const noexcept;
            const prop_desc *find_prop(type_id id, std::string_view prop) const noexcept;

            std::size_t size() const noexcept {
                return _entries.size();
            }

        private:
            struct entry {
                    std::string _name;
                    std::deque<std::string> _prop_names;
                    std::vector<prop_desc> _props;
                    type_desc _desc;
            };

            std::deque<entry> _entries;
            std::map<std::string_view, type_id> _by_name;
    };

}  // namespace elt::core
