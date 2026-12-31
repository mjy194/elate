#include <algorithm>
#include <elt/runtime/react_host.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

#include "suite.hpp"

namespace {
    using namespace elt;

    void check(bool pass, const char *message) {
        if (!pass)
            throw std::runtime_error(message);
    }

    const ui::arranged_ctrl &entry(const ui::ctrl_scene &scene, core::node_id id) {
        const auto &frame = scene.frame();
        const auto it = std::find_if(frame.begin(), frame.end(), [id](const auto &e) {
            return e._id == id;
        });
        if (it == frame.end())
            throw std::runtime_error("SmartHome host has no arranged rectangle");
        return *it;
    }

    core::node_id component(const runtime::react_host &host, std::string_view name) {
        const auto nodes = host.inspection_tree();
        for (const auto &component : nodes)
            if (component._name == name)
                for (const auto &child : nodes)
                    if (child._parent == component._id && child._native)
                        return *child._native;
        throw std::runtime_error("Missing SmartHome React component or its host");
    }
}  // namespace

int elt::test::run_smart_box(const char *path) {
    try {
        std::ifstream file(path, std::ios::binary);
        check(static_cast<bool>(file), "couldn't open SmartHome JSX bundle");
        runtime::react_host host;
        host.enable_inspection();
        host.evaluate(std::string{std::istreambuf_iterator<char>{file}, {}});
        auto &scene = host.controls();
        const auto card = component(host, "ThermostatCard"), slider = component(host, "TempSlider"),
                   tile = component(host, "DeviceTile"), pill = component(host, "ScenePill");
        // Reference window 390 dp: 1 dp of device chrome on each side leaves a 388 dp native viewport.
        const rect reference{146, 94, 534, 495};
        scene.layout(reference);
        const auto &tree = host.uitree();
        const auto &saved = entry(scene, card);
        const auto *card_ctrl = ui::as_ui_ctrl(tree.control(card));
        const auto *tile_ctrl = ui::as_ui_ctrl(tree.control(tile));
        check(saved._bounds == rect{162, 188, 518, 318} && saved._padding_box == rect{163, 189, 517, 317} &&
                  saved._content_box == rect{179, 205, 501, 301} && card_ctrl && card_ctrl->padding() == 16,
              "ThermostatCard does not have the reference border=1, padding=16, content=322x96");
        check(entry(scene, slider)._bounds == rect{179, 293, 501, 301} && scene.hit_test({179, 293}) == slider &&
                  scene.hit_test({500, 300}) == slider && scene.hit_test({501, 300}) != slider &&
                  scene.hit_test({178, 293}) != slider,
              "hit geometry disagrees with the visible slider");
        check(entry(scene, tile)._bounds == rect{162, 342, 334, 432} &&
                  entry(scene, tile)._content_box == rect{175, 355, 321, 419} && tile_ctrl &&
                  tile_ctrl->padding() == 12 && scene.hit_test({162, 342}) == tile &&
                  scene.hit_test({170, 350}) == tile,
              "tile border/padding no longer hit its card");
        const auto before = tree.revisions()._layout;
        check(host.set_live_prop(card, "borderWidth", 4) && tree.revisions()._layout > before,
              "border edit was paint-only");
        scene.layout(reference);
        check(entry(scene, card)._content_box == rect{182, 208, 498, 298} && entry(scene, slider)._bounds._left == 182,
              "edited border did not move real content and hit bounds");
        const auto changed = tree.revisions()._layout;
        check(host.set_live_prop(card, "borderWidth", 4) && tree.revisions()._layout == changed,
              "repeating the same used width caused layout churn");
        check(host.click(pill) && host.live_prop_modified(card, "borderWidth"),
              "theme refresh lost the preview override");
        scene.layout(reference);
        check(entry(scene, card)._content_box == rect{182, 208, 498, 298} && host.reset_live_prop(card, "borderWidth"),
              "theme refresh changed used border or broke Reset");
        scene.layout(reference);
        check(entry(scene, card)._content_box == rect{179, 205, 501, 301} &&
                  entry(scene, slider)._bounds == rect{179, 293, 501, 301},
              "Reset failed to restore authored geometry");
        check(host.set_live_prop(card, "boxSizing", std::string("-elate-overlay")),
              "could not inspect overlay compatibility");
        scene.layout(reference);
        check(entry(scene, card)._padding_box == entry(scene, card)._bounds &&
                  entry(scene, card)._content_box == rect{178, 204, 502, 302},
              "native overlay mode incorrectly reserved a CSS border");
        check(host.reset_live_prop(card, "boxSizing") && host.set_live_prop(card, "padding", 8),
              "could not edit layout padding");
        scene.layout(reference);
        check(entry(scene, card)._content_box == rect{171, 197, 509, 309} && host.reset_live_prop(card, "padding"),
              "padding edit did not affect the real box");
        scene.layout(reference);
        check(entry(scene, card)._content_box == rect{179, 205, 501, 301}, "padding reset did not restore 16 dp");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
