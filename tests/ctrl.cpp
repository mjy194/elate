#include <elt/gfx/painter.hpp>
#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/input_router.hpp>
#include <elt/ui/layout/column.hpp>
#include <elt/ui/layout/tiles.hpp>
#include <iostream>
#include <stdexcept>

#include "suite.hpp"

using namespace elt;
using namespace elt::core;
using namespace elt::ui;

namespace {

    void check(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }

    class no_children final : public layout::children {
        public:
            std::size_t count() const noexcept override {
                return 0;
            }

            elt::sz measure(std::size_t, layout::constraints) override {
                throw std::logic_error("unexpected child");
            }

            void arrange(std::size_t, elt::rect) override {
                throw std::logic_error("unexpected child");
            }
    };

    class fixed_measurer final : public gfx::text_measurer {
        public:
            gfx::text_metrics measure_text(std::string_view utf8, gfx::font_desc) const override {
                return {{static_cast<int>(utf8.size()) * 10, 16}, 13};
            }
    };

    class recording_painter final : public gfx::painter {
        public:
            void fill(elt::rect area, gfx::color color) override {
                _fill = area;
                _color = color;
            }

            void stroke_rect(elt::rect area, gfx::color color, int width) override {
                _stroke = area;
                _stroke_color = color;
                _stroke_width = width;
            }

            void draw_line(elt::pt, elt::pt, gfx::color, int) override {}

            void draw_text(elt::rect area, std::string_view, gfx::color, gfx::text_align, gfx::font_desc) override {
                _text = area;
                _text_clip = _clips.empty() ? std::nullopt : std::optional{_clips.back()};
            }

            void push_clip(elt::rect area) override {
                _clips.push_back(_clips.empty() ? area : _clips.back().intersect(area));
            }

            void pop_clip() noexcept override {
                _clips.pop_back();
            }

            std::vector<elt::rect> _clips;
            std::optional<elt::rect> _fill, _stroke, _text, _text_clip;
            gfx::color _color{}, _stroke_color{};
            int _stroke_width = 0;
    };

    void icon_background() {
        for (const auto kind : {ctrl_kind::icon, ctrl_kind::icon_button}) {
            auto icon = make_ctrl(kind);
            for (const auto enabled : {false, true})
                for (const auto focused : {false, true}) {
                    const ctrl_props props{"", enabled, focused};
                    check(!icon->default_background(props), "icons must not inherit the blue button fill");
                    icon->on_pointer(ptr_phase::down, true);
                    check(!icon->default_background(props), "a pressed icon must not paint through its glyph");
                    icon->on_pointer(ptr_phase::cancel, false);
                }
        }
        check(make_ctrl(ctrl_kind::button)->default_background({"", true, false}) == btn::normal_fill,
              "ordinary buttons must retain their default fill");
    }

