#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
#include <elt/gfx/outline.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/style/css_value.hpp>
#include <elt/ui/style/style_engine.hpp>
#include <elt/ui/style/stylesheet.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "suite.hpp"

using namespace elt::core;

static_assert(!std::is_constructible_v<uitree, type_registry>, "uitree must not bind a temporary type_registry");
static_assert(!std::is_constructible_v<uitree, const type_registry>,
              "uitree must not bind a const temporary type_registry");

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    template <class fn_t>
    void expect_invalid(fn_t &&fn, const char *message) {
        bool rejected = false;
        try {
            fn();
        } catch (const std::invalid_argument &) {
            rejected = true;
        }
        check(rejected, message);
    }

    class probe_ctrl final : public ctrl {
        public:
            bool set_tint(int tint) noexcept {
                if (_tint == tint)
                    return false;
                _tint = tint;
                return true;
            }

            bool set_size(int size) noexcept {
                if (_size == size)
                    return false;
                _size = size;
                return true;
            }

            bool set_size_marking_paint_only(int size) noexcept {
                if (_size == size)
                    return false;
                _size = size;
                mark_dirty(dirty_flag::paint);
                return true;
            }

            bool set_size_marking_layout(int size) noexcept {
                if (_size == size)
                    return false;
                _size = size;
                mark_dirty(dirty_flag::layout);
                return true;
            }

            int _tint{};
            int _size{16};
    };

    const prop_desc probe_props[] = {
        {"tint", prop_kind::integer, dirty_flag::paint,
         [](ctrl &object, const prop_value &value) {
             return static_cast<probe_ctrl &>(object).set_tint(std::get<int>(value));
         }},
        {"size", prop_kind::integer, dirty_flag::layout,
         [](ctrl &object, const prop_value &value) {
             return static_cast<probe_ctrl &>(object).set_size(std::get<int>(value));
         }},
        {"size_paint_only", prop_kind::integer, dirty_flag::layout,
         [](ctrl &object, const prop_value &value) {
             return static_cast<probe_ctrl &>(object).set_size_marking_paint_only(std::get<int>(value));
         }},
        {"size_self_layout", prop_kind::integer, dirty_flag::layout,
         [](ctrl &object, const prop_value &value) {
             return static_cast<probe_ctrl &>(object).set_size_marking_layout(std::get<int>(value));
         }},
    };

    void verify_registry_validation() {
        for (const auto value : {"#AbC", "#AbC8", "#12345600", "#01020380", "#FEDCBA", "transparent"}) {
            const auto parsed = parse_color(value);
            check(parsed && parse_color(format_color(*parsed)) == parsed, "CSS color failed round trip");
        }
        check(format_color(*parse_color("#f008")) == "#FF000088" &&
                  format_color(*parse_color("#12345600")) == "#12345600" &&
                  format_color(*parse_color("#123456FF")) == "#123456",
              "CSS alpha byte ordering or canonical form");
        check(!parse_color("") && !parse_color("#") && !parse_color("#12345") && !parse_color("#00gg") &&
                  !parse_color("#1234567") && !parse_color("#FF1122QQ"),
              "invalid CSS color accepted");
        type_registry registry;
        expect_invalid(
            [&] {
                registry.register_type({"",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        {}});
            },
            "empty type name accepted");
        expect_invalid(
            [&] {
                registry.register_type({"broken", nullptr, {}});
            },
            "null factory accepted");
        const prop_desc bad_null[] = {{"x", prop_kind::integer, dirty_flag::paint, nullptr}};
        expect_invalid(
            [&] {
                registry.register_type({"bad_prop",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        bad_null});
            },
            "null prop callback accepted");
        const prop_desc bad_range[] = {
            {"x", prop_kind::integer, dirty_flag::paint,
             [](ctrl &, const prop_value &) {
                 return false;
             },
             10.0, 5.0},
        };
        expect_invalid(
            [&] {
                registry.register_type({"bad_range",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        bad_range});
            },
            "inverted prop range accepted");
        const prop_desc dup_props[] = {
            {"dup", prop_kind::integer, dirty_flag::paint,
             [](ctrl &, const prop_value &) {
                 return false;
             }},
            {"dup", prop_kind::integer, dirty_flag::paint,
             [](ctrl &, const prop_value &) {
                 return false;
             }},
        };
        expect_invalid(
            [&] {
                registry.register_type({"dup_prop",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        dup_props});
            },
            "duplicate prop name accepted");

        const auto id = registry.register_type({"probe",
                                                []() -> std::unique_ptr<ctrl> {
                                                    return std::make_unique<probe_ctrl>();
                                                },
                                                probe_props});
        check(id == 1 && registry.size() == 1 && registry.find("probe") == id, "type lookup failed");
        check(registry.get(0) == nullptr && registry.get(2) == nullptr, "invalid type_id returned non-null");
        expect_invalid(
            [&] {
                registry.register_type({"probe",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        {}});
            },
            "duplicate type name accepted");
    }

    void verify_dirty_split() {
        type_registry registry;
        const auto probe_type = registry.register_type({"probe",
                                                        []() -> std::unique_ptr<ctrl> {
                                                            return std::make_unique<probe_ctrl>();
                                                        },
                                                        probe_props});
        check(registry.find_prop(probe_type, "missing") == nullptr, "unexpected prop lookup hit");

        uitree tree(registry);
        const auto id = tree.create(probe_type);
        const auto untyped = tree.create(std::make_unique<probe_ctrl>());
        check(tree.type_name(id) == "probe" && tree.type_name(untyped).empty() && tree.type_name(node_id{999}).empty(),
              "type_name did not distinguish registered, untyped, and missing nodes");
        expect_invalid(
            [&] {
                tree.set_prop(untyped, "tint", 1);
            },
            "untyped node accepted set_prop");
        expect_invalid(
            [&] {
                tree.create(99);
            },
            "unknown type_id accepted");

        const auto start = tree.revisions();
        check(tree.set_prop(id, "tint", 42), "paint prop apply failed");
        check(tree.revisions()._paint == start._paint + 1 && tree.revisions()._layout == start._layout,
              "paint-only prop bumped layout revision");
        check(tree.set_prop(id, "tint", 42), "no-op paint prop failed");
        check(tree.revisions()._paint == start._paint + 1 && tree.revisions()._layout == start._layout,
              "no-op paint prop bumped revisions");

        check(tree.set_prop(id, "size", 32), "layout prop apply failed");
        check(tree.revisions()._layout == start._layout + 1 && tree.revisions()._paint == start._paint + 2,
              "layout prop did not bump both layout and paint revisions");

        // Layout descriptor + setter that only marks paint must still advance layout without double-bumping paint.
        const auto before_paint_only = tree.revisions();
        check(tree.set_prop(id, "size_paint_only", 48), "paint-only setter layout prop failed");
        check(tree.revisions()._layout == before_paint_only._layout + 1 &&
                  tree.revisions()._paint == before_paint_only._paint + 1,
              "layout descriptor with paint-only setter did not advance layout cleanly");

        // Layout descriptor + setter that already marks layout must not double-bump either counter.
        const auto before_self_layout = tree.revisions();
        check(tree.set_prop(id, "size_self_layout", 64), "self-layout setter prop failed");
        check(tree.revisions()._layout == before_self_layout._layout + 1 &&
                  tree.revisions()._paint == before_self_layout._paint + 1,
              "self-layout setter double-bumped revisions");

        const auto before_invalid = tree.revisions();
        expect_invalid(
            [&] {
                tree.set_prop(id, "tint", std::string("wrong"));
            },
            "wrong prop value type accepted");
        check(tree.revisions() == before_invalid, "failed prop apply mutated revisions");
    }

    void verify_builtin_column_props() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        const auto col_type = registry.find("column");
        const auto btn_type = registry.find("button");
        check(col_type && btn_type && registry.find("view") && registry.find("text"), "missing builtin types");

        uitree tree(registry);
        const auto col = tree.create(*col_type);
        const auto btn = tree.create(*btn_type);
        check(tree.insert(col, btn), "column attach failed");
        expect_invalid(
            [&] {
                tree.set_prop(btn, "gap", 4);
            },
            "wrong control type accepted column prop");

        const auto before = tree.revisions();
        check(tree.set_prop(col, "padding", 24), "padding apply failed");
        check(tree.revisions()._layout == before._layout + 1 && tree.revisions()._paint == before._paint + 1,
              "padding apply double-bumped or missed revision");
        check(tree.set_prop(col, "padding", 24), "no-op padding apply failed");
        check(tree.revisions() == tree_revisions{before._layout + 1, before._paint + 1},
              "no-op padding apply bumped revision");
        expect_invalid(
            [&] {
                tree.set_prop(col, "gap", -1);
            },
            "negative gap accepted");
        expect_invalid(
            [&] {
                tree.set_prop(col, "padding", 32768);
            },
            "overflow padding accepted");

        elt::ui::ctrl_scene scene(tree, col);
        scene.layout({0, 0, 200, 120});
        check(scene.frame().size() == 2 && scene.frame()[1]._bounds._left == 24 && scene.frame()[1]._bounds._top == 24,
              "registered padding prop did not affect layout");
    }

    void verify_font_props() {
        using namespace elt::gfx;
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto id = tree.create(*registry.find("text"));
        const auto *label = elt::ui::as_ui_ctrl(tree.control(id));
        const auto before = tree.revisions();
        check(label && tree.set_prop(id, "fontFamily", std::string("Space Mono")) &&
                  tree.set_prop(id, "fontWeight", 600) &&
                  label->style().font() == font_desc{14, font_weight::semibold, font_family::code},
              "font style not propagated to renderer descriptor");
        const auto after = tree.revisions();
        check(after == tree_revisions{before._layout + 2, before._paint + 2} && tree.set_prop(id, "fontWeight", 600) &&
                  tree.revisions() == after,
              "font change must invalidate layout exactly once");
        expect_invalid(
            [&] {
                tree.set_prop(id, "fontFamily", std::string("Arbitrary missing face"));
            },
            "unknown font family accepted");
        expect_invalid(
            [&] {
                tree.set_prop(id, "fontWeight", 450);
            },
            "unsupported intermediate weight accepted");
        check(tree.revisions() == after, "invalid font style changed stored descriptor");
        check(tree.set_prop(id, "bold", true) && label->style().font()._weight == font_weight::semibold &&
                  tree.set_prop(id, "fontWeight", 0) && label->style().font()._weight == font_weight::bold,
              "explicit fontWeight overrides legacy bold; clearing restores the legacy style");
    }

    void verify_canonical_style_impact() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto id = tree.create(*registry.find("button"));

        auto check_change = [&](std::string_view name, prop_value value, bool layout, const char *message) {
            const auto before = tree.revisions();
            check(tree.set_prop(id, name, value), message);
            const auto after = tree.revisions();
            check(after._layout == before._layout + (layout ? 1 : 0) && after._paint == before._paint + 1, message);
        };

        check_change("backgroundColor", elt::color{20, 30, 40}, false, "background must be paint-only");
        check_change("borderRadius", 5, false, "radius must be paint-only");
        check_change("width", 120, true, "width must invalidate layout and paint");
        check_change("borderWidth", 2, false, "overlay border width must remain paint-only");
        check_change("boxSizing", std::string("border-box"), true,
                     "switching an existing stroke to border-box must invalidate layout");
        check_change("borderWidth", 3, true, "border-box border width must invalidate layout");
    }

    void verify_css_value_parser() {
        using elt::ui::style::parse_css_value;
        const auto value = [](std::string_view property, std::string_view raw) {
            return parse_css_value(property, raw);
        };
        check(value("width", "120px") == elt::ui::style::css_value{"width", 120},
              "CSS width did not normalize to the native property");
        check(value("flex-grow", "3") == elt::ui::style::css_value{"grow", 3}, "flex-grow did not normalize to grow");
        check(value("padding", "1 2 3 4") == elt::ui::style::css_value{"padding", elt::insets{1, 2, 3, 4}},
              "CSS padding edges did not normalize");
        check(value("padding-left", "7dp") == elt::ui::style::css_value{"paddingLeft", 7},
              "padding-left did not normalize to the native longhand");
        check(value("background-color", "#1234") == elt::ui::style::css_value{"backgroundColor", *parse_color("#1234")},
              "CSS color did not normalize to a native color");
        check(value("font-weight", "bold") == elt::ui::style::css_value{"fontWeight", 700},
              "font-weight keyword did not normalize");
        check(value("text-align", "right") == elt::ui::style::css_value{"textAlign", 2},
              "text-align did not normalize");
        check(value("grid-template-columns", "repeat(3, 1fr)") == elt::ui::style::css_value{"columns", 3},
              "grid columns did not normalize");
        for (const auto &[property, raw] :
             {std::pair{"width", "-1px"}, std::pair{"font-weight", "450"}, std::pair{"text-align", "justify"},
              std::pair{"grid-template-columns", "repeat(0, 1fr)"}, std::pair{"padding-left", "1 2"}})
            check(!value(property, raw), "invalid CSS declaration value accepted by C++");
    }

    void verify_css_stylesheet_parser() {
        using elt::ui::style::compile_stylesheet;
        const auto compiled = compile_stylesheet(
            ":root { --accent: #0037B0; --size: 3px; }\n"
            ".card, .selected { padding: var(--size); background-color: var(--accent); text-align: right; }\n"
            ".card { padding-left: 11px; }",
            "theme.css");
        check(compiled.find("\"classes\":[\"card\",\"selected\"]") != std::string::npos &&
                  compiled.find("\"property\":\"padding\",\"value\":3") != std::string::npos &&
                  compiled.find("\"property\":\"backgroundColor\",\"value\":\"#0037B0\"") != std::string::npos &&
                  compiled.find("\"property\":\"textAlign\",\"value\":\"right\"") != std::string::npos &&
                  compiled.find("\"property\":\"paddingLeft\",\"value\":11") != std::string::npos &&
                  compiled.find("\"file\":\"theme.css\"") != std::string::npos,
              "C++ stylesheet parser lost selectors, theme variables, canonical values or source metadata");
        expect_invalid(
            [&] {
                static_cast<void>(compile_stylesheet(".a { color: maize; }", "bad.css"));
            },
            "C++ stylesheet parser accepted invalid CSS value");
        expect_invalid(
            [&] {
                static_cast<void>(compile_stylesheet(".a { width: var(--missing); }", "bad.css"));
            },
            "C++ stylesheet parser accepted undefined variable");
        expect_invalid(
            [&] {
                static_cast<void>(compile_stylesheet(".a { color: #fff; } trailing", "bad.css"));
            },
            "C++ stylesheet parser accepted trailing malformed CSS");
        expect_invalid(
            [&] {
                static_cast<void>(compile_stylesheet("[data-theme=\"dark\"] { --x: #000; }", "bad.css"));
            },
            "legacy data-theme selector should not be accepted");
        expect_invalid(
            [&] {
                static_cast<void>(compile_stylesheet(":root { --size: 4; } .a { padding: var(--size)px; }", "bad.css"));
            },
            "C++ stylesheet parser accepted invalid spacing variable separator");
        const auto multi_token = compile_stylesheet(
            ":root { --pad-pair: 4px 8px; --pad-h: 12px; }\n"
            ".a { padding: var(--pad-pair); margin: var(--pad-pair) var(--pad-h); }",
            "spacing.css");
        check(multi_token.find("\"property\":\"padding\",\"value\":\"4 8\"") != std::string::npos &&
                  multi_token.find("\"property\":\"margin\",\"value\":\"4 8 12\"") != std::string::npos,
              "C++ stylesheet parser did not expand multi-token spacing variables");
        const auto merged = elt::ui::style::compile_stylesheets({
            {":root { --accent: #111111; } .card { color: var(--accent); }", "base.css"},
            {":root { --accent: #222222; }", "override.css"},
        });
        check(merged.find("#222222") != std::string::npos && merged.find("base.css") != std::string::npos &&
                  merged.find("override.css") == std::string::npos,
              "multiple stylesheet merge did not use the last variable value while preserving rule source");

        const auto cols_defined = compile_stylesheet(
            ":root { --cols: repeat(4, 1fr); }\n"
            ".grid { grid-template-columns: var(--cols, repeat(2, 1fr)); }",
            "grid_defined.css");
        check(cols_defined.find("\"property\":\"columns\",\"value\":4") != std::string::npos,
              "defined variable with parenthesized fallback did not resolve cleanly");

        const auto cols_fallback =
            compile_stylesheet(".grid { grid-template-columns: var(--cols, repeat(2, 1fr)); }", "grid_fallback.css");
        check(cols_fallback.find("\"property\":\"columns\",\"value\":2") != std::string::npos,
              "undefined variable with parenthesized fallback did not resolve cleanly");

        const auto nested_fallback = compile_stylesheet(
            ":root { --cols: repeat(5, 1fr); }\n"
            ".a { grid-template-columns: var(--missing, var(--cols, repeat(2, 1fr))); }\n"
            ".b { grid-template-columns: var(--missing, var(--also-missing, repeat(3, 1fr))); }",
            "nested_fallback.css");
        check(nested_fallback.find("\"property\":\"columns\",\"value\":5") != std::string::npos &&
                  nested_fallback.find("\"property\":\"columns\",\"value\":3") != std::string::npos,
              "nested var() fallbacks or distinct fallbacks for the same undefined variable failed");

        expect_invalid(
            [&] {
                static_cast<void>(
                    compile_stylesheet(".grid { grid-template-columns: var(--cols, repeat(2, 1fr); }", "unclosed.css"));
            },
            "unclosed parenthesis in var() fallback was not rejected");

        {
            std::string dag = ":root { --v0: 1px;";
            for (int i = 1; i <= 30; ++i)
                dag += " --v" + std::to_string(i) + ": var(--v" + std::to_string(i - 1) + ") var(--v" +
                       std::to_string(i - 1) + ");";
            dag += " } .boom { width: var(--v30); }";
            expect_invalid(
                [&] {
                    static_cast<void>(compile_stylesheet(dag, "dag.css"));
                },
                "exponential 30-level acyclic variable chain was not rejected by length limit");
        }

        {
            std::string sequential = ":root { --zero: 0; } .wide { width: ";
            for (int i = 0; i < 70; ++i)
                sequential += "var(--zero)";
            sequential += "42px; }";
            const auto resolved = compile_stylesheet(sequential, "sequential.css");
            check(resolved.find("\"property\":\"width\",\"value\":42") != std::string::npos,
                  "more than 64 sequential var() references in one declaration should not trip nesting depth limit");
        }
    }

    void verify_style_engine() {
        elt::ui::style::style_engine engine;
        engine.load_stylesheet(
            ":root { --pad: 4px; --accent: #112233; }\n"
            ".card { padding: var(--pad); background-color: var(--accent); }\n"
            ".extra { padding-left: 9px; }",
            "base.css");
        const auto node = node_id{1};
        engine.set_node_styles(node, "card extra", {{"backgroundColor", "#445566", *parse_color("#445566")}},
                               {{"padding", "12", 12}});
        auto resolved = engine.resolve(node, true);
        check(resolved._values.at("padding") == prop_value{12} &&
                  resolved._values.at("backgroundColor") == prop_value{*parse_color("#445566")} &&
                  resolved._trace_json.find("base.css") != std::string::npos &&
                  resolved._trace_json.find("JSX property") != std::string::npos,
              "style_engine did not apply rule < inline < attribute cascade");
        check(engine.apply_command(node, "toggle:prop/padding"), "toggle JSX padding failed");
        resolved = engine.resolve(node, true);
        check(resolved._values.at("padding") == prop_value{elt::insets{4, 4, 4, 9}},
              "toggling JSX padding did not fall back to rule shorthand + longhand");
        engine.load_stylesheet(":root { --pad: 6px; }", "override.css");
        resolved = engine.resolve(node, false);
        check(resolved._values.at("padding") == prop_value{elt::insets{6, 6, 6, 9}},
              "loading an override stylesheet did not re-resolve :root variables");
        engine.load_stylesheet(":root { --pad: 8px; }", "override.css");
        resolved = engine.resolve(node, false);
        check(resolved._values.at("padding") == prop_value{elt::insets{8, 8, 8, 9}},
              "reloading same filename did not replace previous override sheet");
        expect_invalid(
            [&] {
                engine.load_stylesheet(".bad { color: invalid; }", "broken.css");
            },
            "broken stylesheet was not rejected");
        resolved = engine.resolve(node, false);
        check(resolved._values.at("padding") == prop_value{elt::insets{8, 8, 8, 9}},
              "failed stylesheet load corrupted previously compiled rules");
        check(engine.apply_command(node, "spacing:padding\n1 2 3 4"), "spacing override failed");
        check(engine.resolve(node, false)._values.at("padding") == prop_value{elt::insets{1, 2, 3, 4}},
              "spacing override did not win");
        check(engine.apply_command(node, "reset"), "reset failed");
        check(engine.resolve(node, false)._values.at("padding") == prop_value{12},
              "reset did not restore authored priority");

        const auto class_only = node_id{2};
        engine.set_node_styles(class_only, "card", {}, {});
        const auto class_resolved = engine.resolve(class_only, true);
        if (!class_resolved._values.contains("padding") || class_resolved._values.at("padding") != prop_value{8})
            throw std::runtime_error("class-only node did not receive CSS style: " + class_resolved._trace_json);
        expect_invalid(
            [&] {
                engine.replace_stylesheets({{".bad { color: invalid; }", "replacement.css"}});
            },
            "invalid replacement stylesheet was accepted");
        check(engine.resolve(class_only, false)._values.at("padding") == prop_value{8},
              "invalid replace changed previous stylesheet or resolved controls");
        engine.replace_stylesheets({{".card { padding: 10px; }", "new.css"}});
        check(engine.resolve(class_only, false)._values.at("padding") == prop_value{10},
              "atomic stylesheet replace did not update class-only control");
        engine.clear_stylesheets();
        check(engine.resolve(class_only, true)._values.empty() && engine.resolve(class_only, true)._trace_json == "[]",
              "clear stylesheets left a stale resolved class style or trace");
        const auto inline_only = node_id{3};
        engine.set_node_styles(inline_only, {}, {{"backgroundColor", "#010203", *parse_color("#010203")}}, {});
        const auto before_clear_trace = engine.resolve(inline_only, true)._trace_json;
        engine.clear_stylesheets();
        check(
            engine.resolve(inline_only, true)._trace_json == before_clear_trace &&
                engine.resolve(inline_only, true)._values.at("backgroundColor") == prop_value{*parse_color("#010203")},
            "clearing stylesheets removed a pure inline style or trace");

        expect_invalid(
            [&] {
                engine.load_stylesheet(":root { --size: 4; } .card { padding: var(--size)px; }", "bad-sep.css");
            },
            "style_engine accepted invalid spacing variable separator");
        engine.replace_stylesheets(
            {{":root { --pad-pair: 4px 8px; --pad-h: 12px; } .card { padding: var(--pad-pair); margin: var(--pad-pair) "
              "var(--pad-h); }",
              "spacing.css"}});
        const auto multi_resolved = engine.resolve(class_only, false);
        check(multi_resolved._values.at("padding") == prop_value{elt::insets{4, 8, 4, 8}} &&
                  multi_resolved._values.at("margin") == prop_value{elt::insets{4, 8, 12, 8}},
              "style_engine did not expand multi-token spacing variables");
    }

    void verify_icon_outline() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto id = tree.create(*registry.find("icon"));
        const auto before = tree.revisions();
        const std::string ring = "0 0 960 0 960 960 0 960;240 240 240 720 720 720 720 240";
        check(tree.set_prop(id, "outline", ring), "valid outline failed");
        const auto changed = tree.revisions();
        check(changed == tree_revisions{before._layout, before._paint + 1} && tree.set_prop(id, "outline", ring) &&
                  tree.revisions() == changed,
              "outline edit/repeat invalidation");
        for (const auto *bad : {"0 0 960 0", "0 0 960 0 80 60;", "5 ;", "5", "4 12 600 600 960 961", "0 0 960 0 -1 500",
                                "0 0 50 X 100 60"}) {
            expect_invalid(
                [&] {
                    tree.set_prop(id, "outline", std::string(bad));
                },
                "malformed outline accepted");
        }
        expect_invalid(
            [&] {
                tree.set_prop(id, "outline", std::string(8193, ' '));
            },
            "oversize outline accepted");
        std::string excessive;
        for (int i = 0; i <= elt::gfx::outline_max_points; ++i)
            excessive += "0 0 ";
        expect_invalid(
            [&] {
                tree.set_prop(id, "outline", excessive);
            },
            "unbounded vertex count");
        check(tree.revisions() == changed, "invalid outline mutated revisions");
        check(tree.set_prop(id, "outline", std::string{}) &&
                  tree.revisions() == tree_revisions{changed._layout, changed._paint + 1},
              "outline not cleared");
    }

    void verify_icon_strokes() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        const auto type = registry.find("icon");
        check(type.has_value(), "missing native icon type");
        uitree tree(registry);
        const auto id = tree.create(*type);
        const auto before = tree.revisions();
        const std::string strokes = "3 5 12 12 21 5;3 19 21 19";
        check(tree.set_prop(id, "strokes", strokes), "icon rejected valid strokes");
        const auto changed = tree.revisions();
        check(changed == tree_revisions{before._layout, before._paint + 1}, "icon edit should only invalidate paint");
        check(tree.set_prop(id, "strokes", strokes) && tree.revisions() == changed, "same strokes should be a no-op");
        for (const auto *malformed : {"3 5 25 17", "3;8 9", "3 5 x 9", "3 5 8", "3 5", "3 5 9 11;"}) {
            expect_invalid(
                [&] {
                    tree.set_prop(id, "strokes", std::string(malformed));
                },
                "icon accepted malformed strokes");
            check(tree.revisions() == changed, "invalid strokes changed the icon");
        }
        check(tree.set_prop(id, "strokes", std::string{}) &&
                  tree.revisions() == tree_revisions{changed._layout, changed._paint + 1},
              "empty strokes should clear the icon without relayout");
    }

}  // namespace

int elt::test::run_prop_registry() {
    try {
        verify_registry_validation();
        verify_dirty_split();
        verify_builtin_column_props();
        verify_font_props();
        verify_canonical_style_impact();
        verify_css_value_parser();
        verify_css_stylesheet_parser();
        verify_style_engine();
        verify_icon_strokes();
        verify_icon_outline();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
