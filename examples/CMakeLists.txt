add_executable(gradient gradient.c)
target_link_libraries(gradient PRIVATE texview_static texview_png texview_kitty texview_ansi)
set_target_properties(gradient PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
