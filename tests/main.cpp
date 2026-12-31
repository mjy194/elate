#include <iostream>
#include <string_view>

#include "suite.hpp"

#ifdef ELATE_TEST_DESKTOP_VIEWER_OPEN
namespace elt::test::desktop {
    int run_viewer_open(const char *viewer);
}
#endif

#ifdef ELATE_TEST_DESKTOP_PICK
namespace elt::test::desktop {
    int run_screen_pick();
}
#endif

#ifdef ELATE_TEST_X11_DRAW_TEXT
namespace elt::test::desktop {
    int run_x11_draw_text();
}
#endif

#ifdef ELATE_TEST_WIN32_CALLBACK_ERROR
namespace elt::test::desktop {
    int run_win32_callback_error();
}
#endif

#ifdef ELATE_TEST_WIN32_MEASURE_TEXT
namespace elt::test::desktop {
    int run_win32_measure_text();
}
#endif

namespace {
    struct test_case {
            std::string_view _name;
            int (*_run)();
    };

    constexpr test_case cases[] = {
        {"elate.core.uitree", elt::test::run_uitree},     {"elate.core.counter", elt::test::run_counter},
        {"elate.core.events", elt::test::run_events},     {"elate.core.prop_registry", elt::test::run_prop_registry},
        {"elate.ui.ctrl", elt::test::run_ctrl},           {"elate.ui.frame", elt::test::run_frame},
        {"elate.runtime.uiloop", elt::test::run_uiloop},  {"elate.gfx.display_list", elt::test::run_display_list},
        {"elate.ui.wnd_event", elt::test::run_wnd_event}, {"elate.core.typed_event", elt::test::run_typed_event},
        {"elate.core.geom", elt::test::run_geom},
        {"elate.render.text_ellipsis", elt::test::run_text_ellipsis},
        {"elate.render.cjk_fallback_cache", elt::test::run_cjk_fallback_cache},
        {"elate.ui.gradient_field", elt::test::run_gradient_field},
        {"elate.ui.slider", elt::test::run_slider},
        {"elate.gfx.gradient", elt::test::run_gradient},
        {"elate.ui.paint_style", elt::test::run_paint_style},
        {"elate.viewer.preview_geometry", elt::test::run_viewer_geometry},
    };
}  // namespace

int main(int argc, char **argv) {
#ifdef ELATE_TEST_MOCK_BACKEND
    if (argc == 2 && std::string_view(argv[1]) == "elate.runtime.embedded_wnd")
        return elt::test::run_embedded_wnd();
    if (argc == 2 && std::string_view(argv[1]) == "elate.runtime.wnd_scene")
        return elt::test::run_wnd_scene();
#ifdef ELATE_TEST_REACT
    if (argc == 2 && std::string_view(argv[1]) == "elate.runtime.react_desktop")
        return elt::test::run_react_desktop();
#endif
#endif
#ifdef ELATE_TEST_DESKTOP_VIEWER_OPEN
    if (argc == 3 && std::string_view(argv[1]) == "desktop-viewer-open")
        return elt::test::desktop::run_viewer_open(argv[2]);
#endif
#ifdef ELATE_TEST_DESKTOP_PICK
    if (argc == 2 && std::string_view(argv[1]) == "desktop-screen-pick")
        return elt::test::desktop::run_screen_pick();
#endif
#ifdef ELATE_TEST_X11_DRAW_TEXT
    if (argc == 2 && std::string_view(argv[1]) == "elate.x11.draw_text")
        return elt::test::desktop::run_x11_draw_text();
#endif
#ifdef ELATE_TEST_WIN32_CALLBACK_ERROR
    if (argc == 2 && std::string_view(argv[1]) == "elate.win32.callback_error")
        return elt::test::desktop::run_win32_callback_error();
#endif
#ifdef ELATE_TEST_WIN32_MEASURE_TEXT
    if (argc == 2 && std::string_view(argv[1]) == "elate.win32.measure_text")
        return elt::test::desktop::run_win32_measure_text();
#endif
#ifdef ELATE_TEST_JSX_COMPILER
    if (argc == 2 && std::string_view(argv[1]) == "elate.viewer.jsx_compiler")
        return elt::test::run_jsx_compiler();
#endif
#ifdef ELATE_TEST_VIEWER_CONTROLLERS
    if (argc == 2 && std::string_view(argv[1]) == "elate.viewer.controllers")
        return elt::test::run_viewer_controllers();
#endif
#ifdef ELATE_TEST_REACT
    if (argc == 2 && std::string_view(argv[1]) == "elate.runtime.react_panel")
        return elt::test::run_react_panel();
    if (argc == 3 && std::string_view(argv[1]) == "elate.build.verify_script")
        return elt::test::run_standard_bundle(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "elate.react.cascade")
        return elt::test::run_cascade(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "elate.react.smart_box")
        return elt::test::run_smart_box(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "elate.viewer.declaration_layout")
        return elt::test::run_viewer_declarations(argv[2]);
    if (argc == 3 && std::string_view(argv[1]) == "elate.react.color_picker")
        return elt::test::run_color_picker(argv[2]);
    if (argc == 2 && std::string_view(argv[1]) == "elate.react.js_embedding")
        return elt::test::run_js_embedding();
    if (argc == 3 && std::string_view(argv[1]) == "elate.react.counter")
        return elt::test::run_react_counter(argv[2]);
#endif
#ifdef ELATE_TEST_DESKTOP
    if (argc == 3 && std::string_view(argv[1]) == "desktop-counter")
        return elt::test::run_desktop_counter(argv[2]);
#endif
    if (argc == 2) {
        const std::string_view name = argv[1];
        for (const auto &test : cases)
            if (test._name == name)
                return test._run();
    }

    std::cerr << "Usage: elt_tests <test-name>\nAvailable tests:\n";
    for (const auto &test : cases)
        std::cerr << "  " << test._name << '\n';
    return 2;
}
