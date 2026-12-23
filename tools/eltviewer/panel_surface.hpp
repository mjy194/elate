#pragma once

#include "ui_root.hpp"

namespace elt::viewer {

    // Small bridge around a retained React panel. Keeping this boundary in one
    // place prevents panel controllers from depending on ui_root's storage.
    class panel_surface final {
        public:
            explicit panel_surface(ui_root &root) noexcept : _root(root) {}

            bool pointer(ui::ptr_phase phase, elt::pt position = {}) {
                return _root.pointer(phase, position);
            }

            bool hover(std::optional<elt::pt> position) {
                return _root.hover(position);
            }

            bool key(const core::input::key_event &event) {
                return _root.key(event);
            }

            bool focus(bool active) {
                return _root.focus(active);
            }

            bool event(std::string_view name, std::string_view value = {}) {
                return _root.event(name, value);
            }

            auto actions() {
                return _root.actions();
            }

            int scroll_limit() const noexcept {
                return _root.scroll_limit();
            }

            auto next_task_delay() const {
                return _root.next_task_delay();
            }

            auto bounds(std::string_view tag) const {
                return _root.bounds(tag);
            }

            auto region_at(elt::pt position, std::string_view prefix) const {
                return _root.region_at(position, prefix);
            }

            auto focused_region(std::string_view prefix) const {
                return _root.focused_region(prefix);
            }

            auto tag_at(elt::pt position) const {
                return _root.tag_at(position);
            }

            void draw(gfx::painter &painter, elt::rect area, const gfx::text_measurer *measure,
                      std::string_view part, const std::string &model, int pinned = 0, int *scroll = nullptr) {
                _root.draw(painter, area, measure, part, model, pinned, scroll);
            }

        private:
            ui_root &_root;
    };

}  // namespace elt::viewer
