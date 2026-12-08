#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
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

    constexpr prop_desc probe_props[] = {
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
        constexpr prop_desc bad_null[] = {{"x", prop_kind::integer, dirty_flag::paint, nullptr}};
        expect_invalid(
            [&] {
                registry.register_type({"bad_prop",
                                        []() -> std::unique_ptr<ctrl> {
                                            return std::make_unique<probe_ctrl>();
                                        },
                                        bad_null});
            },
            "null prop callback accepted");
        constexpr prop_desc bad_range[] = {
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
        constexpr prop_desc dup_props[] = {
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
                tree.set_prop(btn, "padding", 4);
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

}  // namespace

int elt::test::run_prop_registry() {
    try {
        verify_registry_validation();
        verify_dirty_split();
        verify_builtin_column_props();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
