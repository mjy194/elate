#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <elt/core/prop.hpp>
#include <elt/runtime/react_host.hpp>
#include <elt/core/geom.hpp>
#include <elt/ui/ctrl/ctrl.hpp>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "panel_action.hpp"
#include <vector>

namespace elt::viewer {

    struct property_edit {
            core::node_id _id;
            std::string _name;
            std::string _draft;
            core::prop_kind _kind;
            bool _replace{true};
    };

    // Owns Inspector style override state and applies validated edit commands
    // to the current native node. Selection and color UI remain caller policy.
    class styles_controller final {
        public:
            bool capture() const noexcept {
                return _capture;
            }

            void set_capture(bool value) noexcept {
                _capture = value;
            }

            void clear_capture() noexcept {
                _capture = false;
            }
            using override_map = std::map<std::pair<core::node_id, std::string>, core::prop_value>;

            override_map &disabled_overrides() noexcept {
                return _disabled_overrides;
            }

            const override_map &disabled_overrides() const noexcept {
                return _disabled_overrides;
            }

            std::string &error() noexcept {
                return _error;
            }

            const std::string &error() const noexcept {
                return _error;
            }

            std::uint64_t ack() const noexcept {
                return _ack;
            }

            void clear_node(core::node_id id) {
                std::erase_if(_disabled_overrides, [id](const auto &item) {
                    return item.first.first == id;
                });
            }

            void clear() {
                _disabled_overrides.clear();
                _error.clear();
                _ack = 0;
            }

            bool apply(std::string_view command, std::string_view arg, runtime::react_host &host,
                       core::node_id id,
                       const std::function<void(core::node_id, const runtime::live_property &)> &open_color) {
                auto props = host.live_properties(id);
                if (command == "delete" || command == "toggle") {
                    host.change_style_source(id, std::string(command) + ":" + std::string(arg));
                    _error.clear();
                    return true;
                }
                if (command == "setEdge") {
                    if (host.change_style_source(id, "edge:" + std::string(arg))) {
                        _error.clear();
                        ++_ack;
                    } else
                        _error = "Invalid edge length or stale declaration";
                    return true;
                }
                if (command == "reset") {
                    for (const auto &prop : props)
                        if (prop._modified)
                            host.reset_live_prop(id, prop._name);
                    clear_node(id);
                    host.change_style_source(id, "reset");
                    _error.clear();
                    ++_ack;
                    return true;
                }
                const auto separator = arg.find('\n');
                const auto name = arg.substr(0, separator);
                const auto it = std::find_if(props.begin(), props.end(), [&](const auto &prop) {
                    return prop._name == name;
                });
                if (it == props.end())
                    return false;
                const auto key = std::pair{id, std::string(name)};
                if (command == "color" && it->_kind == core::prop_kind::color) {
                    open_color(id, *it);
                    _error.clear();
                } else if (command == "overrideDelete") {
                    if (it->_modified)
                        host.reset_live_prop(id, name);
                    _disabled_overrides.erase(key);
                    _error.clear();
                } else if (command == "overrideToggle") {
                    if (it->_modified) {
                        const auto saved = it->_value;
                        if (host.reset_live_prop(id, name))
                            _disabled_overrides.insert_or_assign(key, saved);
                    } else if (auto saved = _disabled_overrides.find(key);
                               saved != _disabled_overrides.end() && host.set_live_prop(id, name, saved->second))
                        _disabled_overrides.erase(saved);
                } else if (command == "set" && separator != arg.npos) {
                    const property_edit edit{id, std::string(name), std::string(arg.substr(separator + 1)), it->_kind};
                    const auto value = parse(edit);
                    bool accepted = false;
                    if (value) {
                        if (it->_kind == core::prop_kind::spacing) {
                            const auto *edges = std::get_if<elt::insets>(&*value);
                            const auto text = edges ? core::format_spacing(*edges) : std::to_string(std::get<int>(*value));
                            accepted = host.change_style_source(id, "spacing:" + std::string(name) + "\n" + text);
                        }
                        if (!accepted)
                            accepted = host.set_live_prop(id, name, *value);
                    }
                    if (accepted) {
                        _disabled_overrides.erase(key);
                        _error.clear();
                        ++_ack;
                    } else
                        _error = "Invalid " + std::string(name) + ": " + edit._draft.substr(0, 64);
                } else
                    return false;
                return true;
            }

            static bool displayed_prop(const runtime::live_property &prop) {
                return prop._modified || prop._authored || !prop._is_default;
            }

