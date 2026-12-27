#pragma once

#include <elt/core/geom.hpp>
#include <elt/core/uitree.hpp>
#include <elt/gfx/font.hpp>
#include <elt/ui/ctrl/ctrl.hpp>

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

    struct scene_visuals {
            std::optional<core::node_id> _focused;
            std::optional<elt::pt> _hover;
    };

    // Layout and painting for one tree root in logical pixels (dp).
    // Run layout after a tree/metrics change and before hit testing or painting.
    class ctrl_scene {
        public:
            ctrl_scene(core::uitree &tree, core::node_id root, bool include_root_boundary = false)
                : _uitree(tree), _root(root), _include_root_boundary(include_root_boundary) {}

            ctrl_scene(const ctrl_scene &) = delete;
            ctrl_scene &operator=(const ctrl_scene &) = delete;

            void layout(elt::rect viewport, const gfx::text_measurer *measurer = nullptr);
            void paint(gfx::painter &, scene_visuals = {}) const;
            // Geometry only. Input eligibility, capture and hover are owned by input_router.
            std::optional<core::node_id> hit_test(elt::pt pos) const;

            core::node_id root() const noexcept {
                return _root;
            }

            const core::uitree &uitree() const noexcept {
                return _uitree;
            }

            const std::vector<arranged_ctrl> &frame() const noexcept {
                return _frame;
            }

        private:
            core::uitree &_uitree;
            core::node_id _root;
            std::vector<arranged_ctrl> _frame;
            bool _include_root_boundary{};
    };

}  // namespace elt::ui