    void constrained_btn() {
        uitree storage;
        const auto root = storage.create(make_ctrl(ctrl_kind::column));
        const auto id = storage.create(make_ctrl(ctrl_kind::button));
        auto *object = dynamic_cast<btn *>(storage.control(id));
        check(object && storage.insert(root, id), "factory and attachment");
        check(storage.set_text(id, "Button"), "set label");
        no_children empty;
        const fixed_measurer measurer;
        check(object->measure({"Button", true}, {300, 300}, {&measurer}, empty)._w == 120, "natural button width");
        check(object->measure({"Button", true}, {80, 300}, {&measurer}, empty)._w == 80, "constrained width");
        check(object->measure({"Long adaptive button label", true}, {500, 300}, {&measurer}, empty)._w == 284,
              "long button label adapts width to measured text");

        ctrl_scene scene(storage, root);
        input_router scene_input(scene);
        scene.layout({10, 5, 90, 150}, &measurer);
        recording_painter painter;
        scene.paint(painter, scene_input.visuals());
        check(painter._fill && painter._fill->_left == 10 && painter._fill->width() == 80, "paint uses arranged width");
        check(!painter._stroke, "unfocused button has no focus ring");
        check(painter._text && painter._text->width() == 56, "12 dp of padding per side");
        check(scene.hit_test({89, 10}) == id && !scene.hit_test({90, 10}), "right edge must be half-open");

        check(scene_input.pointer(ptr_phase::down, {89, 10})._handled, "pointer down");
        scene.paint(painter, scene_input.visuals());
        check(painter._color._blue != btn::normal_fill._blue, "native button tracks press");
        check(painter._stroke && *painter._stroke == *painter._fill && painter._stroke_width == 2,
              "focused button strokes focus ring");
        scene_input.pointer(ptr_phase::move, {90, 10});
        scene.paint(painter, scene_input.visuals());
        check(painter._color._blue == btn::normal_fill._blue, "moving outside clears visual press");
        check(!scene_input.pointer(ptr_phase::up, {90, 10})._click, "outside release clicked");
        scene_input.pointer(ptr_phase::down, {89, 10});
        scene_input.pointer(ptr_phase::cancel);
        check(!scene_input.pointer(ptr_phase::up, {89, 10})._click, "cancelled click fired");
        scene_input.pointer(ptr_phase::down, {89, 10});
        check(scene_input.pointer(ptr_phase::up, {89, 10})._click == id, "inside release did not click");

        scene_input.pointer(ptr_phase::down, {89, 10});
        storage.set_enabled(root, false);
        scene.layout({10, 5, 90, 150});
        scene_input.reconcile();
        check(scene.hit_test({89, 10}) == id && !scene_input.hit_target({89, 10}) &&
                  !scene_input.pointer(ptr_phase::up, {89, 10})._click,
              "disabling parent did not cancel child input");
        storage.set_enabled(root, true);
        scene.layout({10, 5, 26, 150});
        painter._text.reset();
        scene.paint(painter, scene_input.visuals());
        check(painter._fill->width() == 16 && !painter._text, "no text should be drawn in a 16 dp slot");

        scene_input.pointer(ptr_phase::down, {20, 10});
        check(storage.remove(id), "remove pressed control");
        scene.layout({10, 5, 26, 150});
        scene_input.reconcile();
        check(!scene_input.pointer(ptr_phase::up, {20, 10})._click, "removed control clicked");
    }

    void column_layout() {
        uitree storage;
        const auto root = storage.create(make_ctrl(ctrl_kind::column));
        const auto first = storage.create(make_ctrl(ctrl_kind::text));
        const auto second = storage.create(make_ctrl(ctrl_kind::button));
        auto *layout = static_cast<column *>(storage.control(root));
        check(!layout->set_spacing(0, 0), "setting an unchanged native spacing must not dirty layout");
        layout->set_spacing(20, 8);
        check(storage.insert(root, first) && storage.insert(root, second), "append");
        const auto *object = storage.control(second);
        ctrl_scene scene(storage, root);
        input_router scene_input(scene);
        scene.layout({0, 0, 200, 140});
        check(scene.frame().size() == 3 && scene.frame()[2]._bounds._top == 66, "vertical layout and gap");
        check(storage.insert(root, second, 0), "reorder");
        scene.layout({0, 0, 200, 140});
        check(scene.hit_test({21, 21}) == second && scene.hit_test({21, 66}) == first &&
                  !scene_input.hit_target({21, 66}),
              "reordered geometry");
        check(storage.control(second) == object, "reorder recreated ctrl");
    }

