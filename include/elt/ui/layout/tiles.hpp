#pragma once

#include <elt/core/ctrl/ctrl.hpp>

namespace elt::ui {

    // Equal-width tracks with independent row heights. Row uses one track per child.
    class tile_layout : public core::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            bool set_padding(int value) noexcept;
            bool set_gap(int value) noexcept;

            int padding() const noexcept {
                return _padding;
            }

            int gap() const noexcept {
                return _gap;
            }

            elt::sz measure(core::ctrl_props, layout::constraints, layout::measure_ctx,
                            layout::children &) const override;
            void arrange(elt::rect, layout::children &) const override;

        protected:
            // A zero column count means unwrapped row.
            explicit tile_layout(int columns) noexcept : _columns(columns) {}

            void update_columns(int columns) noexcept;

            int columns() const noexcept {
                return _columns;
            }

        private:
            int _columns, _padding{}, _gap{};
    };

    class row final : public tile_layout {
        public:
            row() noexcept : tile_layout(0) {}
    };

    class grid final : public tile_layout {
        public:
            grid() noexcept : tile_layout(2) {}

            int columns() const noexcept {
                return tile_layout::columns();
            }

            bool set_columns(int value) noexcept;
    };
}  // namespace elt::ui
