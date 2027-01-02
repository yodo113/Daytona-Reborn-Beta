cmake_minimum_required(VERSION 3.20)
project(daytona_recomp LANGUAGES C CXX)
if(IOS)
    enable_language(OBJCXX)
endif()

# Mobile frontends use the same runtime/app code as desktop. Android needs
# SDL's shared JNI library; iOS uses the static library in an app bundle.
set(M2_MOBILE OFF)
if(ANDROID OR IOS)
    set(M2_MOBILE ON)
endif()
set(M2_GEN_ROOT "${CMAKE_BINARY_DIR}/gen" CACHE PATH
    "Directory containing recompiled daytona93/daytona93_tgp/daytona93_snd sources")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # /bigobj: the generated game code has many labels per object file
    add_compile_options(/W4 /fp:strict /bigobj /utf-8)
else()
    # No -ffast-math, ever (rules.md): exact rounding is the point. No FP
    # contraction either: a fused multiply-add (ARM64 always has one) rounds
    # once where the TGP's code rounds twice.
    add_compile_options(-Wall -Wextra -fno-fast-math -ffp-contract=off)
endif()

# Berkeley SoftFloat 3e (scripts/fetch_softfloat.sh): the extF80 reference
# model for i960 FP. 8086-SSE specialisation, FAST_INT64 build.
set(SOFTFLOAT_DIR ${CMAKE_SOURCE_DIR}/extern/softfloat)
include(cmake/softfloat_sources.cmake)
add_library(softfloat STATIC ${SOFTFLOAT_SOURCES})
# SoftFloat's GCC platform header needs __int128, __builtin_clz and GNU inline
# rules, which MSVC rejects (and clang-cl's are not GCC's). Those compilers get
# our portable one (cmake/softfloat-portable): same results, plain functions.
# M2_SOFTFLOAT_PORTABLE forces it anywhere, to test that path off Windows.
option(M2_SOFTFLOAT_PORTABLE "Build SoftFloat without GCC extensions" OFF)
# Ray tracing (sun shadows, light shafts; Direct3D 12): still in the works,
# so off unless asked for. Off, the launcher has no such option and the
# M2_DXR_* variables do nothing.
option(M2_RAY_TRACING "Build the experimental ray-traced lighting" ${WIN32})
option(M2_RTX_DYNAMIC_VIBRANCE "Build the NVIDIA NGX Dynamic Vibrance integration" OFF)
if(M2_RTX_DYNAMIC_VIBRANCE)
    if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT MSVC)
        message(FATAL_ERROR "RTX Dynamic Vibrance requires a 64-bit Windows MSVC-compatible toolchain.")
    endif()
    set(DAYTONA_NGX_INCLUDE_DIR "" CACHE PATH "NGX SDK include directory")
    set(DAYTONA_NGX_LIBRARY "" CACHE FILEPATH "NGX SDK import or static library")
    set(DAYTONA_NGX_PROJECT_ID "" CACHE STRING "NVIDIA NGX project ID for this build")
    if(NOT EXISTS "${DAYTONA_NGX_INCLUDE_DIR}/nvsdk_ngx_defs_deepdvc.h"
       OR NOT EXISTS "${DAYTONA_NGX_LIBRARY}" OR NOT DAYTONA_NGX_PROJECT_ID)
        message(FATAL_ERROR "Set DAYTONA_NGX_INCLUDE_DIR, DAYTONA_NGX_LIBRARY and DAYTONA_NGX_PROJECT_ID to build with NGX.")
    endif()
endif()
if(MSVC OR M2_SOFTFLOAT_PORTABLE)
    set(SOFTFLOAT_PLATFORM ${CMAKE_SOURCE_DIR}/cmake/softfloat-portable)
    set(SOFTFLOAT_INLINE)
else()
    set(SOFTFLOAT_PLATFORM ${SOFTFLOAT_DIR}/build/Linux-x86_64-GCC)
    set(SOFTFLOAT_INLINE INLINE_LEVEL=5)
endif()
target_include_directories(softfloat
    PUBLIC ${SOFTFLOAT_DIR}/source/include
    PRIVATE ${SOFTFLOAT_PLATFORM} ${SOFTFLOAT_DIR}/source/8086-SSE)
target_compile_definitions(softfloat PRIVATE
    SOFTFLOAT_ROUND_ODD ${SOFTFLOAT_INLINE} SOFTFLOAT_FAST_DIV32TO16 SOFTFLOAT_FAST_DIV64TO32)
# FAST_INT64 selects the by-value extF80 API and LITTLEENDIAN the field order of
# extFloat80_t in the public headers, so users must see both (a mismatch silently
# swaps signExp and signif across the call boundary). Little-endian hosts only.
# Rounding mode and flags are globals in SoftFloat: make them per thread.
# C++ users get __thread, not thread_local: on macOS an extern thread_local is
# reached through a C++ wrapper function the C definitions never emit. MSVC and
# clang-cl (Windows TLS has no such wrapper) use __declspec(thread) in C, which
# both accept where MSVC's C may not take _Thread_local, and thread_local in C++.
if(MSVC)
    set(SOFTFLOAT_TLS_C "__declspec(thread)")
    set(SOFTFLOAT_TLS_CXX thread_local)
else()
    set(SOFTFLOAT_TLS_C _Thread_local)
    set(SOFTFLOAT_TLS_CXX __thread)
endif()
target_compile_definitions(softfloat PUBLIC SOFTFLOAT_FAST_INT64 LITTLEENDIAN=1
    $<$<COMPILE_LANGUAGE:C>:THREAD_LOCAL=${SOFTFLOAT_TLS_C}>
    $<$<COMPILE_LANGUAGE:CXX>:THREAD_LOCAL=${SOFTFLOAT_TLS_CXX}>)
set_target_properties(softfloat PROPERTIES C_STANDARD 11)
if(NOT MSVC)
    target_compile_options(softfloat PRIVATE -w) # upstream code, not ours
endif()

add_library(i960 STATIC
    src/i960/isa.cpp
    src/i960/decode.cpp
    src/i960/reach.cpp
    src/i960/fp.cpp
)
target_include_directories(i960 PUBLIC src)
target_link_libraries(i960 PUBLIC softfloat)

add_library(trace STATIC src/trace/trace.cpp)
target_include_directories(trace PUBLIC src)

# Runtime the recompiled game runs on: i960 context and services (call/ret,
# interrupts, memory; MAME's semantics, transplanted, BSD-3), replay bus and
# lockstep. No instruction interpreter.
# The ROM set the game is recompiled from: daytona93 (Daytona USA Deluxe '93,
# the default) or daytona (Revision A, 1994). One set per build directory:
# its generated code, seeds and saves are its own.
set(M2_ROMSET daytona93 CACHE STRING "MAME ROM set to recompile: daytona93 or daytona")
set_property(CACHE M2_ROMSET PROPERTY STRINGS daytona93 daytona)
if(NOT M2_ROMSET MATCHES "^(daytona93|daytona)$")
    message(FATAL_ERROR "M2_ROMSET must be daytona93 or daytona, not ${M2_ROMSET}")
endif()

