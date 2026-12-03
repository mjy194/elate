#include <elt/ui/controls/btn.hpp>
#include <elt/ui/controls/factory.hpp>
#include <elt/ui/layout/column.hpp>
#include <stdexcept>

namespace elt::ui {
    namespace {

        class label final : public core::ctrl {
            public:
                fund::sz measure(core::ctrl_props, layout::constraints room, unsigned dpi,
                                 layout::children &) const override {
                    return room.fit({room._max_w, layout::scaled(38, dpi)});
                }

                void on_paint(gfx::painter &painter, core::ctrl_props props, fund::rect bounds,
                              unsigned) const override {
                    if (!props._text.empty())
                        painter.text_centered(bounds, props._text, {23, 33, 52});
                }
        };

    }  // namespace

    std::unique_ptr<core::ctrl> make_ctrl(core::node_kind kind) {
        using core::node_kind;
        switch (kind) {
            case node_kind::view:
            case node_kind::column:
                return std::make_unique<column>();
            case node_kind::text:
                return std::make_unique<label>();
            case node_kind::button:
                return std::make_unique<btn>();
        }
        throw std::invalid_argument("unknown Elate control kind");
    }

}  // namespace elt::ui
