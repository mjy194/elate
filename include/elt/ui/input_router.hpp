#pragma once

#include <elt/ui/ctrl_scene.hpp>
#include <functional>
#include <utility>

namespace elt::ui {

    struct input_result {
            bool _handled{};
            std::optional<core::node_id> _click{};
            std::optional<core::event::ctrl::value_change> _change{};
    };

    // Routes user input through a laid-out scene and translates control intents
    // into typed control events. One router belongs to one interactive presentation.
    class input_router final {
        public:
            explicit input_router(const ctrl_scene &scene) noexcept : _scene(scene) {}

            input_router(const input_router &) = delete;
            input_router &operator=(const input_router &) = delete;

            bool hover(std::optional<elt::pt>);
            input_result pointer(ptr_phase, elt::pt = {});
            input_result key(const core::input::key_event &);
            bool focus(bool active);
            std::optional<core::node_id> hit_target(elt::pt) const;
            // Individual dispatches report listener delivery. Combined dispatch reports input consumption.
            bool dispatch_click(core::node_id);
            bool dispatch_value(const core::event::ctrl::value_change &);
            bool dispatch(const input_result &);
            std::optional<core::node_id> focused() const;

            scene_visuals visuals() const {
                return {focused(), _hover_pos};
            }

            // Call after scene.layout(); cancels a press if its target disappeared or became disabled.
            bool reconcile();

            void on_key_down(std::function<bool(core::node_id, const core::input::key_event &)> callback) {
                _key_down = std::move(callback);
            }

        private:
            bool eligible(core::node_id) const;
            void set_focus(std::optional<core::node_id>);
            void advance_focus(bool reverse);

            const ctrl_scene &_scene;
            std::optional<core::node_id> _pressed, _focused;
            std::function<bool(core::node_id, const core::input::key_event &)> _key_down;
            bool _window_focused{true};
            elt::pt _ptr_pos{};
            std::optional<elt::pt> _hover_pos;
    };
}  // namespace elt::ui
