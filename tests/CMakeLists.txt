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
    geom.cpp
    text_ellipsis.cpp
    cjk_fallback_cache.cpp
    gradient_field.cpp
    slider.cpp
    gradient.cpp
    paint_style.cpp
    viewer_geometry.cpp)

target_link_libraries(elt_tests PRIVATE Elate::elt elate_warnings)
target_include_directories(elt_tests PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_SOURCE_DIR}/src/runtime"
    "${PROJECT_SOURCE_DIR}/tools/eltviewer")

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
    elate.core.geom
    elate.render.text_ellipsis
    elate.render.cjk_fallback_cache
    elate.ui.gradient_field
    elate.ui.slider
    elate.gfx.gradient
    elate.ui.paint_style
    elate.viewer.preview_geometry)
    add_test(NAME "${test_name}" COMMAND elt_tests "${test_name}")
endforeach()

if(NOT elate_has_desktop)
    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_MOCK_BACKEND)
    target_sources(elt_tests PRIVATE
        "${PROJECT_SOURCE_DIR}/src/runtime/desktop.cpp"
        "${PROJECT_SOURCE_DIR}/src/runtime/embedded_wnd.cpp"
        "${PROJECT_SOURCE_DIR}/src/runtime/wnd_scene.cpp"
        mock_wnd_backend.cpp
        embedded_wnd.cpp
        wnd_scene.cpp)
    add_test(NAME elate.runtime.embedded_wnd COMMAND elt_tests elate.runtime.embedded_wnd)
    add_test(NAME elate.runtime.wnd_scene COMMAND elt_tests elate.runtime.wnd_scene)
endif()

set(elate_omitted_tests)
set(elate_warn_only_omitted_tests)

function(elate_record_omitted_test test_name reason)
    set(entries "${elate_omitted_tests}")
    list(APPEND entries "${test_name} (${reason})")
    set(elate_omitted_tests "${entries}" PARENT_SCOPE)
endfunction()

function(elate_record_warn_only_omitted_test test_name reason)
    set(entries "${elate_warn_only_omitted_tests}")
    list(APPEND entries "${test_name} (${reason})")
    set(elate_warn_only_omitted_tests "${entries}" PARENT_SCOPE)
endfunction()

