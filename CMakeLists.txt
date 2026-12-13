cmake_minimum_required(VERSION 3.10)
project(texview C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(TK_SANITIZE "Build with ASan+UBSan instrumentation" OFF)
option(TK_BUILD_TESTS "Build tests" ON)
option(TK_BUILD_EXAMPLES "Build examples" ON)
option(TK_BUILD_SHARED "Build shared texview library" ON)

# Strict C99 build
add_compile_options(-Wall -Wextra -Werror -pedantic)

if(TK_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fsanitize=address,undefined")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -fsanitize=address,undefined")
endif()

set(TKV_CORE_SOURCES src/view.c src/render.c src/damage.c)

# Core: static libtexview.a + libtexview.so
add_library(texview_static STATIC ${TKV_CORE_SOURCES})
set_target_properties(texview_static PROPERTIES OUTPUT_NAME texview)
target_include_directories(texview_static PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(texview_static PUBLIC m)
add_library(texview ALIAS texview_static)

if(TK_BUILD_SHARED)
    add_library(texview_shared SHARED ${TKV_CORE_SOURCES})
    set_target_properties(texview_shared PROPERTIES OUTPUT_NAME texview)
    target_include_directories(texview_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_link_libraries(texview_shared PUBLIC m)
endif()

# Backends: independent optional static targets
add_library(texview_png STATIC backends/texview_png.c)
target_include_directories(texview_png PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/backends)
target_link_libraries(texview_png PUBLIC texview_static)

add_library(texview_kitty STATIC backends/texview_kitty.c)
target_include_directories(texview_kitty PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/backends)
target_link_libraries(texview_kitty PUBLIC texview_static)

add_library(texview_ansi STATIC backends/texview_ansi.c)
target_include_directories(texview_ansi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/backends)
target_link_libraries(texview_ansi PUBLIC texview_static)




if(TK_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(TK_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
