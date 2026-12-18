#pragma once

#include <elt/core/geom.hpp>
#include <elt/core/uitree.hpp>
#include <elt/gfx/font.hpp>
#include <elt/ui/ctrl/ctrl.hpp>
#include <functional>

namespace elt::ui {

    struct arranged_ctrl {
            core::node_id _id;
            elt::rect _bounds;
            bool _enabled;
            // Logical half-open rectangles, recorded in the same pass that placed the children.
            elt::rect _padding_box{}, _content_box{};
            bool _bounded_paint{};
            elt::rect _margin_box{};
    };

    struct input_result {
            bool _handled{};
            std::optional<core::node_id> _click;
            std::optional<core::event::ctrl::value_change> _change{};
    };

    using pointer_result = input_result;

    // Presentation and input for one tree root in logical pixels (dp). No native window or script dependency.
    // Run layout after a tree/metrics change and before hit testing or painting.
    class ctrl_scene {
        public:
            ctrl_scene(core::uitree &tree, core::node_id root) : _uitree(tree), _root(root) {}

            ctrl_scene(const ctrl_scene &) = delete;
            ctrl_scene &operator=(const ctrl_scene &) = delete;

            void layout(elt::rect viewport, const gfx::text_measurer *measurer = nullptr);
            void paint(gfx::painter &) const;
            std::optional<core::node_id> hit(elt::pt pos) const;
            // Update hover appearance without changing capture, focus, or selection.
            // Return true only when a hovered style changes; nullopt means outside the scene.
            bool hover(std::optional<elt::pt>);
            pointer_result pointer(ptr_phase phase, elt::pt pos = {});
            bool dispatch_click(core::node_id);
            bool dispatch_value(core::event::ctrl::value_change);

            // Observes only eligible, focused input in this scene, before the control's native default.
            void on_key_down(std::function<bool(core::node_id, const core::input::key_event &)> callback) {
                _key_down = std::move(callback);
            }

            input_result key(const core::input::key_event &);
            std::optional<core::node_id> focused() const;
            bool window_focus(bool active);

            const core::uitree &uitree() const noexcept {
                return _uitree;
            }

            const std::vector<arranged_ctrl> &frame() const noexcept {
                return _frame;
            }

        private:
            bool eligible(core::node_id) const;
            void set_focus(std::optional<core::node_id>);
            void advance_focus(bool reverse);
            core::uitree &_uitree;
            core::node_id _root;
            std::vector<arranged_ctrl> _frame;
            std::optional<core::node_id> _pressed, _focused;
            std::function<bool(core::node_id, const core::input::key_event &)> _key_down;
            bool _window_focused{true};
            elt::pt _ptr_pos{};
            std::optional<elt::pt> _hover_pos;
    };

}  // namespace elt::ui
