#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <elt/core/type_registry.hpp>
#include <limits>
#include <set>
#include <stdexcept>

namespace elt::core {

    std::optional<gfx::color> parse_color(std::string_view value) {
        if (value == "transparent")
            return gfx::color{0, 0, 0, 0};
        const bool compact = value.size() == 4 || value.size() == 5;
        if ((!compact && value.size() != 7 && value.size() != 9) || value.front() != '#')
            return std::nullopt;
        const auto digit = [](char ch) {
            if (ch >= '0' && ch <= '9')
                return ch - '0';
            if (ch >= 'a' && ch <= 'f')
                return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F')
                return ch - 'A' + 10;
            return -1;
        };
        unsigned char rgba[]{0, 0, 0, 255};
        const auto count = (value.size() - 1) / (compact ? 1 : 2);
        for (std::size_t i = 0; i < count; ++i) {
            const int high = digit(value[compact ? i + 1 : i * 2 + 1]);
            const int low = compact ? high : digit(value[i * 2 + 2]);
            if (high < 0 || low < 0)
                return std::nullopt;
            rgba[i] = static_cast<unsigned char>(high * 16 + low);
        }
        return gfx::color{rgba[0], rgba[1], rgba[2], rgba[3]};
    }

    std::optional<insets> parse_spacing(std::string_view value) {
        std::array<int, 4> lengths{};
        constexpr std::string_view space = " \t\r\n\f";
        std::size_t count = 0;
        for (;;) {
            const auto start = value.find_first_not_of(space);
            if (start == value.npos)
                break;
            if (count == 4)
                return {};
            value.remove_prefix(start);
            const auto end = value.find_first_of(space);
            auto token = value.substr(0, end);
            value = end == value.npos ? std::string_view{} : value.substr(end);
            if (token.ends_with("px") || token.ends_with("dp"))
                token.remove_suffix(2);
            const auto last = token.data() + token.size();
            const auto [p, err] = std::from_chars(token.data(), last, lengths[count]);
            if (token.empty() || token.front() < '0' || token.front() > '9' || err != std::errc{} || p != last ||
                lengths[count] > 32767)
                return {};
            ++count;
        }
        if (!count)
            return {};
        return insets{lengths[0], count > 1 ? lengths[1] : lengths[0], count > 2 ? lengths[2] : lengths[0],
                      count > 3   ? lengths[3]
                      : count > 1 ? lengths[1]
                                  : lengths[0]};
    }

    std::string format_spacing(insets e) {
        std::string text = std::to_string(e._top);
        if (e == insets::uniform(e._top))
            return text;
        text += " " + std::to_string(e._right);
        if (e._top == e._bottom && e._right == e._left)
            return text;
        text += " " + std::to_string(e._bottom);
        if (e._right != e._left)
            text += " " + std::to_string(e._left);
        return text;
    }

    std::string format_color(gfx::color c) {
        constexpr char digits[] = "0123456789ABCDEF";
        std::string text{"#"};
        const auto append = [&](unsigned char value) {
            text += digits[value >> 4];
            text += digits[value & 15];
        };
        append(c._red);
        append(c._green);
        append(c._blue);
        if (c._alpha != 255)
            append(c._alpha);
        return text;
    }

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
                auto copy = prop;
                copy._name = owned_name;
                stored._props.push_back(std::move(copy));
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
