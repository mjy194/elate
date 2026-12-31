#pragma once

#include <string_view>

namespace elt::test {
    int run_uitree();
    int run_counter();
    int run_events();
    int run_prop_registry();
    int run_ctrl();
    int run_frame();
    int run_uiloop();
    int run_display_list();
    int run_wnd_event();
    int run_typed_event();
    int run_geom();
    int run_text_ellipsis();
    int run_cjk_fallback_cache();
    int run_gradient_field();
    int run_slider();
    int run_gradient();
    int run_paint_style();
    int run_viewer_geometry();
    int run_embedded_wnd();
    int run_wnd_scene();
    int run_react_desktop();
    int run_react_panel();
    int run_viewer_controllers();
    int run_js_embedding();
    int run_standard_bundle(const char *path);
    int run_jsx_compiler();
    int run_cascade(const char *path);
    int run_smart_box(const char *path);
    int run_color_picker(const char *path);
    int run_viewer_declarations(const char *path);
    int run_react_counter(std::string_view path);
    int run_desktop_counter(std::string_view mode);
}  // namespace elt::test
