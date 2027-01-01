# AR's parts, for every build that has AR: the VRX Pro's (CMakeLists.txt) and the DJI Goggles 3's (cmake/goggles.cmake).
# Lists of sources, the script engine, the built-in mods and the program that runs a mod's script; each build makes its own
# libraries of them.
set(KESTREL_SYNTH_SRC synth/synth.cpp synth/wav.cpp)
# Rendered off the picture's thread, but while somebody waits to fly.
set_source_files_properties(${KESTREL_SYNTH_SRC} PROPERTIES COMPILE_OPTIONS -O3)
set(KESTREL_AR_SRC ar/pose.cpp ar/pose_ekf.cpp ar/flow.cpp ar/patch.cpp ar/ground.cpp ar/vio.cpp ar/marker.cpp ar/tag.cpp ar/course.cpp ar/library.cpp ar/race.cpp ar/draw.cpp ar/stage.cpp ar/wave.cpp ar/scene.cpp ar/area.cpp ar/games.cpp ar/playground.cpp ar/bando.cpp ar/air_race.cpp ar/snake.cpp ar/sky_rock.cpp ar/sky_rock_art.cpp ar/sky_rock_3d.cpp ar/lowpoly.cpp ar/lockdown.cpp ar/lockdown_art.cpp ar/canyon.cpp ar/canyon_art.cpp ar/canyon_3d.cpp ar/coin_files.cpp ar/places.cpp ar/ceiling.cpp ar/minimap.cpp ar/ghost_lines.cpp ar/session.cpp
    ar/fc_gyro.cpp ar/calib.cpp ar/status.cpp ar/quad_check.cpp ar/signal_map.cpp ar/home.cpp)
# Loops over whole pictures, many times a second while flying.
set_source_files_properties(ar/flow.cpp ar/patch.cpp ar/ground.cpp ar/vio.cpp PROPERTIES COMPILE_OPTIONS -O3)
# AR mods (armod/): a game as a folder or a zip - what it is (mod.json) and its rules in a script
# (main.luau) - read, checked and run in a box. The script engine is Luau (third_party/luau),
# built with its own flags and always optimised: it runs while flying.
file(GLOB _luau_srcs CONFIGURE_DEPENDS third_party/luau/VM/src/*.cpp third_party/luau/Compiler/src/*.cpp
     third_party/luau/Ast/src/*.cpp third_party/luau/Bytecode/src/*.cpp third_party/luau/Common/src/*.cpp)
add_library(kg_luau STATIC ${_luau_srcs})
target_include_directories(kg_luau PUBLIC third_party/luau/VM/include third_party/luau/Compiler/include
    PRIVATE third_party/luau/VM/src third_party/luau/Ast/include third_party/luau/Bytecode/include
            third_party/luau/Common/include third_party/luau/Compiler/src)
target_compile_options(kg_luau PRIVATE -O2 -w -fno-math-errno)
# The mods that come with the goggles, their files built into the program: mods2/, or what KESTREL_MODS says.
set(KESTREL_MODS mods2 CACHE STRING "The folder of the mods that are built in")
file(GLOB_RECURSE _mod_files CONFIGURE_DEPENDS ${KESTREL_MODS}/*)
add_custom_command(OUTPUT ${PROJECT_BINARY_DIR}/armod_builtin.cpp
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}/${KESTREL_MODS} -DOUT=${PROJECT_BINARY_DIR}/armod_builtin.cpp -P ${CMAKE_SOURCE_DIR}/cmake/embed_mods.cmake
    DEPENDS ${_mod_files} cmake/embed_mods.cmake armod/default-sounds.json
    COMMENT "AR mods built in")
set(KESTREL_ARMOD_SRC armod/unzip.cpp armod/package.cpp armod/content.cpp armod/recipe.cpp armod/vm.cpp armod/script_game.cpp armod/library.cpp armod/sha256.cpp armod/program.cpp armod/saves.cpp armod/mod_host.cpp armod/scene.cpp armod/shader.cpp ${PROJECT_BINARY_DIR}/armod_builtin.cpp)
# What runs a mod's script ("api": "2.0") in a process and a box of its own (modhost/): one static file, built into
# this program (the library given: armod's) and started from memory.
function(kestrel_mod_host armod)
    if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Linux|Android)$")
        return()
    endif()
    if(KESTREL_MODHOST)   # (built before, as the target kestrel-modhost of a build of its own)
        set_source_files_properties(armod/mod_host.cpp PROPERTIES OBJECT_DEPENDS ${KESTREL_MODHOST})
        target_compile_definitions(${armod} PRIVATE MOD_HOST_ELF="${KESTREL_MODHOST}")
        return()
    endif()
    if(CMAKE_SYSTEM_NAME STREQUAL "Android")
        # Android's own allocator takes 9 GB of addresses as it starts, which the box (armod/program.cpp) does not give.
        message(FATAL_ERROR "KESTREL_MODHOST: the static file kestrel-modhost, built by a compiler for Linux on ${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    add_executable(kestrel-modhost modhost/main.cpp modhost/host.cpp modhost/model.cpp modhost/touch.cpp modhost/saved.cpp armod/vm.cpp armod/program.cpp armod/unzip.cpp)
    target_include_directories(kestrel-modhost PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party)
    target_compile_options(kestrel-modhost PRIVATE -O2)
    target_link_libraries(kestrel-modhost PRIVATE kg_luau)
    target_link_libraries(kestrel-modhost PRIVATE pthread)   # (armod/program has the goggles' side in it too)
    target_link_options(kestrel-modhost PRIVATE -static -s)
    add_dependencies(${armod} kestrel-modhost)
    set_source_files_properties(armod/mod_host.cpp PROPERTIES OBJECT_DEPENDS ${PROJECT_BINARY_DIR}/kestrel-modhost)
    target_compile_definitions(${armod} PRIVATE MOD_HOST_ELF="${PROJECT_BINARY_DIR}/kestrel-modhost")
endfunction()
