# kestrel-gnd on the DJI Goggles 3 (KESTREL_HAL=goggles3): one static library,
# libkestrel_goggles.a, with the C interface app/goggles.h, for the TinkerGlass
# mod fpvOS_tinkerglass. Its UI is the AR9311 receivers' (ui/, ui_lvgl/, app/
# ascent_controls, app/ascent_stats); the mod has the radio (Open8030), the
# decoder, the screen and the buttons, and stays the only part that knows the
# goggles. fpvOS's scripts/tinkerglass-mod.sh builds both.
option(KESTREL_TESTS "Build unit tests" OFF)
if(KESTREL_TESTS)
    enable_testing()
endif()
include_directories("${PROJECT_SOURCE_DIR}" "${PROJECT_BINARY_DIR}")
add_library(kg_base STATIC utils/Queue.cpp utils/Msg.cpp base/settings.cpp base/shell.cpp base/frame_log.cpp
    base/scheduling_helper.cpp base/prof.cpp base/sd_log.cpp base/ltrace.cpp base/restart.cpp base/frame_mode.cpp
    base/fc_answers.cpp)
target_link_libraries(kg_base PUBLIC m)
add_library(kg_region STATIC region/zones.cpp region/zones_data.cpp region/fpv_rules.cpp region/height_limits.cpp)
target_link_libraries(kg_region PUBLIC kg_base)
add_library(kg_motion STATIC motion/imu_stream.cpp motion/imu_reader.cpp motion/tricks.cpp motion/trick_moves.cpp)
target_link_libraries(kg_motion PUBLIC kg_base)
add_library(kg_msp STATIC msp/msp_osd.cpp msp/msp_telem.cpp)
target_link_libraries(kg_msp PUBLIC kg_motion)
# AR (the VRX Pro's, hud/osd_ar.cpp): its engine and the mods that come with fpvOS, drawn by the processor
# (render/soft_mesh) as the goggles' chip has no graphics for us. Off until the pilot turns it on.
include(cmake/ar.cmake)
add_library(kg_synth STATIC ${KESTREL_SYNTH_SRC})
target_link_libraries(kg_synth PUBLIC kg_base)
add_library(kg_ar STATIC ${KESTREL_AR_SRC})
target_link_libraries(kg_ar PUBLIC kg_motion)
add_library(kg_armod STATIC ${KESTREL_ARMOD_SRC})
target_link_libraries(kg_armod PUBLIC kg_ar kg_synth kg_luau)
kestrel_mod_host(kg_armod)
set_source_files_properties(render/soft_mesh.cpp PROPERTIES COMPILE_OPTIONS -O3)
include(ui/sources.cmake)
list(APPEND KESTREL_UI_SRC "${PROJECT_SOURCE_DIR}/ui/ar_launcher.cpp")
add_compile_definitions(KESTREL_AR=1)
kestrel_ui_library()
kestrel_ui_tests()
add_subdirectory(ui_lvgl)
add_library(kg_goggles STATIC app/goggles_ui.cpp app/goggles_ar.cpp app/ascent_controls.cpp app/ascent_stats.cpp hud/analog_rows.cpp
    hud/ar_choice.cpp hud/ar_panel.cpp hud/ar_follow.cpp hud/ar_cover.cpp hud/ar_game_options.cpp hud/ar_maps.cpp hud/ar_files.cpp render/soft_mesh.cpp
    radio/model.cpp radio/streams.cpp radio/air_imu.cpp radio/ar8030_sky.cpp)
target_link_libraries(kg_goggles PUBLIC kg_lvgl_view kg_msp kg_region kg_version kg_armod)

# The one archive the mod links: every part's objects.
set(_parts kg_goggles kg_lvgl_view kg_lvgl_core lvgl kg_ui kg_armod kg_luau kg_ar kg_synth kg_msp kg_motion kg_region kg_base kg_version)
set(_goggles_objects "")
foreach(_part IN LISTS _parts)
    list(APPEND _goggles_objects "$<TARGET_OBJECTS:${_part}>")
endforeach()
add_library(kestrel_goggles STATIC ${_goggles_objects})
set_target_properties(kestrel_goggles PROPERTIES LINKER_LANGUAGE CXX)
add_dependencies(kestrel_goggles ${_parts})

add_executable(goggles-ui-sim tools/test/goggles_ui_sim.cpp)
target_link_libraries(goggles-ui-sim PRIVATE kg_goggles)
add_executable(goggles-ar-sim tools/test/goggles_ar_sim.cpp)
target_link_libraries(goggles-ar-sim PRIVATE kg_goggles)
add_executable(goggles-ui-bench tools/test/goggles_ui_bench.cpp)
target_link_libraries(goggles-ui-bench PRIVATE kg_goggles)
if(KESTREL_TESTS AND TARGET kestrel-ui-profiles)
    # The assets as the mod carries them: packed, all in one directory.
    add_test(NAME goggles_assets COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/goggles_assets.py"
        "${PROJECT_BINARY_DIR}/ui-assets" "${PROJECT_BINARY_DIR}/goggles-assets")
    set_tests_properties(goggles_assets PROPERTIES FIXTURES_SETUP goggles_assets)
    add_test(NAME goggles_ui COMMAND goggles-ui-sim "${PROJECT_BINARY_DIR}/goggles-assets" "${PROJECT_BINARY_DIR}/goggles-shots")
    add_test(NAME goggles_ar COMMAND goggles-ar-sim "${PROJECT_BINARY_DIR}/goggles-assets" "${PROJECT_BINARY_DIR}/goggles-ar-shots")
    set_tests_properties(goggles_ui goggles_ar PROPERTIES FIXTURES_REQUIRED goggles_assets)
endif()
