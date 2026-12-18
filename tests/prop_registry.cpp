#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
#include <elt/gfx/outline.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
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
            elt::sz measure(ctrl_props, elt::ui::layout::constraints, elt::ui::layout::measure_ctx,
                            elt::ui::layout::children &) const override {
                return {_size, _size};
            }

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
        const auto id = tree.create(probe_type, node_kind::view);
        const auto untyped = tree.create(node_kind::view, std::make_unique<probe_ctrl>());
        expect_invalid(
            [&] {
                tree.set_prop(untyped, "tint", 1);
            },
            "untyped node accepted set_prop");
        expect_invalid(
            [&] {
                tree.create(99, node_kind::view);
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
        const auto col = tree.create(*col_type, node_kind::column);
        const auto btn = tree.create(*btn_type, node_kind::button);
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
        const auto id = tree.create(*registry.find("text"), node_kind::text);
        const auto *label = tree.control(id);
        const auto before = tree.revisions();
        check(tree.set_prop(id, "fontFamily", std::string("Space Mono")) && tree.set_prop(id, "fontWeight", 600) &&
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

    void verify_icon_outline() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto id = tree.create(*registry.find("icon"), node_kind::icon);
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
        const auto id = tree.create(*type, node_kind::icon);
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
        verify_icon_strokes();
        verify_icon_outline();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
