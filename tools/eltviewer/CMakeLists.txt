add_executable(eltviewer main.cpp viewer.cpp)
target_link_libraries(eltviewer PRIVATE Elate::elt)

if(WIN32)
    target_compile_definitions(eltviewer PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(eltviewer PRIVATE shell32)
endif()
