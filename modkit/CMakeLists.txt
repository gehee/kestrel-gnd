# fpvOS ModKit's checker, built by itself: nothing of the goggles' program but the AR games' own
# code, so it needs a C++17 compiler and CMake and nothing else.
#
#   cmake -S modkit -B build/modkit -DCMAKE_BUILD_TYPE=Release && cmake --build build/modkit -j4
#   build/modkit/modkit-check modkit/examples/ten-rings
cmake_minimum_required(VERSION 3.16)
project(armod_kit CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
get_filename_component(K ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)

file(GLOB luau_srcs ${K}/third_party/luau/VM/src/*.cpp ${K}/third_party/luau/Compiler/src/*.cpp ${K}/third_party/luau/Ast/src/*.cpp
     ${K}/third_party/luau/Bytecode/src/*.cpp ${K}/third_party/luau/Common/src/*.cpp)
add_library(kit_luau STATIC ${luau_srcs})
target_include_directories(kit_luau PUBLIC ${K}/third_party/luau/VM/include ${K}/third_party/luau/Compiler/include
    PRIVATE ${K}/third_party/luau/VM/src ${K}/third_party/luau/Ast/include ${K}/third_party/luau/Bytecode/include
            ${K}/third_party/luau/Common/include ${K}/third_party/luau/Compiler/src)
target_compile_options(kit_luau PRIVATE -O2 -w -fno-math-errno)

# The mods that come with the goggles, built in as the goggles have them.
file(GLOB_RECURSE mod_files ${K}/mods2/*)
add_custom_command(OUTPUT ${PROJECT_BINARY_DIR}/armod_builtin.cpp
    COMMAND ${CMAKE_COMMAND} -DSRC=${K}/mods2 -DOUT=${PROJECT_BINARY_DIR}/armod_builtin.cpp -P ${K}/cmake/embed_mods.cmake
    DEPENDS ${mod_files} ${K}/cmake/embed_mods.cmake ${K}/armod/default-sounds.json)

file(GLOB ar_srcs ${K}/ar/*.cpp)
file(GLOB armod_srcs ${K}/armod/*.cpp)
file(GLOB host_srcs ${K}/modhost/host.cpp ${K}/modhost/model.cpp ${K}/modhost/touch.cpp ${K}/modhost/saved.cpp)
add_executable(modkit-check ${K}/tools/modkit_check.cpp ${ar_srcs} ${armod_srcs} ${host_srcs} ${K}/synth/synth.cpp ${K}/synth/wav.cpp ${K}/motion/trick_moves.cpp ${K}/motion/tricks.cpp ${PROJECT_BINARY_DIR}/armod_builtin.cpp)
target_include_directories(modkit-check PRIVATE ${K} ${K}/third_party ${K}/include ${PROJECT_BINARY_DIR})
target_link_libraries(modkit-check kit_luau)
# (armod/devices.hpp asks which receiver this is built for: none, so every mod is taken)
file(WRITE ${PROJECT_BINARY_DIR}/kestrel_gnd_features.h "// The mod kit's checker: no receiver.\n")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_include_directories(modkit-check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/compat)
    target_compile_options(modkit-check PRIVATE -Wno-deprecated-declarations)
endif()
# What runs a mod's script in its own process and box: one static file, built into the checker (on a Mac the
# checker's own program is that, and there is no box).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(kestrel-modhost ${K}/modhost/main.cpp ${host_srcs} ${K}/armod/vm.cpp ${K}/armod/program.cpp ${K}/armod/unzip.cpp)
    target_include_directories(kestrel-modhost PRIVATE ${K} ${K}/third_party)
    target_link_libraries(kestrel-modhost PRIVATE kit_luau pthread)
    target_link_options(kestrel-modhost PRIVATE -static -s)
    add_dependencies(modkit-check kestrel-modhost)
    set_source_files_properties(${K}/armod/mod_host.cpp PROPERTIES OBJECT_DEPENDS ${PROJECT_BINARY_DIR}/kestrel-modhost)
    target_compile_definitions(modkit-check PRIVATE MOD_HOST_ELF="$<TARGET_FILE:kestrel-modhost>")
endif()
find_package(Threads)
if(Threads_FOUND)
    target_link_libraries(modkit-check Threads::Threads)
endif()
