#include <elt/runtime/react_host.hpp>
#include <elt/ui/layout/column.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

#include "../../../tools/eltviewer/sample_guard.hpp"
#include "suite.hpp"

namespace {
    void require(bool ok, const char *message) {
        if (!ok)
            throw std::runtime_error(message);
    }
}  // namespace

int elt::test::run_cascade(const char *path) {
    try {
        std::ifstream file(path);
        const std::string script{std::istreambuf_iterator<char>(file), {}};
        const auto id_a = static_cast<core::node_id>(20), id_b = static_cast<core::node_id>(21);
        const viewer::sample_guard first{7, 1, id_a}, second{8, 2, id_a};
        require(first.matches(7, 1, id_a) && !first.matches(7, 1, id_b) && !first.matches(7, 2, id_a) &&
                    !first.matches(7, 1, std::nullopt) && !second.matches(7, 2, id_a) && second.matches(8, 2, id_a),
                "delayed picker result must not affect new selection, reload, or picker");
        runtime::react_host host;
        host.enable_inspection();
        host.evaluate(script);
        const auto root = host.uitree().inspect(host.root());
        require(root && root->_children.size() == 1, "expected native root child");
        const auto id = root->_children.front();
        const auto *col = dynamic_cast<const ui::column *>(host.uitree().control(id));
        require(col && col->padding() == 11, "explicit JSX prop wins over inline and rules");
        const auto toggle = [&](std::string_view op) {
            require(host.change_style_source(id, op), "style command failed");
        };
        const auto trace = std::string(host.style_sources(id));
        require(trace.find("cascade.css") != trace.npos && trace.find("var(--pad)") != trace.npos &&
                    trace.find("JSX style") != trace.npos && trace.find("JSX property") != trace.npos,
                "missing actual rule/inline/JSX origins");
        toggle("toggle:prop/padding");
        require(col->padding() == 9, "toggle JSX to inline");
        toggle("delete:inline/padding");
        require(col->padding() == 7, "delete inline to second rule");
        toggle("toggle:css/1/0");
        require(col->padding() == 3, "disable second rule to first var");
        const auto revisions = host.uitree().revisions();
        const auto inspection_rev = host.inspection_revision();
        require(host.set_live_prop(id, "padding", insets::uniform(3)) && !host.live_prop_modified(id, "padding") &&
                    host.inspection_revision() == inspection_rev && host.uitree().revisions() == revisions,
                "equivalent spacing representations must not create a native override or invalidate layout");
        host.evaluate("testTheme()");
        require(col->padding() == 5, "stylesheet replacement did not update padding");

        require(host.set_live_prop(id, "padding", 20), "override");
        host.evaluate("edgeTheme()");
        require(col->padding() == 20, "override survived theme");
        host.evaluate("testTheme()");
        require(host.reset_live_prop(id, "padding") && col->padding() == 5, "reset resolves latest theme");
        toggle("delete:css/0/0");
        require(col->padding() == 0, "fall through to default");
        require(!host.change_style_source(id, "delete:not-real"), "unknown source must fail");
        host.evaluate("testJSX()");
        require(col->padding() == 14, "changed JSX invalidates only its original deletion");
        toggle("reset");
        require(col->padding() == 11, "restore initial declaration priorities");
        const auto row = host.uitree().inspect(id)->_children.at(0);
        const auto nodes = host.uitree().inspect(row)->_children;
        const auto button = nodes.at(0);
        auto &scene = host.controls();
        const auto box = [&](core::node_id node) {
            scene.layout({0, 0, 140, 100});
            const auto &frame = scene.frame();
            const auto it = std::find_if(frame.begin(), frame.end(), [&](const auto &e) {
                return e._id == node;
            });
            if (it == frame.end())
                throw std::runtime_error("missing arranged box");
            return *it;
        };
        const auto before = box(button);
        require(before._margin_box == rect{11, 11, 59, 35} && before._bounds == rect{17, 12, 57, 32} &&
                    before._content_box == rect{20, 14, 52, 28} && box(nodes.at(1))._bounds._left == 59,
                "four side layout or fixed row track includes incorrect slack");
        require(scene.hit_test({16, 12}) != button && scene.hit_test({17, 12}) == button &&
                    scene.hit_test({56, 31}) == button && scene.hit_test({57, 31}) != button,
                "margin consumed input or padding failed hit");
        require(host.change_style_source(button, "toggle:css/2/1") && box(button)._bounds._left == 15,
                "disabling longhand should reveal shorthand's left margin");
        require(host.change_style_source(button, "reset") && box(button)._bounds == before._bounds, "reset margins");
        require(host.change_style_source(button, "toggle:css/2/0") && box(button)._bounds == rect{17, 12, 57, 32},
                "disabling shorthand should preserve explicit left and top sides");
        require(host.set_live_prop(button, "padding", insets{4, 3, 2, 1}) &&
                    box(button)._content_box == rect{18, 16, 54, 30},
                "typed four-side override");
        require(host.reset_live_prop(button, "padding") && box(button)._content_box == rect{20, 14, 52, 28},
                "reset padding");
        require(!host.change_style_source(button, "edge:css/2/3\n2px 4px") &&
                    host.change_style_source(button, "edge:css/2/3\n8px"),
                "edit longhand with validated length");
        require(box(button)._content_box == rect{20, 14, 49, 28}, "side override changed other edges");
        host.evaluate("edgeTheme()");
        require(box(button)._content_box == rect{20, 28, 49, 35}, "editing right padding must not freeze theme's top");
        const bool toggled_edge = host.change_style_source(button, "toggle:edge/paddingRight");
        const auto after_toggle_box = box(button);
        if (!toggled_edge || after_toggle_box._content_box._right != 52)
            throw std::runtime_error("suppress only inspector side override: accepted=" +
                                     std::to_string(toggled_edge) + " right=" +
                                     std::to_string(after_toggle_box._content_box._right) + " trace=" +
                                     std::string(host.style_sources(button)));
        require(host.change_style_source(button, "delete:edge/paddingRight") && box(button)._content_box._right == 52,
                "removing inspector side override did not fall back to rule");

        require(host.change_style_source(button, "reset"), "reset earlier masks and overrides");
        const auto *control = ui::as_ui_ctrl(host.uitree().control(button));
        require(control != nullptr, "expected ui::ctrl button");
        const auto spacing = [&](std::string_view command, insets padding, insets margin) {
            require(host.change_style_source(button, command), "source-aware spacing edit rejected");
            require(control->style()._padding == padding && control->style()._margin == margin,
                    "cascade did not apply the authored/overridden edges");
            const auto actual = box(button);
            const auto &outer = actual._margin_box;
            require(actual._bounds == rect{outer._left + margin._left, outer._top + margin._top,
                                           outer._right - margin._right, outer._bottom - margin._bottom} &&
                        actual._content_box ==
                            rect{actual._bounds._left + padding._left, actual._bounds._top + padding._top,
                                 actual._bounds._right - padding._right, actual._bounds._bottom - padding._bottom},
                    "paint/hit frame does not match spacing after edits");
        };
        require(!host.change_style_source(button, "spacing:margin\n1 2 3 4 5") &&
                    !host.change_style_source(button, "spacing:bogus\n1"),
                "invalid spacing command accepted");
        spacing("spacing:padding\n4 3 2 1", {4, 3, 2, 1}, {8, 2, 3, 6});
        spacing("edge:css/2/3\n8px", {4, 8, 2, 1}, {8, 2, 3, 6});
        spacing("toggle:edge/paddingRight", {4, 3, 2, 1}, {8, 2, 3, 6});
        spacing("toggle:edge/paddingRight", {4, 8, 2, 1}, {8, 2, 3, 6});
        spacing("spacing:padding\n3 7 4 5", {3, 7, 4, 5}, {8, 2, 3, 6});
        spacing("delete:spacing/padding", {9, 8, 4, 3}, {8, 2, 3, 6});
        spacing("spacing:margin\n4 3 2 1", {9, 8, 4, 3}, {4, 3, 2, 1});
        spacing("edge:css/2/1\n10", {9, 8, 4, 3}, {4, 3, 2, 10});
        spacing("toggle:spacing/margin", {9, 8, 4, 3}, {8, 2, 3, 10});
        host.evaluate("testTheme()");
        require(control->style()._padding == insets{2, 8, 4, 3} && control->style()._margin == insets{1, 2, 3, 10},
                "enabled longhand and disabled shorthand do not suppress unrelated theme sides");
        spacing("delete:edge/marginLeft", {2, 8, 4, 3}, {1, 2, 3, 6});
        spacing("toggle:spacing/margin", {2, 8, 4, 3}, {4, 3, 2, 1});
        spacing("reset", {2, 5, 4, 3}, {1, 2, 3, 6});
        require(!host.change_style_source(host.root(), "reset"), "cannot mutate external node");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
