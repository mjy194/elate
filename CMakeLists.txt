cmake_minimum_required(VERSION 3.18.6)
project(Elate VERSION 0.1.0 LANGUAGES C CXX)

option(BUILD_SHARED_LIBS "Build libelt as a shared library" OFF)
option(ELATE_BUILD_VIEWER "Build the native React Elements inspector" ON)
option(ELATE_ENABLE_REACT "Build the QuickJS host (default: enabled for eltviewer)" "${ELATE_BUILD_VIEWER}")
set(elate_default_compiler OFF)
if(ELATE_ENABLE_REACT OR ELATE_BUILD_VIEWER)
    set(elate_default_compiler ON)
endif()
option(ELATE_BUILD_COMPILER "Build the JSX/JS bundler compiler and elt CLI" "${elate_default_compiler}")
option(BUILD_TESTING "Build and register Elate tests" OFF)
option(ELATE_REQUIRE_ALL_TESTS "Fail CMake configuration when any test dependency is missing" OFF)
option(ELATE_STRICT_NAMING "Fail the C++ build on clang-tidy naming violations" OFF)
option(ELATE_WARNINGS_AS_ERRORS "Treat compiler warnings as errors in Elate targets" OFF)
option(ELATE_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
set(ELATE_HOST_ELT "" CACHE FILEPATH "Native elt CLI for generating assets when cross-compiling")

if(ELATE_REQUIRE_ALL_TESTS AND NOT BUILD_TESTING)
    message(FATAL_ERROR
        "ELATE_REQUIRE_ALL_TESTS=ON requires BUILD_TESTING=ON")
endif()

if(ELATE_BUILD_VIEWER AND NOT ELATE_BUILD_COMPILER)
    message(FATAL_ERROR
        "ELATE_BUILD_VIEWER=ON requires ELATE_BUILD_COMPILER=ON (eltviewer uses the in-tree JSX compiler and elt CLI)")
endif()

# Viewer source strings are UTF-8 regardless of the Windows user's code page.
if(MSVC)
    add_compile_options(/utf-8)
endif()

add_library(elate_warnings INTERFACE)
if(MSVC)
    target_compile_options(elate_warnings INTERFACE /W4)
    if(ELATE_WARNINGS_AS_ERRORS)
        target_compile_options(elate_warnings INTERFACE /WX)
    endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(elate_warnings INTERFACE -Wall -Wextra)
    if(ELATE_WARNINGS_AS_ERRORS)
        target_compile_options(elate_warnings INTERFACE -Werror)
    endif()
endif()

add_library(elate_sanitizers INTERFACE)
if(ELATE_ENABLE_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" OR NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR
            "ELATE_ENABLE_SANITIZERS=ON is only supported with GCC or Clang "
            "(detected C compiler: ${CMAKE_C_COMPILER_ID}, C++ compiler: ${CMAKE_CXX_COMPILER_ID})")
    endif()
    target_compile_options(elate_sanitizers INTERFACE
        -fsanitize=address,undefined
        -fno-sanitize-recover=all
        -fno-omit-frame-pointer)
    target_link_options(elate_sanitizers INTERFACE
        -fsanitize=address,undefined)
endif()

if(ELATE_STRICT_NAMING)
    find_program(ELATE_CLANG_TIDY NAMES clang-tidy REQUIRED)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/.clang-tidy")
    execute_process(
        COMMAND "${ELATE_CLANG_TIDY}" --verify-config
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        RESULT_VARIABLE elate_clang_tidy_config_result
        OUTPUT_VARIABLE elate_clang_tidy_config_stdout
        ERROR_VARIABLE elate_clang_tidy_config_stderr
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT elate_clang_tidy_config_result EQUAL 0 OR NOT elate_clang_tidy_config_stderr STREQUAL "")
        message(FATAL_ERROR
            "ELATE_STRICT_NAMING=ON requires a valid .clang-tidy config for ${ELATE_CLANG_TIDY}, "
            "but `--verify-config` failed (exit ${elate_clang_tidy_config_result}):\n"
            "${elate_clang_tidy_config_stderr}\n${elate_clang_tidy_config_stdout}")
    endif()
    set(CMAKE_CXX_CLANG_TIDY
        "${ELATE_CLANG_TIDY};--warnings-as-errors=readability-identifier-naming")
endif()

# Keep the DLL and in-tree executables together without copying the DLL.
if(WIN32 AND BUILD_SHARED_LIBS AND NOT DEFINED CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin")
endif()

add_library(elt
    src/core/type_registry.cpp
    src/core/uitree.cpp
    src/core/event/scope.cpp
    src/core/event/queue.cpp
    src/gfx/gradient.cpp
    src/gfx/display_list.cpp
    src/gfx/outline.cpp
    src/ui/ctrl/btn.cpp
    src/ui/ctrl/gradient_field.cpp
    src/ui/ctrl/slider.cpp
    src/ui/ctrl/factory.cpp
    src/ui/layout/column.cpp
    src/ui/layout/tiles.cpp
    src/ui/layout/ctrl_scene.cpp
    src/ui/layout/input_router.cpp
    src/ui/style/paint_style.cpp
    src/ui/style/css_parser.cpp
    src/ui/style/css_value.cpp
    src/ui/style/stylesheet.cpp
    src/ui/style/style_engine.cpp
    src/runtime/uiloop.cpp)
add_library(Elate::elt ALIAS elt)
target_compile_features(elt PUBLIC cxx_std_20)
target_include_directories(elt
    PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime")
set_target_properties(elt PROPERTIES CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)
target_link_libraries(elt PUBLIC Threads::Threads PRIVATE elate_warnings elate_sanitizers)

set(elate_has_desktop OFF)
set(elate_has_x11 OFF)
if(WIN32)
    set(elate_has_desktop ON)
    target_sources(elt PRIVATE
        src/runtime/win32/native_wnd.cpp
        src/runtime/win32/uiloop.cpp
        src/runtime/win32/wnd_backend.cpp
        src/render/win32/gdi.cpp)
    target_compile_definitions(elt PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(BUILD_TESTING)
        target_compile_definitions(elt PRIVATE ELATE_ENABLE_WIN32_TEST_DPI_HOOK)
    endif()
    target_link_libraries(elt PRIVATE user32 gdi32 msimg32 dwmapi)
    if(MSVC)
        target_link_options(elt INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:/STACK:8388608>")
    elseif(MINGW)
        target_link_options(elt INTERFACE "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-Wl,--stack,8388608>")
    endif()
    if(BUILD_SHARED_LIBS)
        set_target_properties(elt PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(ELATE_ENABLE_X11 "Build the optional X11 window and drawing backends" ON)
    if(ELATE_ENABLE_X11)
        find_package(X11 QUIET)
        set(elate_x11_xcb_targets)
        if(X11_FOUND)
            if(TARGET X11::X11_xcb AND TARGET X11::xcb)
                set(elate_x11_xcb_targets X11::X11_xcb X11::xcb)
            else()
                find_package(PkgConfig QUIET)
                if(PkgConfig_FOUND)
                    pkg_check_modules(ELATE_X11_XCB QUIET IMPORTED_TARGET x11-xcb xcb)
                    if(TARGET PkgConfig::ELATE_X11_XCB)
                        set(elate_x11_xcb_targets PkgConfig::ELATE_X11_XCB)
                    endif()
                endif()
            endif()
        endif()
        if(X11_FOUND AND elate_x11_xcb_targets)
            set(elate_has_desktop ON)
            set(elate_has_x11 ON)
            target_sources(elt PRIVATE
                src/runtime/x11/native_wnd.cpp
                src/runtime/x11/uiloop.cpp
                src/runtime/x11/wnd_backend.cpp
                src/render/x11/painter.cpp)
            target_link_libraries(elt PRIVATE X11::X11 ${elate_x11_xcb_targets})

            option(ELATE_ENABLE_XFT "Enable optional Xft font rendering on X11 when libXft is installed" ON)
            if(ELATE_ENABLE_XFT)
                find_package(PkgConfig QUIET)
                if(PkgConfig_FOUND)
                    pkg_check_modules(ELATE_XFT QUIET IMPORTED_TARGET xft xrender)
                endif()
                if(TARGET PkgConfig::ELATE_XFT)
                    set_source_files_properties(src/render/x11/painter.cpp PROPERTIES
                        COMPILE_DEFINITIONS ELATE_HAS_XFT=1)
                    target_link_libraries(elt PRIVATE PkgConfig::ELATE_XFT)
                else()
                    message(STATUS "Xft development files not found; X11 text falls back to core font 'fixed'")
                endif()
            endif()
        else()
            if(ELATE_REQUIRE_ALL_TESTS)
                message(FATAL_ERROR
                    "X11/XCB development files not found (required when ELATE_REQUIRE_ALL_TESTS=ON and ELATE_ENABLE_X11=ON; install libx11-dev and libx11-xcb-dev)")
            else()
                message(WARNING "X11/XCB development files not found; skipping Linux desktop targets")
            endif()
        endif()
    endif()
endif()

if(elate_has_desktop)
    target_sources(elt PRIVATE src/runtime/desktop.cpp src/runtime/embedded_wnd.cpp src/runtime/wnd_scene.cpp)
endif()

if(ELATE_ENABLE_REACT OR ELATE_BUILD_COMPILER)
    add_subdirectory(3rdparty/quickjs)
    target_sources(elt PRIVATE src/runtime/js/engine.cpp)
    target_link_libraries(elt PRIVATE elate_quickjs)
endif()

if(ELATE_BUILD_COMPILER)
    add_subdirectory(src/compiler)
    add_subdirectory(tools/elt)
endif()

if(ELATE_ENABLE_REACT)
    target_sources(elt PRIVATE
        src/runtime/js/api_bridge.cpp
        src/runtime/react_host.cpp
        src/runtime/react_panel.cpp
        src/runtime/react_view.cpp)
    if(elate_has_desktop)
        target_sources(elt PRIVATE src/runtime/react_desktop.cpp)
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
if(ELATE_BUILD_VIEWER)
    if(ELATE_ENABLE_REACT AND elate_has_desktop)
        add_subdirectory(tools/eltviewer)
    elseif(ELATE_REQUIRE_ALL_TESTS)
        message(FATAL_ERROR
            "eltviewer requires ELATE_ENABLE_REACT=ON and a Win32 or X11 desktop backend (required when ELATE_REQUIRE_ALL_TESTS=ON)")
    else()
        message(WARNING "eltviewer requires the React host and a Win32 or X11 desktop backend; skipping it")
    endif()
endif()
