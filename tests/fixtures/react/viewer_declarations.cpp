#include <algorithm>
#include <array>
#include <elt/runtime/react_host.hpp>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "suite.hpp"

namespace {
    using namespace elt;

    struct declaration {
            std::string_view _name, _kind, _value;
    };

    constexpr std::array declarations{declaration{"padding", "value", "16px"}, declaration{"gap", "value", "12px"},
                                      declaration{"backgroundColor", "color", "#F5F6FF"}};

    void check(bool pass, std::string_view message) {
        if (!pass)
            throw std::runtime_error(std::string(message));
    }

    std::string model(int width, bool checked = true) {
        std::ostringstream sources, props, message;
        sources << '[';
        props << '[';
        for (auto it = declarations.rbegin(); it != declarations.rend(); ++it) {
            if (it != declarations.rbegin()) {
                props << ',';
                sources << ',';
            }
            const auto &[name, kind, value] = *it;
            const bool enabled = checked || name != "padding";
            props << "{\"name\":" << std::quoted(name) << ",\"kind\":" << std::quoted(kind)
                  << ",\"value\":" << std::quoted(value) << ",\"label\":" << std::quoted(value)
                  << ",\"visible\":true,\"modified\":false}";
            sources << "{\"key\":" << std::quoted(name) << ",\"property\":" << std::quoted(name)
                    << ",\"origin\":\"element.style\",\"kind\":\"inline\",\"state\":\""
                    << (enabled ? "active" : "disabled") << "\",\"raw\":" << std::quoted(value)
                    << ",\"value\":" << std::quoted(value) << '}';
        }
        sources << ']';
        props << ']';
        message << "model:[\"styles\",{\"token\":\"fixture\",\"selected\":true,\"editable\":true,\"tab\":\"Styles\","
                   "\"ack\":0,\"declarationWidth\":"
                << width - 24 << ",\"props\":" << props.str() << ",\"sources\":" << std::quoted(sources.str()) << "}]";
        return message.str();
    }

    const ui::arranged_ctrl &control(runtime::react_host &host, std::string_view tag) {
        const auto &frame = host.controls().frame();
        const auto item = std::find_if(frame.begin(), frame.end(), [&](const auto &entry) {
            return host.tool_tag(entry._id) == tag;
        });
        check(item != frame.end(), tag);
        return *item;
    }
}  // namespace

