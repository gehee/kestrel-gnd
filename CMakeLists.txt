cmake_minimum_required(VERSION 3.13.0)

project(kestrel-gnd VERSION 1.0)
# The version as people read it, pre-release suffix included. project() only
# takes numbers, so the label is kept beside it and is what the binary reports.
# A release build (fpvOS's release.sh) passes its own, so the menu always
# shows the release it came from.
set(KESTREL_GND_VERSION_LABEL "2026.10.beta2" CACHE STRING "Version shown in the menu and logs")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Software HUD tools can be tested without the receiver's graphics/media SDKs.
option(KESTREL_LVGL_TOOLS_ONLY "Build only the LVGL frontend tools and tests" OFF)
if(KESTREL_LVGL_TOOLS_ONLY)
    option(KESTREL_TESTS "Build unit tests" OFF)
    if(KESTREL_TESTS)
        enable_testing()
    endif()
    include(ui/sources.cmake)
    kestrel_ui_library()
    kestrel_ui_tests()
    add_subdirectory(ui_lvgl)
    return()
endif()

add_compile_options("-Wno-address-of-packed-member")
include(cmake/features.cmake)
set(TARGET kestrel-gnd)

configure_file(kestrel_gnd_config.h.in kestrel_gnd_config.h)
configure_file(kestrel_gnd_features.h.in kestrel_gnd_features.h)

if(USE_RKMPP)
    message(STATUS "Building with rkmpp")
    add_definitions(-DUSE_RKMPP)
endif()

include(cmake/version.cmake)

# The AR9311 has a native V4L2/DRM pipeline and the software LVGL frontend.
# Select its sources before discovering GLES/FFmpeg/Rockchip dependencies.
if(KESTREL_HAL STREQUAL "ar9311")
    include(cmake/ascent.cmake)
    return()
endif()

# The system libraries, each linked by the parts that call it.
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED libavcodec libavformat libavutil libswscale)
pkg_check_modules(GFX REQUIRED gbm egl glesv2)
pkg_check_modules(DRM REQUIRED libdrm)
pkg_check_modules(CAIRO REQUIRED cairo)
set(_pkgs FFMPEG GFX DRM CAIRO)
set(_va_libs "")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "i.86|x86_64|amd64")
    pkg_check_modules(VAAPI REQUIRED libva libva-drm)
    add_definitions(-DUSE_VAAPI)
    list(APPEND _pkgs VAAPI)
    set(_va_libs ${VAAPI_LIBRARIES})
endif()
foreach(_pkg IN LISTS _pkgs)
    include_directories(${${_pkg}_INCLUDE_DIRS})
    link_directories(${${_pkg}_LIBRARY_DIRS})
    add_compile_options(${${_pkg}_CFLAGS_OTHER})
endforeach()

# Includes are from the source root ("radio/model.hpp"), and the generated
# headers (kestrel_gnd_features.h, kestrel_gnd_config.h) from the build's.
include_directories(. ${PROJECT_BINARY_DIR})

if(USE_RKMPP)
    # ${CMAKE_SYSROOT}/usr/include holds rockchip/ subdir with rk_mpi.h etc.
    include_directories(${CMAKE_SYSROOT}/usr/include)
endif()

# AR8030 baseband client (libar8030_client.so from the VRX firmware).
# Not shipped by any SDK package - it is imported from the device, so look for
# it in the sysroot and let -DAR8030_LIB=... override.
if(NOT AR8030_LIB)
    find_library(AR8030_LIB NAMES ar8030_client
                 PATHS ${CMAKE_SYSROOT}/usr/lib ${CMAKE_SYSROOT}/lib)
endif()
if(AR8030_LIB)
    message(STATUS "AR8030 client library: ${AR8030_LIB}")
    set(_ar8030_libs ${AR8030_LIB} dl)
else()
    message(WARNING "libar8030_client.so not found - --link=ar8030 will not work")
    set(_ar8030_libs "")
endif()

# Rockchip RGA (librga.so.2 from the goggle's stock firmware, installed by
# fpvOS's fpvos-vendor-libs; its headers are in include/rga). The screen
# recorder composites with it; without it, screen recording uses writeback.
set(_rk_libs "")
if(USE_RKMPP)
    set(_rk_libs rockchip_mpp)
    if(NOT RGA_LIB)
        find_library(RGA_LIB NAMES rga librga.so.2
                     PATHS ${CMAKE_SYSROOT}/usr/lib ${CMAKE_SYSROOT}/lib)
    endif()
endif()
if(USE_RKMPP AND RGA_LIB)
    message(STATUS "RGA library: ${RGA_LIB}")
    list(APPEND _rk_libs ${RGA_LIB})
else()
    message(STATUS "librga not found - screen recording falls back to writeback")
endif()

# kestrel_module(<part> FOLDERS <folder>... [DEPS <part>...] [SOURCES <file>...]
#                [LIBS <system library>...])
#
# One part of kestrel-gnd: the library kg_<part> of its SOURCES (an interface
# library when it has none), linked to the parts it is built on and to the
# system libraries it calls. Its line goes into KESTREL_LAYERS: the `layers`
# test fails on an include from a part that is not below it, and on parts
# built on each other in a circle (tools/check_layers.cmake).
set(KESTREL_LAYERS "")
function(kestrel_module name)
    cmake_parse_arguments(M "" "" "FOLDERS;DEPS;SOURCES;LIBS" ${ARGN})
    string(REPLACE ";" " " _folders "${M_FOLDERS}")
    string(REPLACE ";" " " _deps "${M_DEPS}")
    set(KESTREL_LAYERS ${KESTREL_LAYERS} "${name}: ${_folders} | ${_deps}" PARENT_SCOPE)
    set(_libs "")
    foreach(_d IN LISTS M_DEPS)
        list(APPEND _libs kg_${_d})
    endforeach()
    if(M_SOURCES)
        add_library(kg_${name} STATIC ${M_SOURCES})
        target_link_libraries(kg_${name} PUBLIC ${_libs} ${M_LIBS})
    else()
        add_library(kg_${name} INTERFACE)
        target_link_libraries(kg_${name} INTERFACE ${_libs} ${M_LIBS})
    endif()