add_library(runtime STATIC
    src/runtime/cpu.cpp
    src/runtime/tgp.cpp
    src/runtime/m2_tgp_board.cpp
    src/runtime/geo.cpp
    src/runtime/raster.cpp
    src/runtime/video.cpp
    src/runtime/m2_board.cpp
    src/runtime/game_loop.cpp
    src/runtime/zip.cpp
    src/runtime/rom_import.cpp
    src/runtime/archive.cpp
    src/runtime/m2_replay_bus.cpp
    src/runtime/lockstep.cpp
    src/runtime/snd_cpu.cpp
    src/runtime/multipcm.cpp
    src/runtime/sound_board.cpp
    src/runtime/native_sample_mixer.cpp
    src/runtime/native_sound_sequencer.cpp
    src/runtime/native_sound_engine.cpp
    src/runtime/enhance.cpp
    src/runtime/comm_board.cpp
    src/runtime/net_cabinet.cpp
)
target_include_directories(runtime PUBLIC src)
target_compile_definitions(runtime PUBLIC M2_ROMSET="${M2_ROMSET}")
# 7z ROM sets: the 7-Zip LZMA SDK's decoder (public-domain files only),
# fetched by scripts/setup.py into extern/lzma.
set(LZMA_DIR ${CMAKE_SOURCE_DIR}/extern/lzma/C)
if(EXISTS ${LZMA_DIR}/7zArcIn.c)
    add_library(lzma7z STATIC
        ${LZMA_DIR}/7zArcIn.c ${LZMA_DIR}/7zDec.c ${LZMA_DIR}/7zBuf.c ${LZMA_DIR}/7zCrc.c ${LZMA_DIR}/7zCrcOpt.c
        ${LZMA_DIR}/7zStream.c ${LZMA_DIR}/7zAlloc.c ${LZMA_DIR}/Alloc.c ${LZMA_DIR}/LzmaDec.c ${LZMA_DIR}/Lzma2Dec.c
        ${LZMA_DIR}/Bra.c ${LZMA_DIR}/Bra86.c ${LZMA_DIR}/BraIA64.c ${LZMA_DIR}/Bcj2.c ${LZMA_DIR}/Delta.c
        ${LZMA_DIR}/CpuArch.c ${LZMA_DIR}/Ppmd7.c ${LZMA_DIR}/Ppmd7Dec.c)
    target_include_directories(lzma7z SYSTEM PUBLIC ${LZMA_DIR})
    target_compile_definitions(lzma7z PRIVATE Z7_PPMD_SUPPORT) # 7z's PPMd method too, not only LZMA/LZMA2
    if(NOT MSVC)
        target_compile_options(lzma7z PRIVATE -w)
    endif()
    target_link_libraries(runtime PUBLIC lzma7z)
    target_compile_definitions(runtime PRIVATE M2_HAVE_7Z)
else()
    message(STATUS "extern/lzma not found: 7z ROM sets unsupported (run scripts/setup.py)")
endif()
target_link_libraries(runtime PUBLIC trace i960)

# YM3438 (the sound board's FM chip): ymfm, BSD-3, fetched by
# scripts/setup.py into extern/ymfm.
set(YMFM_DIR ${CMAKE_SOURCE_DIR}/extern/ymfm/src)
if(NOT EXISTS ${YMFM_DIR}/ymfm_opn.cpp)
    message(FATAL_ERROR "extern/ymfm not found: run scripts/setup.py")
endif()
add_library(ymfm STATIC ${YMFM_DIR}/ymfm_opn.cpp ${YMFM_DIR}/ymfm_adpcm.cpp ${YMFM_DIR}/ymfm_ssg.cpp)
target_include_directories(ymfm SYSTEM PUBLIC ${YMFM_DIR})
if(NOT MSVC)
    target_compile_options(ymfm PRIVATE -w)
endif()
target_link_libraries(runtime PUBLIC ymfm)

