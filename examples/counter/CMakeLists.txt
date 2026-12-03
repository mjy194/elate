find_program(ELATE_NODE_EXECUTABLE node REQUIRED)
set(react_package "${PROJECT_SOURCE_DIR}/packages/react")
set(counter_bundle "${CMAKE_CURRENT_BINARY_DIR}/counter.js")
add_custom_command(
    OUTPUT "${counter_bundle}"
    COMMAND "${ELATE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/build-counter.mjs" "${counter_bundle}"
    DEPENDS app.jsx "${react_package}/react_adapter.js" build-counter.mjs
            "${react_package}/package.json" "${react_package}/package-lock.json"
    VERBATIM)
add_custom_target(elate_counter_bundle DEPENDS "${counter_bundle}")
add_executable(elate_counter main.cpp)
target_link_libraries(elate_counter PRIVATE elate_runtime)
add_dependencies(elate_counter elate_counter_bundle)
if(BUILD_TESTING)
    add_test(NAME elate.react.counter COMMAND elate_counter "${counter_bundle}")
endif()

if(WIN32 OR TARGET elate_native_x11)
    set(embedded_bundle "${CMAKE_CURRENT_BINARY_DIR}/counter_bundle.inc")
    add_custom_command(
        OUTPUT "${embedded_bundle}"
        COMMAND "${ELATE_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/embed-counter.mjs" "${counter_bundle}" "${embedded_bundle}"
        DEPENDS "${counter_bundle}" embed-counter.mjs
        VERBATIM)
endif()

if(WIN32)
    add_executable(elate_counter_win32 WIN32
        desktop_main.cpp win32_main.cpp ../../tests/desktop/win32_driver.cpp ../../tests/desktop/counter_backend.cpp ../../tests/desktop/counter_wnd.cpp
        "${embedded_bundle}")
    add_dependencies(elate_counter_win32 elate_counter_bundle)
    target_include_directories(elate_counter_win32 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" ../../tests/desktop)
    target_compile_definitions(elate_counter_win32 PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(MINGW AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # Zig's clang driver ignores -mwindows emitted by CMake.
        target_link_options(elate_counter_win32 PRIVATE "LINKER:--subsystem,windows")
    endif()
    target_link_libraries(elate_counter_win32 PRIVATE Elate::react_desktop user32 gdi32)
    if(BUILD_TESTING)
        add_test(NAME elate.win32.counter_backend COMMAND elate_counter_win32 --backend-self-test)
        set_tests_properties(elate.win32.counter_backend PROPERTIES TIMEOUT 20)
        add_test(NAME elate.win32.counter COMMAND elate_counter_win32 --self-test)
        set_tests_properties(elate.win32.counter PROPERTIES TIMEOUT 20)
        add_test(NAME elate.win32.counter_system COMMAND elate_counter_win32 --system --self-test)
        add_test(NAME elate.win32.counter_none COMMAND elate_counter_win32 --none --self-test)
        set_tests_properties(elate.win32.counter_system elate.win32.counter_none PROPERTIES TIMEOUT 20)
    endif()
endif()

if(TARGET elate_native_x11)
    add_executable(elate_counter_x11 desktop_main.cpp x11_main.cpp ../../tests/desktop/x11_driver.cpp ../../tests/desktop/counter_backend.cpp ../../tests/desktop/counter_wnd.cpp "${embedded_bundle}")
    add_dependencies(elate_counter_x11 elate_counter_bundle)
    target_include_directories(elate_counter_x11 PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" ../../tests/desktop)
    target_link_libraries(elate_counter_x11 PRIVATE Elate::react_desktop X11::X11)
    if(BUILD_TESTING)
        find_program(ELATE_XVFB_RUN xvfb-run)
        if(ELATE_XVFB_RUN)
            add_test(NAME elate.x11.counter_backend
                COMMAND "${ELATE_XVFB_RUN}" -a $<TARGET_FILE:elate_counter_x11> --backend-self-test)
            set_tests_properties(elate.x11.counter_backend PROPERTIES TIMEOUT 20)
            add_test(NAME elate.x11.counter
                COMMAND "${ELATE_XVFB_RUN}" -a $<TARGET_FILE:elate_counter_x11> --self-test)
            set_tests_properties(elate.x11.counter PROPERTIES TIMEOUT 20)
            add_test(NAME elate.x11.counter_system
                COMMAND "${ELATE_XVFB_RUN}" -a $<TARGET_FILE:elate_counter_x11> --system --self-test)
            add_test(NAME elate.x11.counter_none
                COMMAND "${ELATE_XVFB_RUN}" -a $<TARGET_FILE:elate_counter_x11> --none --self-test)
            set_tests_properties(elate.x11.counter_system elate.x11.counter_none PROPERTIES TIMEOUT 20)
        endif()
    endif()
endif()
