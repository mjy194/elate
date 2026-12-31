#pragma once

#include <elt/runtime/react_panel.hpp>

#include "workbench.inc"

namespace elt::viewer {

    inline std::string json_string(std::string_view text) {
        static constexpr char hex[] = "0123456789abcdef";
        std::string out{"\""};
        for (const unsigned char byte : text) {
            if (byte == '"' || byte == '\\') {
                out += '\\';
                out += static_cast<char>(byte);
            } else if (byte < 32) {
                out += "\\u00";
                out += hex[byte >> 4];
                out += hex[byte & 15];
            } else
                out += static_cast<char>(byte);
        }
        out += '"';
        return out;
    }

    inline std::string workbench_script() {
        static const std::string script = [] {
            std::string result;
            for (const auto chunk : workbench_parts)
                result.append(chunk);
            return result;
        }();
        return script;
    }

    // Viewer-specific construction only. Hosting, scene routing, scrolling and
    // message framing live in runtime::react_panel.
    class ui_root final {
        public:
            ui_root()
                : _panel([] {
                      return workbench_script();
                  }) {}

            void draw(gfx::painter &painter, elt::rect area, const gfx::text_measurer *measure, std::string_view part,
                      const std::string &model, int pinned = 0, int *scroll = nullptr) {
                _panel.draw(painter, area, measure, part, model, pinned, scroll);
            }

            int scroll_limit() const noexcept {
                return _panel.scroll_limit();
            }

            elt::pt logical(elt::pt position) const {
                return _panel.logical(position);
            }

            bool pointer(ui::ptr_phase phase, elt::pt position = {}) {
                return _panel.pointer(phase, position);
            }

            bool hover(std::optional<elt::pt> position) {
                return _panel.hover(position);
            }

            bool key(const core::input::key_event &event) {
                return _panel.key(event);
            }

            bool focus(bool active) {
                return _panel.focus(active);
            }

            bool event(std::string_view name, std::string_view value = {}) {
                return _panel.event(name, value);
            }

            void drain_ready_tasks() {
                _panel.drain_ready_tasks();
            }

            auto next_task_delay() const {
                return _panel.next_task_delay();
            }

            auto actions() {
                return _panel.actions();
            }

            auto bounds(std::string_view tag) const {
                return _panel.bounds(tag);
            }

            auto region_at(elt::pt position, std::string_view prefix) const {
                return _panel.region_at(position, prefix);
            }

            auto focused_region(std::string_view prefix) const {
                return _panel.focused_region(prefix);
            }

            auto tag_at(elt::pt position) const {
                return _panel.tag_at(position);
            }

        private:
            runtime::react_panel _panel;
    };

}  // namespace elt::viewer
