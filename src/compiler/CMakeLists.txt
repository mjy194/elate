set(vendor "${PROJECT_SOURCE_DIR}/3rdparty")
set(react "${PROJECT_SOURCE_DIR}/packages/react")
set(runtime "${vendor}/react-runtime")
# Both dependencies remain implementation objects of libelt; no extra installable libraries.
add_library(elate_compiler_parser OBJECT
    "${vendor}/tree-sitter/src/lib.c"
    "${vendor}/tree-sitter-javascript/parser.c"
    "${vendor}/tree-sitter-javascript/scanner.c")
target_include_directories(elate_compiler_parser SYSTEM PRIVATE
    "${vendor}/tree-sitter/src"
    "${vendor}/tree-sitter/include" "${vendor}/tree-sitter-javascript")
set_target_properties(elate_compiler_parser PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_compile_definitions(elate_compiler_parser PRIVATE TREE_SITTER_HIDE_SYMBOLS)
if(UNIX)
    target_compile_definitions(elate_compiler_parser PRIVATE _DEFAULT_SOURCE)
endif()
if(MSVC)
    target_compile_definitions(elate_compiler_parser PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

set(asset_dir "${CMAKE_CURRENT_BINARY_DIR}")
set(embed "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake")
function(elate_compiler_asset name input)
    set(output "${asset_dir}/asset_${name}.inc")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${input}" "-DOUTPUT=${output}" "-DSYMBOL=asset_${name}" -P "${embed}"
        DEPENDS "${input}" "${embed}" VERBATIM)
    set(compiler_assets ${compiler_assets} "${output}" PARENT_SCOPE)
endfunction()
elate_compiler_asset(react "${runtime}/react.js")
elate_compiler_asset(jsx_runtime "${runtime}/jsx-runtime.js")
elate_compiler_asset(reconciler "${runtime}/react-reconciler.js")
elate_compiler_asset(constants "${runtime}/reconciler-constants.js")
elate_compiler_asset(scheduler "${runtime}/scheduler.js")
elate_compiler_asset(react_license "${runtime}/react.LICENSE")
elate_compiler_asset(reconciler_license "${runtime}/react-reconciler.LICENSE")
elate_compiler_asset(scheduler_license "${runtime}/scheduler.LICENSE")
elate_compiler_asset(adapter "${react}/react_adapter.js")
elate_compiler_asset(inspect_runtime "${react}/inspect_jsx_runtime.js")
elate_compiler_asset(inspect_source "${react}/inspect_source.js")
elate_compiler_asset(inspector_styles "${react}/inspector_styles.js")
elate_compiler_asset(style_sheet "${react}/style_sheet.js")
elate_compiler_asset(color_picker "${react}/components/color-picker.jsx")
elate_compiler_asset(color_css "${react}/components/color-picker.css")
elate_compiler_asset(picker_color "${react}/components/picker-color.js")
elate_compiler_asset(picker_symbols "${react}/components/picker-symbols.js")
add_custom_target(elate_compiler_assets DEPENDS ${compiler_assets})

target_sources(elt PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/jsx.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bundle.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/link.cpp"
    $<TARGET_OBJECTS:elate_compiler_parser>)
target_include_directories(elt PRIVATE "${asset_dir}")
target_include_directories(elt SYSTEM PRIVATE "${vendor}/tree-sitter/include")
add_dependencies(elt elate_compiler_assets)
