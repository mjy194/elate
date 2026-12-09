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
    add_test(NAME elate.react.style_sheet
        COMMAND "${ELATE_TEST_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/react/style_sheet.mjs")
    set(fixture "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/react")
    set(react_pkg "${PROJECT_SOURCE_DIR}/packages/react")
    set(source_files "${react_pkg}/inspector_styles.js" "${react_pkg}/inspect_source.js" "${react_pkg}/inspect_jsx_runtime.js"
        "${PROJECT_SOURCE_DIR}/tools/eltviewer/source_plugin.mjs")
    add_test(NAME elate.viewer.titlebar_layout COMMAND "${ELATE_TEST_NODE}" "${PROJECT_SOURCE_DIR}/tools/eltviewer/tests/titlebar-layout.mjs")
    if(ELATE_BUILD_VIEWER AND ELATE_VIEWER_STAGE_COMPILER AND (WIN32 OR elate_has_x11))
        set(viewer_sources "${PROJECT_SOURCE_DIR}/tools/eltviewer")
        target_sources(elt_tests PRIVATE fixtures/react/jsx_compiler.cpp "${viewer_sources}/jsx_builder.cpp")
        target_include_directories(elt_tests PRIVATE "${viewer_sources}")
        if(CMAKE_DL_LIBS)
            target_link_libraries(elt_tests PRIVATE ${CMAKE_DL_LIBS})
        endif()
        target_compile_definitions(elt_tests PRIVATE ELATE_TEST_JSX_COMPILER)
        add_test(NAME elate.viewer.jsx_compiler COMMAND elt_tests elate.viewer.jsx_compiler)
        set_tests_properties(elate.viewer.jsx_compiler PROPERTIES TIMEOUT 30
            ENVIRONMENT "ELATE_VIEWER_COMPILER_DIR=${ELATE_VIEWER_STAGE_COMPILER}")
    endif()
    add_test(NAME elate.react.viewer_sources COMMAND "${ELATE_TEST_NODE}"
        "${fixture}/viewer_sources.mjs")
    set(cascade_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-cascade.js")
    add_custom_command(OUTPUT "${cascade_bundle}"
        COMMAND "${ELATE_TEST_NODE}" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs" "${fixture}/cascade.jsx" "${cascade_bundle}"
        DEPENDS "${fixture}/cascade.jsx" "${fixture}/cascade.css" "${react_pkg}/react_adapter.js"
                "${react_pkg}/style_sheet.js" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs" ${source_files} VERBATIM)
    add_custom_target(elt_test_cascade_bundle DEPENDS "${cascade_bundle}")
    add_dependencies(elt_tests elt_test_cascade_bundle)
    target_sources(elt_tests PRIVATE fixtures/react/cascade.cpp)
    add_test(NAME elate.react.cascade COMMAND elt_tests elate.react.cascade "${cascade_bundle}")
    set(home_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-smart-home.js")
    add_custom_command(OUTPUT "${home_bundle}"
        COMMAND "${ELATE_TEST_NODE}" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs" "${fixture}/smart-home.jsx" "${home_bundle}"
        DEPENDS "${fixture}/smart-home.jsx" "${fixture}/smart-home.css" "${fixture}/smart-symbols.mjs" ${source_files}
                "${react_pkg}/react_adapter.js" "${react_pkg}/style_sheet.js" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs"
        VERBATIM)
    add_custom_target(elt_test_home_bundle DEPENDS "${home_bundle}")
    add_dependencies(elt_tests elt_test_home_bundle)
    target_sources(elt_tests PRIVATE fixtures/react/smart_box.cpp)
    add_test(NAME elate.react.smart_box COMMAND elt_tests elate.react.smart_box "${home_bundle}")
    set(picker_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-color-picker.js")
    add_custom_command(OUTPUT "${picker_bundle}"
        COMMAND "${ELATE_TEST_NODE}" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs"
                "${fixture}/color-picker.jsx" "${picker_bundle}"
        DEPENDS ${source_files} "${fixture}/color-picker.jsx" "${react_pkg}/components/color-picker.jsx"
                "${react_pkg}/components/picker-color.js" "${react_pkg}/components/picker-symbols.js"
                "${react_pkg}/components/color-picker.css" "${react_pkg}/react_adapter.js"
                "${react_pkg}/style_sheet.js" "${PROJECT_SOURCE_DIR}/tools/eltviewer/bundle.mjs" VERBATIM)
    add_custom_target(elt_test_picker_bundle DEPENDS "${picker_bundle}")
    add_dependencies(elt_tests elt_test_picker_bundle)
    target_sources(elt_tests PRIVATE fixtures/react/color_picker.cpp)
    add_test(NAME elate.react.color_picker COMMAND elt_tests elate.react.color_picker "${picker_bundle}")
    # Exercise the exact checked-in bundle used by no-Node Viewer builds.
    target_sources(elt_tests PRIVATE fixtures/react/viewer_declarations.cpp)
    add_test(NAME elate.viewer.declaration_layout
        COMMAND elt_tests elate.viewer.declaration_layout "${PROJECT_SOURCE_DIR}/tools/eltviewer/ui/workbench.js")
    set(bundle "${CMAKE_CURRENT_BINARY_DIR}/counter.js")
    add_custom_command(OUTPUT "${bundle}"
        COMMAND "${ELATE_TEST_NODE}" "${fixture}/build-counter.mjs" "${bundle}"
        DEPENDS ${source_files} "${fixture}/app.jsx" "${fixture}/build-counter.mjs"
            "${react_pkg}/react_adapter.js" "${react_pkg}/style_sheet.js" "${react_pkg}/package.json" "${react_pkg}/package-lock.json"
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
                # Optional test-only injection into a private Xvfb; never a runtime dependency.
                find_path(ELATE_XTEST_HEADERS X11/extensions/XTest.h HINTS "${X11_X11_INCLUDE_PATH}")
                find_path(ELATE_XI_HEADERS X11/extensions/XInput.h HINTS "${X11_X11_INCLUDE_PATH}")
                find_library(ELATE_XTEST_LIBRARY NAMES Xtst libXtst.so.6)
                if(ELATE_XTEST_HEADERS AND ELATE_XI_HEADERS AND ELATE_XTEST_LIBRARY)
                    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_X11_PICK)
                    target_sources(elt_tests PRIVATE desktop/screen_pick.cpp)
                    target_include_directories(elt_tests SYSTEM PRIVATE "${ELATE_XTEST_HEADERS}" "${ELATE_XI_HEADERS}")
                    target_link_libraries(elt_tests PRIVATE "${ELATE_XTEST_LIBRARY}")
                    add_test(NAME elate.x11.screen_pick COMMAND "${ELATE_XVFB_RUN}" -a
                        "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY XDG_SESSION_TYPE=x11
                        $<TARGET_FILE:elt_tests> elate.x11.screen_pick)
                    set_tests_properties(elate.x11.screen_pick PROPERTIES TIMEOUT 20)
                endif()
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
