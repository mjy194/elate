#pragma once

#include "styles_controller.hpp"
#include "panel_surface.hpp"
#include <elt/core/geom.hpp>
#include <elt/runtime/react_host.hpp>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <elt/core/geom.hpp>

namespace elt::viewer {

    class styles_panel_model final {
        public:
            static std::string token(std::uint64_t scene_epoch, std::optional<inspect_id> selected) {
                return std::to_string(scene_epoch) + "/" +
                       (selected ? std::to_string(static_cast<std::uint64_t>(*selected)) : "-");
            }

            static std::pair<std::string, std::string> indicators(bool open, std::optional<elt::pt> pointer,
                                                                  bool color_open, elt::rect style_view,
                                                                  bool style_focus, bool style_keyboard,
                                                                  bool styles_tab, const panel_surface &surface,
                                                                  elt::rect details) {
                const auto hovered = open && pointer && !color_open && style_view.contains(*pointer)
                                         ? surface.region_at(*pointer, "declaration-")
                                         : std::string{};
                if (style_focus && style_keyboard && open && !color_open && styles_tab) {
                    if (const auto region = surface.focused_region("toggle-")) {
                        const auto &[tag, box] = *region;
                        return {hovered, "[" + std::to_string(box._left - details._left - 1) + "," +
                                             std::to_string(box._top - details._top) + "," +
                                             quote(tag.substr(7)) + "]"};
                    }
                }
                return {hovered, "null"};
            }

            using property_target = std::function<std::optional<core::node_id>(inspect_id)>;
            using inspect_name = std::function<std::string_view(inspect_id)>;
            using box_json = std::function<std::string(inspect_id)>;
            using computed_rows = std::function<std::vector<std::pair<std::string_view, std::string>>(inspect_id)>;
            using property_label = std::function<std::string(core::node_id, const runtime::live_property &)>;

            std::string build(std::uint64_t scene_epoch, std::optional<inspect_id> selected, bool committing,
                              runtime::react_host *host, std::string_view tab, std::uint64_t ack,
                              std::string_view error, bool color_open, std::string_view color_name,
                              std::string_view hover_row, std::string_view focus_box, int details_width,
                              const styles_controller &styles, property_target target, inspect_name name,
                              box_json box, computed_rows computed, property_label label) const {
                const bool valid = selected && host && !committing && target(*selected).has_value();
                const auto native = valid ? target(*selected) : std::nullopt;
                const bool editable = native && *native != host->root();
                const auto flag = [](bool value) {
                    return value ? "true" : "false";
                };
                const auto token = std::to_string(scene_epoch) + "/" +
                                   (selected ? std::to_string(static_cast<std::uint64_t>(*selected)) : "-");
                std::string model =
                    "{\"token\":" + quote(token) + ",\"selected\":" + flag(valid) +
                    ",\"editable\":" + flag(editable) + ",\"tab\":" + quote(tab) +
                    ",\"ack\":" + std::to_string(ack) + ",\"error\":" + quote(error) +
                    ",\"color\":" + flag(color_open) + ",\"colorName\":" + quote(color_name) +
                    ",\"label\":" + quote(valid ? name(*selected) : std::string_view{}) +
                    ",\"hoverRow\":" + quote(hover_row) + ",\"focusBox\":" + std::string(focus_box) +
                    ",\"declarationWidth\":" + std::to_string(std::max(0, details_width - 1 - 24)) +
                    ",\"box\":" + (valid ? box(*selected) : "null") +
                    ",\"sources\":" + quote(editable ? host->style_sources(*native) : std::string_view{}) +
                    ",\"props\":[";
                bool first = true;
                if (editable)
                    for (const auto &prop : host->live_properties(*native)) {
                        if (!first)
                            model += ',';
                        first = false;
                        const auto kind = prop._kind == core::prop_kind::color     ? "color"
                                          : prop._kind == core::prop_kind::boolean ? "bool"
                                                                                   : "value";
                        model += "{\"name\":" + quote(prop._name) + ",\"kind\":" + quote(kind) +
                                 ",\"value\":" + quote(styles_controller::property_text(prop)) +
                                 ",\"colorName\":" + quote(color_name) + ",\"label\":" +
                                 quote(label(*native, prop)) + ",\"visible\":" +
                                 flag(styles_controller::displayed_prop(prop)) + ",\"modified\":" +
                                 flag(prop._modified);
                        if (auto it = styles.disabled_overrides().find({*native, std::string(prop._name)});
                            it != styles.disabled_overrides().end()) {
                            auto saved = prop;
                            saved._value = it->second;
                            model += ",\"disabled\":" + quote(styles_controller::property_text(saved));
                        }
                        model += "}";
                    }
                model += "],\"computed\":[";
                first = true;
                if (valid && tab == "Computed")
                    for (const auto &[key, value] : computed(*selected)) {
                        if (!first)
                            model += ',';
                        first = false;
                        model += "[" + quote(key) + "," + quote(value) + "]";
                    }
                return model + "]}";
            }

        private:
            static std::string quote(std::string_view value) {
                std::string result{"\""};
                for (const unsigned char byte : value) {
                    if (byte == '"' || byte == '\\') {
                        result += '\\';
                        result += static_cast<char>(byte);
                    } else if (byte < 32) {
                        result += "\\u00";
                        constexpr char hex[] = "0123456789abcdef";
                        result += hex[byte >> 4];
                        result += hex[byte & 15];
                    } else
                        result += static_cast<char>(byte);
                }
                result += '"';
                return result;
            }
    };

}  // namespace elt::viewer
