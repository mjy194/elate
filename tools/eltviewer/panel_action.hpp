#pragma once

#include <charconv>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "elements_controller.hpp"

namespace elt::viewer {

    struct elements_action {
            enum class kind { back, search, pick, select, branch, source } _kind;
            std::uint64_t _id{};
    };

    inline std::optional<elements_action> parse_elements_action(std::string_view name, std::string_view value,
                                                                 std::uint64_t epoch) {
        const auto prefix = std::to_string(epoch) + ":";
        if (!value.starts_with(prefix))
            return std::nullopt;
        if (name == "back")
            return elements_action{elements_action::kind::back};
        if (name == "search")
            return elements_action{elements_action::kind::search};
        if (name == "pick")
            return elements_action{elements_action::kind::pick};
        const auto kind = name == "select" ? elements_action::kind::select
                          : name == "branch" ? elements_action::kind::branch
                          : name == "source" ? elements_action::kind::source
                                              : elements_action::kind::back;
        if (kind == elements_action::kind::back)
            return std::nullopt;
        std::uint64_t id{};
        const auto begin = value.data() + prefix.size();
        const auto end = value.data() + value.size();
        const auto [stop, error] = std::from_chars(begin, end, id);
        if (error != std::errc{} || stop != end)
            return std::nullopt;
        return elements_action{kind, id};
    }

    struct styles_action {
            std::string_view _command;
            std::string_view _argument;
    };

    inline std::optional<styles_action> parse_styles_action(std::string_view name, std::string_view payload,
                                                            std::string_view token) {
        const auto split = payload.find('\n');
        if (split == std::string_view::npos || payload.substr(0, split) != token)
            return std::nullopt;
        return styles_action{name, payload.substr(split + 1)};
    }

    class elements_panel_controller final {
        public:
            void dispatch(
                std::vector<std::pair<std::string, std::string>> pending, std::uint64_t epoch,
                const elements_controller &model, bool committing,
                const std::function<void(const elements_action &)> &handle) const {
                for (const auto &[name, value] : pending) {
                    auto action = parse_elements_action(name, value, epoch);
                    if (!action)
                        continue;
                    if (action->_kind == elements_action::kind::select ||
                        action->_kind == elements_action::kind::branch ||
                        action->_kind == elements_action::kind::source) {
                        const auto id = static_cast<inspect_id>(action->_id);
                        if (committing || !model.tree().inspect(id))
                            continue;
                    }
                    handle(*action);
                }
            }
    };

}  // namespace elt::viewer
