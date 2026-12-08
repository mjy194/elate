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

if(ELATE_ENABLE_REACT)
    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_REACT)
    target_sources(elt_tests PRIVATE fixtures/react/main.cpp fixtures/react/js_embedding.cpp)
    target_include_directories(elt_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/runtime")
    target_include_directories(elt_tests SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/3rdparty/quickjs")
    add_test(NAME elate.react.js_embedding COMMAND elt_tests elate.react.js_embedding)
    target_include_directories(elt_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    find_program(ELATE_TEST_NODE node REQUIRED)
    set(fixture "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/react")
    set(react_pkg "${PROJECT_SOURCE_DIR}/packages/react")
    set(bundle "${CMAKE_CURRENT_BINARY_DIR}/counter.js")
    add_custom_command(OUTPUT "${bundle}"
        COMMAND "${ELATE_TEST_NODE}" "${fixture}/build-counter.mjs" "${bundle}"
        DEPENDS "${fixture}/app.jsx" "${fixture}/build-counter.mjs"
            "${react_pkg}/react_adapter.js" "${react_pkg}/package.json" "${react_pkg}/package-lock.json"
        VERBATIM)
    add_custom_target(elt_test_bundle DEPENDS "${bundle}")
    add_dependencies(elt_tests elt_test_bundle)
    add_test(NAME elate.react.counter COMMAND elt_tests elate.react.counter "${bundle}")

    if(elate_has_desktop)
        set(embedded "${CMAKE_CURRENT_BINARY_DIR}/counter_bundle.inc")
        add_custom_command(OUTPUT "${embedded}"
            COMMAND "${ELATE_TEST_NODE}" "${fixture}/embed-counter.mjs" "${bundle}" "${embedded}"
            DEPENDS "${bundle}" "${fixture}/embed-counter.mjs"
            VERBATIM)
        target_sources(elt_tests PRIVATE
            desktop/counter_fixture.cpp desktop/counter_backend.cpp desktop/counter_wnd.cpp "${embedded}")
        target_include_directories(elt_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(elt_tests PRIVATE ELATE_TEST_DESKTOP)
        if(WIN32)
            target_sources(elt_tests PRIVATE desktop/win32_driver.cpp)
            target_compile_definitions(elt_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
            target_link_libraries(elt_tests PRIVATE user32 gdi32)
            set(test_platform win32)
        elseif(elate_has_x11)
            target_sources(elt_tests PRIVATE desktop/x11_driver.cpp)
            target_link_libraries(elt_tests PRIVATE X11::X11)
            find_program(ELATE_XVFB_RUN xvfb-run)
            if(ELATE_XVFB_RUN)
                set(test_platform x11)
                set(test_prefix "${ELATE_XVFB_RUN}" -a)
            endif()
        endif()
        if(test_platform)
            function(add_desktop_counter_test name mode)
                set(full_name "elate.${test_platform}.${name}")
                add_test(NAME "${full_name}"
                    COMMAND ${test_prefix} $<TARGET_FILE:elt_tests> desktop-counter "${mode}")
                set_tests_properties("${full_name}" PROPERTIES TIMEOUT 20)
            endfunction()
            add_desktop_counter_test(counter_backend backend)
            add_desktop_counter_test(counter custom)
            add_desktop_counter_test(counter_system system)
            add_desktop_counter_test(counter_none none)
        endif()
    endif()
endif()