endfunction()

# The parts, from the bottom up.
kestrel_module(third_party FOLDERS third_party include
    SOURCES third_party/qrcodegen.c)
kestrel_module(utils FOLDERS utils DEPS third_party
    SOURCES utils/Queue.cpp utils/Msg.cpp)
kestrel_module(base FOLDERS base DEPS utils
    SOURCES base/scheduling_helper.cpp base/prof.cpp base/sd_log.cpp base/frame_log.cpp
            base/ltrace.cpp base/video_pool.cpp base/restart.cpp base/settings.cpp base/shell.cpp
            base/frame_mode.cpp base/fc_answers.cpp
    LIBS pthread m)
set(_hal_srcs hal/ffmpeg/vdec_ffmpeg.cpp hal/frame_length.cpp hal/plane_rules.cpp hal/wifi_ap.cpp hal/grey_scaler.cpp
              hal/rockchip/vop2_frame_length.cpp)
if(USE_RKMPP)
    list(APPEND _hal_srcs hal/rockchip/vdec_rk.cpp hal/rockchip/mpp_encoder.cpp
                          hal/rockchip/rga_compositor.cpp hal/rockchip/rga_strips.cpp)
endif()
kestrel_module(hal FOLDERS hal DEPS base
    SOURCES ${_hal_srcs}
    LIBS ${FFMPEG_LIBRARIES} ${DRM_LIBRARIES} ${_va_libs} ${_rk_libs})
if(USE_RKMPP AND RGA_LIB)
    target_compile_definitions(kg_hal PRIVATE USE_RGA)
endif()
kestrel_module(bsp FOLDERS bsp DEPS base
    SOURCES bsp/board.cpp ${KESTREL_BOARD_SRC})
# The parts of the system as the rest sees them (interfaces, no code).
kestrel_module(system FOLDERS system DEPS base)
kestrel_module(region FOLDERS region DEPS base
    SOURCES region/zones.cpp region/zones_data.cpp region/fpv_rules.cpp region/height_limits.cpp)
kestrel_module(render FOLDERS render DEPS base
    SOURCES render/gl_context.cpp render/canvas_gles.cpp render/gles_2d.cpp render/scene3d_gles.cpp render/text_cache.cpp
    LIBS ${GFX_LIBRARIES} ${CAIRO_LIBRARIES})
# radio/bb_sdk_shim.cpp is not here: it overrides a function inside
# libar8030_client.so, nothing of ours calls it, and a library would leave it
# out - it is built into each program that runs the radio (below).
kestrel_module(radio FOLDERS radio DEPS hal region system
    SOURCES radio/ar8030_link.cpp radio/ar8030_link_bb.cpp radio/ar8030_link_bind.cpp radio/ar8030_link_air.cpp
            radio/ar8030_link_rf.cpp radio/ar8030_link_stats.cpp radio/ar8030_link_video.cpp radio/bb_watchdog.cpp radio/ar8030_sky.cpp radio/model.cpp
            radio/air_imu.cpp radio/streams.cpp radio/video_out.cpp radio/strip_video.cpp
    LIBS ${_ar8030_libs})
kestrel_module(motion FOLDERS motion DEPS system
    SOURCES motion/imu_stream.cpp motion/imu_reader.cpp motion/tricks.cpp motion/trick_moves.cpp)
# What a game's sounds are made from and made into (no device here): recipes, .wav files.
kestrel_module(synth FOLDERS synth DEPS base
    SOURCES synth/synth.cpp synth/wav.cpp)
# Rendered off the picture's thread, but while somebody waits to fly.
set_source_files_properties(synth/synth.cpp synth/wav.cpp PROPERTIES COMPILE_OPTIONS -O3)
# The AR gates: race gates anchored to GPS, drawn into the picture (no drawing here: a
# scene of lines and labels).
kestrel_module(ar FOLDERS ar DEPS motion
    SOURCES ar/pose.cpp ar/pose_ekf.cpp ar/flow.cpp ar/patch.cpp ar/ground.cpp ar/vio.cpp ar/marker.cpp ar/tag.cpp ar/course.cpp ar/library.cpp ar/race.cpp ar/draw.cpp ar/stage.cpp ar/wave.cpp ar/scene.cpp ar/area.cpp ar/games.cpp ar/playground.cpp ar/bando.cpp ar/air_race.cpp ar/snake.cpp ar/sky_rock.cpp ar/sky_rock_art.cpp ar/sky_rock_3d.cpp ar/lowpoly.cpp ar/lockdown.cpp ar/lockdown_art.cpp ar/canyon.cpp ar/canyon_art.cpp ar/canyon_3d.cpp ar/coin_files.cpp ar/places.cpp ar/ceiling.cpp ar/minimap.cpp ar/ghost_lines.cpp ar/session.cpp
            ar/fc_gyro.cpp ar/calib.cpp ar/status.cpp ar/signal_map.cpp ar/home.cpp)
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
# The mods that come with the goggles, their files built into the program: mods2/, or what KESTREL_MODS says. The tests
# are of the same games as they were written for the older way too (mods/): those are played there as long as that code is.
if(KESTREL_TESTS)
    set(KESTREL_MODS mods CACHE STRING "The folder of the mods that are built in")
else()
    set(KESTREL_MODS mods2 CACHE STRING "The folder of the mods that are built in")
