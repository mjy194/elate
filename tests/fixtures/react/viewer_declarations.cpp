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
        const auto layout = [&](rect pane, bool checked = true) {
            check(host.send_message(model(pane.width(), checked)), "Viewer refused the style model");
            scene.layout(pane);
        };
        const auto release = [&](pt begin, pt end) {
            scene.pointer(ui::ptr_phase::down, begin);
            const auto result = scene.pointer(ui::ptr_phase::up, end);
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
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
