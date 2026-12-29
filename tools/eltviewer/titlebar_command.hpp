#pragma once

#include <charconv>
#include <cstddef>
#include <optional>
#include <string_view>

namespace elt::viewer {

    enum class titlebar_command_kind { menu, open, reload, close, minimize, maximize, dpi, width, ui_scale };

    struct titlebar_command {
            titlebar_command_kind _kind;
            std::size_t _index{};
            bool _menu_open{};
            int _percent{};
    };

    inline std::optional<titlebar_command> parse_titlebar_command(std::string_view name, std::string_view value,
                                                                  std::size_t dpi_count, std::size_t width_count) {
        if (name == "menu")
            return titlebar_command{titlebar_command_kind::menu, 0, value == "1"};
        if (name == "open")
            return titlebar_command{titlebar_command_kind::open};
        if (name == "reload")
            return titlebar_command{titlebar_command_kind::reload};
        if (name == "close")
            return titlebar_command{titlebar_command_kind::close};
        if (name == "minimize")
            return titlebar_command{titlebar_command_kind::minimize};
        if (name == "maximize")
            return titlebar_command{titlebar_command_kind::maximize};
        if (name == "uiScale") {
            int percent{};
            const auto last = value.data() + value.size();
            const auto [end, error] = std::from_chars(value.data(), last, percent);
            if (error != std::errc{} || end != last || percent < 50 || percent > 300)
                return std::nullopt;
            return titlebar_command{titlebar_command_kind::ui_scale, 0, false, percent};
        }
        const auto kind = name == "dpi"     ? titlebar_command_kind::dpi
                          : name == "width" ? titlebar_command_kind::width
                                            : titlebar_command_kind::menu;
        if (name != "dpi" && name != "width")
            return std::nullopt;
        std::size_t index{};
        const auto last = value.data() + value.size();
        const auto [end, error] = std::from_chars(value.data(), last, index);
        const auto count = kind == titlebar_command_kind::dpi ? dpi_count : width_count;
        if (error != std::errc{} || end != last || index >= count)
            return std::nullopt;
        return titlebar_command{kind, index};
    }

}  // namespace elt::viewer