endif()
file(GLOB_RECURSE _mod_files CONFIGURE_DEPENDS ${KESTREL_MODS}/*)
add_custom_command(OUTPUT ${PROJECT_BINARY_DIR}/armod_builtin.cpp
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}/${KESTREL_MODS} -DOUT=${PROJECT_BINARY_DIR}/armod_builtin.cpp -P ${CMAKE_SOURCE_DIR}/cmake/embed_mods.cmake
    DEPENDS ${_mod_files} cmake/embed_mods.cmake armod/default-sounds.json
    COMMENT "AR mods built in")
kestrel_module(armod FOLDERS armod DEPS ar synth
    SOURCES armod/unzip.cpp armod/package.cpp armod/content.cpp armod/recipe.cpp armod/vm.cpp armod/script_game.cpp armod/kinds.cpp armod/kind_snake.cpp armod/kind_coins.cpp
            armod/kind_playground.cpp armod/kind_race.cpp armod/kind_lockdown.cpp armod/kind_building.cpp armod/kind_island.cpp armod/kind_canyon.cpp armod/library.cpp armod/sha256.cpp armod/program.cpp armod/saves.cpp armod/mod_host.cpp armod/scene.cpp armod/shader.cpp ${PROJECT_BINARY_DIR}/armod_builtin.cpp
    LIBS kg_luau)
# What runs a mod's script ("api": "2.0") in a process and a box of its own (modhost/): one static file, built into
# this program and started from memory.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(kestrel-modhost modhost/main.cpp modhost/host.cpp modhost/model.cpp modhost/touch.cpp modhost/saved.cpp armod/vm.cpp armod/program.cpp armod/unzip.cpp)
    target_include_directories(kestrel-modhost PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/third_party)
    target_compile_options(kestrel-modhost PRIVATE -O2)
    target_link_libraries(kestrel-modhost PRIVATE kg_luau pthread)   # (pthread: armod/program has the goggles' side in it too)
    target_link_options(kestrel-modhost PRIVATE -static -s)
    add_dependencies(kg_armod kestrel-modhost)
    set_source_files_properties(armod/mod_host.cpp PROPERTIES OBJECT_DEPENDS ${PROJECT_BINARY_DIR}/kestrel-modhost)
    target_compile_definitions(kg_armod PRIVATE MOD_HOST_ELF="${PROJECT_BINARY_DIR}/kestrel-modhost")
endif()
# Loops over whole pictures, many times a second while flying.
set_source_files_properties(ar/flow.cpp ar/patch.cpp ar/ground.cpp ar/vio.cpp hud/ar_vision.cpp PROPERTIES COMPILE_OPTIONS -O3)
kestrel_module(msp FOLDERS msp DEPS motion
    SOURCES msp/betaflight_glyphs.cpp msp/msp_osd.cpp msp/msp_telem.cpp
    LIBS ${CAIRO_LIBRARIES})
kestrel_module(display FOLDERS display DEPS hal
    SOURCES display/kms/drm.c display/screen_id.c display/screen_tap.cpp display/renderer.cpp
            display/display_lock.cpp display/drm.cpp
    LIBS ${DRM_LIBRARIES} ${FFMPEG_LIBRARIES})
# The analog receiver: AnalogAscention's engine (third_party/analogascention,
# its demodulator built as its own Makefile builds it) on the radio's client.
set(_aa_srcs third_party/analogascention/aa_engine.c third_party/analogascention/ardsp.c
             third_party/analogascention/dma_tl.c third_party/analogascention/dma_tl4.c
             third_party/analogascention/aa_latdbg.c third_party/analogascention/aa_rxlog.c
             third_party/analogascention/aa_fast.c third_party/analogascention/aa_fusion.c)
# (AA_FAST: the fast decoder in, and AA_FUSION: the two-antenna pair stream's
# radio side (RADIO > Antennas FUSION), as AnalogAscention builds them. The
# pair stream runs only when the receiver asks for it, AA_FUSION_LOADED=1.)
set(_aa_flags "-O3 -ffast-math -w -DAA_FAST -DAA_FUSION")
# The lean decoder (aaf.c) as AnalogAscention builds it: its reference
# arithmetic models the CPU's half-precision floats exactly, so no -ffast-math.
set(_aaf_flags "-O3 -w")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    string(APPEND _aa_flags " -mcpu=cortex-a55")
    string(APPEND _aaf_flags " -mcpu=cortex-a55")
endif()
set_source_files_properties(${_aa_srcs} PROPERTIES COMPILE_FLAGS "${_aa_flags}")
set_source_files_properties(third_party/analogascention/aaf.c PROPERTIES COMPILE_FLAGS "${_aaf_flags}")
list(APPEND _aa_srcs third_party/analogascention/aaf.c)
kestrel_module(analog FOLDERS analog DEPS hal system
    SOURCES analog/analog_system.cpp analog/receiver.cpp analog/i420_fields.cpp analog/picture_i420.cpp ${_aa_srcs}
    LIBS ${_ar8030_libs} pthread m)
# The box's backends, each picked here: a file per box (KESTREL_BOARD), and
# what the boxes with KMS and GLES share.
kestrel_module(platform FOLDERS platform DEPS hal bsp render display system
    SOURCES platform/caps.cpp platform/kms_gles.cpp platform/gles_hud_layer.cpp platform/supply.cpp platform/temperature.cpp platform/pwm_beeper.cpp platform/box_beeper.cpp ${KESTREL_PLATFORM_SRC}
            ${KESTREL_PANEL_SRC} platform/rc_buttons.cpp
    LIBS ${GFX_LIBRARIES} ${DRM_LIBRARIES} ${CAIRO_LIBRARIES})
kestrel_module(dvr FOLDERS dvr DEPS platform system
    SOURCES dvr/camera_track.cpp dvr/rec_tracks.cpp dvr/h264_cfr.cpp dvr/hevc_repair.cpp dvr/dvr.cpp dvr/dvr_sink.cpp dvr/writer.cpp dvr/mp4.cpp
            dvr/dvr_library.cpp dvr/dvr_recover.cpp dvr/screenshot.cpp dvr/audio_encoder.cpp dvr/picture_sound.cpp)
# The recordings' audio track (DVR > Audio Record): its encoder is Opus,
# libopus (Buildroot's package opus), as on the AR9311 receivers
# (cmake/ascent.cmake). Without it the row is not offered and recordings have
# no audio track.
find_library(OPUS_LIB NAMES opus)
find_path(OPUS_INCLUDE_DIR opus/opus.h)
if(OPUS_LIB AND OPUS_INCLUDE_DIR)
    message(STATUS "libopus: ${OPUS_LIB} (DVR audio track on)")
    target_compile_definitions(kg_dvr PRIVATE KESTREL_HAVE_OPUS)
    target_include_directories(kg_dvr PRIVATE "${OPUS_INCLUDE_DIR}")
    target_link_libraries(kg_dvr PUBLIC "${OPUS_LIB}" m)
else()
    message(STATUS "libopus not found - no DVR > Audio Record, recordings are video-only")
endif()
# Sound over HDMI, through the kernel's sound interface - no sound library: the one
# owner of the device with the AR games' sounds mixed into it, and the air unit's
# microphone live (DISPLAY > HDMI Sound).
kestrel_module(sound FOLDERS sound DEPS synth dvr system
    SOURCES sound/pcm_out.cpp sound/voices.cpp sound/output.cpp sound/screen_sound.cpp sound/game_sound.cpp sound/live_sound.cpp)
set_source_files_properties(sound/voices.cpp sound/output.cpp PROPERTIES COMPILE_OPTIONS -O3)
# The UI's model (ui/): the menu, the HUD's data and what it looks like,
# engine-independent - no GPU, no toolkit. Two engines draw it, each on its
# own GPU path and neither built on the other: the VRX Pro's (hud/, through
# render::Canvas, GLES behind it in render/) and the AR9311s' on LVGL
# (ui_lvgl/, built by cmake/ascent.cmake; listed here so this build's layers
# test keeps it off the VRX Pro's engine).
include(ui/sources.cmake)
# AR's strip and panel, this build's alone: the AR9311s' and the LVGL tools'
# (kestrel_ui_library) are made without KESTREL_AR and have none of it.
list(APPEND KESTREL_UI_SRC "${PROJECT_SOURCE_DIR}/ui/ar_launcher.cpp")
add_compile_definitions(KESTREL_AR=1)
kestrel_module(ui FOLDERS ui DEPS system region motion
    SOURCES ${KESTREL_UI_SRC})
target_compile_options(kg_ui PRIVATE -Wall -Wextra -Wpedantic)
# What every receiver's screen menus say alike (Refresh Sync, Calibrate
# Screen), made from what its display reports: headers only.
kestrel_module(screen FOLDERS screen DEPS display ui)
kestrel_module(hud FOLDERS hud icons DEPS ui screen bsp render msp ar armod display platform dvr sound region system
    SOURCES hud/gallery.cpp hud/osd_gallery.cpp hud/osd_screen.cpp
            hud/osd_images.cpp hud/osd_frame.cpp hud/osd_video.cpp hud/osd_radio.cpp hud/osd_menu_rows.cpp hud/osd_calibrate.cpp hud/osd_best.cpp hud/osd_prompt.cpp hud/osd_keys.cpp hud/osd_ui.cpp
            hud/hud_idle.cpp hud/hud_analog.cpp hud/hud_strip.cpp hud/hud_arena.cpp hud/hud_betaflight.cpp hud/hud_tricks.cpp hud/hud_trick_library.cpp hud/osd_ar_launcher.cpp
            hud/osd_channel.cpp hud/osd_analog.cpp hud/osd.cpp hud/hud_canopy.cpp hud/hud_lock.cpp
            hud/hud_menu.cpp hud/vec_icons.cpp hud/bg_video.cpp hud/link_view.cpp hud/analog_rows.cpp hud/osd_ar.cpp hud/osd_ar_menu.cpp hud/ar_vision.cpp hud/ar_files.cpp hud/ar_sim.cpp hud/osd_ar_sim.cpp hud/ar_settings.cpp hud/ar_covers.cpp hud/ar_courses_page.cpp hud/ar_maps.cpp hud/ar_maps_page.cpp hud/ar_mods_page.cpp hud/ar_game_options.cpp hud/wifi_page.cpp
    LIBS kg_version ${GFX_LIBRARIES} ${CAIRO_LIBRARIES} ${DRM_LIBRARIES} ${FFMPEG_LIBRARIES})
kestrel_module(ui_lvgl FOLDERS ui_lvgl DEPS ui)
include(cmake/overlay.cmake)   # the recording's HUD overlay track, both engines
# Every receiver's web server: the DVR recordings over HTTP, for the fpvOS
# Companion (httpd/server.hpp); the AR9311s' build (cmake/ascent.cmake) uses
# it as it is.
kestrel_module(httpd FOLDERS httpd DEPS dvr
    SOURCES httpd/server.cpp)
# The VRX Pro's own on it: the page and its live view.
kestrel_module(web FOLDERS web DEPS hud httpd
    SOURCES web/webstream.cpp)
# app/ holds both mains: main.cpp on the VRX Pro's engine (through web),
# ascent_main.cpp on the AR9311s' LVGL one.
kestrel_module(app FOLDERS app DEPS web radio ui_lvgl analog)
kestrel_module(splash FOLDERS splash DEPS display)

# kestrel-gnd: main and the wiring, on every part.
add_executable(${TARGET} app/main.cpp app/shader_trial.cpp app/options.cpp app/signals.cpp app/input.cpp app/wiring.cpp
                         radio/bb_sdk_shim.cpp)
target_link_libraries(${TARGET} kg_app kg_version ${GFX_LIBRARIES} ${_ar8030_libs})
if(AR8030_LIB)
    # radio/bb_sdk_shim.cpp overrides get_bb_ioctl_cmdiptlen() inside
    # libar8030_client.so. That only works if the executable exports its
    # dynamic symbols, so this flag is load-bearing, not a debug convenience.
    set_target_properties(${TARGET} PROPERTIES ENABLE_EXPORTS ON)
    target_link_options(${TARGET} PRIVATE -rdynamic)
endif()

# kestrel-splash — tiny standalone DRM/cairo boot splash (no GL/MPP).
# Links only libdrm + cairo.
add_executable(kestrel-splash splash/splash.c display/screen_id.c)
target_link_libraries(kestrel-splash ${DRM_LIBRARIES} ${CAIRO_LIBRARIES} m)

# kestrel-gpio-joystick — GPIO/ADC joystick → uinput mapper for OSD menu
# navigation (libc only; previously built ad hoc outside the build system).
add_executable(kestrel-gpio-joystick bsp/gpio_joystick.c)

if(CMAKE_BUILD_TYPE MATCHES "Debug")
  set(
    CMAKE_C_FLAGS
    "${CMAKE_C_FLAGS} -g -fsanitize=undefined -fsanitize=address"
  )
  target_link_options(${TARGET}
    BEFORE PUBLIC -fsanitize=undefined PUBLIC -fsanitize=address
  )
endif()

# set(
#     CMAKE_C_FLAGS
#     "${CMAKE_C_FLAGS} -O3 -ffast-math -ftree-vectorize"
#   )

# Kept commented for years because kestrel was always deployed by copying the
# binary onto the goggle by hand. Buildroot installs packages with `make
# install`, so without this the package builds and installs nothing - the image
# comes out with no kestrel-gnd at all, and the build still exits 0.
include(GNUInstallDirs)
install(TARGETS ${TARGET} kestrel-splash
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Unit tests: cmake -DKESTREL_TESTS=ON, then ctest. Each test is one program
# that exits non-zero on a failure, so a cross build's binaries also run on
# the unit as they are.
option(KESTREL_TESTS "Build the unit tests (run them with ctest)" OFF)
if(KESTREL_TESTS)
    enable_testing()
    kestrel_ui_tests()
    # Each part includes only from the parts it is built on (KESTREL_LAYERS).
    string(REPLACE ";" "\n" _layers "${KESTREL_LAYERS}")
    file(WRITE ${PROJECT_BINARY_DIR}/layers.txt "${_layers}\n")
    add_test(NAME layers COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
             -DLAYERS=${PROJECT_BINARY_DIR}/layers.txt -DNM=${CMAKE_NM} -DLIBDIR=${PROJECT_BINARY_DIR}
             -P ${CMAKE_SOURCE_DIR}/tools/check_layers.cmake)
    # Each key of the settings file declared once (tools/check_settings.cmake).
    add_test(NAME settings_keys COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR}
             -P ${CMAKE_SOURCE_DIR}/tools/check_settings.cmake)
    # The radio's video path on a recorded stream, with a fake decoder (not a
    # ctest: it takes the stream as its argument) - see the source. A host
    # check: the PC's HAL.
    if(NOT KESTREL_HAL STREQUAL "rockchip")
        add_executable(video_replay_check tools/test/video_replay_check.cpp radio/bb_sdk_shim.cpp)
        target_link_libraries(video_replay_check kg_radio kg_dvr)
        if(AR8030_LIB)
            set_target_properties(video_replay_check PROPERTIES ENABLE_EXPORTS ON)
        endif()
    endif()
    # The HUD's screens drawn on this machine's GPU, to compare before and
    # after a change to how they are drawn (not a ctest: see the source).
    if(NOT KESTREL_HAL STREQUAL "rockchip")
        add_executable(hud_shot tools/test/hud_shot.cpp)
        target_link_libraries(hud_shot kg_hud kg_radio)   # the camera's modes (radio/ar8030_sky)
    endif()
    # kestrel_test(<name> <part>... [SOURCES <file>...]): tools/test/<name>.cpp,
    # linked to the parts it tests.
    function(kestrel_test name)
        cmake_parse_arguments(T "" "" "SOURCES" ${ARGN})
        add_executable(${name} tools/test/${name}.cpp ${T_SOURCES})
        foreach(_part IN LISTS T_UNPARSED_ARGUMENTS)
            target_link_libraries(${name} kg_${_part})
        endforeach()
        target_link_libraries(${name} pthread)
        add_test(NAME ${name} COMMAND ${name})
    endfunction()
    # Both boxes' facts, whichever this build is for.
    kestrel_test(bsp_test base SOURCES bsp/board.cpp bsp/vrx_pro.cpp bsp/pc.cpp)
    # Every box's supply and beeper, and the reader and beeper they share.
    kestrel_test(board_feedback_test base SOURCES bsp/vrx_pro.cpp bsp/pc.cpp bsp/ascent.cpp bsp/p1_goggle.cpp
                 platform/supply.cpp platform/temperature.cpp platform/pwm_beeper.cpp platform/box_beeper.cpp)
    kestrel_test(hal_test hal)
    kestrel_test(edid_retry_test)   # display/edid_retry.hpp: header only
    kestrel_test(canvas_test render)
    kestrel_test(ar_models_test ar render)   # models drawn by the chip (base/scene3d): the lens, what covers what
    kestrel_test(annexb_test)   # start codes found 16 bytes at a time, as one at a time
    kestrel_test(platform_test platform)
    kestrel_test(rc_buttons_test)   # platform/rc_buttons.hpp's frames and levels: header only
    kestrel_test(battery_alarm_test)
    kestrel_test(air_clock_test radio)
    kestrel_test(display_lock_test)
    kestrel_test(lead_lock_test)      # display/lead_lock.hpp, lock_target.hpp: header only
    kestrel_test(std_modes_test)      # display/kms/std_modes.h: header only
    kestrel_test(edid_caps_test)      # display/kms/edid_caps.h: header only
    kestrel_test(sync_verified_test)  # display/sync_verified.hpp: header only
    kestrel_test(rows_race_test)      # display/rows_race.hpp: header only
    kestrel_test(chase_test)          # display/chase.hpp with race_next.hpp: header only
    kestrel_test(race_next_test)      # display/race_next.hpp: header only
    kestrel_test(refresh_pace_test)   # hud/refresh_pace.hpp: header only
    kestrel_test(fence_wait_test)     # platform/fence_wait.hpp: header only
    kestrel_test(calibration_test ui)  # display/calibration.hpp; the panel: screen/calibration_panel.hpp, ui/prompt.hpp
    kestrel_test(refresh_sync_menu_test)  # screen/refresh_sync_menu.hpp: header only
    kestrel_test(best_settings_test ui)  # screen/best_settings.hpp, best_flow.hpp, best_store.hpp; ui/best_card.hpp
    kestrel_test(ascent_board_test)     # bsp/ascent_board.hpp: header only
    kestrel_test(gallery_stats_test ui)
    kestrel_test(link_view_test hud)
    # The DVR recordings over HTTP: the HUD sidecar, CORS for the fpvOS Companion.
    kestrel_test(web_dvr_test httpd)
    # A picture of the screen for the Companion: the pixels, the one picture's states.
    kestrel_test(screenshot_test dvr)
    # The analog receiver: its menu rows, its channel plan, its side of the
    # box (a stand-in system: no radio, /sys or /proc) and the kept mode.
    kestrel_test(analog_rows_test hud)
    kestrel_test(analog_channels_test)
    kestrel_test(picture_seen_test)   # analog/picture_seen.hpp, ui/video_reveal.hpp: header only
    kestrel_test(analog_trace_test analog)   # the fast decoder on made-up signals, and which count as a picture
    kestrel_test(analog_receiver_test analog)
    target_link_options(analog_receiver_test PRIVATE -Wl,--wrap=aa_field_chroma)   # the fields' colour, the test's
    kestrel_test(power_test)   # system/air/power.hpp: header only
    kestrel_test(uplink_power_test)   # system/gnd/uplink_power.hpp: header only
    kestrel_test(ar8030_policy_test base)   # the saved RF policy both launchers load
    kestrel_test(bus_test base)
    kestrel_test(settings_test base)
    kestrel_test(hevc_repair_test dvr)
    kestrel_test(dvr_split_test dvr base)
    kestrel_test(rec_unified_test dvr base)   # the unified recording: GPMF + JSON tracks, recovery
    kestrel_test(overlay_recording_test dvr ui base)   # the overlay track's encoder follows REC, both receivers
    kestrel_test(strips_recording_test dvr base)   # STREAM recordings from the joined strips: the screen first, no air switch
    kestrel_test(recording_number_test dvr ui)   # recordings made with no clock keep their order   # a new file when the stream's parameter sets change (fpvOS#35)
    kestrel_test(model_test radio)
    kestrel_test(mode_pick_test)
    kestrel_test(sky_modes_test radio)   # the modes an air unit lists (its info's modes=)
    kestrel_test(sky_config_test radio)  # the handshake's SET_CONFIG frames: Auto Standby, as kept per air unit
    kestrel_test(start_code_test radio)  # the split of the radio's video into NALs
    kestrel_test(audio_log_test)         # radio/audio_log.hpp: header only - an audio packet's header in the log, not its sound
    # The strip joiner with RGA and the DRM device stubbed (see the source).
    kestrel_test(strip_joiner_test SOURCES hal/rockchip/rga_strips.cpp)
    target_compile_definitions(strip_joiner_test PRIVATE USE_RGA)
    target_include_directories(strip_joiner_test PRIVATE ${DRM_INCLUDE_DIRS})
    # base/sd_log.cpp first: the order in which the old exit crash showed
    # every time (see the test's header).
    add_executable(sd_log_test base/sd_log.cpp tools/test/sd_log_test.cpp)
    target_link_libraries(sd_log_test pthread)
    add_test(NAME sd_log_test COMMAND sd_log_test)
    kestrel_test(imu_stream_test motion radio)
    kestrel_test(tricks_test motion)
    kestrel_test(msp_telem_test msp)
    kestrel_test(msp_osd_hide_test msp)
    kestrel_test(msp_osd_idle_test msp)   # set_idle: the idle screen clears the canvas
    kestrel_test(msp_osd_lq_test msp)
    kestrel_test(msp_osd_fcimu_test msp)
    kestrel_test(msp_osd_sticks_test msp)
    kestrel_test(height_limits_test region)
    kestrel_test(ar_test ar)
    kestrel_test(ar_ground_test ar)
    kestrel_test(ar_vio_test ar)
    kestrel_test(ar_together_test ar)
    kestrel_test(ar_plane_test ar)
    kestrel_test(ar_indoor_test ar)
    # Lockdown's rules, in a room and on a field, flown by a made-up pilot who stands and turns.
    kestrel_test(ar_lockdown_test ar)
    # The button as Lockdown's trigger, and what each game is heard to do.
    kestrel_test(ar_cues_test armod)
    target_compile_definitions(ar_cues_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    # A mod's sounds, each as a .wav (not a ctest: tools/mod_sounds.cpp).
    add_executable(mod_sounds tools/mod_sounds.cpp)
    target_link_libraries(mod_sounds kg_armod)
    kestrel_test(sound_test sound)       # the mixer: its voices, no clicks, an alarm first, no device
    kestrel_test(mod_sounds_test armod)  # a mod's sounds: what is taken, what is left out, and sound.play
    target_compile_definitions(mod_sounds_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    kestrel_test(ar_signal_test ar)
    kestrel_test(ar_home_test ar)
    kestrel_test(ar_games_test ar)
    kestrel_test(armod_test armod)       # AR mods: the zip rules, the box a script runs in, each converted game against the built-in one
    target_compile_definitions(armod_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    # Each game that was C++ and is now a mod's script, against the built-in one: a part each (armod_same_test snake).
    kestrel_test(armod_same_test armod SOURCES tools/test/armod_same_snake.cpp tools/test/armod_same_coins.cpp tools/test/armod_same_playground.cpp
                                               tools/test/armod_same_race.cpp tools/test/armod_same_lockdown.cpp tools/test/armod_same_worlds.cpp tools/test/armod_same_gates.cpp)
    target_compile_definitions(armod_same_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    # Mods written for API 1.0 against the record of how each played when 1.0 was set (tools/test/records).
    kestrel_test(armod_record_test armod)
    target_compile_definitions(armod_record_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods" ARMOD_KIT_DIR="${CMAKE_SOURCE_DIR}/modkit"
                                                         ARMOD_RECORDS_DIR="${CMAKE_SOURCE_DIR}/tools/test/records")
    # Mods whose script has a process of its own (modhost/) and brings models: what is read of a .glb, the goggles'
    # own rules for what is drawn (armod/scene), and scripts that do what they must not.
    kestrel_test(modhost_model_test armod SOURCES modhost/model.cpp modhost/touch.cpp modhost/saved.cpp)
    kestrel_test(armod_scene_test armod)
    target_include_directories(modhost_model_test PRIVATE ${CMAKE_SOURCE_DIR}/third_party)
    target_include_directories(armod_scene_test PRIVATE ${CMAKE_SOURCE_DIR}/third_party)
    target_compile_definitions(armod_scene_test PRIVATE ARMOD_KIT_DIR="${CMAKE_SOURCE_DIR}/modkit")
    kestrel_test(mod2_playground_test armod) # Freestyle Playground's stations and what they judge, at each HEIGHT
    target_compile_definitions(mod2_playground_test PRIVATE ARMOD_MODS2_DIR="${CMAKE_SOURCE_DIR}/mods2")
    kestrel_test(mod2_canyon_test armod)     # Worlds' canyon, laid out on the ground, keeps to what is known only later
    target_compile_definitions(mod2_canyon_test PRIVATE ARMOD_MODS2_DIR="${CMAKE_SOURCE_DIR}/mods2")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")   # the program that runs the scripts, taken over by a mod: what the goggles make of it
        add_executable(armod_host_hostile tools/test/fixtures/armod_host_fixture.c)
        target_compile_options(armod_host_hostile PRIVATE -std=gnu99 -O2 -Wno-unused-result)
        target_link_options(armod_host_hostile PRIVATE -static)
        add_dependencies(armod_scene_test armod_host_hostile)
        target_compile_definitions(armod_scene_test PRIVATE ARMOD_HOSTILE="$<TARGET_FILE:armod_host_hostile>")
    endif()
    kestrel_test(armod_shader_test armod)    # what may be in a mod's shader
    kestrel_test(armod_chip_test hud)   # a mod's models as the graphics chip draws them
    target_sources(armod_chip_test PRIVATE app/shader_trial.cpp)
    target_compile_definitions(armod_chip_test PRIVATE ARMOD_KIT_DIR="${CMAKE_SOURCE_DIR}/modkit")
    kestrel_test(ar_air_race_test ar)
    # AR Gates' made courses (mods2/ar-gates): by themselves, and flown in the whole session over a pilot's course.
    kestrel_test(ar_gates_levels_test armod)
    kestrel_test(ar_gates_session_test armod)
    foreach(_t IN ITEMS ar_gates_levels_test ar_gates_session_test)
        target_link_libraries(${_t} kg_luau)
        target_compile_definitions(${_t} PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods2")
        # (a level each, side by side: a minute altogether, or three)
        set_tests_properties(${_t} PROPERTIES DISABLED TRUE)
        foreach(_l IN ITEMS 1 2 3)
            add_test(NAME ${_t}_${_l} COMMAND ${_t} level ${_l})
        endforeach()
    endforeach()
    kestrel_test(ar_canyon_test ar)
    kestrel_test(ar_wave_test ar)        # how worlds come up (ar/wave)
    kestrel_test(ar_area_test ar)
    kestrel_test(ar_sim_test hud)        # a recorded flight under another game
    kestrel_test(ar_settings_test hud)   # the Companion's AR page
    kestrel_test(wifi_page_test hud)     # and its Wi-Fi page
    kestrel_test(ar_maps_test hud)           # maps for mods: declared, read, kept, sent by the Companion, and given to a game
    target_compile_definitions(ar_maps_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    kestrel_test(ar_courses_page_test hud)   # its Map Editor's courses
    kestrel_test(live_sound_test sound)  # DISPLAY > HDMI Sound: the resampler and the player's cushion
    kestrel_test(ar_mods_page_test hud)      # and its mods: put on, taken off
    kestrel_test(modkit_test hud)            # fpvOS ModKit: the kinds of mod, the older folders taken over, the page with kinds and sources
    # A mod's own program in its box (armod/program): the template game and programs that do what they must not,
    # each built here as the kit builds a mod's (one static file), and run by the test.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(_armod_progs template)
        add_executable(armod_prog_template modkit/templates/ar-game-native/src/main.c)
        foreach(_p IN ITEMS mute:1 garbage:2 hang:3 escape:4 exits:5 flood:6 nocall:7 bigline:8 nokind:9 nothing:10 crash:11 noevent:12 ahead:13)
            string(REPLACE ":" ";" _p ${_p})
            list(GET _p 0 _name)
            list(GET _p 1 _mode)
            add_executable(armod_prog_${_name} tools/test/fixtures/armod_program_fixture.c)
            target_compile_definitions(armod_prog_${_name} PRIVATE MODE=${_mode})
            list(APPEND _armod_progs ${_name})
        endforeach()
        foreach(_name IN LISTS _armod_progs)
            target_include_directories(armod_prog_${_name} PRIVATE modkit/sdk)
            target_compile_options(armod_prog_${_name} PRIVATE -std=gnu99 -O2 -Wno-unused-result -Wno-unused-function)
            target_link_options(armod_prog_${_name} PRIVATE -static)
            set_target_properties(armod_prog_${_name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/armod_progs)
        endforeach()
        kestrel_test(armod_program_test hud)
        target_compile_definitions(armod_program_test PRIVATE ARMOD_PROG_DIR="${PROJECT_BINARY_DIR}/armod_progs" ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
        foreach(_name IN LISTS _armod_progs)
            add_dependencies(armod_program_test armod_prog_${_name})
        endforeach()
    endif()
    # The mods' folders and the line to a mod's program, given what an honest card and an honest program never
    # give them (armod_box_test): its programs write their lines themselves, without the kit.
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        kestrel_test(armod_box_test armod)
        target_compile_definitions(armod_box_test PRIVATE ARMOD_PROG_DIR="${PROJECT_BINARY_DIR}/armod_progs" ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
        add_dependencies(armod_box_test armod_prog_template)
        foreach(_p IN ITEMS slowread:1 longhello:2 rawbytes:3)
            string(REPLACE ":" ";" _p ${_p})
            list(GET _p 0 _name)
            list(GET _p 1 _mode)
            add_executable(armod_prog_${_name} tools/test/fixtures/armod_box_fixture.c)
            target_compile_definitions(armod_prog_${_name} PRIVATE MODE=${_mode})
            target_compile_options(armod_prog_${_name} PRIVATE -std=gnu99 -O2)
            target_link_options(armod_prog_${_name} PRIVATE -static)
            set_target_properties(armod_prog_${_name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/armod_progs)
            add_dependencies(armod_box_test armod_prog_${_name})
        endforeach()
    endif()
    kestrel_test(ar_options_test hud)        # each game's own options: kept, carried over from the settings before them, on the Companion's page
    target_compile_definitions(ar_options_test PRIVATE ARMOD_MODS_DIR="${CMAKE_SOURCE_DIR}/mods")
    # fpvOS ModKit's checker, for whoever writes a mod: reads it as the goggles do and, an AR game, flies it (modkit/README.md).
    add_executable(modkit-check tools/modkit_check.cpp)
    target_link_libraries(modkit-check kg_armod)
    # The covers of the games that come with the goggles, drawn by the games themselves (tools/ar_covers.sh).
    add_executable(ar_cover tools/ar_cover.cpp)
    target_link_libraries(ar_cover kg_ar)
    # A world drawn from models and as before, side by side (not a ctest: see the source).
    add_executable(ar_models_shot tools/ar_models_shot.cpp)
    target_link_libraries(ar_models_shot kg_ar kg_render)
    # A recorded AR flight played on this machine (not a ctest: see the source).
    add_executable(ar_replay tools/ar_replay.cpp)
    target_link_libraries(ar_replay kg_ar)
    # The place without GPS (ar/vio) from a recorded flight and its video (not a ctest: see the source).
    add_executable(ar_vio tools/ar_vio.cpp)
    target_link_libraries(ar_vio kg_ar)
    # Either way of finding the place, with a GPS, the same way (not a ctest: see the source).
    add_executable(ar_score tools/ar_score.cpp)
    target_link_libraries(ar_score kg_ar)
    # How well what is drawn turns with the picture it goes up with, from a recording.
    add_executable(ar_ahead tools/ar_ahead.cpp)
    target_link_libraries(ar_ahead kg_ar)
    # The AR drawn onto a recorded DVR video, with a horizon and a take-off marker to show
    # how right it is (not a ctest: see the source).
    add_executable(ar_overlay tools/ar_overlay.cpp)
    target_link_libraries(ar_overlay kg_ar)
    # The gallery's simulation of a DVR video (hud/ar_sim), on this machine (not a ctest: see the source).
    add_executable(ar_sim_video tools/ar_sim_video.cpp)
    target_link_libraries(ar_sim_video kg_hud)
endif()

# Benchmarks: cmake -DKESTREL_BENCH=ON. bus_bench replays a recorded stream
# through today's video and state paths and through base/bus.hpp's, and prints
# what each costs the radio thread (see its header).
option(KESTREL_BENCH "Build the benchmarks" OFF)
# How long the AR takes on the goggles, over a video file (tools/bench/ar_replay_goggles.md): never in a release.
option(KESTREL_AR_REPLAY "Floating Island over a replayed video, along poses from a file" OFF)
if(KESTREL_AR_REPLAY)
    target_compile_definitions(kg_hud PRIVATE KESTREL_AR_REPLAY=1)
    target_compile_definitions(kg_radio PRIVATE KESTREL_AR_REPLAY=1)
endif()
if(KESTREL_BENCH)
    # A game as a mod's script against the same game built in, a picture's cost (run on the receiver).
    add_executable(armod_bench tools/bench/armod_bench.cpp)
    target_link_libraries(armod_bench kg_armod)
    # The box a mod's program runs in, tried on the receiver itself (tools/bench/armod_box_trial.cpp).
    add_executable(armod_box_trial tools/bench/armod_box_trial.cpp)
    target_link_libraries(armod_box_trial kg_armod)
    add_executable(bus_bench tools/bench/bus_bench.cpp)
    target_link_libraries(bus_bench pthread)
endif()
