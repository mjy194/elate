add_executable(eltviewer main.cpp viewer.cpp file_dialog.cpp jsx_builder.cpp)
target_link_libraries(eltviewer PRIVATE Elate::elt elate_warnings elate_sanitizers)
if(WIN32)
    target_compile_definitions(eltviewer PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(eltviewer PRIVATE shell32 comdlg32)
else()
    target_sources(eltviewer PRIVATE file_dialog_x11.cpp)
    target_link_libraries(eltviewer PRIVATE X11::X11)
endif()

set(tool_ui "${CMAKE_CURRENT_SOURCE_DIR}/ui")
file(GLOB ui_sources CONFIGURE_DEPENDS "${tool_ui}/*.jsx" "${tool_ui}/*.css"
    "${tool_ui}/*-symbols.js" "${tool_ui}/titlebar-layout.js")
function(elate_viewer_ui entry symbol output)
    set(bundle "${CMAKE_CURRENT_BINARY_DIR}/${entry}.js")
    if(NOT CMAKE_CROSSCOMPILING)
        add_custom_command(OUTPUT "${bundle}"
            COMMAND $<TARGET_FILE:elt_cli> build "${tool_ui}/${entry}.jsx" -o "${bundle}"
            DEPENDS elt_cli ${ui_sources} VERBATIM)
    elseif(ELATE_HOST_ELT)
        add_custom_command(OUTPUT "${bundle}"
            COMMAND "${ELATE_HOST_ELT}" build "${tool_ui}/${entry}.jsx" -o "${bundle}"
            DEPENDS "${ELATE_HOST_ELT}" ${ui_sources} VERBATIM)
    else()
        # Produced with the same elt build entry point, never with a cross-target executable.
        set(bundle "${tool_ui}/${entry}.js")
    endif()
    set(embedded "${CMAKE_CURRENT_BINARY_DIR}/${output}.inc")
    add_custom_command(OUTPUT "${embedded}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${bundle}" "-DOUTPUT=${embedded}"
                "-DSYMBOL=${symbol}" -P "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
        DEPENDS "${bundle}" "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake" VERBATIM)
    target_sources(eltviewer PRIVATE "${embedded}")
endfunction()

elate_viewer_ui(color-tool color_tool_parts color_tool)
elate_viewer_ui(workbench workbench_parts workbench)
target_include_directories(eltviewer SYSTEM PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
