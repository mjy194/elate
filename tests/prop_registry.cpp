#include <elt/core/type_registry.hpp>
#include <elt/core/uitree.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace elt::core;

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
            elt::sz measure(ctrl_props, elt::ui::layout::constraints, unsigned,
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
        const auto *tint_prop = registry.find_prop(probe_type, "tint");
        const auto *size_prop = registry.find_prop(probe_type, "size");
        check(tint_prop && size_prop && registry.find_prop(probe_type, "missing") == nullptr, "prop lookup failed");

        uitree tree;
        const auto id = tree.create(node_kind::view, registry.get(probe_type)->_create());
        const auto start = tree.revisions();
        check(tree.apply_prop(id, *tint_prop, 42), "paint prop apply failed");
        check(tree.revisions()._paint == start._paint + 1 && tree.revisions()._layout == start._layout,
              "paint-only prop bumped layout revision");
        check(tree.apply_prop(id, *tint_prop, 42), "no-op paint prop failed");
        check(tree.revisions()._paint == start._paint + 1 && tree.revisions()._layout == start._layout,
              "no-op paint prop bumped revisions");
        check(tree.apply_prop(id, *size_prop, 32), "layout prop apply failed");
        check(tree.revisions()._layout == start._layout + 1 && tree.revisions()._paint == start._paint + 2,
              "layout prop did not bump both layout and paint revisions");
        expect_invalid(
            [&] {
                tree.apply_prop(id, *tint_prop, std::string("wrong"));
            },
            "wrong prop value type accepted");
        check(tree.revisions()._layout == start._layout + 1 && tree.revisions()._paint == start._paint + 2,
              "failed prop apply mutated revisions");
    }

    void verify_builtin_column_props() {
        type_registry registry;
        elt::ui::register_builtin_ctrls(registry);
        const auto col_type = registry.find("column");
        const auto btn_type = registry.find("button");
        check(col_type && btn_type && registry.find("view") && registry.find("text"), "missing builtin types");
        const auto *padding_prop = registry.find_prop(*col_type, "padding");
        const auto *gap_prop = registry.find_prop(*col_type, "gap");
        check(padding_prop && gap_prop, "missing column props");

        uitree tree;
        const auto col = tree.create(node_kind::column, registry.get(*col_type)->_create());
        const auto btn = tree.create(node_kind::button, registry.get(*btn_type)->_create());
        check(tree.insert(col, btn), "column attach failed");
        const auto before = tree.revisions();
        check(tree.apply_prop(col, *padding_prop, 24), "padding apply failed");
        check(tree.revisions()._layout == before._layout + 1 && tree.revisions()._paint == before._paint + 1,
              "padding apply double-bumped or missed revision");
        check(tree.apply_prop(col, *padding_prop, 24), "no-op padding apply failed");
        check(tree.revisions() == tree_revisions{before._layout + 1, before._paint + 1},
              "no-op padding apply bumped revision");
        expect_invalid(
            [&] {
                tree.apply_prop(col, *gap_prop, -1);
            },
            "negative gap accepted");
        elt::ui::ctrl_scene scene(tree, col);
        scene.layout({0, 0, 200, 120}, 96);
        check(scene.frame().size() == 2 && scene.frame()[1]._bounds._left == 24 && scene.frame()[1]._bounds._top == 24,
              "registered padding prop did not affect layout");
    }

}  // namespace

int main() {
    try {
        verify_registry_validation();
        verify_dirty_split();
        verify_builtin_column_props();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
