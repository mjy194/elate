add_executable(elt_tests
    main.cpp
    core_uitree.cpp
    prop_registry.cpp
    ctrl.cpp
    frame.cpp
    uiloop.cpp
    display_list.cpp
    wnd_event.cpp
    event.cpp
    geom.cpp)

target_link_libraries(elt_tests PRIVATE Elate::elt)
target_include_directories(elt_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/runtime")

# CTest starts a fresh process for every case, even though they use one binary.
foreach(test_name IN ITEMS
    elate.core.uitree
    elate.core.counter
    elate.core.events
    elate.core.prop_registry
    elate.ui.ctrl
    elate.ui.frame
    elate.runtime.uiloop
    elate.gfx.display_list
    elate.ui.wnd_event
    elate.core.typed_event
    elate.core.geom)
    add_test(NAME "${test_name}" COMMAND elt_tests "${test_name}")
endforeach()
