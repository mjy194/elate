add_executable(elate_core_tests core_uitree.cpp)
target_link_libraries(elate_core_tests PRIVATE Elate::ui)
add_test(NAME elate.core.uitree COMMAND elate_core_tests uitree)
add_test(NAME elate.core.counter COMMAND elate_core_tests counter)
add_test(NAME elate.core.events COMMAND elate_core_tests events)

add_executable(elate_prop_registry_tests prop_registry.cpp)
target_link_libraries(elate_prop_registry_tests PRIVATE Elate::ui)
add_test(NAME elate.core.prop_registry COMMAND elate_prop_registry_tests)

add_executable(elate_ctrl_tests ctrl.cpp)
target_link_libraries(elate_ctrl_tests PRIVATE Elate::ui)
add_test(NAME elate.ui.ctrl COMMAND elate_ctrl_tests)

add_executable(elate_frame_tests frame.cpp)
target_link_libraries(elate_frame_tests PRIVATE Elate::elate)
add_test(NAME elate.ui.frame COMMAND elate_frame_tests)

add_executable(elate_uiloop_tests uiloop.cpp)
target_link_libraries(elate_uiloop_tests PRIVATE elate_uiloop Elate::elate)
add_test(NAME elate.runtime.uiloop COMMAND elate_uiloop_tests)

add_executable(elate_display_list_tests display_list.cpp)
target_link_libraries(elate_display_list_tests PRIVATE Elate::gfx)
add_test(NAME elate.gfx.display_list COMMAND elate_display_list_tests)

add_executable(elate_wnd_event_tests wnd_event.cpp)
target_link_libraries(elate_wnd_event_tests PRIVATE Elate::elate)
add_test(NAME elate.ui.wnd_event COMMAND elate_wnd_event_tests)

add_executable(elate_typed_event_tests event.cpp)
target_link_libraries(elate_typed_event_tests PRIVATE Elate::elate Elate::ui)
add_test(NAME elate.core.typed_event COMMAND elate_typed_event_tests)

add_executable(elate_geom_tests geom.cpp)
target_compile_features(elate_geom_tests PRIVATE cxx_std_20)
target_include_directories(elate_geom_tests PRIVATE "${PROJECT_SOURCE_DIR}/include")
add_test(NAME elate.core.geom COMMAND elate_geom_tests)
