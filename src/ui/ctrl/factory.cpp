#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/layout/column.hpp>
#include <stdexcept>

namespace elt::ui {
    namespace {

        class label final : public core::ctrl {
            public:
                elt::sz measure(core::ctrl_props, layout::constraints room, unsigned dpi,
                                layout::children &) const override {
                    return room.fit({room._max_w, layout::scaled(38, dpi)});
                }

                void on_paint(gfx::painter &painter, core::ctrl_props props, elt::rect bounds,
                              unsigned) const override {
                    if (!props._text.empty())
                        painter.text_centered(bounds, props._text, {23, 33, 52});
                }
        };

        int check_spacing(const core::prop_value &value) {
            const int length = std::get<int>(value);
            if (length < 0 || length > 32767)
                throw std::invalid_argument("spacing must be between 0 and 32767");
            return length;
        }

        constexpr core::prop_desc column_props[] = {
            {"padding", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return static_cast<column &>(object).set_padding(check_spacing(value));
             }},
            {"gap", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return static_cast<column &>(object).set_gap(check_spacing(value));
             }},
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

    void register_builtin_ctrls(core::type_registry &registry) {
        registry.register_type({"view",
                                []() -> std::unique_ptr<core::ctrl> {
                                    return std::make_unique<column>();
                                },
                                {}});
        registry.register_type({"text",
                                []() -> std::unique_ptr<core::ctrl> {
                                    return std::make_unique<label>();
                                },
                                {}});
        registry.register_type({"button",
                                []() -> std::unique_ptr<core::ctrl> {
                                    return std::make_unique<btn>();
                                },
                                {}});
        registry.register_type({"column",
                                []() -> std::unique_ptr<core::ctrl> {
                                    return std::make_unique<column>();
                                },
                                column_props});
    }

}  // namespace elt::ui
