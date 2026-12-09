add_executable(eltviewer main.cpp viewer.cpp file_dialog.cpp jsx_builder.cpp)
target_link_libraries(eltviewer PRIVATE Elate::elt ${CMAKE_DL_LIBS})
set(ELATE_VIEWER_STAGE_COMPILER "" CACHE PATH "Optional prebuilt JSX compiler pack to stage next to eltviewer")
if(ELATE_VIEWER_STAGE_COMPILER)
    if(NOT EXISTS "${ELATE_VIEWER_STAGE_COMPILER}/renderer/react_adapter.js")
        message(FATAL_ERROR "ELATE_VIEWER_STAGE_COMPILER must point to a built JSX compiler pack")
    endif()
    add_custom_target(eltviewer_compiler_pack ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_directory "${ELATE_VIEWER_STAGE_COMPILER}"
                "$<TARGET_FILE_DIR:eltviewer>/jsx-compiler"
        DEPENDS eltviewer VERBATIM)
endif()

if(WIN32)
    target_compile_definitions(eltviewer PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(eltviewer PRIVATE shell32 comdlg32)
endif()

# End-user and source-only CMake builds need neither Node nor npm nor network access.
# With the pinned JS development tools installed, recompile component edits automatically.
set(tool_ui "${CMAKE_CURRENT_SOURCE_DIR}/ui")
set(react_ui "${PROJECT_SOURCE_DIR}/packages/react")
find_program(ELATE_VIEWER_NODE node)
if(ELATE_VIEWER_NODE AND EXISTS "${react_ui}/node_modules/esbuild/package.json")
    set(color_js "${CMAKE_CURRENT_BINARY_DIR}/color-tool.js")
    add_custom_command(OUTPUT "${color_js}"
        COMMAND "${ELATE_VIEWER_NODE}" "${tool_ui}/build.mjs" "${color_js}"
        DEPENDS "${tool_ui}/build.mjs" "${tool_ui}/color-tool.jsx" "${react_ui}/components/color-picker.jsx"
                "${react_ui}/components/picker-color.js" "${react_ui}/components/picker-symbols.js"
                "${react_ui}/components/color-picker.css" "${react_ui}/inspect_source.js" "${react_ui}/inspector_styles.js" "${react_ui}/style_sheet.js" "${react_ui}/react_adapter.js"
                "${react_ui}/package-lock.json"
        VERBATIM)
else()
    set(color_js "${tool_ui}/color-tool.js")
endif()
set(color_inc "${CMAKE_CURRENT_BINARY_DIR}/color_tool.inc")
add_custom_command(OUTPUT "${color_inc}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${color_js}" "-DOUTPUT=${color_inc}" -P "${tool_ui}/embed.cmake"
    DEPENDS "${color_js}" "${tool_ui}/embed.cmake" VERBATIM)
target_sources(eltviewer PRIVATE "${color_inc}")
target_include_directories(eltviewer PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
file(GLOB chrome_sources CONFIGURE_DEPENDS "${tool_ui}/*.jsx" "${tool_ui}/*-symbols.js" "${tool_ui}/titlebar-layout.js")
if(ELATE_VIEWER_NODE AND EXISTS "${react_ui}/node_modules/esbuild/package.json")
    set(chrome_js "${CMAKE_CURRENT_BINARY_DIR}/workbench.js")
    add_custom_command(OUTPUT "${chrome_js}"
        COMMAND "${ELATE_VIEWER_NODE}" "${tool_ui}/build.mjs" "${chrome_js}" chrome
        DEPENDS ${chrome_sources} "${tool_ui}/build.mjs" "${react_ui}/react_adapter.js"
                "${react_ui}/inspect_source.js" "${react_ui}/inspector_styles.js" "${react_ui}/style_sheet.js" "${react_ui}/package-lock.json"
        VERBATIM)
else()
    set(chrome_js "${tool_ui}/workbench.js")
endif()
set(chrome_inc "${CMAKE_CURRENT_BINARY_DIR}/workbench.inc")
add_custom_command(OUTPUT "${chrome_inc}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${chrome_js}" "-DOUTPUT=${chrome_inc}"
            "-DSYMBOL=workbench_parts" -P "${tool_ui}/embed.cmake"
    DEPENDS "${chrome_js}" "${tool_ui}/embed.cmake" VERBATIM)
target_sources(eltviewer PRIVATE "${chrome_inc}")