int elt::test::run_viewer_declarations(const char *path) {
    try {
        std::ifstream file(path, std::ios::binary);
        check(static_cast<bool>(file), "could not open the offline Viewer workbench bundle");
        const std::string bundle{std::istreambuf_iterator<char>(file), {}};
        runtime::react_host host;
        std::vector<std::string> actions;
        host.on_message([&](std::string_view message) {
            actions.emplace_back(message);
        });
        host.evaluate(bundle);
        auto &scene = host.controls();
        auto &input = host.input();
        const auto layout = [&](rect pane, bool checked = true) {
            check(host.send_message(model(pane.width(), checked)), "Viewer refused the style model");
            scene.layout(pane);
            input.reconcile();
        };
        const auto release = [&](pt begin, pt end) {
            input.pointer(ui::ptr_phase::down, begin);
            const auto result = input.pointer(ui::ptr_phase::up, end);
            if (result._click)
                host.click(*result._click);
        };
        for (const int width : {150, 278, 390, 640}) {
            const rect pane{11, 79, 11 + width, 480};
            layout(pane);
            const auto first = control(host, "declaration-padding")._bounds;
            for (std::size_t i = 0; i < declarations.size(); ++i) {
                const std::string name(declarations[i]._name);
                const auto row = control(host, "declaration-" + name)._bounds;
                const auto toggle = control(host, "toggle-" + name)._bounds;
                const auto &label = control(host, "name-" + name);
                const auto value = control(host, "value-" + name)._bounds;
                const auto remove = control(host, "delete-" + name)._bounds;
                check(row.height() == 20 && row._top == first._top + 24 * static_cast<int>(i),
                      "incorrect declaration height/spacing");
                check(toggle == rect{pane._left + 24, row._top + 3, pane._left + 38, row._top + 17},
                      "checkbox must occupy exactly 14dp and align at the authored inset");
                const auto *label_ctrl = ui::as_ui_ctrl(host.uitree().control(label._id));
                check(label._bounds._left == pane._left + 44 && label._bounds._top == row._top + 2 &&
                          label._bounds.height() == 16 && label_ctrl && label_ctrl->style().font()._size_dp == 11,
                      "property name is not aligned with the checkbox");
                check(value._top == label._bounds._top && value.height() == 16 && value._right == pane._right - 36 &&
                          remove._top == toggle._top && remove._right == pane._right - 16,
                      "value and remove columns lost their baseline/edge");
                if (declarations[i]._kind == "color") {
                    const auto swatch = control(host, "swatch-" + name)._bounds;
                    check(swatch._top == toggle._top && swatch.width() == 14 && swatch.height() == 14 &&
                              swatch._right + 6 == value._left,
                          "color swatch must be square, centered and adjacent to its value");
                }
                actions.clear();
                const pt center{toggle._left + 7, toggle._top + 7}, outside{toggle._right, center._y};
                release(outside, outside);
                release(center, outside);
                check(actions.empty(), "the surrounding gap hit the checkbox");
                release(center, center);
                check(actions == std::vector<std::string>{"toggle\nfixture\n" + name},
                      "the real checkbox did not emit one toggle");
            }
            const auto before = control(host, "toggle-padding")._bounds;
            layout(pane, false);
            check(control(host, "toggle-padding")._bounds == before, "switching off a declaration moved the checkbox");
        }
        check(
            host.send_message(
                R"(model:["styles",{"token":"box","selected":true,"editable":false,"tab":"Computed","ack":0,"computed":[],"props":[],"box":{"marginBox":[0,0,120,90],"outer":[4,1,118,87],"paddingBox":[5,2,117,86],"content":[13,7,111,79]}}])"),
            "viewer computed message");
        scene.layout({0, 0, 300, 900});
        for (const auto &value : {"1 / 2 / 3 / 4", "5 / 6 / 7 / 8", "98 × 72"}) {
            check(std::any_of(scene.frame().begin(), scene.frame().end(),
                              [&](const auto &e) {
                                  return host.uitree().inspect(e._id)->_text == value;
                              }),
                  "incorrect computed four-side labels");
        }
        // Exercise CSS state changes through the same message channel as the native panels.
        const auto style = [&](std::string_view tag) -> const ui::ctrl_style & {
            const auto *ctrl = ui::as_ui_ctrl(host.uitree().control(control(host, tag)._id));
            check(ctrl != nullptr, "missing styled control");
            return ctrl->style();
        };
        check(host.send_message(R"(model:["titlebar",{"windowWidth":1200,"name":"","nameWidths":[],"brand":100,
            "windowHeight":200,"panelLeft":600,"error":true,"status":"Build failed","uiPercent":150,
            "stage":{"width":600,"bottom":200,"left":100,"right":500,"top":60},
            "presets":[35,35,35,35],"widthIndex":1,"dpi":21,"longDpi":90,"dpiIndex":0,"maximize":true}])"),
              "viewer titlebar message");
        scene.layout({0, 0, 1200, 200});
        check(style("preset-1")._border_width == 1 && style("preset-0")._border_width == 0 &&
                  style("maximize")._font_size == 14,
              "titlebar preset or icon CSS");
        check(host.send_message(R"(event:["hover","close"])"), "titlebar hover event");
        scene.layout({0, 0, 1200, 200});
        check(style("close")._background == color{255, 218, 214}, "close button hover CSS");
        check(host.send_message(R"(event:["blur",""])"), "titlebar blur event");
        scene.layout({0, 0, 1200, 200});
        check(style("close")._background == color{255, 255, 255}, "close button hover did not reset");
        check(control(host, "status-message")._bounds._left == 622 &&
                  control(host, "status-message")._bounds._top == 177 &&
                  style("status-message")._foreground == color{186, 26, 26},
              "build error status placement or color");
        check(control(host, "scale-down")._bounds == rect{512, 72, 544, 98} &&
                  control(host, "scale-up")._bounds == rect{512, 132, 544, 158},
              "scale button placement");
        actions.clear();
        release({520, 78}, {520, 110});
        release({520, 100}, {520, 100});
        check(actions.empty(), "scale release outside or in gap triggered a change");
        for (const int y : {78, 108, 138})
            release({520, y}, {520, y});
        check(actions == std::vector<std::string>{"uiScale\n125", "uiScale\n100", "uiScale\n175"},
              "scale controls sent incorrect actions");
        check(host.send_message(R"(model:["elements",{"width":400,"height":300,"widths":{},"rows":[
            {"id":1,"indent":0,"name":"Demo","text":"","props":[],"sel":true,"branch":true}]}])"),
              "viewer elements message");
        scene.layout({0, 0, 400, 300});
        check(style("elements-branch-1")._foreground == color{0, 70, 102} &&
                  control(host, "elements-row-1")._bounds.height() == 24,
              "selected Elements row CSS");
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
