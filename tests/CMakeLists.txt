file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/tmp)

set(TKV_TEST_DEFS
    TKV_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
    TKV_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/tmp")

function(tk_add_test name)
    add_executable(${name} ${name}.c ${ARGN} util.c)
    target_compile_definitions(${name} PRIVATE ${TKV_TEST_DEFS})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(${name} PRIVATE texview_static texview_png texview_kitty texview_ansi)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

tk_add_test(test_core golden_cases.c)
tk_add_test(test_kitty)
tk_add_test(test_ansi)

# Independent PNG oracle cross-validation (needs python3)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME validate_png
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/validate_png.py
                     ${CMAKE_CURRENT_BINARY_DIR}/tmp)
    set_tests_properties(validate_png PROPERTIES DEPENDS test_core)
endif()