            static std::string property_text(const runtime::live_property &prop) {
                if (const auto *flag = std::get_if<bool>(&prop._value))
                    return *flag ? "true" : "false";
                if (const auto *number = std::get_if<int>(&prop._value)) {
                    if (prop._name == "textAlign")
                        return *number < 0 ? "auto" : *number == 0 ? "left" : *number == 1 ? "center" : "right";
                    return std::to_string(*number);
                }
                if (const auto *number = std::get_if<double>(&prop._value))
                    return std::to_string(*number);
                if (const auto *text = std::get_if<std::string>(&prop._value))
                    return *text;
                if (const auto *spacing = std::get_if<elt::insets>(&prop._value))
                    return core::format_spacing(*spacing);
                return core::format_color(std::get<elt::color>(prop._value));
            }

            static std::optional<core::prop_value> parse(const property_edit &edit) {
                if (edit._kind == core::prop_kind::boolean) {
                    if (edit._draft == "true" || edit._draft == "false")
                        return edit._draft == "true";
                    return std::nullopt;
                }
                if (edit._kind == core::prop_kind::spacing) {
                    if (const auto edges = core::parse_spacing(edit._draft)) {
                        if (*edges == elt::insets::uniform(edges->_top))
                            return edges->_top;
                        return *edges;
                    }
                    return std::nullopt;
                }
                if (edit._kind == core::prop_kind::text)
                    return edit._draft;
                if (edit._kind == core::prop_kind::color) {
                    auto color = core::parse_color(edit._draft);
                    if (!color && (edit._draft.size() == 3 || edit._draft.size() == 6))
                        color = core::parse_color("#" + edit._draft);
                    if (color)
                        return *color;
                    return std::nullopt;
                }
                if (edit._name == "textAlign") {
                    if (edit._draft == "auto")
                        return -1;
                    if (edit._draft == "left")
                        return 0;
                    if (edit._draft == "center")
                        return 1;
                    if (edit._draft == "right")
                        return 2;
                    return std::nullopt;
                }
                const auto *last = edit._draft.data() + edit._draft.size();
                if (edit._kind == core::prop_kind::integer) {
                    int value{};
                    const auto result = std::from_chars(edit._draft.data(), last, value);
                    if (result.ec == std::errc{} && result.ptr == last)
                        return value;
                } else if (edit._kind == core::prop_kind::number) {
                    double value{};
                    const auto result = std::from_chars(edit._draft.data(), last, value);
                    if (result.ec == std::errc{} && result.ptr == last && std::isfinite(value))
                        return value;
                }
                return std::nullopt;
            }

        private:
            override_map _disabled_overrides;
            std::string _error;
            std::uint64_t _ack{};
            bool _capture{};
    };

    class styles_panel_controller final {
        public:
            using color_handler = std::function<void(core::node_id, const runtime::live_property &)>;
            using tab_handler = std::function<void(std::string_view)>;

            template <class surface_t>
            bool pointer(ui::ptr_phase phase, bool button_ok, bool inside, bool split_drag, bool splitter_hit,
                         bool preview_press, bool panel_press, elt::pt position, surface_t &surface,
                         styles_controller &styles, const std::function<bool()> &indicators_changed,
                         const std::function<void()> &clear_focus, const std::function<void()> &focus,
                         const std::function<void()> &actions, const std::function<void()> &redraw) const {
                if (!button_ok)
                    return false;
                if (phase == ui::ptr_phase::down && !inside)
                    clear_focus();
                if ((phase == ui::ptr_phase::down && splitter_hit) || split_drag ||
                    ((preview_press || panel_press) && !styles.capture()))
                    return false;
                const bool changed = indicators_changed() || surface.hover(inside ? std::optional{position} : std::nullopt);
                if (changed)
                    redraw();
                if (phase == ui::ptr_phase::cancel) {
                    if (styles.capture())
                        surface.pointer(ui::ptr_phase::cancel);
                    styles.clear_capture();
                    return false;
                }
                if (!inside && !styles.capture())
                    return false;
                if (phase == ui::ptr_phase::down) {
                    styles.set_capture(true);
                    focus();
                }
                if (phase == ui::ptr_phase::move && !styles.capture())
                    return inside;
                if (phase == ui::ptr_phase::up)
                    styles.clear_capture();
                surface.pointer(phase, position);
                actions();
                redraw();
                return true;
            }

            void dispatch(std::vector<std::pair<std::string, std::string>> pending, std::string_view token,
                          runtime::react_host *host, std::optional<core::node_id> native, bool committing,
                          styles_controller &styles,
                          color_handler open_color, tab_handler change_tab) const {
                if (!host)
                    return;
                for (const auto &[command, payload] : pending) {
                    const auto action = parse_styles_action(command, payload, token);
                    if (!action)
                        continue;
                    const auto arg = action->_argument;
                    if (action->_command == "tab") {
                        if (arg == "Styles" || arg == "Computed")
                            change_tab(arg);
                        continue;
                    }
                    if (committing || !native || *native == host->root())
                        continue;
                    styles.apply(action->_command, arg, *host, *native, open_color);
                }
            }
    };

}  // namespace elt::viewer