if(ELATE_ENABLE_REACT)
    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_REACT)
    target_sources(elt_tests PRIVATE
        fixtures/react/main.cpp
        fixtures/react/js_embedding.cpp
        fixtures/react/standard_bundle.cpp
        react_panel.cpp)
    target_include_directories(elt_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/runtime")
    target_include_directories(elt_tests SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/3rdparty/quickjs")
    add_test(NAME elate.react.js_embedding COMMAND elt_tests elate.react.js_embedding)
    add_test(NAME elate.runtime.react_panel COMMAND elt_tests elate.runtime.react_panel)
    if(NOT elate_has_desktop)
        target_sources(elt_tests PRIVATE
            "${PROJECT_SOURCE_DIR}/src/runtime/react_desktop.cpp"
            react_desktop.cpp)
        add_test(NAME elate.runtime.react_desktop COMMAND elt_tests elate.runtime.react_desktop)
    endif()
    target_include_directories(elt_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    # Node-only unit checks are optional; production builds and executable fixtures use elt.
    find_program(ELATE_TEST_NODE node)
    set(fixture "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/react")
    if(ELATE_TEST_NODE)
        add_test(NAME elate.viewer.titlebar_layout COMMAND "${ELATE_TEST_NODE}"
            "${PROJECT_SOURCE_DIR}/tools/eltviewer/tests/titlebar-layout.mjs")
        add_test(NAME elate.react.unit
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}/packages/react"
            COMMAND "${ELATE_TEST_NODE}"
            --import ./tests/register-react-runtime.mjs
            --test "tests/*.test.mjs")
    else()
        elate_record_omitted_test(elate.viewer.titlebar_layout "missing node (ELATE_TEST_NODE)")
        elate_record_omitted_test(elate.react.unit "missing node (ELATE_TEST_NODE)")
    endif()
    if(ELATE_BUILD_COMPILER)
        set(viewer_sources "${PROJECT_SOURCE_DIR}/tools/eltviewer")
        target_sources(elt_tests PRIVATE
            fixtures/react/jsx_compiler.cpp
            viewer_controllers.cpp
            "${viewer_sources}/jsx_builder.cpp")
        target_include_directories(elt_tests PRIVATE "${viewer_sources}")
        target_compile_definitions(elt_tests PRIVATE ELATE_TEST_JSX_COMPILER ELATE_TEST_VIEWER_CONTROLLERS)
        add_test(NAME elate.viewer.jsx_compiler COMMAND elt_tests elate.viewer.jsx_compiler)
        add_test(NAME elate.viewer.controllers COMMAND elt_tests elate.viewer.controllers)
        set_tests_properties(elate.viewer.jsx_compiler elate.viewer.controllers PROPERTIES TIMEOUT 30)
    else()
        elate_record_omitted_test(elate.viewer.jsx_compiler "missing ELATE_BUILD_COMPILER=ON")
        elate_record_omitted_test(elate.viewer.controllers "missing ELATE_BUILD_COMPILER=ON")
    endif()
    if(CMAKE_CROSSCOMPILING)
        if(NOT ELATE_HOST_ELT)
            message(FATAL_ERROR "Cross-building React tests requires ELATE_HOST_ELT pointing to a matching native elt")
        endif()
        set(host_elt "${ELATE_HOST_ELT}")
    elseif(ELATE_BUILD_COMPILER)
        set(host_elt "$<TARGET_FILE:elt_cli>")
    elseif(ELATE_HOST_ELT)
        set(host_elt "${ELATE_HOST_ELT}")
    else()
        message(FATAL_ERROR
            "Native React tests require ELATE_BUILD_COMPILER=ON or ELATE_HOST_ELT pointing to a matching native elt")
    endif()
    if(NOT CMAKE_CROSSCOMPILING)
        add_test(NAME elate.build.standard_js
            COMMAND "${CMAKE_COMMAND}" "-DELT=${host_elt}" "-DTESTS=$<TARGET_FILE:elt_tests>"
                    "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/standard-js"
                    "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/compiler"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/compiler/run.cmake")
    else()
        elate_record_warn_only_omitted_test(elate.build.standard_js
            "skipped when CMAKE_CROSSCOMPILING=ON")
    endif()
    function(elate_react_fixture target entry output)
        add_custom_command(OUTPUT "${output}"
            COMMAND "${host_elt}" build "${fixture}/${entry}" -o "${output}"
            DEPENDS "${host_elt}" "${fixture}/${entry}" ${ARGN} VERBATIM)
        add_custom_target("${target}" DEPENDS "${output}")
        add_dependencies(elt_tests "${target}")
    endfunction()
    set(cascade_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-cascade.js")
    elate_react_fixture(elt_test_cascade_bundle cascade.jsx "${cascade_bundle}" "${fixture}/cascade.css")
    target_sources(elt_tests PRIVATE fixtures/react/cascade.cpp)
    add_test(NAME elate.react.cascade COMMAND elt_tests elate.react.cascade "${cascade_bundle}")
    set(home_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-smart-home.js")
    elate_react_fixture(elt_test_home_bundle smart-home.jsx "${home_bundle}" "${fixture}/smart-home.css"
        "${fixture}/smart-symbols.mjs")
    target_sources(elt_tests PRIVATE fixtures/react/smart_box.cpp)
    add_test(NAME elate.react.smart_box COMMAND elt_tests elate.react.smart_box "${home_bundle}")
    set(picker_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-color-picker.js")
    elate_react_fixture(elt_test_picker_bundle color-picker.jsx "${picker_bundle}")
    target_sources(elt_tests PRIVATE fixtures/react/color_picker.cpp)
    add_test(NAME elate.react.color_picker COMMAND elt_tests elate.react.color_picker "${picker_bundle}")
    target_sources(elt_tests PRIVATE fixtures/react/viewer_declarations.cpp)
    set(viewer_ui "${PROJECT_SOURCE_DIR}/tools/eltviewer/ui")
    file(GLOB workbench_sources CONFIGURE_DEPENDS "${viewer_ui}/*.css" "${viewer_ui}/*.jsx"
        "${viewer_ui}/*-symbols.js" "${viewer_ui}/titlebar-layout.js")
    set(workbench_bundle "${CMAKE_CURRENT_BINARY_DIR}/test-workbench.js")
    add_custom_command(OUTPUT "${workbench_bundle}"
        COMMAND "${host_elt}" build "${viewer_ui}/workbench.jsx" -o "${workbench_bundle}"
        DEPENDS "${host_elt}" ${workbench_sources} VERBATIM)
    add_custom_target(elt_test_workbench_bundle DEPENDS "${workbench_bundle}")
    add_dependencies(elt_tests elt_test_workbench_bundle)
    add_test(NAME elate.viewer.workbench_css
        COMMAND elt_tests elate.viewer.declaration_layout "${workbench_bundle}")
    add_test(NAME elate.viewer.declaration_layout
        COMMAND elt_tests elate.viewer.declaration_layout "${viewer_ui}/workbench.js")
    set(bundle "${CMAKE_CURRENT_BINARY_DIR}/counter.js")
    elate_react_fixture(elt_test_bundle app.jsx "${bundle}")
    add_test(NAME elate.react.counter COMMAND elt_tests elate.react.counter "${bundle}")

    if(elate_has_desktop)
        set(embedded "${CMAKE_CURRENT_BINARY_DIR}/counter_bundle.inc")
        add_custom_command(OUTPUT "${embedded}"
            COMMAND "${CMAKE_COMMAND}" "-DINPUT=${bundle}" "-DOUTPUT=${embedded}" -DSYMBOL=counter_bundle_parts
                    -P "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
            DEPENDS "${bundle}" "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake" VERBATIM)
        target_sources(elt_tests PRIVATE
            desktop/counter_fixture.cpp desktop/counter_backend.cpp desktop/counter_wnd.cpp
            desktop/multi_window.cpp "${embedded}")
        target_include_directories(elt_tests SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_compile_definitions(elt_tests PRIVATE ELATE_TEST_DESKTOP)
        if(WIN32)
            target_sources(elt_tests PRIVATE desktop/win32_driver.cpp desktop/win32_callback_error.cpp
                desktop/win32_measure_text.cpp desktop/screen_pick.cpp)
            target_compile_definitions(elt_tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN
                ELATE_ENABLE_WIN32_TEST_DPI_HOOK ELATE_TEST_WIN32_CALLBACK_ERROR ELATE_TEST_WIN32_MEASURE_TEXT
                ELATE_TEST_DESKTOP_PICK)
            target_link_libraries(elt_tests PRIVATE user32 gdi32)
            add_test(NAME elate.win32.callback_error
                COMMAND $<TARGET_FILE:elt_tests> elate.win32.callback_error)
            set_tests_properties(elate.win32.callback_error PROPERTIES TIMEOUT 20)
            add_test(NAME elate.win32.measure_text
                COMMAND $<TARGET_FILE:elt_tests> elate.win32.measure_text)
            set_tests_properties(elate.win32.measure_text PROPERTIES TIMEOUT 20)
            add_test(NAME elate.win32.screen_pick
                COMMAND $<TARGET_FILE:elt_tests> desktop-screen-pick)
            set_tests_properties(elate.win32.screen_pick PROPERTIES TIMEOUT 20)
            if(ELATE_BUILD_VIEWER)
                target_compile_definitions(elt_tests PRIVATE ELATE_TEST_DESKTOP_VIEWER_OPEN)
                target_sources(elt_tests PRIVATE desktop/viewer_open.cpp)
                add_test(NAME elate.win32.viewer_open
                    COMMAND $<TARGET_FILE:elt_tests> desktop-viewer-open "$<TARGET_FILE:eltviewer>")
                set_tests_properties(elate.win32.viewer_open PROPERTIES TIMEOUT 25)
            endif()
            set(test_platform win32)
        elseif(elate_has_x11)
            target_sources(elt_tests PRIVATE desktop/x11_driver.cpp)
            target_link_libraries(elt_tests PRIVATE X11::X11)
            find_program(ELATE_XVFB_RUN xvfb-run)
            if(ELATE_XVFB_RUN)
                # Keep Xvfb alive across sequential Display open/close cycles in multi-window tests.
                set(elate_xvfb_cmd "${ELATE_XVFB_RUN}" -a -s "-screen 0 1280x1024x24 -noreset")
                # Optional test-only injection into a private Xvfb; never a runtime dependency.
                find_path(ELATE_XTEST_HEADERS X11/extensions/XTest.h HINTS "${X11_X11_INCLUDE_PATH}")
                find_path(ELATE_XI_HEADERS X11/extensions/XInput.h HINTS "${X11_X11_INCLUDE_PATH}")
                find_library(ELATE_XTEST_LIBRARY NAMES Xtst libXtst.so.6)
                if(ELATE_XTEST_HEADERS AND ELATE_XI_HEADERS AND ELATE_XTEST_LIBRARY)
                    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_DESKTOP_PICK)
                    target_sources(elt_tests PRIVATE desktop/screen_pick.cpp)
                    target_include_directories(elt_tests SYSTEM PRIVATE "${ELATE_XTEST_HEADERS}" "${ELATE_XI_HEADERS}")
                    target_link_libraries(elt_tests PRIVATE "${ELATE_XTEST_LIBRARY}")
                    add_test(NAME elate.x11.screen_pick COMMAND ${elate_xvfb_cmd}
                        "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY XDG_SESSION_TYPE=x11
                        $<TARGET_FILE:elt_tests> desktop-screen-pick)
                    set_tests_properties(elate.x11.screen_pick PROPERTIES TIMEOUT 20)
                else()
                    set(elate_screen_pick_missing)
                    if(NOT ELATE_XTEST_HEADERS)
                        list(APPEND elate_screen_pick_missing "X11/extensions/XTest.h (libxtst-dev)")
                    endif()
                    if(NOT ELATE_XI_HEADERS)
                        list(APPEND elate_screen_pick_missing "X11/extensions/XInput.h (libxi-dev)")
                    endif()
                    if(NOT ELATE_XTEST_LIBRARY)
                        list(APPEND elate_screen_pick_missing "libXtst (libxtst-dev)")
                    endif()
                    string(JOIN ", " elate_screen_pick_missing_str ${elate_screen_pick_missing})
                    elate_record_omitted_test(elate.x11.screen_pick "missing ${elate_screen_pick_missing_str}")
                endif()
                if(ELATE_BUILD_VIEWER)
                    target_compile_definitions(elt_tests PRIVATE ELATE_TEST_DESKTOP_VIEWER_OPEN)
                    target_sources(elt_tests PRIVATE desktop/viewer_open.cpp)
                    add_test(NAME elate.x11.viewer_open COMMAND ${elate_xvfb_cmd}
                        "${CMAKE_COMMAND}" -E env --unset=WAYLAND_DISPLAY XDG_SESSION_TYPE=x11
                        $<TARGET_FILE:elt_tests> desktop-viewer-open "$<TARGET_FILE:eltviewer>")
                    set_tests_properties(elate.x11.viewer_open PROPERTIES TIMEOUT 25)
                else()
                    elate_record_omitted_test(elate.x11.viewer_open "missing ELATE_BUILD_VIEWER=ON")
                endif()
                set(test_platform x11)
                set(test_prefix ${elate_xvfb_cmd})
                target_compile_definitions(elt_tests PRIVATE ELATE_TEST_X11_DRAW_TEXT)
                target_sources(elt_tests PRIVATE desktop/x11_draw_text.cpp)
                add_test(NAME elate.x11.draw_text COMMAND ${elate_xvfb_cmd}
                    $<TARGET_FILE:elt_tests> elate.x11.draw_text)
                set_tests_properties(elate.x11.draw_text PROPERTIES TIMEOUT 20)
            else()
                foreach(x11_test_name IN ITEMS
                    elate.x11.screen_pick
                    elate.x11.viewer_open
                    elate.x11.draw_text
                    elate.x11.counter_backend
                    elate.x11.counter
                    elate.x11.counter_system
                    elate.x11.counter_none
                    elate.x11.multi_window)
                    if(x11_test_name STREQUAL "elate.x11.viewer_open" AND NOT ELATE_BUILD_VIEWER)
                        elate_record_omitted_test("${x11_test_name}"
                            "missing xvfb-run (ELATE_XVFB_RUN) and ELATE_BUILD_VIEWER=ON")
                    else()
                        elate_record_omitted_test("${x11_test_name}" "missing xvfb-run (ELATE_XVFB_RUN)")
                    endif()
                endforeach()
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
            add_desktop_counter_test(multi_window multi)
        endif()
    else()
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            if(NOT ELATE_ENABLE_X11)
                set(elate_desktop_missing_reason "ELATE_ENABLE_X11=OFF")
            else()
                set(elate_desktop_missing_reason "missing X11 desktop backend (libx11-dev)")
            endif()
            foreach(x11_test_name IN ITEMS
                elate.x11.screen_pick
                elate.x11.viewer_open
                elate.x11.draw_text
                elate.x11.counter_backend
                elate.x11.counter
                elate.x11.counter_system
                elate.x11.counter_none
                elate.x11.multi_window)
                elate_record_omitted_test("${x11_test_name}" "${elate_desktop_missing_reason}")
            endforeach()
        else()
            elate_record_omitted_test("desktop counter tests" "missing desktop backend (elate_has_desktop=OFF)")
        endif()
    endif()
else()
    elate_record_omitted_test("React, viewer, and desktop tests" "ELATE_ENABLE_REACT=OFF")
endif()

if(ELATE_REQUIRE_ALL_TESTS)
    if(elate_warn_only_omitted_tests)
        string(JOIN "\n  - " elate_warn_only_summary ${elate_warn_only_omitted_tests})
        message(WARNING
            "Some Elate tests were omitted due to cross-compilation:\n  - ${elate_warn_only_summary}")
    endif()
    if(elate_omitted_tests)
        string(JOIN "\n  - " elate_omitted_summary ${elate_omitted_tests})
        message(FATAL_ERROR
            "ELATE_REQUIRE_ALL_TESTS=ON cannot proceed because required test dependencies are missing:\n  - ${elate_omitted_summary}")
    endif()
else()
    set(elate_all_omitted_tests ${elate_omitted_tests} ${elate_warn_only_omitted_tests})
    if(elate_all_omitted_tests)
        string(JOIN "\n  - " elate_omitted_summary ${elate_all_omitted_tests})
        message(WARNING
            "Some Elate tests were omitted (configure with -DELATE_REQUIRE_ALL_TESTS=ON to fail on missing test dependencies):\n  - ${elate_omitted_summary}")
    endif()
endif()
