#pragma once

#include <elt/core/geom.hpp>
#include <elt/ui/ctrl/ctrl.hpp>

namespace elt::ui {

    class column final : public ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            bool scene_boundary() const noexcept override {
                return _scene_boundary;
            }

            bool focusable() const noexcept override {
                return _focusable;
            }

            bool accepts_pointer() const noexcept override {
                return _focusable;
            }

            bool set_focusable(bool) noexcept;
            bool set_gap(int gap) noexcept;
            bool set_spacing(int padding, int gap) noexcept;
            bool set_scene_boundary(bool) noexcept;

            int gap() const noexcept {
                return _gap;
            }

            elt::sz measure(ctrl_props, layout::constraints, layout::measure_ctx, layout::children &) const override;
            void arrange(elt::rect, layout::children &) const override;

        private:
            int _gap{};
            bool _focusable{};
            bool _scene_boundary{};
    };

}  // namespace elt::ui