    // Unlike column's cross-axis stretch, this test parent uses the child's intrinsic measure on BOTH axes.
    class intrinsic_parent final : public ui::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }

            elt::sz measure(ctrl_props, layout::constraints room, layout::measure_ctx,
                            layout::children &kids) const override {
                return kids.count() ? kids.measure(0, room) : elt::sz{};
            }

            void arrange(elt::rect area, layout::children &kids) const override {
                if (kids.count()) {
                    const auto wish = kids.measure(0, {area.width(), area.height()});
                    kids.arrange(0, {area._left, area._top, area._left + wish._w, area._top + wish._h});
                }
            }
    };

    // Existing native containers may subtract their own padding in both callbacks.
    // Do not pass them a second inset or replace the virtual value with an absent style.
    class native_padded_panel final : public ui::ctrl {
        public:
            explicit native_padded_panel(int pad) noexcept : _pad(pad) {}

            int padding() const noexcept override {
                return _pad;
            }

            bool accepts_children() const noexcept override {
                return true;
            }

            elt::sz measure(ctrl_props, layout::constraints room, layout::measure_ctx,
                            layout::children &kids) const override {
                const auto pad = style()._padding ? 0 : std::max(0, padding());
                const auto bounds = layout::inset_box({0, 0, room._max_w, room._max_h}, pad);
                const auto child = kids.measure(0, {bounds.width(), bounds.height()});
                return {room._max_w - bounds.width() + child._w, room._max_h - bounds.height() + child._h};
            }

            void arrange(elt::rect box, layout::children &kids) const override {
                const auto used = style()._padding ? box : layout::inset_box(box, padding());
                kids.arrange(0, used);
            }

        private:
            int _pad;
    };

    void legacy_native_padding() {
        type_registry registry;
        register_builtin_ctrls(registry);
        for (const auto implicit : {10, -4}) {
            uitree tree(registry);
            const auto root = tree.create(std::make_unique<intrinsic_parent>());
            const auto pane = tree.create(std::make_unique<native_padded_panel>(implicit));
            const auto button = tree.create(*registry.find("button"));
            check(tree.insert(root, pane) && tree.insert(pane, button), "attach native padding regression");
            tree.set_prop(button, "width", 60);
            tree.set_prop(button, "height", 30);
            auto *native = as_ui_ctrl(tree.control(pane));
            check(native != nullptr, "expected ui::ctrl pane");
            ctrl_scene scene(tree, root);
            input_router scene_input(scene);
            constexpr rect viewport{20, 30, 220, 230};
            const auto pad = std::max(0, implicit);
            scene.layout(viewport);
            check(scene.frame().at(1)._bounds == rect{20, 30, 80 + 2 * pad, 60 + 2 * pad} &&
                      scene.frame().at(1)._content_box == rect{20 + pad, 30 + pad, 80 + pad, 60 + pad} &&
                      scene.frame().at(2)._bounds == scene.frame().at(1)._content_box,
                  "virtual native padding ignored or applied twice");
            check(scene.hit_test({20 + pad, 30 + pad}) == button && (scene.hit_test({20, 30}) == button) == (pad == 0),
                  "native padding/hit ignored or negative padding expanded the box");
            auto style = native->style();
            style._padding = insets{3, 7, 11, 13};
            style._margin = {2, 4, 6, 8};
            check(native->set_style(style), "explicit style did not apply to the custom control");
            scene.layout(viewport);
            check(scene.frame().at(1)._margin_box == rect{20, 30, 112, 82} &&
                      scene.frame().at(1)._bounds == rect{28, 32, 108, 76} &&
                      scene.frame().at(1)._content_box == rect{41, 35, 101, 65} &&
                      scene.frame().at(2)._bounds == scene.frame().at(1)._content_box &&
                      !scene_input.hit_target({28, 32}) && scene_input.hit_target({41, 35}) == button,
                  "styled native edges must override virtual padding and agree with the child bounds");
            style._padding = insets{};
            style._margin = {};
            check(native->set_style(style), "explicit zero must override native padding");
            scene.layout(viewport);
            check(scene.frame().at(1)._bounds == rect{20, 30, 80, 60} &&
                      scene.frame().at(2)._bounds == scene.frame().at(1)._bounds && scene.hit_test({20, 30}) == button,
                  "explicit zero used virtual padding");
            style._padding.reset();
            check(native->set_style(style), "removing padding does not restore native behavior");
            scene.layout(viewport);
            check(scene.frame().at(1)._content_box == rect{20 + pad, 30 + pad, 80 + pad, 60 + pad},
                  "native padding not restored after removing style");
        }
    }

    void border_layout() {
        type_registry registry;
        register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto root = tree.create(std::make_unique<intrinsic_parent>());
        const auto card = tree.create(*registry.find("column"));
        const auto action = tree.create(*registry.find("button"));
        check(tree.insert(root, card) && tree.insert(card, action) && tree.set_text(action, "Child"),
              "attach border probe");
        tree.set_prop(card, "padding", 5);
        tree.set_prop(card, "focusable", true);
        tree.set_prop(action, "flat", true);
        ctrl_scene scene(tree, root);
        input_router scene_input(scene);
        constexpr rect room{10, 20, 210, 220};
        const auto layout_before = tree.revisions()._layout;
        tree.set_prop(card, "borderWidth", 2);
        check(tree.revisions()._layout == layout_before, "legacy overlay changed layout");
        scene.layout(room);
        check(scene.frame()[1]._bounds == rect{10, 20, 140, 68}, "legacy stroke incorrectly increased intrinsic size");
        tree.set_prop(card, "boxSizing", std::string("border-box"));
        check(tree.revisions()._layout > layout_before, "turning a stroke into a layout border left stale geometry");
        scene.layout(room);
        const auto &box = scene.frame().at(1);
        check(box._bounds == rect{10, 20, 144, 72} && box._padding_box == rect{12, 22, 142, 70} &&
                  box._content_box == rect{17, 27, 137, 65} && scene.frame().at(2)._bounds == box._content_box,
              "an intrinsic box must add both border and padding even when its border color is transparent");
        for (const auto scale : {1.0f, 1.5f}) {
            recording_painter recorder;
            gfx::scaled_painter device(recorder, scale);
            scene.paint(device, scene_input.visuals());
            const auto expected = scale == 1.0f ? rect{17, 27, 137, 65} : rect{26, 41, 206, 98};
            check(recorder._text == expected && recorder._text_clip == expected && recorder._clips.empty(),
                  "child paint/clip did not track the same logical box at 96/144 DPI");
            check(scene.hit_test({gfx::unscale_coord(expected._left, scale),
                                  gfx::unscale_coord(expected._top, scale)}) == action &&
                      scene.hit_test({gfx::unscale_coord(expected._right, scale),
                                      gfx::unscale_coord(expected._top, scale)}) == card,
                  "scaled half-open hit disagrees with child geometry");
        }
        tree.set_prop(card, "width", 40);
        scene.layout(room);
        check(scene.frame().at(1)._bounds == rect{10, 20, 50, 72}, "explicit width was not border-inclusive");
        tree.set_prop(card, "width", -1);
        tree.set_prop(card, "height", 25);
        scene.layout(room);
        check(scene.frame().at(1)._bounds == rect{10, 20, 144, 45}, "explicit height or auto width used the wrong box");
        tree.set_prop(card, "width", 3);
        tree.set_prop(card, "height", 7);
        constexpr gfx::color stroke{10, 20, 30};
        tree.set_prop(card, "borderColor", stroke);
        scene.layout(room);
        const auto &thin = scene.frame().at(1);
        check(scene.frame().size() == 2 && thin._bounds == rect{10, 20, 13, 27} &&
                  thin._padding_box == rect{12, 22, 12, 25} && thin._content_box.empty() &&
                  scene.hit_test({12, 26}) == card && scene.hit_test({13, 26}) == root &&
                  !scene_input.hit_target({13, 26}),
              "an oversized border inverted its content or left a phantom child on an odd pixel");
        recording_painter clipped;
        scene.paint(clipped, scene_input.visuals());
        check(clipped._fill == thin._bounds && clipped._color == stroke && !clipped._text,
              "a collapsed border left a hole or painted its child");
    }

    void tile_border_layout() {
        for (const auto *name : {"row", "grid"}) {
            type_registry registry;
            register_builtin_ctrls(registry);
            uitree tree(registry);
            const auto root = tree.create(*registry.find("column"));
            const auto tiles = tree.create(*registry.find(name));
            tree.insert(root, tiles);
            tree.set_prop(tiles, "boxSizing", std::string("border-box"));
            tree.set_prop(tiles, "padding", 5);
            tree.set_prop(tiles, "borderWidth", 3);
            tree.set_prop(tiles, "gap", 4);
            for (int i = 0; i < 2; ++i) {
                const auto id = tree.create(*registry.find("button"));
                tree.insert(tiles, id);
                tree.set_prop(id, "height", 26);
            }
            ctrl_scene scene(tree, root);
            scene.layout({0, 0, 104, 100});
            const auto &frame = scene.frame();
            check(frame.size() == 4 && frame[1]._bounds == rect{0, 0, 104, 42} &&
                      frame[1]._content_box == rect{8, 8, 96, 34} && frame[2]._bounds == rect{8, 8, 50, 34} &&
                      frame[3]._bounds == rect{54, 8, 96, 34},
                  "row or grid applied the border during only one of measure/arrange");
        }
    }

    void focusable_card() {
        using namespace elt::core::input;
        constexpr gfx::color idle{196, 197, 215}, accent{0, 55, 176};
        type_registry registry;
        register_builtin_ctrls(registry);
        uitree tree(registry);
        const auto root = tree.create(*registry.find("column"));
        const auto card = tree.create(*registry.find("column"));
        const auto action = tree.create(*registry.find("button"));
        check(tree.insert(root, card) && tree.insert(card, action), "attach card and action");
        const auto label = tree.create(*registry.find("text"));
        check(tree.insert(card, label) && tree.set_text(label, "Caption"), "attach passive label");
        tree.set_prop(card, "height", 90);
        tree.set_prop(card, "padding", 12);
        tree.set_prop(card, "borderWidth", 1);
        tree.set_prop(card, "borderColor", idle);
        tree.set_prop(card, "hoverBorderColor", accent);
        tree.set_prop(card, "focusable", true);
        tree.set_prop(action, "flat", true);
        tree.set_prop(action, "width", 38);
        tree.set_prop(action, "height", 18);

        ctrl_scene scene(tree, root);
        input_router scene_input(scene);
        const elt::rect viewport{0, 0, 200, 150};
        scene.layout(viewport);
        recording_painter p;
        scene.paint(p, scene_input.visuals());
        const auto label_box = scene.frame().at(3)._bounds;
        const elt::pt caption{label_box._left, label_box._top};
        check(scene.hit_test(caption) == label && scene_input.hit_target(caption) == card,
              "passive text must not block its focusable parent");
        check(p._stroke_color == idle && !scene_input.focused(), "card initially has only a normal border");
        check(scene_input.hover(elt::pt{100, 80}) && !scene_input.hover(elt::pt{20, 17}),
              "enter must repaint, moving within a descendant must not reschedule hover paint");
        scene.paint(p, scene_input.visuals());
        check(p._stroke_color == accent && scene.hit_test({20, 17}) == action,
              "child must be hovered and still hit first");
        check(scene_input.hover(std::nullopt) && !scene_input.hover(std::nullopt), "leaving clears only changed hover");
        scene.paint(p, scene_input.visuals());
        check(p._stroke_color == idle, "outline sticks after pointer leaves");

        const key_event tab{key_code::tab, key_phase::down};
        const key_event enter{key_code::enter, key_phase::down};
        check(scene_input.key(tab)._handled && scene_input.focused() == card, "Tab focuses the card");
        scene.paint(p, scene_input.visuals());
        check(p._stroke_color == accent && !scene_input.key(enter)._click, "focused card has a ring but no action");
        check(
            scene_input.key(tab)._handled && scene_input.focused() == action && scene_input.key(enter)._click == action,
            "Tab and Enter still activate the actual child button");

        scene_input.pointer(ptr_phase::down, {20, 17});
        scene_input.hover(std::nullopt);
        check(scene_input.pointer(ptr_phase::up, {20, 17})._click == action, "hover does not cancel a child press");
        check(scene_input.pointer(ptr_phase::down, {100, 80})._handled && scene_input.focused() == card &&
                  !scene_input.pointer(ptr_phase::up, {100, 80})._click,
              "the whole card focuses without toggling its child");
        scene_input.hover(elt::pt{100, 80});
        tree.set_enabled(root, false);
        scene.layout(viewport);
        scene_input.reconcile();
        scene.paint(p, scene_input.visuals());
        check(p._stroke_color == idle && !scene_input.focused() &&
                  !scene_input.pointer(ptr_phase::down, {100, 80})._handled,
              "disabled card is inert");
    }

    class non_visual_probe final : public core::ctrl {
        public:
            bool accepts_children() const noexcept override {
                return true;
            }
    };

    void mixed_core_and_ui_tree() {
        using namespace elt::core::input;
        uitree storage;
        const auto root = storage.create(make_ctrl(ctrl_kind::column));
        const auto pure_core = storage.create(std::make_unique<non_visual_probe>());
        const auto hidden_child = storage.create(make_ctrl(ctrl_kind::button));
        const auto visible_button = storage.create(make_ctrl(ctrl_kind::button));
        check(storage.insert(root, pure_core) && storage.insert(pure_core, hidden_child) &&
                  storage.insert(root, visible_button) && storage.set_text(visible_button, "OK"),
              "attach mixed core/ui subtree");
        check(
            as_ui_ctrl(storage.control(pure_core)) == nullptr && as_ui_ctrl(storage.control(visible_button)) != nullptr,
            "as_ui_ctrl must distinguish pure core::ctrl from ui::ctrl");

        ctrl_scene scene(storage, root);
        input_router scene_input(scene);
        auto *col = static_cast<column *>(storage.control(root));
        col->set_gap(12);
        const auto trailing_core = storage.create(std::make_unique<non_visual_probe>());
        const auto second_button = storage.create(make_ctrl(ctrl_kind::button));
        check(storage.insert(root, trailing_core) && storage.insert(root, second_button),
              "attach trailing mixed siblings");
        scene.layout({0, 0, 160, 100});
        check(scene.frame().size() == 3 && scene.frame()[0]._id == root && scene.frame()[1]._id == visible_button &&
                  scene.frame()[1]._bounds == rect{0, 0, 160, 38} && scene.frame()[2]._id == second_button &&
                  scene.frame()[2]._bounds == rect{0, 50, 160, 88},
              "non-visual core::ctrl must not add extra column gap or occupy layout space");
        recording_painter painter;
        scene.paint(painter, scene_input.visuals());
        check(scene.hit_test({10, 10}) == visible_button &&
                  scene_input.key({key_code::tab, key_phase::down})._handled && scene_input.focused() == visible_button,
              "hit testing and focus traversal must ignore non-visual core::ctrl nodes");
        check(scene_input.pointer(ptr_phase::down, {10, 10})._handled &&
                  scene_input.pointer(ptr_phase::up, {10, 10})._click == visible_button,
              "pointer interaction on visual sibling must remain intact");

        for (const auto kind : {ctrl_kind::row, ctrl_kind::grid}) {
            uitree tiles_tree;
            const auto container = tiles_tree.create(make_ctrl(kind));
            auto *tiles_ctrl = static_cast<tile_layout *>(tiles_tree.control(container));
            tiles_ctrl->set_gap(10);
            const auto c0 = tiles_tree.create(std::make_unique<non_visual_probe>());
            const auto b0 = tiles_tree.create(make_ctrl(ctrl_kind::button));
            const auto c1 = tiles_tree.create(std::make_unique<non_visual_probe>());
            const auto b1 = tiles_tree.create(make_ctrl(ctrl_kind::button));
            check(tiles_tree.insert(container, c0) && tiles_tree.insert(container, b0) &&
                      tiles_tree.insert(container, c1) && tiles_tree.insert(container, b1),
                  "attach mixed row/grid children");
            ctrl_scene tiles_scene(tiles_tree, container);
            tiles_scene.layout({0, 0, 110, 100});
            check(tiles_scene.frame().size() == 3 && tiles_scene.frame()[1]._id == b0 &&
                      tiles_scene.frame()[1]._bounds == rect{0, 0, 50, 38} && tiles_scene.frame()[2]._id == b1 &&
                      tiles_scene.frame()[2]._bounds == rect{60, 0, 110, 38},
                  "non-visual core::ctrl must not consume row/grid tracks or add extra gaps");
        }

        const auto detached_core_root = storage.create(std::make_unique<non_visual_probe>());
        ctrl_scene empty_scene(storage, detached_core_root);
        input_router empty_scene_input(empty_scene);
        empty_scene.layout({0, 0, 100, 100});
        empty_scene.paint(painter, empty_scene_input.visuals());
        check(empty_scene.frame().empty() && !empty_scene.hit_test({10, 10}) &&
                  !empty_scene_input.hover(elt::pt{10, 10}) &&
                  !empty_scene_input.pointer(ptr_phase::down, {10, 10})._handled &&
                  empty_scene_input.key({key_code::tab, key_phase::down})._handled && !empty_scene_input.focused(),
              "scene rooted at a pure core::ctrl must stay inert");
    }

    void keyboard_focus() {
        using namespace elt::core::input;
        uitree storage;
        const auto root = storage.create(make_ctrl(ctrl_kind::column));
        const auto first = storage.create(make_ctrl(ctrl_kind::button));
        const auto disabled = storage.create(make_ctrl(ctrl_kind::button));
        const auto last = storage.create(make_ctrl(ctrl_kind::button));
        check(storage.insert(root, first) && storage.insert(root, disabled) && storage.insert(root, last),
              "attach focus targets");
        storage.set_enabled(disabled, false);
        ctrl_scene scene(storage, root);
        input_router scene_input(scene);
        const elt::rect viewport{0, 0, 160, 150};
        scene.layout(viewport);
        const key_event tab{key_code::tab, key_phase::down};
        const key_event back_tab{key_code::tab, key_phase::down, {._shift = true}};
        const key_event enter{key_code::enter, key_phase::down};
        const key_event repeated{key_code::enter, key_phase::down, {}, true};
        const key_event space_down{key_code::space, key_phase::down};
        const key_event space_up{key_code::space, key_phase::up};

        check(!scene_input.key(enter)._click, "no focused target");
        check(scene_input.key(tab)._handled && scene_input.focused() == first, "first Tab");
        check(scene_input.key(tab)._handled && scene_input.focused() == last, "Tab skips disabled");
        check(scene_input.key(tab)._handled && scene_input.focused() == first, "Tab wraps");
        check(scene_input.key(back_tab)._handled && scene_input.focused() == last, "reverse Tab wraps");
        check(scene_input.key(enter)._click == last && !scene_input.key(repeated)._click, "Enter fires once");
        check(!scene_input.key({key_code::enter, key_phase::down, {._ctrl = true}})._click,
              "Ctrl+Enter is not activation");
        check(!scene_input.key(space_down)._click && scene_input.key(space_up)._click == last,
              "Space release activates");

        scene_input.key(space_down);
        check(scene_input.focus(false) && !scene_input.focused() && !scene_input.key(enter)._click,
              "window blur clears active focus");
        check(scene_input.focus(true) && scene_input.focused() == last && !scene_input.key(space_up)._click,
              "focus restoration drops unfinished activation");
        check(storage.remove(last), "remove focused control");
        scene.layout(viewport);
        scene_input.reconcile();
        check(!scene_input.focused() && !scene_input.key(enter)._click, "removed focus target");
        scene_input.pointer(ptr_phase::down, {10, 10});
        check(scene_input.focused() == first, "mouse press assigns focus");
        storage.set_enabled(root, false);
        scene.layout(viewport);
        scene_input.reconcile();
        check(!scene_input.focused() && !scene_input.key(enter)._click, "disabled ancestor clears focus");
    }

}  // namespace

int elt::test::run_ctrl() {
    try {
        icon_background();
        constrained_btn();
        border_layout();
        tile_border_layout();
        legacy_native_padding();
        column_layout();
        focusable_card();
        mixed_core_and_ui_tree();
        keyboard_focus();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
