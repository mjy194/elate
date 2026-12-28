#include <algorithm>
#include <elt/runtime/react_host.hpp>
#include <elt/ui/ctrl/btn.hpp>
#include <elt/ui/ctrl/slider.hpp>
#include <elt/ui/layout/column.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <thread>

#include "suite.hpp"

using namespace elt::core;
using elt::ui::ptr_phase;

void check(bool good, const char *message) {
    if (!good)
        throw std::runtime_error(message);
}

int elt::test::run_react_counter(std::string_view path) {
    try {
        std::ifstream file(std::string(path), std::ios::binary);
        check(static_cast<bool>(file), "cannot open React bundle");
        const std::string script{std::istreambuf_iterator<char>{file}, {}};
        {
            elt::runtime::react_host preview;
            preview.enable_inspection();
            preview.evaluate(script);
            auto nodes = preview.inspection_tree();
            check(preview.has_inspection_tree() && nodes.size() == 5, "missing committed React component tree");
            check(nodes[0]._name == "Window" && nodes[0]._parent == 0 && !nodes[0]._native &&
                      nodes[1]._name == "Counter" && nodes[1]._parent == nodes[0]._id && !nodes[1]._native &&
                      nodes[2]._name == "column" && nodes[2]._parent == nodes[1]._id && nodes[2]._native &&
                      nodes[3]._name == "text" && nodes[3]._parent == nodes[2]._id && nodes[3]._native &&
                      nodes[4]._name == "button" && nodes[4]._parent == nodes[2]._id && nodes[4]._native,
                  "React components and native child links do not match the JSX");
            const auto source_at = [&](const runtime::react_inspect_node &node, std::string_view token) {
                if (!node._source)
                    return false;
                const auto &loc = *node._source;
                const auto *doc = preview.inspection_source(loc._file);
                return doc && doc->_path == "app.jsx" && loc._column > 0 &&
                       doc->line(loc._line).substr(static_cast<std::size_t>(loc._column - 1)).starts_with(token);
            };
            check(source_at(nodes[1], "<Counter tone=") && source_at(nodes[2], "<column padding=") &&
                      source_at(nodes[3], "<text key=") && source_at(nodes[4], "<button key="),
                  "committed JSX callsite does not point to the original component/host tag");
            check(nodes[1]._props.size() == 1 && nodes[1]._props[0]._name == "tone" &&
                      nodes[1]._props[0]._value == "\"normal\"",
                  "composite prop preview did not capture the committed React prop");
            check(nodes[2]._props.size() == 2 && nodes[2]._props[0]._name == "padding" &&
                      nodes[2]._props[0]._value == "20" && nodes[2]._props[1]._name == "gap" &&
                      nodes[2]._props[1]._value == "8",
                  "native JSX props are missing from the React inspection snapshot");
            const auto component = nodes[1]._id, button_fiber = nodes[4]._id;
            const auto column_id = *nodes[2]._native, button_id = *nodes[4]._native;
            const auto &preview_tree = preview.uitree();
            const auto *preview_col = dynamic_cast<const elt::ui::column *>(preview_tree.control(column_id));
            check(preview_col && preview_col->padding() == 20, "bad declared padding");
            check(preview.set_live_prop(column_id, "gap", 10) && preview.live_prop_modified(column_id, "gap") &&
                      preview.reset_live_prop(column_id, "gap") && !preview.live_prop_modified(column_id, "gap") &&
                      preview_col->gap() == 8,
                  "reset did not restore the declared value and clear the highlight");
            check(preview.set_live_prop(column_id, "padding", 24) && preview.live_prop_modified(column_id, "padding"),
                  "preview override was not marked modified");
            check(preview.click(button_id), "could not click preview");
            nodes = preview.inspection_tree();
            check(nodes[1]._id == component && nodes[3]._id == button_fiber && nodes[3]._native == button_id &&
                      source_at(nodes[3], "<button key="),
                  "React inspection identity changed after a keyed reorder");
            check(preview_col->padding() == 24 && preview.live_prop_modified(column_id, "padding"),
                  "an unchanged JSX declaration erased the live override");
            preview.controls().layout({0, 0, 160, 180});
            check(preview.controls().frame()[2]._bounds._left == 24, "override did not affect computed geometry");
            check(preview.click(button_id) && preview_col->padding() == 12 &&
                      !preview.live_prop_modified(column_id, "padding"),
                  "a new JSX declaration did not replace the override");
            preview.evaluate("unmountCounter()");
            check(preview.inspection_tree().empty() && !preview.reset_live_prop(column_id, "padding"),
                  "React unmount left stale Inspector information");
        }
        {
            elt::runtime::react_host preview;
            preview.enable_inspection();
            preview.evaluate(script);
            preview.evaluate("renderLayoutControls()");
            std::vector<int> same_line_columns;
            for (const auto &node : preview.inspection_tree()) {
                if (node._name != "button" || !node._source)
                    continue;
                const auto &loc = *node._source;
                const auto *doc = preview.inspection_source(loc._file);
                if (doc && doc->line(loc._line).find("Right") != std::string_view::npos &&
                    doc->line(loc._line).substr(static_cast<std::size_t>(loc._column - 1)).starts_with("<button>"))
                    same_line_columns.push_back(loc._column);
            }
            check(same_line_columns.size() == 2 && same_line_columns[0] < same_line_columns[1],
                  "two sibling button callsites on the same source line were conflated");
            const auto &test_tree = preview.uitree();
            const auto ids = test_tree.inspect(test_tree.inspect(preview.root())->_children.at(0))->_children;
            check(ids.size() == 4, "layout controls did not mount");
            const auto pair = test_tree.inspect(ids[0])->_children;
            const auto cells = test_tree.inspect(ids[1])->_children;
            check(test_tree.type_name(ids[0]) == "row" && pair.size() == 2 && test_tree.type_name(ids[1]) == "grid" &&
                      cells.size() == 3,
                  "row/grid did not retain their React children");
            const auto *thumb = dynamic_cast<const elt::ui::slider *>(test_tree.control(ids[2]));
            check(thumb && thumb->value() == 0.6, "slider initial React value not applied");
            auto &native = preview.controls();
            auto &input = preview.input();
            auto bounds = [&](node_id id) {
                const auto &frame = native.frame();
                const auto it = std::find_if(frame.begin(), frame.end(), [&](const auto &entry) {
                    return entry._id == id;
                });
                check(it != frame.end(), "layout lost a child control");
                return it->_bounds;
            };
            const elt::rect viewport{0, 0, 241, 360};
            native.layout(viewport);
            const auto left = bounds(pair[0]), right = bounds(pair[1]);
            check(left._top == right._top && right._left - left._right == 10 && left.width() == 106 &&
                      right.width() == 105,
                  "row failed to divide odd remaining width without losing pixels");
            const auto cell = bounds(cells[0]), next_cell = bounds(cells[1]), next_row = bounds(cells[2]);
            check(cell._top == next_cell._top && next_cell._left - cell._right == 8 && next_row._left == cell._left &&
                      next_row._top - cell._bottom == 8,
                  "grid failed to keep consistent columns and row gaps");
            const auto layout_revision = test_tree.revisions()._layout;
            preview.evaluate("changeColumns(3)");
            check(test_tree.revisions()._layout > layout_revision, "changing grid columns did not invalidate layout");
            native.layout(viewport);
            check(bounds(cells[2])._top == bounds(cells[0])._top && bounds(cells[2])._right == 231,
                  "grid did not reflow existing nodes into three columns");
            const auto track = bounds(ids[2]);
            const auto y = track._top + 12;
            const auto emit = [&](elt::ui::input_result result) {
                if (!result._change)
                    return false;
                check(input.dispatch_value(*result._change), "slider intent did not reach the React handler");
                preview.drain_ready_tasks();
                return true;
            };
            check(emit(input.pointer(ptr_phase::down, {track._left, y})) && test_tree.inspect(ids[3])->_text == "0",
                  "press at left did not deliver zero");
            check(emit(input.pointer(ptr_phase::move, {track._right + 100, y})) &&
                      test_tree.inspect(ids[3])->_text == "100",
                  "captured drag did not clamp to one");
            check(!emit(input.pointer(ptr_phase::up, {track._right + 100, y})),
                  "slider fired duplicate change on release");
            using namespace elt::core::input;
            check(emit(input.key({key_code::left, key_phase::down})) && test_tree.inspect(ids[3])->_text == "95",
                  "focused slider did not respond to arrow key");
            check(emit(input.pointer(ptr_phase::down, {track._left, y})), "slider did not begin second drag");
            input.pointer(ptr_phase::cancel);
            check(!emit(input.pointer(ptr_phase::move, {track._right + 100, y})),
                  "cancelled drag still published value changes");
            check(preview.set_live_prop(ids[2], "enabled", false), "could not disable slider");
            native.layout(viewport);
            check(!input.pointer(ptr_phase::down, {track._left, y})._handled, "disabled slider accepted input");
            preview.evaluate("if (sliderChanges !== 4) throw Error('unexpected slider event count')");
        }
        {
            elt::runtime::react_host preview;
            preview.enable_inspection();
            preview.evaluate(script);
            preview.evaluate("renderSliderReview()");
            const auto &tree = preview.uitree();
            const auto parent = tree.inspect(preview.root())->_children.front();
            const auto ids = tree.inspect(parent)->_children;
            const auto *thumb = dynamic_cast<const elt::ui::slider *>(tree.control(ids[0]));
            check(thumb && thumb->value() == 0.6, "bad initial controlled value");
            auto &scene = preview.controls();
            auto &input = preview.input();
            const elt::rect area{0, 0, 113, 90};
            scene.layout(area);
            const auto dispatch = [&](elt::ui::input_result result, double expected) {
                check(result._change && result._change->_value == expected, "bad slider proposal");
                check(input.dispatch_value(*result._change), "did not deliver slider proposal to React");
                preview.drain_ready_tasks();
            };
            dispatch(input.pointer(ptr_phase::down, {6, 12}), 0);
            check(!input.pointer(ptr_phase::up, {6, 12})._change && thumb->value() == 0.6 &&
                      tree.inspect(ids[1])->_text == "60",
                  "rejected controlled proposal moved the thumb or repeated on release");
            preview.evaluate("sliderReviewMode('clamp')");
            dispatch(input.pointer(ptr_phase::down, {106, 12}), 1);
            check(thumb->value() == 0.7 && tree.inspect(ids[1])->_text == "70",
                  "React clamped value did not match the visible slider");
            check(!input.pointer(ptr_phase::up, {106, 12})._change && thumb->value() == 0.7,
                  "same-position release repeated the clamped proposal");
            preview.evaluate("if (sliderReviewEvents.join(',') !== '0,1') throw Error('duplicate slider proposal')");
            preview.evaluate("sliderReviewValue(0.2)");
            check(thumb->value() == 0.2 && tree.inspect(parent)->_children.front() == ids[0],
                  "programmatic change remounted the slider or lost its declared value");
            preview.evaluate(
                "if (sliderReviewEvents.length !== 2) throw Error('programmatic change emitted onChange')");

            // Keep the existing arranged frame deliberately: a keyboard event can arrive before redraw/layout.
            preview.evaluate("sliderReviewDisabled(true)");
            using namespace elt::core::input;
            check(!input.focused() && !input.key({key_code::right, key_phase::down})._change && thumb->value() == 0.2,
                  "disabled ancestor allowed keyboard input through a stale arranged frame");
            input.key({key_code::tab, key_phase::down});
            check(!input.focused() && !input.pointer(ptr_phase::down, {30, 12})._handled,
                  "disabled slider remained in focus traversal or hit test");

            preview.evaluate("sliderReviewMode('native'); sliderReviewDisabled(false)");
            scene.layout(area);
            dispatch(input.pointer(ptr_phase::down, {56, 12}), 0.5);
            check(!input.pointer(ptr_phase::up, {56, 12})._change && thumb->value() == 0.5,
                  "removed value prop did not return to native-owned input");
        }
        {
            elt::runtime::react_host preview;
            preview.enable_inspection();
            preview.evaluate(script);
            preview.evaluate("renderCssProbe()");
            const auto &tree = preview.uitree();
            const auto row = tree.inspect(preview.root())->_children.front();
            const auto children = tree.inspect(row)->_children;
            const auto left = children.at(0), right = children.at(1);
            auto &scene = preview.controls();
            scene.layout({0, 0, 390, 100});
            const auto frame = scene.frame();
            check(frame.size() == 4 && frame[2]._id == left && frame[3]._id == right &&
                      frame[2]._bounds.width() == 304 && frame[3]._bounds.width() == 78 &&
                      frame[3]._bounds._left - frame[2]._bounds._right == 8,
                  "CSS grow and fixed width did not allocate the reference header tracks");
            const elt::gfx::color declared{0x24, 0x68, 0xac}, dark{0xe7, 0xab, 0x12}, override{4, 5, 6};
            const auto *right_ctrl = elt::ui::as_ui_ctrl(tree.control(right));
            check(right_ctrl && right_ctrl->style()._background == declared && right_ctrl->style()._radius == 5,
                  "CSS token or radius missing");
            const auto live = [](const elt::runtime::react_host &host, node_id id, std::string_view name) {
                for (const auto &prop : host.live_properties(id))
                    if (prop._name == name)
                        return prop;
                throw std::runtime_error("missing live property");
            };
            check(live(preview, right, "borderWidth")._authored && live(preview, right, "borderWidth")._is_default &&
                      !live(preview, right, "color")._authored,
                  "an explicit default was not distinguished from an unset style");
            check(live(preview, row, "gap")._authored && !live(preview, row, "padding")._authored,
                  "row layout lost its source declaration status");
            check(preview.set_live_prop(right, "color", override) && preview.live_prop_modified(right, "color") &&
                      right_ctrl->style()._foreground == override && preview.reset_live_prop(right, "color") &&
                      !preview.live_prop_modified(right, "color") && live(preview, right, "color")._is_default &&
                      !live(preview, right, "color")._authored,
                  "Inspector could not add and remove an unset style");
            const elt::gfx::color clear{0, 0, 0, 0};
            check(preview.set_live_prop(right, "color", clear) && right_ctrl->style()._foreground == clear &&
                      preview.live_prop_modified(right, "color") && preview.reset_live_prop(right, "color") &&
                      !right_ctrl->style()._foreground,
                  "explicit zero alpha must not become the default text pigment");
            check(preview.set_live_prop(right, "backgroundColor", override) &&
                      right_ctrl->style()._background == override &&
                      preview.live_prop_modified(right, "backgroundColor"),
                  "Inspector override did not use the CSS style property");
            check(preview.set_live_prop(row, "gap", 10) && preview.live_prop_modified(row, "gap"),
                  "could not preview a row gap");
            const auto layout = tree.revisions()._layout;
            preview.evaluate("darkCssProbe()");
            check(right_ctrl->style()._background == override && tree.inspect(row)->_children == children &&
                      tree.revisions()._layout == layout && preview.live_prop_modified(right, "backgroundColor") &&
                      preview.live_prop_modified(row, "gap") && std::get<int>(live(preview, row, "gap")._value) == 10,
                  "theme refresh erased overrides, remounted or churned layout");
            check(preview.reset_live_prop(right, "backgroundColor") && right_ctrl->style()._background == dark &&
                      !preview.live_prop_modified(right, "backgroundColor"),
                  "Inspector reset did not restore the latest CSS theme value");
            check(preview.reset_live_prop(row, "gap") && std::get<int>(live(preview, row, "gap")._value) == 12 &&
                      !preview.live_prop_modified(row, "gap"),
                  "layout style reset did not restore the latest CSS theme value");
        }
        elt::runtime::react_host ui;
        const auto &tree = ui.uitree();
        ui.evaluate(script);
        check(!ui.has_inspection_tree(), "non-Viewer host published React inspection data");
        check(ui.take_window_decor() == elt::ui::wnd_decor::custom && ui.window_title() == "Elate | React Counter" &&
                  ui.window_client_sz() == elt::szf{640, 480},
              "React window did not provide the title, default size and custom frame");
        std::string observed_title;
        int title_updates = 0;
        ui.on_window_title([&](std::string_view next_title) {
            observed_title = std::string(next_title);
            ++title_updates;
        });
        ui.evaluate(R"(
            elt.window.configure('Elate | React Counter', 'custom');
            elt.window.configure('Elate | Dynamic Title', 'custom');
            elt.window.configure('Elate | Dynamic Title', 'custom', 640, 480);
            let decorRejected = false;
            try { elt.window.configure('Elate | Dynamic Title', 'system'); }
            catch (_) { decorRejected = true; }
            if (!decorRejected) throw Error('decoration changed after native creation');
            let sizeRejected = false;
            try { elt.window.configure('Elate | Dynamic Title', 'custom', 800, 600); }
            catch (_) { sizeRejected = true; }
            if (!sizeRejected) throw Error('initial size changed after native creation');
        )");
        check(ui.window_title() == "Elate | Dynamic Title" && observed_title == "Elate | Dynamic Title" &&
                  title_updates == 1,
              "dynamic window title update did not propagate exactly once");
        {
            elt::runtime::react_host sized;
            sized.evaluate(R"(
                elt.window.configure('Sized Window', 'system', 800, 600);
                for (const bad of [
                    () => elt.window.configure('Bad', 'system', 800),
                    () => elt.window.configure('Bad', 'system', undefined, 600),
                    () => elt.window.configure('Bad', 'system', 0, 600),
                    () => elt.window.configure('Bad', 'system', 800, 20000),
                    () => elt.window.configure('Bad', 'system', NaN, 600),
                ]) {
                    let rejected = false;
                    try { bad(); }
                    catch (_) { rejected = true; }
                    if (!rejected) throw Error('invalid window size was accepted');
                }
            )");
            check(sized.take_window_decor() == elt::ui::wnd_decor::system && sized.window_title() == "Sized Window" &&
                      sized.window_client_sz() == elt::szf{800, 600},
                  "custom initial window size was not preserved");
        }
        const auto roots = tree.read(ui.root())->_children;
        check(roots.size() == 1, "React did not mount a single root");
        const auto view = roots.front();
        check(tree.type_name(view) == "column", "React did not create a column");
        const auto nodes = tree.read(view)->_children;
        check(nodes.size() == 2, "React did not mount two controls");
        const auto [text, button] = std::pair{nodes[0], nodes[1]};
        check(tree.type_name(text) == "text" && tree.read(text)->_text == "0", "bad initial text");
        check(tree.type_name(button) == "button" && tree.read(button)->_text == "+1", "bad button");
        check(!ui.set_live_prop(ui.root(), "enabled", false), "inspector allowed editing the internal root");
        check(!ui.set_live_prop(node_id{99999}, "enabled", false), "inspector allowed editing a missing node");
        const auto *layout = dynamic_cast<const elt::ui::column *>(tree.control(view));
        check(layout && layout->padding() == 20, "React column padding not applied");
        const auto rev = tree.revisions()._layout;
        check(ui.set_live_prop(view, "padding", 24) && layout->padding() == 24 && tree.revisions()._layout > rev,
              "inspector padding did not update native layout");
        check(ui.set_live_prop(view, "padding", 20), "inspector could not restore padding");
        check(ui.set_live_prop(button, "enabled", false) && !tree.read(button)->_enabled &&
                  ui.set_live_prop(button, "enabled", true),
              "inspector enabled toggle did not propagate");
        const auto *object = dynamic_cast<const elt::ui::btn *>(tree.control(button));
        check(object, "React button was not backed by a native ctrl");
        auto &scene = ui.controls();
        auto &input = ui.input();
        for (int count = 1; count <= 2; ++count) {
            scene.layout({0, 0, 120, 180});
            const int y = count == 1 ? 68 : 22;
            check(input.hit_target({99, y}) == button && !input.hit_target({100, y}), "expected an 80 px slot");
            input.reconcile();
            check(input.pointer(ptr_phase::down, {99, y})._handled, "button refused pointer down");
            const auto result = input.pointer(ptr_phase::up, {99, y});
            check(result._click == button && input.dispatch_click(button), "C++ click was not dispatched");
            ui.drain_ready_tasks();
            const auto state = tree.read(text);
            check(state && state->_text == std::to_string(count), "React did not update the original C++ text node");
            const auto order = count % 2 ? std::vector{button, text} : nodes;
            check(tree.read(view)->_children == order && tree.control(button) == object,
                  "React recreated a keyed native button");
        }
        ui.evaluate(R"(
            const cancelled = setTimeout(() => { throw Error('cancelled timer fired'); }, 0);
            clearTimeout(cancelled);
            var timerFired = false;
            setTimeout(() => { timerFired = true; }, 15);
        )");
        if (const auto delay = ui.next_task_delay()) {
            std::this_thread::sleep_for(*delay);
            ui.drain_ready_tasks();
        }
        ui.evaluate("if (!timerFired) throw Error('host did not wake its pending timer')");
        check(!ui.next_task_delay(), "timer queue did not become idle");
        ui.evaluate("unmountCounter()");
        check(tree.read(ui.root())->_children.empty(), "React did not clear the root");
        check(!tree.read(view) && !tree.read(text) && !ui.click(button) && !tree.control(button),
              "React left stale native nodes");
        check(tree.size() == 1, "React unmount left native controls");
        ui.evaluate(R"(
            var elateProbe = globalThis.__elateReactHost;
            if (typeof elateProbe.root !== 'object' || typeof setTimeout !== 'function'
                    || typeof performance.now !== 'function' || typeof elt.window.configure !== 'function'
                    || typeof elateProbe.setProp !== 'function' || typeof elateProbe.setProps !== 'function'
                    || typeof elateProbe.applyStyle !== 'function' || typeof elateProbe.style !== 'function')
                throw Error('expected an opaque React bridge and independent host APIs');

            (() => {
                const column = elateProbe.create('column');
                const button = elateProbe.create('button');
                elateProbe.setProp(column, 'padding', 12);
                elateProbe.setProp(column, 'gap', 4);
                // Pre-edge bundles send layout props followed by the legacy style bag.
                elateProbe.setProps(column, {padding:12,gap:4});
                elateProbe.style(column, {width:80});
                for (const bad of [
                    () => elateProbe.setProp(column, 'unknown', 1),
                    () => elateProbe.setProp(column, 'padding', -1),
                    () => elateProbe.setProp(column, 'padding', -0.25),
                    () => elateProbe.setProp(column, 'padding', 32767.25),
                    () => elateProbe.setProp(button, 'gap', 4),
                ]) {
                    let badPropRejected = false;
                    try { bad(); }
                    catch (_) { badPropRejected = true; }
                    if (!badPropRejected) throw Error('invalid setProp call was accepted');
                }
                elateProbe.move(column, button);
                column.probe = () => column;
                button.probe = () => button;
                let rejected = false;
                try { elateProbe.onClick(button, () => button); }
                catch (_) { rejected = true; }
                if (!rejected) throw Error('rooted handler on an abandoned candidate');
            })();

            var atomicCol = elateProbe.create('column');
            var atomicBtn = elateProbe.create('button');
            elateProbe.setProps(atomicCol, { padding: 10, gap: 0 });
            elateProbe.move(atomicCol, atomicBtn);
            elateProbe.move(elateProbe.root, atomicCol);
            let atomicRejected = false;
            try { elateProbe.setProps(atomicCol, { padding: 20, gap: -1 }); }
            catch (_) { atomicRejected = true; }
            if (!atomicRejected) throw Error('invalid batch setProps was accepted');
        )");
        scene.layout({0, 0, 200, 120});
        check(scene.frame().size() == 3 && scene.frame()[2]._bounds._left == 10 && scene.frame()[2]._bounds._top == 10,
              "legacy style bridge reset setProps padding/gap or failed setProps partially mutated padding");
        ui.evaluate(R"(
            let staleDuringReadRejected = false;
            try {
                elateProbe.setProps(atomicCol, {
                    get padding() {
                        elateProbe.remove(elateProbe.root, atomicCol);
                        return 12;
                    }
                });
            } catch (_) { staleDuringReadRejected = true; }
            if (!staleDuringReadRejected) throw Error('setProps succeeded after getter removed target');
            var liveHandle = elateProbe.create('button');
            elateProbe.beginCommit();
            elateProbe.move(elateProbe.root, liveHandle);
        )");
        check(ui.committing(), "host did not preserve the active commit boundary");
        ui.evaluate("elateProbe.endCommit()");
        ui.collect_garbage();
        check(!ui.committing() && tree.size() == 2 && tree.read(ui.root())->_children.size() == 1,
              "abandoned subtree was not reclaimed or mounted control was lost");
        ui.evaluate(R"(
            elateProbe.remove(elateProbe.root, liveHandle);
            let staleRejected = false;
            try { elateProbe.text(liveHandle, 'invalid'); }
            catch (_) { staleRejected = true; }
            if (!staleRejected) throw Error('old QuickJS handle survived removal');
        )");
        check(tree.size() == 1, "weak JS handle kept a removed control alive");
        {
            elt::runtime::react_host nested;
            nested.evaluate(script);
            nested.evaluate("renderNestedWindows()");
            const auto nested_root = nested.uitree().inspect(nested.root())->_children.at(0);
            const auto nested_children = nested.uitree().inspect(nested_root)->_children;
            check(nested_children.size() == 2 && nested.uitree().type_name(nested_children[0]) == "window" &&
                      nested.uitree().type_name(nested_children[1]) == "window",
                  "nested Window declarations did not create window controls");
            const auto records = nested.window_records();
            check(records.size() == 2 && records[0]._title == "Inner" && records[0]._mode == "embedded" &&
                      records[1]._title == "Floating" && records[1]._mode == "owned",
                  "nested Window metadata was not committed natively");
            auto &parent_scene = nested.controls();
            parent_scene.layout({0, 0, 400, 300});
            check(std::none_of(parent_scene.frame().begin(), parent_scene.frame().end(),
                               [&](const auto &entry) {
                                   return nested.uitree().type_name(entry._id) == "text";
                               }),
                  "parent scene laid out a nested Window subtree");
            auto guest = nested.create_window_scene(records[0]._node);
            auto guest_input = nested.create_window_input(*guest);
            guest->layout({0, 0, 200, 100});
            check(std::any_of(guest->frame().begin(), guest->frame().end(),
                              [&](const auto &entry) {
                                  return nested.uitree().type_name(entry._id) == "text";
                              }),
                  "separate Window scene did not lay out its children");
            using namespace elt::core::input;
            guest_input->key({key_code::tab, key_phase::down});
            check(guest_input->focused() == guest->frame().back()._id && !nested.input().focused(),
                  "nested Window focus leaked into its parent");
            const auto enter = guest_input->key({key_code::enter, key_phase::down});
            check(enter._handled && !enter._click, "nested onKeyDown did not suppress the default click");
            nested.evaluate("if (globalThis.nestedKey !== 'Enter') throw Error('missing nested key')");
            const auto check_key = [&](key_code code, key_mods mods, std::string_view expected) {
                const auto res = guest_input->key({code, key_phase::down, mods});
                check(res._handled, "symbol key was not delivered to React onKeyDown");
                nested.evaluate("if (globalThis.nestedKey !== '" + std::string(expected) +
                                "') throw Error('unexpected React key: ' + globalThis.nestedKey)");
            };
            check_key(key_code::hash, {._shift = true}, "#");
            check_key(key_code::percent, {._shift = true}, "%");
            check_key(key_code::paren_left, {._shift = true}, "(");
            check_key(key_code::paren_right, {._shift = true}, ")");
            check_key(key_code::digit_3, {._shift = true}, "3");
            check_key(key_code::digit_5, {._shift = true}, "5");
            check_key(key_code::digit_9, {._shift = true}, "9");
            check_key(key_code::digit_0, {._shift = true}, "0");
            const auto original_node = records[0]._node;
            const auto original_generation = records[0]._generation;
            nested.evaluate("updateNestedWindow('Renamed', 'owned')");
            const auto updated = nested.window_records();
            check(updated.size() == 2 && updated[0]._node == original_node && updated[0]._title == "Renamed" &&
                      updated[0]._mode == "owned" && updated[0]._generation > original_generation,
                  "nested Window update replaced its native record or lost metadata");
            check(nested.close_window(original_node), "native close did not find its declaration");
            nested.evaluate("updateNestedWindow('Still closed', 'owned')");
            check(nested.window_records()[0]._closed && !nested.window_records()[1]._closed,
                  "a title change reopened a closed window or affected its sibling");
            nested.evaluate("updateNestedWindow('Restored', 'embedded')");
            check(!nested.window_records()[0]._closed, "a new mode did not restore a closed declaration");
            nested.evaluate("unmountCounter()");
            check(nested.window_records().empty(), "unmount retained nested Window records");
            guest->layout({0, 0, 200, 100});
            guest_input->reconcile();
            check(guest->frame().empty() && !guest_input->focused(), "detached Window retained removed controls");
            const auto initial_window_records = nested.window_records().size();
            nested.evaluate(R"(
                const host = globalThis.__elateReactHost;
                const outerA = host.create('window');
                const outerB = host.create('window');
                const panel = host.create('column');
                const inner = host.create('window');
                host.move(host.root, outerA);
                host.move(host.root, outerB);
                host.move(outerA, panel);
                host.move(panel, inner);
                host.move(outerB, panel);
            )");
            const auto moved_records = nested.window_records();
            check(moved_records.size() == initial_window_records + 3 &&
                      moved_records.back()._parent_window == moved_records[initial_window_records + 1]._node,
                  "moving an ancestor did not refresh nested Window parent relationships");
        }
        std::cout << "QuickJS + React: 0 -> 1 -> 2; keyed native nodes reused; unmount passed\n";
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
