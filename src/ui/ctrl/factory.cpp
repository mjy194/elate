#include <algorithm>
#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/layout/column.hpp>
#include <limits>
#include <stdexcept>

namespace elt::ui {
    namespace {

        class label final : public core::ctrl {
            public:
                elt::sz measure(core::ctrl_props props, layout::constraints room, layout::measure_ctx ctx,
                                layout::children &) const override {
                    const auto metrics = props._text.empty() ? gfx::text_metrics{} : ctx.measure_text(props._text);
                    const int text_h = std::clamp(metrics._size._h, 0, std::numeric_limits<int>::max() - 16);
                    const int width = props._text.empty() ? room._max_w : std::max(0, metrics._size._w);
                    return room.fit({width, std::max(38, text_h + 16)});
                }

                void on_paint(gfx::painter &painter, core::ctrl_props props, elt::rect bounds) const override {
                    if (!props._text.empty())
                        painter.text_centered(bounds, props._text, {23, 33, 52});
                }
        };

        constexpr core::prop_desc column_props[] = {
            {"padding", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return static_cast<column &>(object).set_padding(std::get<int>(value));
             },
             0.0, 32767.0},
            {"gap", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return static_cast<column &>(object).set_gap(std::get<int>(value));
             },
             0.0, 32767.0},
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
