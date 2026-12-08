#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/factory.hpp>
#include <elt/ui/ctrl_scene.hpp>
#include <elt/ui/layout/column.hpp>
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
            }

            void push_clip(elt::rect) override {}

            void pop_clip() noexcept override {}

            std::optional<elt::rect> _fill, _stroke, _text;
            gfx::color _color{}, _stroke_color{};
            int _stroke_width = 0;
    };

    void constrained_btn() {
        uitree storage;
        const auto root = storage.create(node_kind::column, make_ctrl(node_kind::column));
        const auto id = storage.create(node_kind::button, make_ctrl(node_kind::button));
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
        scene.layout({10, 5, 90, 150}, &measurer);
        recording_painter painter;
        scene.paint(painter);
        check(painter._fill && painter._fill->_left == 10 && painter._fill->width() == 80, "paint uses arranged width");
        check(!painter._stroke, "unfocused button has no focus ring");
        check(painter._text && painter._text->width() == 56, "12 dp of padding per side");
        check(scene.hit({89, 10}) == id && !scene.hit({90, 10}), "right edge must be half-open");

        check(scene.pointer(ptr_phase::down, {89, 10})._handled, "pointer down");
        scene.paint(painter);
        check(painter._color._blue != btn::normal_fill._blue, "native button tracks press");
        check(painter._stroke && *painter._stroke == *painter._fill && painter._stroke_width == 2,
              "focused button strokes focus ring");
        scene.pointer(ptr_phase::move, {90, 10});
        scene.paint(painter);
        check(painter._color._blue == btn::normal_fill._blue, "moving outside clears visual press");
        check(!scene.pointer(ptr_phase::up, {90, 10})._click, "outside release clicked");
        scene.pointer(ptr_phase::down, {89, 10});
        scene.pointer(ptr_phase::cancel);
        check(!scene.pointer(ptr_phase::up, {89, 10})._click, "cancelled click fired");
        scene.pointer(ptr_phase::down, {89, 10});
        check(scene.pointer(ptr_phase::up, {89, 10})._click == id, "inside release did not click");

        scene.pointer(ptr_phase::down, {89, 10});
        storage.set_enabled(root, false);
        scene.layout({10, 5, 90, 150});
        check(!scene.hit({89, 10}) && !scene.pointer(ptr_phase::up, {89, 10})._click,
              "disabling parent did not cancel child input");
        storage.set_enabled(root, true);
        scene.layout({10, 5, 26, 150});
        painter._text.reset();
        scene.paint(painter);
        check(painter._fill->width() == 16 && !painter._text, "no text should be drawn in a 16 dp slot");

        scene.pointer(ptr_phase::down, {20, 10});
        check(storage.remove(id), "remove pressed control");
        scene.layout({10, 5, 26, 150});
        check(!scene.pointer(ptr_phase::up, {20, 10})._click, "removed control clicked");
    }

    void column_layout() {
        uitree storage;
        const auto root = storage.create(node_kind::column, make_ctrl(node_kind::column));
        const auto first = storage.create(node_kind::text, make_ctrl(node_kind::text));
        const auto second = storage.create(node_kind::button, make_ctrl(node_kind::button));
        static_cast<column *>(storage.control(root))->set_spacing(20, 8);
        check(storage.insert(root, first) && storage.insert(root, second), "append");
        const auto *object = storage.control(second);
        ctrl_scene scene(storage, root);
        scene.layout({0, 0, 200, 140});
        check(scene.frame().size() == 3 && scene.frame()[2]._bounds._top == 66, "vertical layout and gap");
        check(storage.insert(root, second, 0), "reorder");
        scene.layout({0, 0, 200, 140});
        check(scene.hit({21, 21}) == second && !scene.hit({21, 66}), "reordered geometry");
        check(storage.control(second) == object, "reorder recreated ctrl");
    }

    void keyboard_focus() {
        using namespace elt::core::input;
        uitree storage;
        const auto root = storage.create(node_kind::column, make_ctrl(node_kind::column));
        const auto first = storage.create(node_kind::button, make_ctrl(node_kind::button));
        const auto disabled = storage.create(node_kind::button, make_ctrl(node_kind::button));
        const auto last = storage.create(node_kind::button, make_ctrl(node_kind::button));
        check(storage.insert(root, first) && storage.insert(root, disabled) && storage.insert(root, last),
              "attach focus targets");
        storage.set_enabled(disabled, false);
        ctrl_scene scene(storage, root);
        const elt::rect viewport{0, 0, 160, 150};
        scene.layout(viewport);
        const key_event tab{key_code::tab, key_phase::down};
        const key_event back_tab{key_code::tab, key_phase::down, {._shift = true}};
        const key_event enter{key_code::enter, key_phase::down};
        const key_event repeated{key_code::enter, key_phase::down, {}, true};
        const key_event space_down{key_code::space, key_phase::down};
        const key_event space_up{key_code::space, key_phase::up};

        check(!scene.key(enter)._click, "no focused target");
        check(scene.key(tab)._handled && scene.focused() == first, "first Tab");
        check(scene.key(tab)._handled && scene.focused() == last, "Tab skips disabled");
        check(scene.key(tab)._handled && scene.focused() == first, "Tab wraps");
        check(scene.key(back_tab)._handled && scene.focused() == last, "reverse Tab wraps");
        check(scene.key(enter)._click == last && !scene.key(repeated)._click, "Enter fires once");
        check(!scene.key({key_code::enter, key_phase::down, {._ctrl = true}})._click, "Ctrl+Enter is not activation");
        check(!scene.key(space_down)._click && scene.key(space_up)._click == last, "Space release activates");

        scene.key(space_down);
        check(scene.window_focus(false) && !scene.focused() && !scene.key(enter)._click,
              "window blur clears active focus");
        check(scene.window_focus(true) && scene.focused() == last && !scene.key(space_up)._click,
              "focus restoration drops unfinished activation");
        check(storage.remove(last), "remove focused control");
        scene.layout(viewport);
        check(!scene.focused() && !scene.key(enter)._click, "removed focus target");
        scene.pointer(ptr_phase::down, {10, 10});
        check(scene.focused() == first, "mouse press assigns focus");
        storage.set_enabled(root, false);
        scene.layout(viewport);
        check(!scene.focused() && !scene.key(enter)._click, "disabled ancestor clears focus");
    }

}  // namespace

int elt::test::run_ctrl() {
    try {
        constrained_btn();
        column_layout();
        keyboard_focus();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
