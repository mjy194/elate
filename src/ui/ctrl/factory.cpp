#include <algorithm>
#include <array>
#include <charconv>
#include <elt/gfx/outline.hpp>
#include <elt/gfx/painter.hpp>
#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl/gradient_field.hpp>
#include <elt/ui/ctrl/slider.hpp>
#include <elt/ui/layout/column.hpp>
#include <elt/ui/layout/tiles.hpp>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace elt::ui {
    namespace {

        class label final : public ctrl {
            public:
                elt::sz measure(ctrl_props props, layout::constraints room, layout::measure_ctx ctx,
                                layout::children &) const override {
                    const auto metrics =
                        props._text.empty() ? gfx::text_metrics{} : ctx.measure_text(props._text, style().font());
                    const int text_h = std::clamp(metrics._size._h, 0, std::numeric_limits<int>::max() - 16);
                    const int width = props._text.empty() ? room._max_w : std::max(0, metrics._size._w);
                    return room.fit({width, std::max(38, text_h + 16)});
                }

                void on_paint(gfx::painter &painter, ctrl_props props, elt::rect bounds) const override {
                    if (!props._text.empty())
                        painter.draw_text(bounds, props._text, style()._foreground.value_or(gfx::color{23, 33, 52}),
                                          style().align(), style().font());
                }
        };

        // Overlay siblings in paint order without assigning a separate window or surface.
        class stack final : public ctrl {
            public:
                bool accepts_children() const noexcept override {
                    return true;
                }

                elt::sz measure(ctrl_props, layout::constraints room, layout::measure_ctx,
                                layout::children &children) const override {
                    elt::sz size{};
                    for (std::size_t i = 0; i < children.count(); ++i) {
                        const auto c = children.measure(i, room);
                        size._w = std::max(size._w, c._w);
                        size._h = std::max(size._h, c._h);
                    }
                    return room.fit(size);
                }

                void arrange(elt::rect box, layout::children &children) const override {
                    for (std::size_t i = 0; i < children.count(); ++i)
                        children.arrange(i, box);
                }
        };

        // A small native stroke icon; the artwork is supplied by the React application.
        // Coordinates are integers on a 24-unit square, pairs separated by spaces and strokes by semicolons.
        class icon final : public btn {
            public:
                explicit icon(bool action = false) : _action(action) {}

                // Reuse button activation, not the button's default chrome. The icon and
                // iconButton background remain the parent's unless the caller supplies a fill.
                std::optional<gfx::color> default_background(ctrl_props) const noexcept override {
                    return std::nullopt;
                }

                bool accepts_pointer() const noexcept override {
                    return _action;
                }

                bool focusable() const noexcept override {
                    return _action;
                }

                bool set_outline(std::string_view source) {
                    if (source.size() > 8192)
                        throw std::invalid_argument("icon outline exceeds 8192 bytes");
                    if (source == _outline_source)
                        return false;
                    const std::string text(source);
                    std::vector<gfx::outline_point> points;
                    int count = 0;
                    const auto spaces = [&] {
                        while (!source.empty() && source.front() == ' ')
                            source.remove_prefix(1);
                    };
                    const auto coordinate = [&]() {
                        int value{};
                        const auto *end = source.data() + source.size();
                        const auto [next, ec] = std::from_chars(source.data(), end, value);
                        if (ec != std::errc{} || value < 0 || value > gfx::outline_extent ||
                            (next != end && *next != ' ' && *next != ';'))
                            throw std::invalid_argument("invalid icon outline coordinate");
                        source.remove_prefix(static_cast<std::size_t>(next - source.data()));
                        spaces();
                        return static_cast<std::int16_t>(value);
                    };
                    spaces();
                    while (!source.empty()) {
                        if (source.front() == ';') {
                            if (count < 3)
                                throw std::invalid_argument("incomplete icon contour");
                            count = 0;
                            source.remove_prefix(1);
                            spaces();
                            continue;
                        }
                        if (points.size() == gfx::outline_max_points)
                            throw std::invalid_argument("too many icon outline vertices");
                        const auto x = coordinate();
                        const auto y = coordinate();
                        points.push_back({x, y, count++ == 0});
                    }
                    if (!points.empty() && count < 3)
                        throw std::invalid_argument("incomplete icon contour");
                    _outline_source = text;
                    _outline = std::move(points);
                    mark_dirty(core::dirty_flag::paint);
                    return true;
                }

                bool set_strokes(std::string_view source) {
                    if (source.size() > 2048)
                        throw std::invalid_argument("icon strokes exceed 2048 bytes");
                    while (!source.empty() && source.back() == ' ')
                        source.remove_suffix(1);
                    if (source == _source)
                        return false;
                    std::vector<segment> segments;
                    std::array<int, 2> coords{};
                    std::size_t coord = 0;
                    std::optional<elt::pt> previous;
                    bool has_segment = false;
                    const std::string normalized(source);
                    while (!source.empty()) {
                        if (source.front() == ' ' || source.front() == ';') {
                            if (source.front() == ';') {
                                if (!has_segment || coord != 0)
                                    throw std::invalid_argument("incomplete icon stroke");
                                previous.reset();
                                has_segment = false;
                            }
                            source.remove_prefix(1);
                            continue;
                        }
                        int value{};
                        const auto *end = source.data() + source.size();
                        const auto [next, ec] = std::from_chars(source.data(), end, value);
                        if (ec != std::errc{} || value < 0 || value > 24 ||
                            (next != end && *next != ' ' && *next != ';'))
                            throw std::invalid_argument("invalid icon coordinate");
                        source.remove_prefix(static_cast<std::size_t>(next - source.data()));
                        coords[coord++] = value;
                        if (coord == 2) {
                            const elt::pt point{coords[0], coords[1]};
                            if (previous) {
                                segments.push_back({*previous, point});
                                has_segment = true;
                            }
                            previous = point;
                            coord = 0;
                        }
                    }
                    if (coord != 0 || (!normalized.empty() && !has_segment))
                        throw std::invalid_argument("incomplete icon stroke");
                    _source = normalized;
                    _segments = std::move(segments);
                    mark_dirty(core::dirty_flag::paint);
                    return true;
                }

                elt::sz measure(ctrl_props, layout::constraints room, layout::measure_ctx,
                                layout::children &) const override {
                    return room.fit({20, 20});
                }

                void on_paint(gfx::painter &painter, ctrl_props props, elt::rect bounds) const override {
                    if (_action && props._focused)
                        painter.stroke_rect(bounds, {0, 55, 176});
                    const auto color = style()._foreground.value_or(gfx::color{26, 27, 35});
                    if (!_outline.empty()) {
                        const int size =
                            std::min({_action && style()._font_size > 0 ? style()._font_size : bounds.width(),
                                      bounds.width(), bounds.height()});
                        const int x = bounds._left + (bounds.width() - size) / 2;
                        const int y = bounds._top + (bounds.height() - size) / 2;
                        gfx::draw_outline(painter, {x, y, x + size, y + size}, _outline, color, {0, 0, 0, 0});
                        return;
                    }
                    const int size = std::min({bounds.width(), bounds.height(), 24});
                    if (size <= 2)
                        return;
                    const int x = bounds._left + (bounds.width() - size) / 2;
                    const int y = bounds._top + (bounds.height() - size) / 2;
                    const auto map = [&](elt::pt pos) -> elt::pt {
                        return {x + (pos._x * (size - 1) + 12) / 24, y + (pos._y * (size - 1) + 12) / 24};
                    };
                    for (const auto &s : _segments)
                        painter.draw_line(map(s._from), map(s._to), color, size >= 18 ? 2 : 1);
                }

            private:
                bool _action{};

                struct segment {
                        elt::pt _from, _to;
                };

                std::string _outline_source;
                std::vector<gfx::outline_point> _outline;
                std::string _source;
                std::vector<segment> _segments;
        };

        template <class ctrl_t = ctrl>
        ctrl_t &require_ctrl(core::ctrl &object) {
            auto *typed = dynamic_cast<ctrl_t *>(&object);
            if (!typed)
                throw std::invalid_argument("Elate property target control type mismatch");
            return *typed;
        }

        template <class ctrl_t = ctrl>
        const ctrl_t &require_ctrl(const core::ctrl &object) {
            const auto *typed = dynamic_cast<const ctrl_t *>(&object);
            if (!typed)
                throw std::invalid_argument("Elate property target control type mismatch");
            return *typed;
        }

        const core::prop_desc icon_props[]{
            {"outline", core::prop_kind::text, core::dirty_flag::paint,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<icon>(object).set_outline(std::get<std::string>(value));
             }},
            {"strokes", core::prop_kind::text, core::dirty_flag::paint,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<icon>(object).set_strokes(std::get<std::string>(value));
             }},
        };

        template <auto member, core::prop_kind kind, core::dirty_flag dirty = core::dirty_flag::paint>
        core::prop_desc style_definition(std::string_view name, core::prop_value initial, double min = 0,
                                         double max = 32767) {
            using value_type = std::remove_cvref_t<decltype(ctrl_style{}.*member)>;
            return {name,
                    kind,
                    dirty,
                    [](core::ctrl &object, const core::prop_value &value) {
                        auto &ui_obj = require_ctrl(object);
                        auto style = ui_obj.style();
                        style.*member = std::get<value_type>(value);
                        return ui_obj.set_style(style);
                    },
                    min,
                    max,
                    [](const core::ctrl &object) -> core::prop_value {
                        return require_ctrl(object).style().*member;
                    },
                    std::move(initial),
                    true};
        }

        template <std::optional<gfx::color> ctrl_style::*member>
        core::prop_desc optional_color(std::string_view name) {
            constexpr gfx::color clear{0, 0, 0, 0};
            return {name,
                    core::prop_kind::color,
                    core::dirty_flag::paint,
                    [](core::ctrl &object, const core::prop_value &value) {
                        auto &ui_obj = require_ctrl(object);
                        auto style = ui_obj.style();
                        style.*member = std::get<gfx::color>(value);
                        return ui_obj.set_style(style);
                    },
                    0,
                    0,
                    [](const core::ctrl &object) -> core::prop_value {
                        return (require_ctrl(object).style().*member).value_or(gfx::color{0, 0, 0, 0});
                    },
                    clear,
                    true,
                    [](core::ctrl &object) {
                        auto &ui_obj = require_ctrl(object);
                        auto style = ui_obj.style();
                        (style.*member).reset();
                        ui_obj.set_style(style);
                    }};
        }

        constexpr std::pair<std::string_view, gfx::font_family> font_families[]{
            {"system-ui", gfx::font_family::ui},
            {"Space Mono", gfx::font_family::code},
            {"Space Grotesk", gfx::font_family::headline},
            {"Ubuntu", gfx::font_family::label}};
        constexpr std::pair<int, gfx::font_weight> font_weights[]{{400, gfx::font_weight::normal},
                                                                  {500, gfx::font_weight::medium},
                                                                  {600, gfx::font_weight::semibold},
                                                                  {700, gfx::font_weight::bold}};

        const core::prop_desc box_sizing_prop{
            "boxSizing",
            core::prop_kind::text,
            core::dirty_flag::paint,  // ctrl::set_style promotes changes to the used border to layout.
            [](core::ctrl &object, const core::prop_value &value) {
                const auto &name = std::get<std::string>(value);
                if (name != "border-box" && name != "-elate-overlay")
                    throw std::invalid_argument("unsupported Elate box sizing");
                auto &ui_obj = require_ctrl(object);
                auto style = ui_obj.style();
                style._border_box = name == "border-box";
                return ui_obj.set_style(style);
            },
            0,
            0,
            [](const core::ctrl &object) -> core::prop_value {
                return std::string(require_ctrl(object).style()._border_box ? "border-box" : "-elate-overlay");
            },
            std::string("-elate-overlay"),
            true};

        const core::prop_desc font_family_prop{
            "fontFamily",
            core::prop_kind::text,
            core::dirty_flag::layout,
            [](core::ctrl &object, const core::prop_value &value) {
                const auto &name = std::get<std::string>(value);
                const auto *font = std::find_if(std::begin(font_families), std::end(font_families), [&](auto entry) {
                    return entry.first == name;
                });
                if (font == std::end(font_families))
                    throw std::invalid_argument("unsupported Elate font family");
                auto &ui_obj = require_ctrl(object);
                auto style = ui_obj.style();
                style._font_family = font->second;
                return ui_obj.set_style(style);
            },
            0,
            0,
            [](const core::ctrl &object) -> core::prop_value {
                const auto current = require_ctrl(object).style()._font_family;
                for (const auto &[name, family] : font_families)
                    if (family == current)
                        return std::string(name);
                return std::string("system-ui");
            },
            std::string("system-ui"),
            true};

        const core::prop_desc font_weight_prop{
            "fontWeight",
            core::prop_kind::integer,
            core::dirty_flag::layout,
            [](core::ctrl &object, const core::prop_value &value) {
                const auto weight = std::get<int>(value);
                auto &ui_obj = require_ctrl(object);
                auto style = ui_obj.style();
                if (weight == 0)
                    style._font_weight.reset();  // Fall back to the legacy bold prop.
                else {
                    const auto *font = std::find_if(std::begin(font_weights), std::end(font_weights), [&](auto entry) {
                        return entry.first == weight;
                    });
                    if (font == std::end(font_weights))
                        throw std::invalid_argument("unsupported Elate font weight");
                    style._font_weight = font->second;
                }
                return ui_obj.set_style(style);
            },
            0,
            700,
            [](const core::ctrl &object) -> core::prop_value {
                const auto current = require_ctrl(object).style()._font_weight;
                for (const auto &[weight, font] : font_weights)
                    if (font == current)
                        return weight;
                return 0;
            },
            0,
            true};

        template <auto member>
        core::prop_desc spacing_prop(std::string_view name) {
            constexpr bool has_native_fallback = std::is_same_v<decltype(member), std::optional<insets> ctrl_style::*>;
            void (*unset)(core::ctrl &) = nullptr;
            if constexpr (has_native_fallback)
                unset = [](core::ctrl &object) {
                    auto &ui_obj = require_ctrl(object);
                    auto style = ui_obj.style();
                    (style.*member).reset();
                    ui_obj.set_style(style);
                };
            return {name,
                    core::prop_kind::spacing,
                    core::dirty_flag::layout,
                    [](core::ctrl &object, const core::prop_value &value) {
                        auto &ui_obj = require_ctrl(object);
                        auto style = ui_obj.style();
                        const auto *edges = std::get_if<insets>(&value);
                        style.*member = edges ? *edges : insets::uniform(std::get<int>(value));
                        return ui_obj.set_style(style);
                    },
                    0,
                    32767,
                    [](const core::ctrl &object) -> core::prop_value {
                        const auto &ui_obj = require_ctrl(object);
                        auto e = insets{};
                        if constexpr (has_native_fallback) {
                            const auto &authored = ui_obj.style().*member;
                            e = authored ? *authored : insets::uniform(std::max(0, ui_obj.padding()));
                        } else
                            e = ui_obj.style().*member;
                        if (e == insets::uniform(e._top))
                            return e._top;
                        return e;
                    },
                    0,
                    true,
                    unset};
        }

        std::vector<core::prop_desc> builtins(std::span<const core::prop_desc> extra, bool legacy_padding) {
            using s = ctrl_style;
            using enum core::prop_kind;
            constexpr auto layout = core::dirty_flag::layout;
            const gfx::color none{0, 0, 0, 0};
            std::vector<core::prop_desc> values{
                box_sizing_prop,
                spacing_prop<&s::_padding>("padding"),
                spacing_prop<&s::_margin>("margin"),
                style_definition<&s::_width, integer, layout>("width", -1, -1),
                style_definition<&s::_height, integer, layout>("height", -1, -1),
                style_definition<&s::_grow, integer, layout>("grow", 0, 0, 256),
                optional_color<&s::_background>("backgroundColor"),
                optional_color<&s::_foreground>("color"),
                style_definition<&s::_border, color>("borderColor", none),
                optional_color<&s::_hover_border>("hoverBorderColor"),
                style_definition<&s::_border_width, integer>("borderWidth", 0, 0, 256),
                style_definition<&s::_radius, integer>("borderRadius", 0, 0, 256),
                style_definition<&s::_font_size, integer, layout>("fontSize", 0, 0, 256),
                style_definition<&s::_bold, boolean, layout>("bold", false),
                font_family_prop,
                font_weight_prop,
                style_definition<&s::_align, integer>("textAlign", -1, -1, 2),
            };
            if (legacy_padding) {
                // Existing distributed JSX bundles send container padding via setProps before the style bag.
                const auto prop = std::find_if(values.begin(), values.end(), [](const auto &p) {
                    return p._name == "padding";
                });
                prop->_style = false;
            }
            values.insert(values.begin(), extra.begin(), extra.end());
            return values;
        }

        const core::prop_desc focusable_column{
            "focusable",
            core::prop_kind::boolean,
            core::dirty_flag::layout,
            [](core::ctrl &object, const core::prop_value &value) {
                return require_ctrl<column>(object).set_focusable(std::get<bool>(value));
            },
            0,
            1,
            [](const core::ctrl &object) -> core::prop_value {
                return require_ctrl<column>(object).focusable();
            },
            false};

        const core::prop_desc column_props[] = {
            focusable_column,
            {"gap", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<column>(object).set_gap(std::get<int>(value));
             },
             0.0, 32767.0,
             [](const core::ctrl &c) -> core::prop_value {
                 return require_ctrl<column>(c).gap();
             },
             0},
        };

        const core::prop_desc tile_gap{"gap",
                                       core::prop_kind::integer,
                                       core::dirty_flag::layout,
                                       [](core::ctrl &object, const core::prop_value &value) {
                                           return require_ctrl<tile_layout>(object).set_gap(std::get<int>(value));
                                       },
                                       0,
                                       32767,
                                       [](const core::ctrl &object) -> core::prop_value {
                                           return require_ctrl<tile_layout>(object).gap();
                                       },
                                       0};
        const core::prop_desc row_props[]{tile_gap};
        const core::prop_desc grid_props[]{
            tile_gap,
            {"columns", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<grid>(object).set_columns(std::get<int>(value));
             },
             1, 256,
             [](const core::ctrl &c) -> core::prop_value {
                 return require_ctrl<grid>(c).columns();
             },
             2},
        };
        const core::prop_desc button_props[]{
            {"flat", core::prop_kind::boolean, core::dirty_flag::paint,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<btn>(object).set_flat(std::get<bool>(value));
             }},
        };
        const core::prop_desc field_props[]{
            {"stops", core::prop_kind::text, core::dirty_flag::paint,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).stops(std::get<std::string>(v));
             }},
            {"bottomColor", core::prop_kind::color, core::dirty_flag::paint,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).bottom(std::get<gfx::color>(v));
             }},
            {"checkerSize", core::prop_kind::integer, core::dirty_flag::paint,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).checker(std::get<int>(v));
             },
             0, 256},
            {"axes", core::prop_kind::integer, core::dirty_flag::layout,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).axes(std::get<int>(v));
             },
             0, 2},
            {"x", core::prop_kind::number, core::dirty_flag::paint,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).position(std::get<double>(v), false);
             },
             0, 1},
            {"y", core::prop_kind::number, core::dirty_flag::paint,
             [](core::ctrl &o, const core::prop_value &v) {
                 return require_ctrl<gradient_field>(o).position(std::get<double>(v), true);
             },
             0, 1}};
        const core::prop_desc slider_props[]{
            {"trackOnly", core::prop_kind::boolean, core::dirty_flag::paint,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<slider>(object).set_track_only(std::get<bool>(value));
             }},
            {"value", core::prop_kind::number, core::dirty_flag::paint,
             [](core::ctrl &object, const core::prop_value &value) {
                 return require_ctrl<slider>(object).set_value(std::get<double>(value));
             },
             0, 1},
        };

    }  // namespace

    std::unique_ptr<ctrl> make_ctrl(ctrl_kind kind) {
        switch (kind) {
            case ctrl_kind::view:
            case ctrl_kind::column:
                return std::make_unique<column>();
            case ctrl_kind::text:
                return std::make_unique<label>();
            case ctrl_kind::button:
                return std::make_unique<btn>();
            case ctrl_kind::row:
                return std::make_unique<row>();
            case ctrl_kind::grid:
                return std::make_unique<grid>();
            case ctrl_kind::stack:
                return std::make_unique<stack>();
            case ctrl_kind::gradient_field:
                return std::make_unique<gradient_field>();
            case ctrl_kind::icon_button:
                return std::make_unique<icon>(true);
            case ctrl_kind::slider:
                return std::make_unique<slider>();
            case ctrl_kind::icon:
                return std::make_unique<icon>();
        }
        throw std::invalid_argument("unknown Elate control kind");
    }

    void register_builtin_ctrls(core::type_registry &registry) {
        const auto add = [&](std::string_view name, std::unique_ptr<core::ctrl> (*factory)(),
                             std::span<const core::prop_desc> extra = {}) {
            const auto props = builtins(extra, name == "column" || name == "row" || name == "grid");
            registry.register_type({name, factory, props});
        };
        add(
            "view",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<column>();
            },
            std::span(&focusable_column, 1));
        add(
            "window",
            []() -> std::unique_ptr<core::ctrl> {
                auto result = std::make_unique<column>();
                result->set_scene_boundary(true);
                return result;
            },
            std::span(&focusable_column, 1));
        add("text", []() -> std::unique_ptr<core::ctrl> {
            return std::make_unique<label>();
        });
        add(
            "button",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<btn>();
            },
            button_props);
        add(
            "column",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<column>();
            },
            column_props);
        add(
            "row",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<row>();
            },
            row_props);
        add(
            "grid",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<grid>();
            },
            grid_props);
        add("stack", []() -> std::unique_ptr<core::ctrl> {
            return std::make_unique<stack>();
        });
        add(
            "gradientField",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<gradient_field>();
            },
            field_props);
        add(
            "iconButton",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<icon>(true);
            },
            icon_props);
        add(
            "slider",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<slider>();
            },
            slider_props);
        add(
            "icon",
            []() -> std::unique_ptr<core::ctrl> {
                return std::make_unique<icon>();
            },
            icon_props);
    }

}  // namespace elt::ui
