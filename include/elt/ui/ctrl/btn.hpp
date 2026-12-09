#pragma once

#include <elt/core/ctrl/ctrl.hpp>
#include <elt/core/geom.hpp>

namespace elt::ui {

    class btn : public core::ctrl {
        public:
            static constexpr gfx::color normal_fill{34, 76, 171};

            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            std::optional<gfx::color> default_background(core::ctrl_props) const noexcept override;
            void on_paint(gfx::painter &, core::ctrl_props, elt::rect) const override;

            bool focusable() const noexcept override {
                return true;
            }

            void on_focus(bool active) noexcept override;
            core::key_result on_key(const core::input::key_event &) noexcept override;

            bool accepts_pointer() const noexcept override {
                return true;
            }

            bool on_pointer(core::ptr_phase, bool inside) noexcept override;

            bool set_flat(bool value) noexcept {
                if (_flat == value)
                    return false;
                _flat = value;
                mark_dirty(core::dirty_flag::paint);
                return true;
            }

        private:
            bool _flat{};
            bool _held{};
            bool _pressed{}, _key_held{};
    };

}  // namespace elt::ui