# Reference interpreter (MAME's i960 executor, transplanted, BSD-3). Test
# oracle only: m2replay links it; the game never does.
add_library(refcore STATIC src/refcore/i960_ref.cpp)
target_link_libraries(refcore PUBLIC runtime)
if(NOT MSVC)
    # Upstream MAME code: keep its own warnings out of ours.
    set_source_files_properties(src/runtime/cpu.cpp src/refcore/i960_ref.cpp src/runtime/geo.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-parameter;-Wno-sign-compare;-Wno-unused-but-set-variable;-Wno-attributes")
endif()

add_executable(m2replay tools/m2replay/main.cpp)
target_link_libraries(m2replay PRIVATE refcore)

# The recompiler (ours; committed) and, when it has been run, its output.
add_executable(m2recomp tools/m2recomp/main.cpp)
target_link_libraries(m2recomp PRIVATE i960)

# The sound CPU (68000) decoder and static recompiler.
add_library(m68k STATIC src/m68k/decode.cpp src/m68k/reach.cpp)
target_include_directories(m68k PUBLIC src)
add_executable(m2sndrecomp tools/m2sndrecomp/main.cpp)
target_link_libraries(m2sndrecomp PRIVATE m68k)

# The windowed app: SDL3 (window, input, SDL_GPU: Vulkan, Direct3D 12, Metal),
# fetched by scripts/setup.py into extern/sdl3, Dear ImGui for the launcher,
# and the app's own code. Built whenever SDL is there, ROM set or not, so CI
# compiles all of it; the daytona executable itself also needs the generated
# game code (below).
if(EXISTS ${CMAKE_SOURCE_DIR}/extern/sdl3/CMakeLists.txt)
    if(ANDROID)
        # SDLActivity loads libSDL3.so before the game's libmain.so.
        set(M2_SDL_TARGET SDL3::SDL3-shared)
        set(SDL_SHARED ON CACHE BOOL "" FORCE)
        set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    else()
        set(M2_SDL_TARGET SDL3::SDL3-static)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
    endif()
    if(NOT TARGET ${M2_SDL_TARGET})
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
        set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
        # SDL builds with its own flags, not ours: MSVC's /fp:strict (our FP
        # rule, for our code) rejects SDL's float constant tables (C2099).
        get_directory_property(M2_COMPILE_OPTIONS COMPILE_OPTIONS)
        set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
        add_subdirectory(${CMAKE_SOURCE_DIR}/extern/sdl3 ${CMAKE_BINARY_DIR}/sdl3 EXCLUDE_FROM_ALL SYSTEM)
        # Visual Studio can write the absolute SDL include in the local ANSI
        # code page. clang-cl reads it as UTF-8 and rejects accented paths.
        if(WIN32 AND CMAKE_GENERATOR MATCHES "^Visual Studio" AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
           AND CMAKE_SOURCE_DIR MATCHES "[^ -~]" AND TARGET SDL3-static)
            set_property(TARGET SDL3-static PROPERTY DISABLE_PRECOMPILE_HEADERS ON)
        endif()
        set_directory_properties(PROPERTIES COMPILE_OPTIONS "${M2_COMPILE_OPTIONS}")
    endif()

    if(WIN32)
        add_executable(gpu_source_readback_smoke EXCLUDE_FROM_ALL tests/gpu_source_readback_smoke.cpp)
        target_link_libraries(gpu_source_readback_smoke PRIVATE ${M2_SDL_TARGET})
    endif()

    # Dear ImGui (launcher UI), with its SDL3 and SDL_GPU backends
    if(NOT ANDROID AND NOT IOS)
        add_executable(test_gpu_startup tests/test_gpu_startup.cpp)
        target_include_directories(test_gpu_startup PRIVATE src ${CMAKE_SOURCE_DIR}/extern/sdl3/include)
        add_test(NAME gpu_startup COMMAND test_gpu_startup)
        add_executable(test_d3d12_uniform_fallback tests/test_d3d12_uniform_fallback.cpp)
        add_test(NAME d3d12_uniform_fallback COMMAND test_d3d12_uniform_fallback
            ${CMAKE_SOURCE_DIR}/patches/sdl3/0003-d3d12-uniform-upload-fallback.patch)
        add_executable(test_windows_sandbox_session tests/test_windows_sandbox_session.cpp
            src/app/windows_sandbox.cpp)
        target_include_directories(test_windows_sandbox_session PRIVATE src)
        if(WIN32)
            target_link_libraries(test_windows_sandbox_session PRIVATE advapi32)
        endif()
        add_test(NAME windows_sandbox_session COMMAND test_windows_sandbox_session
            ${CMAKE_SOURCE_DIR}/src/app/windows_sandbox.h
            ${CMAKE_SOURCE_DIR}/src/app/windows_sandbox.cpp
            ${CMAKE_SOURCE_DIR}/src/app/config.h
            ${CMAKE_SOURCE_DIR}/src/app/config.cpp
            ${CMAKE_SOURCE_DIR}/src/app/main.cpp)
    endif()
    set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/extern/imgui)
    add_library(imgui STATIC
        ${IMGUI_DIR}/imgui.cpp ${IMGUI_DIR}/imgui_draw.cpp ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp ${IMGUI_DIR}/imgui_demo.cpp
        ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp ${IMGUI_DIR}/backends/imgui_impl_sdlgpu3.cpp)
    target_include_directories(imgui SYSTEM PUBLIC ${IMGUI_DIR})
    target_link_libraries(imgui PUBLIC ${M2_SDL_TARGET})
    if(NOT MSVC)
        target_compile_options(imgui PRIVATE -w)
    endif()
    # The hardware renderer (SDL_GPU), shared by the app and m2gpushot.
    if(WIN32 AND NOT M2_MOBILE)
        add_executable(m2sceneshot tools/m2sceneshot/main.cpp)
        target_include_directories(m2sceneshot PRIVATE src)
        target_link_libraries(m2sceneshot PRIVATE ${M2_SDL_TARGET})
    endif()
    add_library(gpurender STATIC src/app/gpu/gpu_renderer.cpp src/app/gpu/opponent_bodies.cpp src/app/gpu/dxr_scene.cpp)
    target_include_directories(gpurender PUBLIC src)
    target_link_libraries(gpurender PUBLIC runtime ${M2_SDL_TARGET})
    if(WIN32 AND NOT M2_MOBILE)
        target_link_libraries(gpurender PRIVATE dxgi)
    endif()
    add_library(daytona_app OBJECT src/app/main.cpp src/app/launcher.cpp src/app/i18n.cpp src/app/config.cpp src/app/controls.cpp src/app/ffb.cpp src/app/link_socket.cpp src/app/hub_link.cpp src/app/upnp.cpp src/app/relay_bridge.cpp src/app/pacing.cpp src/app/windows_sandbox.cpp)
    if(NOT M2_MOBILE)
        target_sources(daytona_app PRIVATE src/app/home_menu.cpp
            src/app/wheel_screen.cpp src/app/wheel_catalog.cpp src/app/haptic_test.cpp)
        target_include_directories(daytona_app PRIVATE tools)
        set(M2_EXTRA_COURSES "" CACHE PATH "Local experimental solo catalogue from pack_courses.py")
        if(M2_EXTRA_COURSES)
            if(NOT EXISTS "${M2_EXTRA_COURSES}/reborn_courses.inc")
                message(FATAL_ERROR "Missing generated solo catalogue in M2_EXTRA_COURSES")
            endif()
            target_include_directories(daytona_app PRIVATE "${M2_EXTRA_COURSES}")
            target_compile_definitions(daytona_app PRIVATE M2_EXTRA_COURSES=1)
            target_compile_definitions(gpurender PRIVATE M2_EXTRA_COURSES=1)
        endif()
        add_library(race_music OBJECT src/app/folder_player.cpp)
        target_include_directories(race_music PRIVATE src)
        target_include_directories(race_music SYSTEM PRIVATE extern/dr_libs)
        target_link_libraries(race_music PRIVATE SDL3::SDL3-static)
    endif()
    target_link_libraries(daytona_app PRIVATE runtime imgui gpurender ${M2_SDL_TARGET})
    if(M2_RTX_DYNAMIC_VIBRANCE)
        # Build the bridge inside SDL's pinned D3D12 backend translation unit.
        set(d3d12_backend_dir "${CMAKE_SOURCE_DIR}/extern/sdl3/src/gpu/d3d12")
        set_source_files_properties("${d3d12_backend_dir}/SDL_gpu_d3d12.c"
            TARGET_DIRECTORY SDL3-static PROPERTIES HEADER_FILE_ONLY TRUE)
        target_sources(SDL3-static PRIVATE "${CMAKE_SOURCE_DIR}/src/app/gpu/dvc_bridge.c")
        set_source_files_properties("${CMAKE_SOURCE_DIR}/src/app/gpu/dvc_bridge.c"
            TARGET_DIRECTORY SDL3-static PROPERTIES INCLUDE_DIRECTORIES "${d3d12_backend_dir}")
        target_sources(daytona_app PRIVATE src/app/dvc.cpp)
        target_include_directories(daytona_app PRIVATE "${DAYTONA_NGX_INCLUDE_DIR}")
        target_compile_definitions(daytona_app PRIVATE DAYTONA_NGX_PROJECT_ID="${DAYTONA_NGX_PROJECT_ID}")
    else()
        target_sources(daytona_app PRIVATE src/app/dvc_unavailable.cpp)
    endif()
    if(M2_RAY_TRACING)
        target_compile_definitions(daytona_app PRIVATE M2_RAY_TRACING=1)
    endif()
    # La version affichee a l'accueil : celle de l'outil de mise a jour (une seule source).
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-installer/ReleaseVersion.cs" m2_release_line
         REGEX "Number = \"[^\"]+\"")
    string(REGEX REPLACE ".*Number = \"([^\"]+)\".*" "\\1" M2_GAME_VERSION "${m2_release_line}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-installer/ReleaseVersion.cs")
    if(M2_GAME_VERSION)
        target_compile_definitions(daytona_app PRIVATE M2_GAME_VERSION="${M2_GAME_VERSION}")
        target_compile_definitions(daytona_app PRIVATE M2_SHOWN_VERSION="${M2_GAME_VERSION}")
    endif()
    if(WIN32)
        target_link_libraries(daytona_app PUBLIC ws2_32) # link play's sockets
    endif()
    if(IOS)
        target_sources(daytona_app PRIVATE platform/mobile/ios/rom_picker.mm)
        set_source_files_properties(platform/mobile/ios/rom_picker.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
        target_include_directories(daytona_app PRIVATE platform/mobile/ios)
    endif()
    if(M2_MOBILE)
        target_compile_definitions(daytona_app PRIVATE M2_MOBILE=1)
    endif()
endif()

# Recompiled game code lives in build/gen/<set>/ (derived from the game: never
# committed). scripts/recompile.sh generates it and re-runs CMake.
set(GEN_DIR ${M2_GEN_ROOT}/${M2_ROMSET})
set(TGP_GEN ${M2_GEN_ROOT}/${M2_ROMSET}_tgp/tgp_gen.cpp)
set(SND_GEN ${M2_GEN_ROOT}/${M2_ROMSET}_snd/snd_gen.cpp)
if(EXISTS ${GEN_DIR}/gen_table.cpp AND EXISTS ${TGP_GEN} AND EXISTS ${SND_GEN})
    file(GLOB GEN_SOURCES ${GEN_DIR}/*.cpp)
    add_executable(m2native tools/m2native/main.cpp ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
    target_link_libraries(m2native PRIVATE runtime)
    # The game on its own: native board runtime, no trace.
    add_executable(m2run tools/m2run/main.cpp src/app/link_socket.cpp ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
    target_link_libraries(m2run PRIVATE runtime)
    # Linked cabinets without a window, to measure network play (not in the app build).
    add_executable(m2link EXCLUDE_FROM_ALL tools/m2link/main.cpp src/app/hub_link.cpp ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
    target_link_libraries(m2link PRIVATE runtime)
    if(WIN32)
        target_link_libraries(m2link PRIVATE ws2_32)
    endif()
    if(M2_ROMSET STREQUAL "daytona")
        # Offline tests with user-provided data. Never linked into the game.
        add_executable(dcgroundcheck EXCLUDE_FROM_ALL tools/dc_course_probe/native_ground.cpp ${TGP_GEN})
        target_link_libraries(dcgroundcheck PRIVATE runtime)
        # Bounded selection experiment; never part of the normal app build.
        add_executable(m2selectionprobe EXCLUDE_FROM_ALL tools/m2selectionprobe.cpp
            ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
        target_link_libraries(m2selectionprobe PRIVATE runtime)
    endif()
    if(WIN32)
        target_link_libraries(m2run PRIVATE ws2_32) # link play's sockets
    endif()

    # The game in a window (needs the app objects below).
    if(TARGET daytona_app)
        if(ANDROID)
            # SDLActivity loads this as libmain.so and calls SDL_main from it.
            add_library(daytona SHARED $<TARGET_OBJECTS:daytona_app> ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
            set_target_properties(daytona PROPERTIES OUTPUT_NAME main)
        elseif(IOS)
            add_executable(daytona MACOSX_BUNDLE $<TARGET_OBJECTS:daytona_app> ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
            set_target_properties(daytona PROPERTIES
                MACOSX_BUNDLE_BUNDLE_NAME "Daytona USA"
                MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/platform/mobile/ios/Info.plist.in"
                MACOSX_BUNDLE_GUI_IDENTIFIER "com.boucydesigns.daytona"
                MACOSX_BUNDLE_SHORT_VERSION_STRING "0.1"
                MACOSX_BUNDLE_BUNDLE_VERSION "1"
                XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.boucydesigns.daytona"
                XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
                XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
                XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO")
        else()
            add_executable(daytona WIN32 $<TARGET_OBJECTS:daytona_app> ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
        endif()
        target_link_libraries(daytona PRIVATE runtime imgui gpurender ${M2_SDL_TARGET})
        if(TARGET race_music)
            target_sources(daytona PRIVATE $<TARGET_OBJECTS:race_music>)
        endif()
        if(M2_RTX_DYNAMIC_VIBRANCE)
            target_link_libraries(daytona PRIVATE "${DAYTONA_NGX_LIBRARY}")
        endif()
        if(WIN32)
            enable_language(RC)
            target_link_libraries(daytona PRIVATE comctl32)
            add_custom_target(daytona_original_music
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets/music"
                    "$<TARGET_FILE_DIR:daytona>/atelier-music" VERBATIM)
            add_dependencies(daytona daytona_original_music)
            set(update_tools "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-installer")
            set(update_checker "${CMAKE_CURRENT_BINARY_DIR}/update-tools/Daytona-CheckUpdate.exe")
            add_custom_command(OUTPUT "${update_checker}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/update-tools"
                COMMAND "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
                    /nologo /target:winexe /optimize+ /reference:System.Windows.Forms.dll
                    /reference:System.Runtime.Serialization.dll "/out:${update_checker}"
                    CheckUpdate.cs ReleaseVersion.cs
                WORKING_DIRECTORY "${update_tools}"
                DEPENDS "${update_tools}/CheckUpdate.cs" "${update_tools}/ReleaseVersion.cs" VERBATIM)
            add_custom_target(copy_update_checker
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:daytona>"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${update_checker}" "$<TARGET_FILE_DIR:daytona>/Daytona-CheckUpdate.exe"
                DEPENDS "${update_checker}" VERBATIM)
            add_dependencies(daytona copy_update_checker)
            set(dual_helper "${CMAKE_CURRENT_BINARY_DIR}/update-tools/Daytona-DualScreen.exe")
            add_custom_command(OUTPUT "${dual_helper}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/update-tools"
                COMMAND "$ENV{WINDIR}/Microsoft.NET/Framework64/v4.0.30319/csc.exe"
                    /nologo /target:winexe /optimize+ /reference:System.Windows.Forms.dll
                    "/out:${dual_helper}" DualScreen.cs
                WORKING_DIRECTORY "${update_tools}"
                DEPENDS "${update_tools}/DualScreen.cs" VERBATIM)
            add_custom_target(copy_dual_helper
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:daytona>"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${dual_helper}" "$<TARGET_FILE_DIR:daytona>/Daytona-DualScreen.exe"
                DEPENDS "${dual_helper}" VERBATIM)
            add_dependencies(daytona copy_dual_helper)
            target_sources(daytona PRIVATE assets/windows/daytona.rc)
            target_include_directories(daytona PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/assets/windows")
            target_link_libraries(daytona PRIVATE ws2_32 advapi32) # sockets; Sandbox guest indicator
        endif()
        if(WIN32)
            find_package(Python3 REQUIRED COMPONENTS Interpreter)
            if(M2_ROMSET STREQUAL "daytona")
                target_sources(daytona_app PRIVATE src/app/magpie.cpp)
                target_compile_definitions(daytona_app PRIVATE M2_MAGPIE)
                # Keep the filter query windowless and retain its process exit status.
                get_filename_component(nvapp_python_dir "${Python3_EXECUTABLE}" DIRECTORY)
                set(nvapp_python "${Python3_EXECUTABLE}")
                if(EXISTS "${nvapp_python_dir}/pythonw.exe")
                    set(nvapp_python "${nvapp_python_dir}/pythonw.exe")
                endif()
                target_compile_definitions(daytona_app PRIVATE
                    M2_NVAPP_PYTHON="${nvapp_python}"
                    M2_NVAPP_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/scripts/nvidia_vibrance.py"
                    M2_DISC_PYTHON="${Python3_EXECUTABLE}"
                    M2_DISC_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/scripts/add_courses.py")
            endif()
            set(billboard_asset "${CMAKE_SOURCE_DIR}/assets/billboard/rua-96.rgba.zlib")
            set(billboard_unpack "${CMAKE_SOURCE_DIR}/scripts/unpack_billboard.py")
            add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/assets/rua-96.bin"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/assets"
                COMMAND Python3::Interpreter "${billboard_unpack}" "${billboard_asset}"
                        "${CMAKE_CURRENT_BINARY_DIR}/assets/rua-96.bin"
                DEPENDS "${billboard_unpack}" "${billboard_asset}" VERBATIM)
            add_custom_target(daytona_billboard ALL
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:daytona>"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/assets/rua-96.bin"
                        "$<TARGET_FILE_DIR:daytona>/rua-96.bin"
                DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/assets/rua-96.bin" VERBATIM)
            add_dependencies(daytona daytona_billboard)
        endif()
        add_custom_command(TARGET daytona POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/hud-preview.bmp" "$<TARGET_FILE_DIR:daytona>/hud-preview.bmp" VERBATIM)
        add_custom_command(TARGET daytona POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/sakura-branches.bin" "$<TARGET_FILE_DIR:daytona>/sakura-branches.bin" VERBATIM)
        add_custom_command(TARGET daytona POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/allee-lointaine.bin" "$<TARGET_FILE_DIR:daytona>/allee-lointaine.bin" VERBATIM)
        # Refresh translations even if only the PO files changed.
        add_custom_target(daytona_languages
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/lang" "$<TARGET_FILE_DIR:daytona>/lang" VERBATIM)
        add_dependencies(daytona daytona_languages)
        # Headless frames through the hardware renderer, to compare with m2run's.
        add_executable(m2gpushot tools/m2gpushot/main.cpp ${GEN_SOURCES} ${TGP_GEN} ${SND_GEN})
        target_link_libraries(m2gpushot PRIVATE runtime gpurender)
    else()
        message(STATUS "extern/sdl3 not found: skipping the windowed game (run scripts/setup.py)")
    endif()
    if(NOT MSVC)
        set_source_files_properties(${GEN_SOURCES} ${TGP_GEN} ${SND_GEN} PROPERTIES COMPILE_OPTIONS "-Wno-unused-label")
    endif()
endif()

# The TGP recompiler and, when it has been run, the lockstep check of its
# output against MAME's TGP log.
# The ROM set importer (zip or 7z) for the build.
add_executable(m2import tools/m2import/main.cpp)
target_link_libraries(m2import PRIVATE runtime)

add_executable(m2tgprecomp tools/m2tgprecomp/main.cpp)
target_include_directories(m2tgprecomp PRIVATE src)
if(EXISTS ${TGP_GEN})
    add_executable(m2tgpcheck tools/m2tgpcheck/main.cpp ${TGP_GEN})
    target_link_libraries(m2tgpcheck PRIVATE runtime)
    # The per-instruction hook exists only in this test build.
    target_compile_definitions(m2tgpcheck PRIVATE M2TGP_WITH_HOOK)
    if(NOT MSVC)
        set_source_files_properties(${TGP_GEN} PROPERTIES COMPILE_OPTIONS "-Wno-unused-label")
    endif()
endif()

# The lockstep check of the recompiled sound 68000 against MAME's log
# (M2TRACE_SNDLOG, patches/mame/0003).
if(EXISTS ${SND_GEN})
    add_executable(m2sndcheck tools/m2sndcheck/main.cpp ${SND_GEN})
    target_link_libraries(m2sndcheck PRIVATE runtime)
    if(NOT MSVC)
        set_source_files_properties(${SND_GEN} PROPERTIES COMPILE_OPTIONS "-Wno-unused-label")
    endif()
endif()

add_executable(i960dis tools/i960dis/main.cpp)
target_link_libraries(i960dis PRIVATE i960)

add_executable(tracediff tools/tracediff/main.cpp)
target_link_libraries(tracediff PRIVATE trace)

add_executable(tracedev tools/tracedev/main.cpp)
target_link_libraries(tracedev PRIVATE trace)

add_executable(traceinfo tools/traceinfo/main.cpp)
target_link_libraries(traceinfo PRIVATE trace)

enable_testing()

add_executable(test_hud_laps tests/test_hud_laps.cpp)
target_link_libraries(test_hud_laps PRIVATE runtime)
target_include_directories(test_hud_laps PRIVATE src)
add_test(NAME hud_laps COMMAND test_hud_laps)

add_executable(test_scenery tests/test_scenery.cpp src/runtime/enhance.cpp)
target_include_directories(test_scenery PRIVATE src)
add_test(NAME scenery COMMAND test_scenery)

# Geometrizer clipping and display-list streaming (shared runtime code).
add_executable(test_geo_clip tests/test_geo_clip.cpp)
target_include_directories(test_geo_clip PRIVATE src)
add_test(NAME geo_clip COMMAND test_geo_clip)

add_executable(test_geo_stream tests/test_geo_stream.cpp)
target_include_directories(test_geo_stream PRIVATE src)
add_test(NAME geo_stream COMMAND test_geo_stream)
add_executable(test_mobile_identity tests/test_mobile_identity.cpp)
target_include_directories(test_mobile_identity PRIVATE src)
add_test(NAME mobile_identity COMMAND test_mobile_identity)

add_executable(test_geo_provenance tests/test_geo_provenance.cpp)
target_include_directories(test_geo_provenance PRIVATE src)
add_test(NAME geo_provenance COMMAND test_geo_provenance "${CMAKE_CURRENT_BINARY_DIR}/geo-provenance.csv")

add_executable(test_writer_trace tests/test_writer_trace.cpp src/runtime/m2_tgp_board.cpp src/runtime/tgp.cpp src/runtime/geo.cpp)
target_include_directories(test_writer_trace PRIVATE src)
add_test(NAME writer_trace COMMAND test_writer_trace "${CMAKE_CURRENT_BINARY_DIR}/writer-provenance.csv")

add_executable(test_object_positions tests/test_object_positions.cpp)
target_include_directories(test_object_positions PRIVATE src)
add_test(NAME object_positions COMMAND test_object_positions)
add_executable(test_background_motion tests/test_background_motion.cpp)
target_include_directories(test_background_motion PRIVATE src)
add_test(NAME background_motion COMMAND test_background_motion)
add_executable(test_object_positions_fast tests/test_object_positions.cpp)
target_include_directories(test_object_positions_fast PRIVATE src)
target_compile_definitions(test_object_positions_fast PRIVATE M2_FAST_GEO)
add_test(NAME object_positions_fast COMMAND test_object_positions_fast)
add_executable(test_scene_cache tests/test_scene_cache.cpp)
target_include_directories(test_scene_cache PRIVATE src)
add_test(NAME scene_cache COMMAND test_scene_cache)

# Check the cache fixtures when polygon vertex storage is not zero-filled.
add_executable(test_scene_cache_fast tests/test_scene_cache.cpp)
target_include_directories(test_scene_cache_fast PRIVATE src)
target_compile_definitions(test_scene_cache_fast PRIVATE M2_FAST_GEO)
add_test(NAME scene_cache_fast COMMAND test_scene_cache_fast)

add_executable(m2scenecheck tools/m2scenecheck/main.cpp)
target_include_directories(m2scenecheck PRIVATE src)

add_executable(test_msc2_snapshot tests/test_msc2_snapshot.cpp)
target_include_directories(test_msc2_snapshot PRIVATE src)
add_test(NAME msc2_snapshot COMMAND test_msc2_snapshot)

add_executable(test_m2_polygon_material tests/test_m2_polygon_material.cpp)
target_include_directories(test_m2_polygon_material PRIVATE src)
add_test(NAME m2_polygon_material COMMAND test_m2_polygon_material)

add_executable(test_scene_state tests/test_scene_state.cpp)
target_include_directories(test_scene_state PRIVATE src)
add_test(NAME scene_state COMMAND test_scene_state "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(test_board_scene_lifetime tests/test_board_scene_lifetime.cpp)
target_link_libraries(test_board_scene_lifetime PRIVATE runtime)
add_test(NAME board_scene_lifetime COMMAND test_board_scene_lifetime "${CMAKE_CURRENT_BINARY_DIR}")

add_executable(test_snapshot_timing tests/test_snapshot_timing.cpp)
target_include_directories(test_snapshot_timing PRIVATE src)
add_test(NAME snapshot_timing COMMAND test_snapshot_timing)

add_executable(test_race_session tests/test_race_session.cpp)
target_link_libraries(test_race_session PRIVATE runtime)
add_test(NAME race_session COMMAND test_race_session)

add_executable(test_input_script tests/test_input_script.cpp)
target_link_libraries(test_input_script PRIVATE runtime)
add_test(NAME input_script COMMAND test_input_script ${CMAKE_CURRENT_SOURCE_DIR}/tests/input_script)

if(TARGET m2sceneshot)
    add_test(NAME scene_vertex_arena_self_test COMMAND m2sceneshot --self-test-vertex-arena)
endif()
add_executable(test_gpu_submission tests/test_gpu_submission.cpp)
add_test(NAME gpu_submission COMMAND test_gpu_submission)

add_executable(test_decode tests/test_decode.cpp)
target_link_libraries(test_decode PRIVATE i960)
add_test(NAME decode COMMAND test_decode)

add_executable(test_m68k tests/test_m68k.cpp)
target_link_libraries(test_m68k PRIVATE m68k runtime)
add_test(NAME m68k COMMAND test_m68k)

add_executable(test_fp tests/test_fp.cpp)
target_link_libraries(test_fp PRIVATE i960)
find_package(Threads REQUIRED)
target_link_libraries(test_fp PRIVATE Threads::Threads)
add_test(NAME fp COMMAND test_fp)

add_executable(test_native_sample_mixer tests/test_native_sample_mixer.cpp src/runtime/native_sample_mixer.cpp)
target_include_directories(test_native_sample_mixer PRIVATE src/runtime)
add_test(NAME native_sample_mixer COMMAND test_native_sample_mixer)

add_executable(test_multipcm_volumes tests/test_multipcm_volumes.cpp src/runtime/multipcm.cpp)
target_include_directories(test_multipcm_volumes PRIVATE src)
add_test(NAME multipcm_volumes COMMAND test_multipcm_volumes)

add_executable(test_multipcm_lfo_phase tests/test_multipcm_lfo_phase.cpp src/runtime/multipcm.cpp)
target_include_directories(test_multipcm_lfo_phase PRIVATE src)
add_test(NAME multipcm_lfo_phase COMMAND test_multipcm_lfo_phase)

add_executable(test_app_pacing tests/test_app_pacing.cpp src/app/pacing.cpp)
target_include_directories(test_app_pacing PRIVATE src)
add_test(NAME app_pacing COMMAND test_app_pacing)

add_executable(test_camera_lineage tests/test_camera_lineage.cpp)
target_include_directories(test_camera_lineage PRIVATE src)
add_test(NAME camera_lineage COMMAND test_camera_lineage)

add_executable(test_test_hold tests/test_test_hold.cpp)
target_include_directories(test_test_hold PRIVATE src)
add_test(NAME test_hold COMMAND test_test_hold)

add_executable(test_native_sound_sequencer tests/test_native_sound_sequencer.cpp src/runtime/native_sound_sequencer.cpp)
target_include_directories(test_native_sound_sequencer PRIVATE src)
add_test(NAME native_sound_sequencer COMMAND test_native_sound_sequencer)

add_executable(test_native_sound_uart tests/test_native_sound_uart.cpp)
target_include_directories(test_native_sound_uart PRIVATE src)
add_test(NAME native_sound_uart COMMAND test_native_sound_uart)

add_executable(test_player_input_trace tests/test_player_input_trace.cpp)
add_test(NAME player_input_trace COMMAND test_player_input_trace)
add_executable(test_native_sound_engine_uart tests/test_native_sound_engine_uart.cpp)
target_include_directories(test_native_sound_engine_uart PRIVATE src)
target_link_libraries(test_native_sound_engine_uart PRIVATE runtime)
add_test(NAME native_sound_engine_uart COMMAND test_native_sound_engine_uart)

add_executable(test_native_audio_packets tests/test_native_audio_packets.cpp)
target_include_directories(test_native_audio_packets PRIVATE src)
target_link_libraries(test_native_audio_packets PRIVATE Threads::Threads)
add_test(NAME native_audio_packets COMMAND test_native_audio_packets)

add_executable(test_native_audio_sim_clock tests/test_native_audio_sim_clock.cpp)
add_test(NAME native_audio_sim_clock COMMAND test_native_audio_sim_clock)

add_executable(test_hdr10_encode tests/test_hdr10_encode.cpp)
target_include_directories(test_hdr10_encode PRIVATE src)
add_test(NAME hdr10_encode COMMAND test_hdr10_encode)

add_executable(test_pose_interp tests/test_pose_interp.cpp)
target_include_directories(test_pose_interp PRIVATE src)
add_test(NAME pose_interp COMMAND test_pose_interp)

add_executable(test_hdr10_choice tests/test_hdr10_choice.cpp)
target_include_directories(test_hdr10_choice PRIVATE src)
add_test(NAME hdr10_choice COMMAND test_hdr10_choice)

# Link play's communication board, two boards wired in memory (no ROM, no network).
add_executable(test_comm_board tests/test_comm_board.cpp src/runtime/comm_board.cpp src/runtime/net_cabinet.cpp)
target_include_directories(test_comm_board PRIVATE src)
add_test(NAME comm_board COMMAND test_comm_board)

# One local race update per simulated frame, even with queued messages.
add_executable(test_local_framesync tests/test_local_framesync.cpp)
target_link_libraries(test_local_framesync PRIVATE runtime)
add_test(NAME local_framesync COMMAND test_local_framesync)

# Link play in a star (host relays the ring): three cabinets over local TCP.
add_executable(test_hub_link tests/test_hub_link.cpp src/app/hub_link.cpp src/runtime/comm_board.cpp src/runtime/net_cabinet.cpp)
target_include_directories(test_hub_link PRIVATE src)
add_test(NAME hub_link COMMAND test_hub_link)

# Network race: the never-waiting cabinet, over a delayed line and two clocks.
add_executable(test_net_cabinet tests/test_net_cabinet.cpp src/runtime/net_cabinet.cpp src/runtime/comm_board.cpp)
target_include_directories(test_net_cabinet PRIVATE src)
add_test(NAME net_cabinet COMMAND test_net_cabinet)

# Cars pushed by other cars stay out of the walls (no game data).
add_executable(test_wall_guard tests/test_wall_guard.cpp)
target_include_directories(test_wall_guard PRIVATE src)
add_test(NAME wall_guard COMMAND test_wall_guard)

# The router port opening (UPnP) against a fake router on 127.0.0.1.
add_executable(test_upnp tests/test_upnp.cpp src/app/upnp.cpp src/app/hub_link.cpp src/runtime/comm_board.cpp src/runtime/net_cabinet.cpp)
target_include_directories(test_upnp PRIVATE src)
add_test(NAME upnp COMMAND test_upnp)
# The Internet relay: a fake relay on 127.0.0.1, three cabinets through it
add_executable(test_relay tests/test_relay.cpp src/app/relay_bridge.cpp src/app/hub_link.cpp src/runtime/comm_board.cpp src/runtime/net_cabinet.cpp)
target_include_directories(test_relay PRIVATE src)
add_test(NAME relay COMMAND test_relay)
add_test(NAME relay_3_frames COMMAND test_relay 3)
add_executable(test_share_link tests/test_share_link.cpp)
target_include_directories(test_share_link PRIVATE src)
add_test(NAME share_link COMMAND test_share_link)
# These tests use only 127.0.0.1. Do not expose their temporary listeners
# on LAN interfaces or require inbound access for the installer.
foreach(local_test IN ITEMS test_hub_link test_upnp test_relay)
    target_compile_definitions(${local_test} PRIVATE M2_TEST_LOOPBACK_ONLY=1)
endforeach()

# Wheel and pedal bindings against SDL virtual joysticks.
if(TARGET SDL3::SDL3-static)
    add_executable(test_app_config tests/test_app_config.cpp src/app/config.cpp src/app/controls.cpp)
    target_include_directories(test_app_config PRIVATE src)
    target_link_libraries(test_app_config PRIVATE runtime SDL3::SDL3-static)
    add_test(NAME app_config COMMAND test_app_config)
    if(WIN32)
        # Requires an interactive Windows desktop. Invoke explicitly on test machines.
        add_executable(test_panorama EXCLUDE_FROM_ALL tests/test_panorama.cpp src/app/controls.cpp src/app/config.cpp)
        target_include_directories(test_panorama PRIVATE src)
        target_link_libraries(test_panorama PRIVATE runtime SDL3::SDL3-static)
    endif()
    add_executable(test_local_music tests/test_local_music.cpp)
    target_include_directories(test_local_music PRIVATE src)
    target_link_libraries(test_local_music PRIVATE SDL3::SDL3-static)
    add_test(NAME local_music COMMAND test_local_music)
    if(TARGET race_music)
        add_executable(test_folder_player tests/test_folder_player.cpp $<TARGET_OBJECTS:race_music>)
        target_include_directories(test_folder_player PRIVATE src)
        target_link_libraries(test_folder_player PRIVATE SDL3::SDL3-static)
        if(WIN32)
            target_link_libraries(test_folder_player PRIVATE comctl32)
        endif()
        add_test(NAME folder_player COMMAND test_folder_player)
        add_executable(test_frame_counter tests/test_frame_counter.cpp)
        target_include_directories(test_frame_counter PRIVATE src)
        target_link_libraries(test_frame_counter PRIVATE imgui)
        add_test(NAME frame_counter COMMAND test_frame_counter)
        add_executable(test_music_hud tests/test_music_hud.cpp src/app/i18n.cpp src/app/config.cpp src/app/controls.cpp)
        target_include_directories(test_music_hud PRIVATE src)
        target_link_libraries(test_music_hud PRIVATE runtime imgui SDL3::SDL3-static)
        add_test(NAME music_hud COMMAND test_music_hud)
    endif()
    add_executable(test_app_controls tests/test_app_controls.cpp src/app/controls.cpp src/app/ffb.cpp
        src/app/wheel_catalog.cpp src/app/haptic_test.cpp)
    target_include_directories(test_app_controls PRIVATE src)
    target_link_libraries(test_app_controls PRIVATE runtime SDL3::SDL3-static)
    add_test(NAME app_controls COMMAND test_app_controls)
    add_executable(test_app_ffb_failures tests/test_app_ffb_failures.cpp src/app/ffb.cpp)
    target_include_directories(test_app_ffb_failures PRIVATE src)
    target_link_libraries(test_app_ffb_failures PRIVATE SDL3::Headers)
    add_test(NAME app_ffb_failures COMMAND test_app_ffb_failures)
endif()

if(TARGET imgui AND WIN32 AND NOT M2_MOBILE)
    add_executable(test_course_map tests/test_course_map.cpp)
    target_include_directories(test_course_map PRIVATE src)
    add_test(NAME course_map COMMAND test_course_map)
    add_executable(test_garage_close tests/test_garage_close.cpp)
    target_include_directories(test_garage_close PRIVATE src)
    target_link_libraries(test_garage_close PRIVATE runtime SDL3::SDL3-static)
    add_test(NAME garage_close COMMAND test_garage_close)
    add_executable(test_car_model tests/test_car_model.cpp)
    target_include_directories(test_car_model PRIVATE src)
    add_test(NAME car_model COMMAND test_car_model)
    add_executable(test_home_menu_navigation tests/test_home_menu_navigation.cpp src/app/home_menu.cpp src/app/i18n.cpp src/app/controls.cpp)
    target_include_directories(test_home_menu_navigation PRIVATE src)
    target_link_libraries(test_home_menu_navigation PRIVATE imgui)
    add_test(NAME home_menu_navigation COMMAND test_home_menu_navigation)
    if(M2_EXTRA_COURSES)
        add_executable(test_extra_courses tests/test_home_menu_navigation.cpp src/app/home_menu.cpp src/app/i18n.cpp src/app/controls.cpp)
        target_include_directories(test_extra_courses PRIVATE src "${M2_EXTRA_COURSES}")
        target_compile_definitions(test_extra_courses PRIVATE M2_EXTRA_COURSES=1)
        target_link_libraries(test_extra_courses PRIVATE imgui)
        add_test(NAME extra_courses COMMAND test_extra_courses)
    endif()
    add_executable(test_i18n tests/test_i18n.cpp src/app/i18n.cpp)
    if(WIN32 AND TARGET daytona AND M2_ROMSET STREQUAL "daytona")
        add_executable(test_nvapp_wait EXCLUDE_FROM_ALL tests/test_nvapp_wait.cpp)
        target_include_directories(test_nvapp_wait PRIVATE src)
        target_compile_definitions(test_nvapp_wait PRIVATE
            M2_NVAPP_PYTHON="${nvapp_python}"
            M2_NVAPP_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/tests/nvapp_fake.py")
        target_link_libraries(test_nvapp_wait PRIVATE imgui)
    endif()
    target_include_directories(test_i18n PRIVATE src)
    target_link_libraries(test_i18n PRIVATE imgui)
    add_test(NAME i18n COMMAND test_i18n)
    # The Windows tests use the same output directory as the game.
    if(NOT TARGET daytona_languages)
        add_custom_target(daytona_languages
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/lang" "$<TARGET_FILE_DIR:test_i18n>/lang" VERBATIM)
    endif()
    add_dependencies(test_i18n daytona_languages)
    add_dependencies(test_home_menu_navigation daytona_languages)
    if(TARGET test_music_hud)
        add_dependencies(test_music_hud daytona_languages)
    endif()
endif()

# SDL passes UTF-8 paths to the game and to the UI tests. Win32's narrow
# file APIs must use that encoding as well. Keep the system code page and
# the console import tools (which receive ANSI argv) unchanged.
if(WIN32 AND (MSVC OR CMAKE_CXX_SIMULATE_ID STREQUAL "MSVC"))
    foreach(ui_target IN ITEMS daytona test_i18n test_music_hud)
        if(TARGET ${ui_target})
            target_sources(${ui_target} PRIVATE assets/windows/utf8.manifest)
        endif()
    endforeach()
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/extern/sdl3/include/SDL3/SDL_audio.h)
    add_executable(test_app_native_audio tests/test_app_native_audio.cpp)
    target_include_directories(test_app_native_audio PRIVATE extern/sdl3/include)
    target_link_libraries(test_app_native_audio PRIVATE Threads::Threads)
    add_test(NAME app_native_audio COMMAND test_app_native_audio)
endif()

# PS Vita frontend tests: platform/vita code against narrow host mocks of the
# Vita SDK. ROM-free; they check CPU data and lifetimes, not GXM rendering or
# device frame rates. Off by default: not part of the desktop build.
option(M2_VITA_TESTS "Build the PS Vita frontend's host tests" OFF)
if(M2_VITA_TESTS)
    add_executable(test_vita_imgui tests/test_vita_imgui.cpp
        extern/imgui/imgui.cpp extern/imgui/imgui_draw.cpp
        extern/imgui/imgui_tables.cpp extern/imgui/imgui_widgets.cpp)
    target_include_directories(test_vita_imgui PRIVATE . tests/vita_gpu_shim extern/imgui)
    add_test(NAME vita_imgui COMMAND test_vita_imgui)
    # The same menu through the vitaGL backend (GPU_GL builds), gpu_gl.h mocked.
    add_executable(test_vita_imgui_gl tests/test_vita_imgui_gl.cpp
        extern/imgui/imgui.cpp extern/imgui/imgui_draw.cpp
        extern/imgui/imgui_tables.cpp extern/imgui/imgui_widgets.cpp)
    target_include_directories(test_vita_imgui_gl PRIVATE . tests/vita_gl_shim tests/vita_gpu_shim src platform/vita extern/imgui)
    add_test(NAME vita_imgui_gl COMMAND test_vita_imgui_gl)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(test_vita_link tests/test_vita_link.cpp src/app/link_socket.cpp src/runtime/comm_board.cpp src/runtime/net_cabinet.cpp)
        target_include_directories(test_vita_link PRIVATE tests/vita_link_shim src)
        add_test(NAME vita_link COMMAND test_vita_link)
    endif()
    add_executable(test_vita_controls tests/test_vita_controls.cpp)
    add_executable(test_vita_core_policy tests/test_vita_core_policy.cpp)
    add_test(NAME vita_core_policy COMMAND test_vita_core_policy)
    add_test(NAME vita_controls COMMAND test_vita_controls)
    add_executable(test_vita_gpu_memory tests/test_vita_gpu_memory.cpp)
    target_include_directories(test_vita_gpu_memory PRIVATE tests/vita_gpu_shim platform/vita)
    add_test(NAME vita_gpu_memory COMMAND test_vita_gpu_memory)

    add_executable(test_vita_gpu_lifetime tests/test_vita_gpu_lifetime.cpp
        src/runtime/video.cpp src/runtime/raster.cpp)
    target_include_directories(test_vita_gpu_lifetime PRIVATE tests/vita_gpu_shim src)
    target_compile_definitions(test_vita_gpu_lifetime PRIVATE M2_VITA_RENDER_OPT=1)
    add_test(NAME vita_gpu_lifetime COMMAND test_vita_gpu_lifetime)

    add_executable(test_vita_tessellation tests/test_vita_tessellation.cpp)
    target_include_directories(test_vita_tessellation PRIVATE tests/vita_gpu_shim platform/vita)
    add_test(NAME vita_tessellation COMMAND test_vita_tessellation)

    add_executable(test_vita_polygon_order tests/test_vita_polygon_order.cpp)
    target_include_directories(test_vita_polygon_order PRIVATE platform/vita src)
    add_test(NAME vita_polygon_order COMMAND test_vita_polygon_order)

    # The multicore/vitaGL helpers: texel index, flat index, reference audio pacing.
    add_executable(test_vita_texel_index tests/test_vita_texel_index.cpp)
    target_include_directories(test_vita_texel_index PRIVATE src)
    add_test(NAME vita_texel_index COMMAND test_vita_texel_index)
    add_executable(test_vita_flat_index tests/test_vita_flat_index.cpp)
    add_test(NAME vita_flat_index COMMAND test_vita_flat_index)
    add_executable(test_vita_audio_rate tests/test_vita_audio_rate.cpp)
    add_test(NAME vita_audio_rate COMMAND test_vita_audio_rate)

    add_executable(test_vita_native_audio tests/test_vita_native_audio.cpp)
    target_include_directories(test_vita_native_audio PRIVATE tests/vita_audio_shim)
    target_link_libraries(test_vita_native_audio PRIVATE Threads::Threads)
    add_test(NAME vita_native_audio COMMAND test_vita_native_audio)

    add_executable(test_vita_sound_worker tests/test_vita_sound_worker.cpp)
    target_include_directories(test_vita_sound_worker PRIVATE tests/vita_audio_shim)
    target_link_libraries(test_vita_sound_worker PRIVATE Threads::Threads)
    add_test(NAME vita_sound_worker COMMAND test_vita_sound_worker)

    add_executable(test_vita_audio_worker tests/test_vita_audio_worker.cpp)
    target_include_directories(test_vita_audio_worker PRIVATE tests/vita_audio_shim)
    target_link_libraries(test_vita_audio_worker PRIVATE Threads::Threads)
    add_test(NAME vita_audio_worker COMMAND test_vita_audio_worker)

    add_executable(test_vita_async_log tests/test_vita_async_log.cpp)
    target_include_directories(test_vita_async_log PRIVATE tests/vita_log_shim)
    target_link_libraries(test_vita_async_log PRIVATE Threads::Threads)
    add_test(NAME vita_async_log COMMAND test_vita_async_log)
    set_tests_properties(vita_async_log PROPERTIES TIMEOUT 20)

    add_executable(test_vita_log tests/test_vita_log.cpp)
    target_include_directories(test_vita_log PRIVATE tests/vita_log_shim)
    add_test(NAME vita_log COMMAND test_vita_log)
endif()

# Measurement, not a test: where MAME's double FP disagrees with the model.
add_executable(fp_vs_mame tests/fp_vs_mame.cpp)
target_link_libraries(fp_vs_mame PRIVATE i960 Threads::Threads)

add_executable(test_reach tests/test_reach.cpp)
target_link_libraries(test_reach PRIVATE i960)
add_test(NAME reach COMMAND test_reach)

add_executable(test_trace tests/test_trace.cpp)
target_link_libraries(test_trace PRIVATE trace)
add_test(NAME trace COMMAND test_trace ${CMAKE_CURRENT_BINARY_DIR})

# The MAME plugin's Lua core against the C++ trace library (needs lupa).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    if(TARGET m2sceneshot)
        add_test(NAME scene_vertex_reuse_self_test COMMAND m2sceneshot --self-test-vertex-reuse)
        add_test(NAME scene_vertex_reuse_cli
            COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/check_msc2_vertex_reuse.py
                    $<TARGET_FILE:m2sceneshot>)
    endif()
    foreach(presentation_test IN ITEMS
            presentation_digest_cadence presentation_generation_digest_cli
            presentmon_contiguous_match presentmon_source_pair)
        add_test(NAME ${presentation_test}
            COMMAND Python3::Interpreter -B ${CMAKE_SOURCE_DIR}/tests/check_${presentation_test}.py)
    endforeach()
    add_test(NAME validate_race_lifecycle
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_validate_race_lifecycle.py)
    add_test(NAME validate_player_replay_metadata
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_validate_player_replay_metadata.py)
    add_test(NAME build_player_replay_metadata
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_build_player_replay_metadata.py)
    add_test(NAME convert_player_input_trace
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_convert_player_input_trace.py)
    add_test(NAME convert_effective_input_m2in
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_convert_effective_input_m2in.py)
    add_test(NAME scene_draw_order
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_check_scene_draw_order.py)
    add_test(NAME scene_callback_identity
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/check_scene_callback_identity.py)
    foreach(identity_mutant IN ITEMS slot_callback order)
        add_test(NAME scene_callback_identity_${identity_mutant}
            COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/check_scene_callback_identity.py
                    --mutant ${identity_mutant})
    endforeach()
    add_test(NAME scene_invocation_grouping
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/check_scene_invocation_grouping.py)
    foreach(grouping_mutant IN ITEMS nobound globalseq validclaims)
        add_test(NAME scene_invocation_grouping_${grouping_mutant}
            COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/check_scene_invocation_grouping.py
                    --mutant ${grouping_mutant})
    endforeach()
    add_test(NAME compare_scene_traces
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_compare_scene_traces.py)
    add_test(NAME compare_startup_runs
        COMMAND Python3::Interpreter -m unittest discover
            -s ${CMAKE_SOURCE_DIR}/tests -p test_compare_startup_runs.py)
    add_test(NAME lua_core
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/lua_core_test.py
                $<TARGET_FILE_DIR:tracediff> ${CMAKE_CURRENT_BINARY_DIR}/lua_core/$<CONFIG>)
    set_tests_properties(lua_core PROPERTIES SKIP_RETURN_CODE 77)
    add_test(NAME lua_plugin_mock
        COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/lua_plugin_mock_test.py
                $<TARGET_FILE_DIR:tracediff> ${CMAKE_CURRENT_BINARY_DIR}/lua_plugin_mock/$<CONFIG>)
    set_tests_properties(lua_plugin_mock PROPERTIES SKIP_RETURN_CODE 77)
    # Second decode reference: Ghidra SLEIGH (third-party i960 module via
    # pypcode). Needs scripts/fetch_ghidra_i960.sh and pip install pypcode.
    if(EXISTS ${CMAKE_SOURCE_DIR}/extern/ghidra_i960/data/languages/i960.slaspec)
        add_test(NAME ghidra_oracle
            COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tests/ghidra_oracle.py
                    ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_SOURCE_DIR}/extern/ghidra_i960 --random 200000)
        set_tests_properties(ghidra_oracle PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endif()

# Differential test against MAME's disassembler. Needs scripts/fetch_mame.sh.
set(MAME_DIR ${CMAKE_SOURCE_DIR}/extern/mame CACHE PATH "Pinned MAME checkout")
if(EXISTS ${MAME_DIR}/src/devices/cpu/i960/i960dis.cpp)
    add_executable(mame_oracle
        tests/mame_oracle.cpp
        ${MAME_DIR}/src/devices/cpu/i960/i960dis.cpp
    )
    target_include_directories(mame_oracle PRIVATE
        tests/mame_shim
        ${MAME_DIR}/src/devices
        ${MAME_DIR}/src/devices/cpu/i960
    )
    target_link_libraries(mame_oracle PRIVATE i960)
    find_package(Threads REQUIRED)
    target_link_libraries(mame_oracle PRIVATE Threads::Threads)
    # MAME's source, not ours: don't drown our warnings in its.
    set_source_files_properties(${MAME_DIR}/src/devices/cpu/i960/i960dis.cpp
        PROPERTIES COMPILE_OPTIONS "-w")
    add_test(NAME mame_oracle COMMAND mame_oracle)
else()
    message(STATUS "extern/mame not found: skipping mame_oracle (run scripts/fetch_mame.sh)")
endif()
