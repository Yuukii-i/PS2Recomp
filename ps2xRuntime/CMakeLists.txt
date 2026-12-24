cmake_minimum_required(VERSION 3.20)

project(PS2Runtime VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(PS2X_ENABLE_RUNNER_UNITY_BUILD "Build ps2EntryRunner with CMake unity build" ON)
set(PS2X_RUNNER_UNITY_BUILD_BATCH_SIZE 32 CACHE STRING "Unity build batch size for ps2EntryRunner")
option(PS2X_ENABLE_RUNNER_PCH "Precompile the heavy runtime headers for ps2EntryRunner" ON)
option(PS2X_ENABLE_SCCACHE "Use sccache as compiler launcher when available" ON)

option(PS2X_ENABLE_RUNTIME_LOGS "Enable PS2 runtime logs" ON)
option(PS2X_ENABLE_AGRESSIVE_LOGS "Enable very verbose/agressive PS2 runtime logs" OFF)
option(PS2X_ENABLE_IOP_RPC_TRACE "Log unhandled IOP/SIF RPC trace suggestions" ON)
option(PS2X_STRICT_RETURN_DIAGNOSTICS "Route generated JR $ra returns through runtime branch diagnostics" OFF)
option(PS2X_SHOW_WINDOWS_CONSOLE "Show a console window for ps2EntryRunner on Windows release builds" ON)
option(PS2X_ENABLE_DEBUG_UI "Build the desktop runtime debug UI" ON)

if(PS2X_ENABLE_SCCACHE)
    find_program(PS2X_SCCACHE_PROGRAM sccache)

    if(PS2X_SCCACHE_PROGRAM)
        if(CMAKE_C_COMPILER)
            set(CMAKE_C_COMPILER_LAUNCHER "${PS2X_SCCACHE_PROGRAM}")
        endif()

        set(CMAKE_CXX_COMPILER_LAUNCHER "${PS2X_SCCACHE_PROGRAM}")
        message(STATUS "Using sccache: ${PS2X_SCCACHE_PROGRAM}")
    else()
        message(STATUS "sccache not found; continuing without compiler launcher")
    endif()
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/ReleaseMode.cmake")

set(PS2X_IS_VITA OFF)

if((CMAKE_C_COMPILER MATCHES "arm-vita-eabi") OR
    (CMAKE_CXX_COMPILER MATCHES "arm-vita-eabi"))
    set(PS2X_IS_VITA ON)
endif()

set(PS2X_IS_ANDROID OFF)

if(ANDROID)
    set(PS2X_IS_ANDROID ON)
endif()

option(PS2X_VITA_CREATE_PACKAGE "Create Vita eboot/vpk targets" ON)
set(PS2X_VITA_APP_NAME "PS2 Retro X" CACHE STRING "Display name for the Vita bubble")
set(PS2X_VITA_TITLEID "RANJ00001" CACHE STRING "9-character Vita title id")
set(PS2X_VITA_VERSION "01.00" CACHE STRING "Vita app version")
set(PS2X_DEFAULT_BOOT_ELF "" CACHE STRING "Guest ELF path passed directly to main() when argv is unavailable")

if(PS2X_IS_VITA)
    if(NOT DEFINED ENV{VITASDK})
        message(FATAL_ERROR "VITASDK is not defined. Configure inside the VitaSDK environment or pass the Vita toolchain file.")
    endif()

    set(PS2X_VITASDK "$ENV{VITASDK}")

    if(NOT EXISTS "${PS2X_VITASDK}/share/vita.cmake")
        message(FATAL_ERROR "Could not find vita.cmake under ${PS2X_VITASDK}/share.")
    endif()

    include("${PS2X_VITASDK}/share/vita.cmake" REQUIRED)
else()
    include(FetchContent)
    set(FETCHCONTENT_QUIET FALSE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)

    if(PS2X_IS_ANDROID)
        set(PLATFORM "Android" CACHE STRING "" FORCE)
    endif()

    FetchContent_Declare(
        raylib
        GIT_REPOSITORY "https://github.com/raysan5/raylib.git"
        GIT_TAG "5.5" # we will migrate to 4.2.0 later, trust me it will be better
        GIT_PROGRESS TRUE
    )
    FetchContent_MakeAvailable(raylib)

    option(PS2X_ENABLE_SDL3 "SDL3 platform layer (Vulkan frontend)" ON) # SDL-PLAT
    if(PS2X_ENABLE_SDL3 AND NOT PS2X_IS_ANDROID AND NOT PS2X_IS_VITA) # SDL-PLAT
        set(SDL_SHARED OFF CACHE BOOL "" FORCE) # SDL-PLAT
        set(SDL_STATIC ON CACHE BOOL "" FORCE) # SDL-PLAT
        set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE) # SDL-PLAT
        set(SDL_INSTALL OFF CACHE BOOL "" FORCE) # SDL-PLAT
        FetchContent_Declare( # SDL-PLAT
            SDL3 # SDL-PLAT
            GIT_REPOSITORY "https://github.com/libsdl-org/SDL.git" # SDL-PLAT
            GIT_TAG "release-3.2.28" # SDL-PLAT
            GIT_SHALLOW TRUE # SDL-PLAT
        ) # SDL-PLAT
        FetchContent_MakeAvailable(SDL3) # SDL-PLAT
    endif() # SDL-PLAT

    if(PS2X_ENABLE_DEBUG_UI AND NOT PS2X_IS_ANDROID)
        FetchContent_Declare(
            imgui
            GIT_REPOSITORY https://github.com/ocornut/imgui.git
            GIT_TAG "v1.92.7-docking"
            GIT_SHALLOW TRUE
        )
        FetchContent_GetProperties(imgui)

        if(NOT imgui_POPULATED)
            FetchContent_Populate(imgui)
        endif()

        set(PS2X_IMGUI_SOURCE_DIR "${imgui_SOURCE_DIR}")

        add_library(imgui STATIC
            "${PS2X_IMGUI_SOURCE_DIR}/imgui.cpp"
            "${PS2X_IMGUI_SOURCE_DIR}/imgui_draw.cpp"
            "${PS2X_IMGUI_SOURCE_DIR}/imgui_tables.cpp"
            "${PS2X_IMGUI_SOURCE_DIR}/imgui_widgets.cpp"
            "${PS2X_IMGUI_SOURCE_DIR}/imgui_demo.cpp"
        )
        target_include_directories(imgui PUBLIC "${PS2X_IMGUI_SOURCE_DIR}")

        FetchContent_Declare(
            rlImGui
            GIT_REPOSITORY https://github.com/raylib-extras/rlImGui.git
            GIT_TAG "Raylib_5_5"
            GIT_SHALLOW TRUE
        )
        FetchContent_GetProperties(rlImGui)

        if(NOT rlimgui_POPULATED)
            FetchContent_Populate(rlImGui)
        endif()

        set(PS2X_RLIMGUI_SOURCE_DIR "${rlimgui_SOURCE_DIR}")

        add_library(rlImGui STATIC
            "${PS2X_RLIMGUI_SOURCE_DIR}/rlImGui.cpp"
        )
        target_include_directories(rlImGui PUBLIC "${PS2X_RLIMGUI_SOURCE_DIR}")
        target_link_libraries(rlImGui PUBLIC raylib imgui)
    endif()
endif()

add_library(ps2_host_backend INTERFACE)

set(PS2X_DEFAULT_BOOT_ELF_DEFINE "")

if(PS2X_DEFAULT_BOOT_ELF)
    set(PS2X_DEFAULT_BOOT_ELF_DEFINE "${PS2X_DEFAULT_BOOT_ELF}")
    string(REPLACE "\\" "\\\\" PS2X_DEFAULT_BOOT_ELF_DEFINE "${PS2X_DEFAULT_BOOT_ELF_DEFINE}")
    string(REPLACE "\"" "\\\"" PS2X_DEFAULT_BOOT_ELF_DEFINE "${PS2X_DEFAULT_BOOT_ELF_DEFINE}")
endif()

if(PS2X_IS_VITA)
    set(PS2X_VITA_PREFIX "${PS2X_VITASDK}/arm-vita-eabi")
    set(PS2X_VITA_EXTRA_INCLUDE_DIRS "" CACHE STRING "Extra include directories for Vita host dependencies")
    set(PS2X_VITA_LIBRARY_DIR "${PS2X_VITA_PREFIX}/lib")
    set(PS2X_VITA_REQUIRED_LIBRARY_NAMES
        raylib
        SDL2
        OpenSLES
        taihen_stub
        SceAppMgr_stub
        SceCtrl_stub
        SceGxm_stub
        SceCommonDialog_stub
        SceLibKernel_stub
        SceAudio_stub
        SceTouch_stub
        SceHid_stub
        SceMotion_stub
        SceSysmodule_stub
        SceIofilemgr_stub
        SceNetCtl_stub
        SceNet_stub
        SceDisplay_stub
        SceAppUtil_stub
        SceAudioIn_stub
        ScePower_stub
        SceProcessmgr_stub
        SceIme_stub
        libIMGEGL_stub_weak
        libgpu_es4_ext_stub_weak
        libGLESv2_stub_weak
        libGL_stub_weak
        libGLESv1_CM_stub_weak
    )

    set(PS2X_VITA_INCLUDE_DIRS
        "${PS2X_VITA_PREFIX}/include"
    )

    foreach(PS2X_VITA_OPTIONAL_INCLUDE_DIR IN ITEMS
        "${PS2X_VITA_PREFIX}/include/raylib"
        "${PS2X_VITA_PREFIX}/include/SDL2")
        if(EXISTS "${PS2X_VITA_OPTIONAL_INCLUDE_DIR}")
            list(APPEND PS2X_VITA_INCLUDE_DIRS "${PS2X_VITA_OPTIONAL_INCLUDE_DIR}")
        endif()
    endforeach()

    if(PS2X_VITA_EXTRA_INCLUDE_DIRS)
        list(APPEND PS2X_VITA_INCLUDE_DIRS ${PS2X_VITA_EXTRA_INCLUDE_DIRS})
    endif()

    if(NOT EXISTS "${PS2X_VITA_PREFIX}/include/SDL2/SDL.h")
        message(FATAL_ERROR
            "Missing SDL2 headers under ${PS2X_VITA_PREFIX}/include/SDL2. "
            "Quenom/raylib-5.5-vita requires SDL2 with PVR support installed into VitaSDK.")
    endif()

    if(NOT EXISTS "${PS2X_VITA_LIBRARY_DIR}")
        message(FATAL_ERROR "Missing Vita library directory: ${PS2X_VITA_LIBRARY_DIR}")
    endif()

    function(ps2x_find_vita_library out_var library_name)
        string(MAKE_C_IDENTIFIER "${library_name}" library_id)
        set(cache_var "PS2X_VITA_LIB_${library_id}")

        find_library(${cache_var}
            NAMES "${library_name}" "${library_name}.a" "lib${library_name}.a"
            PATHS "${PS2X_VITA_LIBRARY_DIR}"
            NO_DEFAULT_PATH
        )

        if(NOT ${cache_var})
            message(FATAL_ERROR
                "Could not find Vita library '${library_name}' under ${PS2X_VITA_LIBRARY_DIR}. "
                "Install Quenom/raylib-5.5-vita and its SDL2/PVR dependencies into VitaSDK first.")
        endif()

        set(${out_var} "${${cache_var}}" PARENT_SCOPE)
    endfunction()

    set(PS2X_VITA_RESOLVED_LIBRARIES "")

    foreach(PS2X_VITA_LIBRARY_NAME IN LISTS PS2X_VITA_REQUIRED_LIBRARY_NAMES)
        ps2x_find_vita_library(PS2X_VITA_LIBRARY_PATH "${PS2X_VITA_LIBRARY_NAME}")
        list(APPEND PS2X_VITA_RESOLVED_LIBRARIES "${PS2X_VITA_LIBRARY_PATH}")
    endforeach()

    target_compile_definitions(ps2_host_backend INTERFACE PLATFORM_VITA)
    target_include_directories(ps2_host_backend INTERFACE ${PS2X_VITA_INCLUDE_DIRS})
    target_link_libraries(ps2_host_backend INTERFACE
        ${PS2X_VITA_RESOLVED_LIBRARIES}
        m
        c
        pthread
    )
else()
    target_link_libraries(ps2_host_backend INTERFACE raylib)

    if(PS2X_IS_ANDROID)
        target_link_libraries(ps2_host_backend INTERFACE log android)
    endif()
endif()

if(PS2X_IS_ANDROID)
    set(PS2X_ENABLE_FFMPEG_DEFAULT OFF)
else()
    set(PS2X_ENABLE_FFMPEG_DEFAULT ON)
endif()

option(PS2X_ENABLE_FFMPEG "Enable FFmpeg-backed MPEG video decoding" ${PS2X_ENABLE_FFMPEG_DEFAULT})

if(NOT PS2X_ENABLE_FFMPEG)
    message(STATUS "FFmpeg disabled; MPEG video decode falls back to stub frames")
    add_library(ffmpeg INTERFACE)
elseif(WIN32)
    include(ExternalProject)

    set(FFMPEG_PREBUILT_TAG "n7.1-241205")
    set(FFMPEG_PREBUILT_URL
        "https://github.com/System233/ffmpeg-msvc-prebuilt/releases/download/${FFMPEG_PREBUILT_TAG}/ffmpeg-${FFMPEG_PREBUILT_TAG}-lgpl-amd64-shared.zip")

    set(FFMPEG_PREFIX_DIR "${CMAKE_BINARY_DIR}/ThirdParty/ffmpeg-prefix")
    set(FFMPEG_SOURCE_DIR "${FFMPEG_PREFIX_DIR}/src/ffmpeg_external")
    set(FFMPEG_INCLUDE_DIR "${FFMPEG_SOURCE_DIR}/include")
    set(FFMPEG_LIB_DIR "${FFMPEG_SOURCE_DIR}/bin")
    set(FFMPEG_BIN_DIR "${FFMPEG_SOURCE_DIR}/bin")

    ExternalProject_Add(ffmpeg_external
        URL "${FFMPEG_PREBUILT_URL}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        PREFIX "${FFMPEG_PREFIX_DIR}"
        CONFIGURE_COMMAND ""
        BUILD_COMMAND ""
        INSTALL_COMMAND ""
        BUILD_BYPRODUCTS
        "${FFMPEG_LIB_DIR}/avcodec.lib"
        "${FFMPEG_LIB_DIR}/avformat.lib"
        "${FFMPEG_LIB_DIR}/avutil.lib"
        "${FFMPEG_LIB_DIR}/swresample.lib"
        "${FFMPEG_LIB_DIR}/swscale.lib"
    )

    # Link against the import libraries shipped with the Windows DLLs.
    add_library(ffmpeg_avcodec STATIC IMPORTED GLOBAL)
    set_target_properties(ffmpeg_avcodec PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_LIB_DIR}/avcodec.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
    )
    add_dependencies(ffmpeg_avcodec ffmpeg_external)

    add_library(ffmpeg_avformat STATIC IMPORTED GLOBAL)
    set_target_properties(ffmpeg_avformat PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_LIB_DIR}/avformat.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
    )
    add_dependencies(ffmpeg_avformat ffmpeg_external)

    add_library(ffmpeg_avutil STATIC IMPORTED GLOBAL)
    set_target_properties(ffmpeg_avutil PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_LIB_DIR}/avutil.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
    )
    add_dependencies(ffmpeg_avutil ffmpeg_external)

    add_library(ffmpeg_swresample STATIC IMPORTED GLOBAL)
    set_target_properties(ffmpeg_swresample PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_LIB_DIR}/swresample.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
    )
    add_dependencies(ffmpeg_swresample ffmpeg_external)

    add_library(ffmpeg_swscale STATIC IMPORTED GLOBAL)
    set_target_properties(ffmpeg_swscale PROPERTIES
        IMPORTED_LOCATION "${FFMPEG_LIB_DIR}/swscale.lib"
        INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
    )
    add_dependencies(ffmpeg_swscale ffmpeg_external)

    add_library(ffmpeg INTERFACE)
    target_link_libraries(ffmpeg INTERFACE
        ffmpeg_avcodec
        ffmpeg_avformat
        ffmpeg_avutil
        ffmpeg_swresample
        ffmpeg_swscale
        bcrypt
        secur32
        ws2_32
        user32
        advapi32
        ole32
        shell32
    )

    set(PS2X_FFMPEG_BIN_DIR "${FFMPEG_BIN_DIR}" CACHE INTERNAL "Directory containing FFmpeg runtime DLLs")
    set(PS2X_COPY_FFMPEG_DLLS_SCRIPT
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/CopyFfmpegDlls.cmake"
        CACHE INTERNAL
        "Script used to stage FFmpeg runtime DLLs beside executables")
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET GLOBAL
        libavcodec
        libavformat
        libavutil
        libswresample
        libswscale
    )

    add_library(ffmpeg INTERFACE)
    target_link_libraries(ffmpeg INTERFACE PkgConfig::FFMPEG)
endif()

function(ps2x_stage_ffmpeg_runtime_dlls target_name)
    if(NOT WIN32)
        return()
    endif()

    if(NOT PS2X_FFMPEG_BIN_DIR OR NOT PS2X_COPY_FFMPEG_DLLS_SCRIPT)
        return()
    endif()

    if(TARGET ffmpeg_external)
        add_dependencies(${target_name} ffmpeg_external)
    endif()

    add_custom_command(
        TARGET ${target_name} POST_BUILD
        COMMAND "${CMAKE_COMMAND}"
        "-Dsource_dir=${PS2X_FFMPEG_BIN_DIR}"
        "-Ddest_dir=$<TARGET_FILE_DIR:${target_name}>"
        -P "${PS2X_COPY_FFMPEG_DLLS_SCRIPT}"
        VERBATIM
    )
endfunction()

add_library(ps2_runtime STATIC
    src/lib/game_overrides.cpp
    src/lib/gs/ps2_gif_arbiter.cpp
    src/lib/ps2_audio.cpp
    src/lib/ps2_audio_vag.cpp
    src/lib/ps2_spu2_audio.cpp
    src/lib/gs/ps2_gs_memory.cpp
    src/lib/gs/gs_frontend.cpp
    src/lib/gs/gs_cpu_backend.cpp
    src/lib/gs/ps2_vk_backend.cpp
    src/lib/gs/ps2_vk_gs_backend.cpp
    src/lib/ps2_iop_host.cpp
    src/lib/ps2_memory.cpp
    src/lib/ps2_pad.cpp
    src/lib/ps2_rom_device.cpp
    src/lib/ps2_vfs.cpp
    src/lib/ps2_dcall.cpp
    src/lib/ps2_runtime.cpp
    src/lib/ps2_vif1_interpreter.cpp
    src/lib/vu/ps2_vu1_core.cpp
    src/lib/vu/ps2_vu1_upper.cpp
    src/lib/vu/ps2_vu1_lower.cpp
    src/lib/vu/generated/vu1_native_exec_0.cpp
    src/lib/vu/generated/vu1_native_exec_1.cpp
    src/lib/vu/generated/vu1_native_exec_2.cpp
    src/lib/vu/generated/vu1_native_exec_3.cpp
    src/lib/vu/generated/vu1_native_dispatch.cpp
    src/lib/vu/generated/vu1_hot_blocks.cpp
    src/lib/vu/generated/vu1_hot_blocks_t4020.cpp
    src/lib/vu/generated/vu1_native_exec_t4020.cpp
    src/lib/vu/generated/vu0_native_exec_0.cpp
    src/lib/vu/generated/vu0_native_dispatch.cpp
    src/lib/vu/generated/vu0_hot_blocks.cpp
    src/lib/games_database.cpp
    src/lib/probe_prof.cpp
    src/lib/decomp/ee_gfx_decomp.cpp # DECOMP-BM
    src/lib/dev/dev_console.cpp # FEAT-DF
    src/lib/dev/lean_ab.cpp # DEV-TP1
    src/lib/dev/free_cam.cpp # FEAT-FREECAM
    src/lib/dev/char_select.cpp # FEAT-CS1
    src/lib/dev/select_room.cpp # FEAT-SEL1
    src/lib/dev/loading_screen.cpp # FEAT-LS2
    src/lib/dev/player_registry.cpp # FEAT-PM2
    src/lib/render/rd_view.cpp # FEAT-RD1
    src/lib/render/rd_enhance_profile.cpp # FEAT-ENH3
    src/lib/render/rd_lamps.cpp # FEAT-LAMP
    src/lib/render/rd_grass.cpp # FEAT-GRASS
    src/lib/render/rd_bounce.cpp # FEAT-BOUNCE
    src/lib/render/rd_scenery_decode.cpp # FEAT-SCN1
    src/lib/render/rd_scenery.cpp # FEAT-SCN1
    src/lib/render/rd_gfx_gl.cpp # RDG1
    src/lib/config/ps2x_config.cpp # FEAT-CFG
    src/lib/platform/ps2x_discord.cpp # FEAT-DRP
    src/lib/render/rd_texture.cpp # FEAT-RD3
    src/lib/render/rd_memprobe.cpp # PROBE-T94
)

if(MSVC) # DEV-FAIR1
    set_source_files_properties(src/lib/dev/lean_ab.cpp PROPERTIES COMPILE_OPTIONS "/GL-;/fp:precise")
endif() # DEV-FAIR1

if(PS2X_ENABLE_SDL3 AND NOT PS2X_IS_ANDROID AND NOT PS2X_IS_VITA) # SDL-PLAT
    target_sources(ps2_runtime PRIVATE src/lib/platform/ps2_sdl_platform.cpp) # SDL-PLAT
    target_sources(ps2_runtime PRIVATE src/lib/render/rd_gfx_vk.cpp) # RDG2
    target_link_libraries(ps2_runtime PRIVATE SDL3::SDL3-static) # SDL-PLAT
    target_compile_definitions(ps2_runtime PRIVATE PS2X_HAS_SDL3=1) # SDL-PLAT
    target_sources(ps2_runtime PRIVATE src/lib/render/rd_fsr_vk.cpp) # FEAT-FSR2
    # FEAT-FSR2: optional FidelityFX SDK 1.1.4; only rd_fsr_vk.cpp sees it, the DLL is loaded at runtime
    set(PS2X_FFX_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../external/fsr/sdk" CACHE PATH "FidelityFX SDK for FSR frame generation")
    if(WIN32 AND EXISTS "${PS2X_FFX_SDK}/ffx-api/include/ffx_api/ffx_api.h") # FEAT-FSR2
        set_property(SOURCE src/lib/render/rd_fsr_vk.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${PS2X_FFX_SDK}/ffx-api/include")
        set_property(SOURCE src/lib/render/rd_fsr_vk.cpp APPEND PROPERTY COMPILE_DEFINITIONS PS2X_HAS_FFX=1)
    endif() # FEAT-FSR2
endif() # SDL-PLAT

if(PS2X_ENABLE_RUNTIME_LOGS)
    target_compile_definitions(ps2_runtime PUBLIC
        PS2_RUNTIME_LOGS=1
    )
endif()

if(PS2X_ENABLE_AGRESSIVE_LOGS)
    target_compile_definitions(ps2_runtime PUBLIC
        AGRESSIVE_LOGS=1
        PS2_FUNCTION_LOG_TRACKER=1
    )
endif()

if(PS2X_ENABLE_IOP_RPC_TRACE)
    target_compile_definitions(ps2_runtime PUBLIC
        PS2X_ENABLE_IOP_RPC_TRACE=1
    )
else()
    target_compile_definitions(ps2_runtime PUBLIC
        PS2X_ENABLE_IOP_RPC_TRACE=0
    )
endif()

if(PS2X_STRICT_RETURN_DIAGNOSTICS)
    target_compile_definitions(ps2_runtime PUBLIC
        PS2X_STRICT_RETURN_DIAGNOSTICS=1
    )
endif()

target_compile_definitions(ps2_runtime PRIVATE
    PS2X_HAS_FFMPEG=$<BOOL:${PS2X_ENABLE_FFMPEG}>
)

file(GLOB_RECURSE KERNEL_SRC_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/lib/Kernel/*.cpp"
)

target_sources(ps2_runtime PRIVATE
    ${KERNEL_SRC_FILES}
)

file(GLOB RUNNER_SRC_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/runner/*.cpp"
)

set(RUNNER_MAIN_CPP "${CMAKE_CURRENT_SOURCE_DIR}/src/runner/main.cpp")
set(ROOT_MAIN_CPP "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")

if(EXISTS "${RUNNER_MAIN_CPP}")
    list(APPEND RUNNER_SRC_FILES "${RUNNER_MAIN_CPP}")
elseif(EXISTS "${ROOT_MAIN_CPP}")
    list(APPEND RUNNER_SRC_FILES "${ROOT_MAIN_CPP}")
endif()

if(PS2X_IS_ANDROID)
    add_library(ps2EntryRunner SHARED
        ${RUNNER_SRC_FILES}
    )

    target_link_options(ps2EntryRunner PRIVATE "-Wl,--undefined=ANativeActivity_onCreate")
else()
    add_executable(ps2EntryRunner
        ${RUNNER_SRC_FILES}
    )
endif()

if(PS2X_ENABLE_RUNNER_UNITY_BUILD)
    set_target_properties(ps2EntryRunner PROPERTIES
        UNITY_BUILD ON
        UNITY_BUILD_BATCH_SIZE "${PS2X_RUNNER_UNITY_BUILD_BATCH_SIZE}"
    )
endif()

if(PS2X_ENABLE_RUNNER_PCH)
    set(PS2X_RUNNER_PCH_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_runtime_macros.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_runtime.h"
    )

    foreach(PS2X_RUNNER_GENERATED_HEADER IN ITEMS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_recompiled_functions.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_recompiled_stubs.h")
        if(EXISTS "${PS2X_RUNNER_GENERATED_HEADER}")
            list(APPEND PS2X_RUNNER_PCH_HEADERS "${PS2X_RUNNER_GENERATED_HEADER}")
        endif()
    endforeach()

    list(APPEND PS2X_RUNNER_PCH_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_syscalls.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/ps2_stubs.h"
    )

    target_precompile_headers(ps2EntryRunner PRIVATE ${PS2X_RUNNER_PCH_HEADERS})
endif()

if(PS2X_DEFAULT_BOOT_ELF_DEFINE)
    target_compile_definitions(ps2EntryRunner PRIVATE
        PS2X_DEFAULT_BOOT_ELF="${PS2X_DEFAULT_BOOT_ELF_DEFINE}"
    )
endif()

if(MSVC)
    target_compile_options(ps2EntryRunner PRIVATE /FS)
endif()

target_include_directories(ps2_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src/lib/Kernel
)

find_package(Vulkan REQUIRED) # PERF-VK: GS Vulkan backend (docs/VULKAN_PLAN.md)
target_link_libraries(ps2_runtime PRIVATE Vulkan::Vulkan)

if(PS2X_ENABLE_SDL3 AND PS2X_ENABLE_DEBUG_UI AND NOT PS2X_IS_ANDROID AND NOT PS2X_IS_VITA) # DBG1
    target_sources(imgui PRIVATE # DBG1
        "${PS2X_IMGUI_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp" # DBG1
        "${PS2X_IMGUI_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp" # DBG1
    ) # DBG1
    target_link_libraries(imgui PRIVATE SDL3::SDL3-static Vulkan::Vulkan) # DBG1
    target_link_libraries(ps2_runtime PRIVATE imgui) # DBG1
    target_compile_definitions(ps2_runtime PRIVATE PS2X_HAS_IMGUI=1) # DBG1
endif() # DBG1
target_link_libraries(ps2_runtime PUBLIC ps2_host_backend ffmpeg ps2_iop)
if(WIN32) # PROBE-M14
    target_link_libraries(ps2_runtime PRIVATE dbghelp) # PROBE-M14
endif() # PROBE-M14
target_link_libraries(ps2EntryRunner
    PRIVATE
    ps2_runtime
)

if(PS2X_ENABLE_SDL3 AND NOT PS2X_IS_ANDROID AND NOT PS2X_IS_VITA) # RDG2
    set(PS2X_RD_GLSLC "${Vulkan_GLSLC_EXECUTABLE}") # RDG2
    if(NOT PS2X_RD_GLSLC) # RDG2
        find_program(PS2X_RD_GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "C:/VulkanSDK/1.4.363.0/Bin") # RDG2
    endif() # RDG2
    if(PS2X_RD_GLSLC) # RDG2
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shaders") # RDG2
        set(PS2X_RD_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/rd.vert.spv") # RDG2
        set(PS2X_RD_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/rd.frag.spv") # RDG2
        set(PS2X_FX_FULL_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/fx_full.vert.spv") # FEAT-ENH1
        set(PS2X_FX_COMPOSITE_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_composite.frag.spv") # FEAT-ENH1
        add_custom_command( # RDG2
            OUTPUT "${PS2X_RD_VERT_SPV}" # RDG2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rd.vert" -o "${PS2X_RD_VERT_SPV}" # RDG2 FIX-RDG3C
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rd.vert" # RDG2
            COMMENT "Compiling rd.vert -> rd.vert.spv" # RDG2
            VERBATIM # RDG2
        ) # RDG2
        add_custom_command( # RDG2
            OUTPUT "${PS2X_RD_FRAG_SPV}" # RDG2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rd.frag" -o "${PS2X_RD_FRAG_SPV}" # RDG2 FIX-RDG3C
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/rd.frag" # RDG2
            COMMENT "Compiling rd.frag -> rd.frag.spv" # RDG2
            VERBATIM # RDG2
        ) # RDG2
        add_custom_command( # FEAT-ENH1
            OUTPUT "${PS2X_FX_FULL_VERT_SPV}" # FEAT-ENH1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_full.vert" -o "${PS2X_FX_FULL_VERT_SPV}" # FEAT-ENH1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_full.vert" # FEAT-ENH1
            COMMENT "Compiling fx_full.vert -> fx_full.vert.spv" # FEAT-ENH1
            VERBATIM # FEAT-ENH1
        ) # FEAT-ENH1
        add_custom_command( # FEAT-ENH1
            OUTPUT "${PS2X_FX_COMPOSITE_FRAG_SPV}" # FEAT-ENH1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_composite.frag" -o "${PS2X_FX_COMPOSITE_FRAG_SPV}" # FEAT-ENH1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_composite.frag" # FEAT-ENH1
            COMMENT "Compiling fx_composite.frag -> fx_composite.frag.spv" # FEAT-ENH1
            VERBATIM # FEAT-ENH1
        ) # FEAT-ENH1
        set(PS2X_FX_DEBUG_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_debug.frag.spv") # FEAT-ENH2
        set(PS2X_FX_DEBUG_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_debug_ms.frag.spv") # FEAT-ENH2
        add_custom_command( # FEAT-ENH2
            OUTPUT "${PS2X_FX_DEBUG_FRAG_SPV}" # FEAT-ENH2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_debug.frag" -o "${PS2X_FX_DEBUG_FRAG_SPV}" # FEAT-ENH2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_debug.frag" # FEAT-ENH2
            COMMENT "Compiling fx_debug.frag -> fx_debug.frag.spv" # FEAT-ENH2
            VERBATIM # FEAT-ENH2
        ) # FEAT-ENH2
        add_custom_command( # FEAT-ENH2
            OUTPUT "${PS2X_FX_DEBUG_MS_FRAG_SPV}" # FEAT-ENH2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_debug.frag" -o "${PS2X_FX_DEBUG_MS_FRAG_SPV}" # FEAT-ENH2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_debug.frag" # FEAT-ENH2
            COMMENT "Compiling fx_debug.frag -> fx_debug_ms.frag.spv" # FEAT-ENH2
            VERBATIM # FEAT-ENH2
        ) # FEAT-ENH2
        set(PS2X_FX_EFFECTS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_effects.frag.spv") # FEAT-ENH4
        add_custom_command( # FEAT-ENH4
            OUTPUT "${PS2X_FX_EFFECTS_FRAG_SPV}" # FEAT-ENH4
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_effects.frag" -o "${PS2X_FX_EFFECTS_FRAG_SPV}" # FEAT-ENH4
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_effects.frag" # FEAT-ENH4
            COMMENT "Compiling fx_effects.frag -> fx_effects.frag.spv" # FEAT-ENH4
            VERBATIM # FEAT-ENH4
        ) # FEAT-ENH4
        set(PS2X_FX_EFFECTS_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_effects_ms.frag.spv") # FEAT-ENH4
        add_custom_command( # FEAT-ENH4
            OUTPUT "${PS2X_FX_EFFECTS_MS_FRAG_SPV}" # FEAT-ENH4
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_effects.frag" -o "${PS2X_FX_EFFECTS_MS_FRAG_SPV}" # FEAT-ENH4
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_effects.frag" # FEAT-ENH4
            COMMENT "Compiling fx_effects.frag -> fx_effects_ms.frag.spv" # FEAT-ENH4
            VERBATIM # FEAT-ENH4
        ) # FEAT-ENH4
        set(PS2X_FX_SHIST_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_shist.frag.spv") # FIX-SCN22
        add_custom_command( # FIX-SCN22
            OUTPUT "${PS2X_FX_SHIST_FRAG_SPV}" # FIX-SCN22
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_shist.frag" -o "${PS2X_FX_SHIST_FRAG_SPV}" # FIX-SCN22
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_shist.frag" # FIX-SCN22
            COMMENT "Compiling fx_shist.frag -> fx_shist.frag.spv" # FIX-SCN22
            VERBATIM # FIX-SCN22
        ) # FIX-SCN22
        set(PS2X_FX_SHIST_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_shist_ms.frag.spv") # FIX-SCN22
        add_custom_command( # FIX-SCN22
            OUTPUT "${PS2X_FX_SHIST_MS_FRAG_SPV}" # FIX-SCN22
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_shist.frag" -o "${PS2X_FX_SHIST_MS_FRAG_SPV}" # FIX-SCN22
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_shist.frag" # FIX-SCN22
            COMMENT "Compiling fx_shist.frag -> fx_shist_ms.frag.spv" # FIX-SCN22
            VERBATIM # FIX-SCN22
        ) # FIX-SCN22
        set(PS2X_FOG_LIGHT_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fog_light.frag.spv") # FEAT-VOLFOG
        add_custom_command( # FEAT-VOLFOG
            OUTPUT "${PS2X_FOG_LIGHT_FRAG_SPV}" # FEAT-VOLFOG
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fog_light.frag" -o "${PS2X_FOG_LIGHT_FRAG_SPV}" # FEAT-VOLFOG
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fog_light.frag" # FEAT-VOLFOG
            COMMENT "Compiling fog_light.frag -> fog_light.frag.spv" # FEAT-VOLFOG
            VERBATIM # FEAT-VOLFOG
        ) # FEAT-VOLFOG
        set(PS2X_FOG_INTEGRATE_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fog_integrate.frag.spv") # FEAT-VOLFOG
        add_custom_command( # FEAT-VOLFOG
            OUTPUT "${PS2X_FOG_INTEGRATE_FRAG_SPV}" # FEAT-VOLFOG
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fog_integrate.frag" -o "${PS2X_FOG_INTEGRATE_FRAG_SPV}" # FEAT-VOLFOG
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fog_integrate.frag" # FEAT-VOLFOG
            COMMENT "Compiling fog_integrate.frag -> fog_integrate.frag.spv" # FEAT-VOLFOG
            VERBATIM # FEAT-VOLFOG
        ) # FEAT-VOLFOG
        set(PS2X_FX_BLOOM_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_bloom.frag.spv") # FIX-ATMO2
        add_custom_command( # FIX-ATMO2
            OUTPUT "${PS2X_FX_BLOOM_FRAG_SPV}" # FIX-ATMO2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_bloom.frag" -o "${PS2X_FX_BLOOM_FRAG_SPV}" # FIX-ATMO2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_bloom.frag" # FIX-ATMO2
            COMMENT "Compiling fx_bloom.frag -> fx_bloom.frag.spv" # FIX-ATMO2
            VERBATIM # FIX-ATMO2
        ) # FIX-ATMO2
        set(PS2X_FX_SUN_VIS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_sun_vis.frag.spv") # FIX-SUN1
        add_custom_command( # FIX-SUN1
            OUTPUT "${PS2X_FX_SUN_VIS_FRAG_SPV}" # FIX-SUN1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_sun_vis.frag" -o "${PS2X_FX_SUN_VIS_FRAG_SPV}" # FIX-SUN1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_sun_vis.frag" # FIX-SUN1
            COMMENT "Compiling fx_sun_vis.frag -> fx_sun_vis.frag.spv" # FIX-SUN1
            VERBATIM # FIX-SUN1
        ) # FIX-SUN1
        set(PS2X_FX_SUN_APPLY_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_sun_apply.frag.spv") # FIX-SUN1
        add_custom_command( # FIX-SUN1
            OUTPUT "${PS2X_FX_SUN_APPLY_FRAG_SPV}" # FIX-SUN1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_sun_apply.frag" -o "${PS2X_FX_SUN_APPLY_FRAG_SPV}" # FIX-SUN1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_sun_apply.frag" # FIX-SUN1
            COMMENT "Compiling fx_sun_apply.frag -> fx_sun_apply.frag.spv" # FIX-SUN1
            VERBATIM # FIX-SUN1
        ) # FIX-SUN1
        set(PS2X_FX_MOTION_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_motion.frag.spv") # FEAT-FSR1
        add_custom_command( # FEAT-FSR1
            OUTPUT "${PS2X_FX_MOTION_FRAG_SPV}" # FEAT-FSR1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_motion.frag" -o "${PS2X_FX_MOTION_FRAG_SPV}" # FEAT-FSR1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_motion.frag" # FEAT-FSR1
            COMMENT "Compiling fx_motion.frag -> fx_motion.frag.spv" # FEAT-FSR1
            VERBATIM # FEAT-FSR1
        ) # FEAT-FSR1
        set(PS2X_FX_MOTION_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/fx_motion_ms.frag.spv") # FEAT-FSR1
        add_custom_command( # FEAT-FSR1
            OUTPUT "${PS2X_FX_MOTION_MS_FRAG_SPV}" # FEAT-FSR1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_motion.frag" -o "${PS2X_FX_MOTION_MS_FRAG_SPV}" # FEAT-FSR1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/fx_motion.frag" # FEAT-FSR1
            COMMENT "Compiling fx_motion.frag -> fx_motion_ms.frag.spv" # FEAT-FSR1
            VERBATIM # FEAT-FSR1
        ) # FEAT-FSR1
        set(PS2X_SCENERY_LINES_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/scenery_lines.vert.spv") # FEAT-SCN2
        add_custom_command( # FEAT-SCN2
            OUTPUT "${PS2X_SCENERY_LINES_VERT_SPV}" # FEAT-SCN2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_lines.vert" -o "${PS2X_SCENERY_LINES_VERT_SPV}" # FEAT-SCN2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_lines.vert" # FEAT-SCN2
            COMMENT "Compiling scenery_lines.vert -> scenery_lines.vert.spv" # FEAT-SCN2
            VERBATIM # FEAT-SCN2
        ) # FEAT-SCN2
        set(PS2X_SCENERY_LINES_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/scenery_lines.frag.spv") # FEAT-SCN2
        add_custom_command( # FEAT-SCN2
            OUTPUT "${PS2X_SCENERY_LINES_FRAG_SPV}" # FEAT-SCN2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_lines.frag" -o "${PS2X_SCENERY_LINES_FRAG_SPV}" # FEAT-SCN2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_lines.frag" # FEAT-SCN2
            COMMENT "Compiling scenery_lines.frag -> scenery_lines.frag.spv" # FEAT-SCN2
            VERBATIM # FEAT-SCN2
        ) # FEAT-SCN2
        set(PS2X_SCENERY_SUN_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/scenery_sun.vert.spv") # FEAT-SCN4
        add_custom_command( # FEAT-SCN4
            OUTPUT "${PS2X_SCENERY_SUN_VERT_SPV}" # FEAT-SCN4
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_sun.vert" -o "${PS2X_SCENERY_SUN_VERT_SPV}" # FEAT-SCN4
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_sun.vert" # FEAT-SCN4
            COMMENT "Compiling scenery_sun.vert -> scenery_sun.vert.spv" # FEAT-SCN4
            VERBATIM # FEAT-SCN4
        ) # FEAT-SCN4
        set(PS2X_SCENERY_CASTER_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/scenery_caster.vert.spv") # FEAT-SCN7
        add_custom_command( # FEAT-SCN7
            OUTPUT "${PS2X_SCENERY_CASTER_VERT_SPV}" # FEAT-SCN7
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_caster.vert" -o "${PS2X_SCENERY_CASTER_VERT_SPV}" # FEAT-SCN7
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_caster.vert" # FEAT-SCN7
            COMMENT "Compiling scenery_caster.vert -> scenery_caster.vert.spv" # FEAT-SCN7
            VERBATIM # FEAT-SCN7
        ) # FEAT-SCN7
        set(PS2X_SCENERY_CASTER_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/scenery_caster.frag.spv") # FEAT-SCN7
        add_custom_command( # FEAT-SCN7
            OUTPUT "${PS2X_SCENERY_CASTER_FRAG_SPV}" # FEAT-SCN7
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_caster.frag" -o "${PS2X_SCENERY_CASTER_FRAG_SPV}" # FEAT-SCN7
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/scenery_caster.frag" # FEAT-SCN7
            COMMENT "Compiling scenery_caster.frag -> scenery_caster.frag.spv" # FEAT-SCN7
            VERBATIM # FEAT-SCN7
        ) # FEAT-SCN7
        set(PS2X_GRASS_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/grass.vert.spv") # FEAT-GRASS
        add_custom_command( # FEAT-GRASS
            OUTPUT "${PS2X_GRASS_VERT_SPV}" # FEAT-GRASS
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.vert" -o "${PS2X_GRASS_VERT_SPV}" # FEAT-GRASS
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.vert" # FEAT-GRASS
            COMMENT "Compiling grass.vert -> grass.vert.spv" # FEAT-GRASS
            VERBATIM # FEAT-GRASS
        ) # FEAT-GRASS
        set(PS2X_GRASS_MS_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/grass_ms.vert.spv") # FEAT-GRASSSOFT
        add_custom_command( # FEAT-GRASSSOFT
            OUTPUT "${PS2X_GRASS_MS_VERT_SPV}" # FEAT-GRASSSOFT
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.vert" -o "${PS2X_GRASS_MS_VERT_SPV}" # FEAT-GRASSSOFT
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.vert" # FEAT-GRASSSOFT
            COMMENT "Compiling grass.vert -> grass_ms.vert.spv" # FEAT-GRASSSOFT
            VERBATIM # FEAT-GRASSSOFT
        ) # FEAT-GRASSSOFT
        set(PS2X_GRASS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/grass.frag.spv") # FEAT-GRASS
        add_custom_command( # FEAT-GRASS
            OUTPUT "${PS2X_GRASS_FRAG_SPV}" # FEAT-GRASS
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.frag" -o "${PS2X_GRASS_FRAG_SPV}" # FEAT-GRASS
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.frag" # FEAT-GRASS
            COMMENT "Compiling grass.frag -> grass.frag.spv" # FEAT-GRASS
            VERBATIM # FEAT-GRASS
        ) # FEAT-GRASS
        set(PS2X_GRASS_MASK_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/grass_mask.frag.spv") # FEAT-GRASSMASK
        add_custom_command( # FEAT-GRASSMASK
            OUTPUT "${PS2X_GRASS_MASK_FRAG_SPV}" # FEAT-GRASSMASK
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass_mask.frag" -o "${PS2X_GRASS_MASK_FRAG_SPV}" # FEAT-GRASSMASK
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass_mask.frag" # FEAT-GRASSMASK
            COMMENT "Compiling grass_mask.frag -> grass_mask.frag.spv" # FEAT-GRASSMASK
            VERBATIM # FEAT-GRASSMASK
        ) # FEAT-GRASSMASK
        set(PS2X_GRASS_MASK_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/grass_mask_ms.frag.spv") # FEAT-GRASSMASK
        add_custom_command( # FEAT-GRASSMASK
            OUTPUT "${PS2X_GRASS_MASK_MS_FRAG_SPV}" # FEAT-GRASSMASK
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass_mask.frag" -o "${PS2X_GRASS_MASK_MS_FRAG_SPV}" # FEAT-GRASSMASK
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass_mask.frag" # FEAT-GRASSMASK
            COMMENT "Compiling grass_mask.frag -> grass_mask_ms.frag.spv" # FEAT-GRASSMASK
            VERBATIM # FEAT-GRASSMASK
        ) # FEAT-GRASSMASK
        set(PS2X_RELIEF_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/relief.vert.spv") # FEAT-RELIEF
        add_custom_command( # FEAT-RELIEF
            OUTPUT "${PS2X_RELIEF_VERT_SPV}" # FEAT-RELIEF
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.vert" -o "${PS2X_RELIEF_VERT_SPV}" # FEAT-RELIEF
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.vert" # FEAT-RELIEF
            COMMENT "Compiling relief.vert -> relief.vert.spv" # FEAT-RELIEF
            VERBATIM # FEAT-RELIEF
        ) # FEAT-RELIEF
        set(PS2X_RELIEF_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/relief.frag.spv") # FEAT-RELIEF
        add_custom_command( # FEAT-RELIEF
            OUTPUT "${PS2X_RELIEF_FRAG_SPV}" # FEAT-RELIEF
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.frag" -o "${PS2X_RELIEF_FRAG_SPV}" # FEAT-RELIEF
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.frag" # FEAT-RELIEF
            COMMENT "Compiling relief.frag -> relief.frag.spv" # FEAT-RELIEF
            VERBATIM # FEAT-RELIEF
        ) # FEAT-RELIEF
        set(PS2X_RELIEF_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/relief_ms.frag.spv") # FEAT-RELIEF
        add_custom_command( # FEAT-RELIEF
            OUTPUT "${PS2X_RELIEF_MS_FRAG_SPV}" # FEAT-RELIEF
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.frag" -o "${PS2X_RELIEF_MS_FRAG_SPV}" # FEAT-RELIEF
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/relief.frag" # FEAT-RELIEF
            COMMENT "Compiling relief.frag -> relief_ms.frag.spv" # FEAT-RELIEF
            VERBATIM # FEAT-RELIEF
        ) # FEAT-RELIEF
        set(PS2X_DOF_FOCUS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_focus.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_FOCUS_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_focus.frag" -o "${PS2X_DOF_FOCUS_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_focus.frag" # FEAT-DOF1
            COMMENT "Compiling dof_focus.frag -> dof_focus.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_FOCUS_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_focus_ms.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_FOCUS_MS_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_focus.frag" -o "${PS2X_DOF_FOCUS_MS_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_focus.frag" # FEAT-DOF1
            COMMENT "Compiling dof_focus.frag -> dof_focus_ms.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_COC_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_coc.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_COC_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_coc.frag" -o "${PS2X_DOF_COC_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_coc.frag" # FEAT-DOF1
            COMMENT "Compiling dof_coc.frag -> dof_coc.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_COC_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_coc_ms.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_COC_MS_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_coc.frag" -o "${PS2X_DOF_COC_MS_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_coc.frag" # FEAT-DOF1
            COMMENT "Compiling dof_coc.frag -> dof_coc_ms.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_GATHER_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_gather.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_GATHER_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_gather.frag" -o "${PS2X_DOF_GATHER_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_gather.frag" # FEAT-DOF1
            COMMENT "Compiling dof_gather.frag -> dof_gather.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_SMOOTH_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_smooth.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_SMOOTH_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_smooth.frag" -o "${PS2X_DOF_SMOOTH_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_smooth.frag" # FEAT-DOF1
            COMMENT "Compiling dof_smooth.frag -> dof_smooth.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_COMP_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_comp.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_COMP_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_comp.frag" -o "${PS2X_DOF_COMP_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_comp.frag" # FEAT-DOF1
            COMMENT "Compiling dof_comp.frag -> dof_comp.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_DOF_COMP_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/dof_comp_ms.frag.spv") # FEAT-DOF1
        add_custom_command( # FEAT-DOF1
            OUTPUT "${PS2X_DOF_COMP_MS_FRAG_SPV}" # FEAT-DOF1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_comp.frag" -o "${PS2X_DOF_COMP_MS_FRAG_SPV}" # FEAT-DOF1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/dof_comp.frag" # FEAT-DOF1
            COMMENT "Compiling dof_comp.frag -> dof_comp_ms.frag.spv" # FEAT-DOF1
            VERBATIM # FEAT-DOF1
        ) # FEAT-DOF1
        set(PS2X_CS_BLUR_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/cs_blur.frag.spv") # FEAT-T222
        add_custom_command( # FEAT-T222
            OUTPUT "${PS2X_CS_BLUR_FRAG_SPV}" # FEAT-T222
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_blur.frag" -o "${PS2X_CS_BLUR_FRAG_SPV}" # FEAT-T222
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_blur.frag" # FEAT-T222
            COMMENT "Compiling cs_blur.frag -> cs_blur.frag.spv" # FEAT-T222
            VERBATIM # FEAT-T222
        ) # FEAT-T222
        set(PS2X_CS_BLUR_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/cs_blur_ms.frag.spv") # FEAT-T222
        add_custom_command( # FEAT-T222
            OUTPUT "${PS2X_CS_BLUR_MS_FRAG_SPV}" # FEAT-T222
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_blur.frag" -o "${PS2X_CS_BLUR_MS_FRAG_SPV}" # FEAT-T222
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_blur.frag" # FEAT-T222
            COMMENT "Compiling cs_blur.frag -> cs_blur_ms.frag.spv" # FEAT-T222
            VERBATIM # FEAT-T222
        ) # FEAT-T222
        set(PS2X_CS_SOFT_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/cs_soft.frag.spv") # FEAT-T224
        add_custom_command( # FEAT-T224
            OUTPUT "${PS2X_CS_SOFT_FRAG_SPV}" # FEAT-T224
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_soft.frag" -o "${PS2X_CS_SOFT_FRAG_SPV}" # FEAT-T224
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_soft.frag" # FEAT-T224
            COMMENT "Compiling cs_soft.frag -> cs_soft.frag.spv" # FEAT-T224
            VERBATIM # FEAT-T224
        ) # FEAT-T224
        set(PS2X_CS_SOFT_COMP_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/cs_soft_comp.frag.spv") # FEAT-T224
        add_custom_command( # FEAT-T224
            OUTPUT "${PS2X_CS_SOFT_COMP_FRAG_SPV}" # FEAT-T224
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_soft_comp.frag" -o "${PS2X_CS_SOFT_COMP_FRAG_SPV}" # FEAT-T224
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cs_soft_comp.frag" # FEAT-T224
            COMMENT "Compiling cs_soft_comp.frag -> cs_soft_comp.frag.spv" # FEAT-T224
            VERBATIM # FEAT-T224
        ) # FEAT-T224
        set(PS2X_WATER_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/water.vert.spv") # FEAT-WATER1
        add_custom_command( # FEAT-WATER1
            OUTPUT "${PS2X_WATER_VERT_SPV}" # FEAT-WATER1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.vert" -o "${PS2X_WATER_VERT_SPV}" # FEAT-WATER1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.vert" # FEAT-WATER1
            COMMENT "Compiling water.vert -> water.vert.spv" # FEAT-WATER1
            VERBATIM # FEAT-WATER1
        ) # FEAT-WATER1
        set(PS2X_WATER_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water.frag.spv") # FEAT-WATER1
        add_custom_command( # FEAT-WATER1
            OUTPUT "${PS2X_WATER_FRAG_SPV}" # FEAT-WATER1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.frag" -o "${PS2X_WATER_FRAG_SPV}" # FEAT-WATER1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.frag" # FEAT-WATER1
            COMMENT "Compiling water.frag -> water.frag.spv" # FEAT-WATER1
            VERBATIM # FEAT-WATER1
        ) # FEAT-WATER1
        set(PS2X_WATER_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_ms.frag.spv") # FEAT-WATER1
        add_custom_command( # FEAT-WATER1
            OUTPUT "${PS2X_WATER_MS_FRAG_SPV}" # FEAT-WATER1
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.frag" -o "${PS2X_WATER_MS_FRAG_SPV}" # FEAT-WATER1
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water.frag" # FEAT-WATER1
            COMMENT "Compiling water.frag -> water_ms.frag.spv" # FEAT-WATER1
            VERBATIM # FEAT-WATER1
        ) # FEAT-WATER1
        set(PS2X_WATER_DCOPY_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_depth_copy.frag.spv") # FEAT-WATER2
        add_custom_command( # FEAT-WATER2
            OUTPUT "${PS2X_WATER_DCOPY_FRAG_SPV}" # FEAT-WATER2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_depth_copy.frag" -o "${PS2X_WATER_DCOPY_FRAG_SPV}" # FEAT-WATER2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_depth_copy.frag" # FEAT-WATER2
            COMMENT "Compiling water_depth_copy.frag -> water_depth_copy.frag.spv" # FEAT-WATER2
            VERBATIM # FEAT-WATER2
        ) # FEAT-WATER2
        set(PS2X_WATER_DCOPY_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_depth_copy_ms.frag.spv") # FEAT-WATER2
        add_custom_command( # FEAT-WATER2
            OUTPUT "${PS2X_WATER_DCOPY_MS_FRAG_SPV}" # FEAT-WATER2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_depth_copy.frag" -o "${PS2X_WATER_DCOPY_MS_FRAG_SPV}" # FEAT-WATER2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_depth_copy.frag" # FEAT-WATER2
            COMMENT "Compiling water_depth_copy.frag -> water_depth_copy_ms.frag.spv" # FEAT-WATER2
            VERBATIM # FEAT-WATER2
        ) # FEAT-WATER2
        set(PS2X_WATER_FOAM_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_foam.frag.spv") # FEAT-WATER2
        add_custom_command( # FEAT-WATER2
            OUTPUT "${PS2X_WATER_FOAM_FRAG_SPV}" # FEAT-WATER2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_foam.frag" -o "${PS2X_WATER_FOAM_FRAG_SPV}" # FEAT-WATER2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_foam.frag" # FEAT-WATER2
            COMMENT "Compiling water_foam.frag -> water_foam.frag.spv" # FEAT-WATER2
            VERBATIM # FEAT-WATER2
        ) # FEAT-WATER2
        set(PS2X_WATER_SURF_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_surf.frag.spv") # FEAT-WATER2
        add_custom_command( # FEAT-WATER2
            OUTPUT "${PS2X_WATER_SURF_FRAG_SPV}" # FEAT-WATER2
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_surf.frag" -o "${PS2X_WATER_SURF_FRAG_SPV}" # FEAT-WATER2
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_surf.frag" # FEAT-WATER2
            COMMENT "Compiling water_surf.frag -> water_surf.frag.spv" # FEAT-WATER2
            VERBATIM # FEAT-WATER2
        ) # FEAT-WATER2
        set(PS2X_WATER_MESH_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/water_mesh.vert.spv") # FEAT-T34
        add_custom_command( # FEAT-T34
            OUTPUT "${PS2X_WATER_MESH_VERT_SPV}" # FEAT-T34
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_mesh.vert" -o "${PS2X_WATER_MESH_VERT_SPV}" # FEAT-T34
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_mesh.vert" # FEAT-T34
            COMMENT "Compiling water_mesh.vert -> water_mesh.vert.spv" # FEAT-T34
            VERBATIM # FEAT-T34
        ) # FEAT-T34
        set(PS2X_CLONE_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/clone.vert.spv") # FEAT-T5
        add_custom_command( # FEAT-T5
            OUTPUT "${PS2X_CLONE_VERT_SPV}" # FEAT-T5
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clone.vert" -o "${PS2X_CLONE_VERT_SPV}" # FEAT-T5
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clone.vert" # FEAT-T5
            COMMENT "Compiling clone.vert -> clone.vert.spv" # FEAT-T5
            VERBATIM # FEAT-T5
        ) # FEAT-T5
        set(PS2X_CLONE_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/clone.frag.spv") # FEAT-T5
        add_custom_command( # FEAT-T5
            OUTPUT "${PS2X_CLONE_FRAG_SPV}" # FEAT-T5
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clone.frag" -o "${PS2X_CLONE_FRAG_SPV}" # FEAT-T5
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clone.frag" # FEAT-T5
            COMMENT "Compiling clone.frag -> clone.frag.spv" # FEAT-T5
            VERBATIM # FEAT-T5
        ) # FEAT-T5
        set(PS2X_WATER_RIPPLE_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_ripple.frag.spv") # FEAT-T6
        add_custom_command( # FEAT-T6
            OUTPUT "${PS2X_WATER_RIPPLE_FRAG_SPV}" # FEAT-T6
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_ripple.frag" -o "${PS2X_WATER_RIPPLE_FRAG_SPV}" # FEAT-T6
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_ripple.frag" # FEAT-T6
            COMMENT "Compiling water_ripple.frag -> water_ripple.frag.spv" # FEAT-T6
            VERBATIM # FEAT-T6
        ) # FEAT-T6
        set(PS2X_WATER_FOAMSIM_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_foamsim.frag.spv") # FEAT-T49
        add_custom_command( # FEAT-T49
            OUTPUT "${PS2X_WATER_FOAMSIM_FRAG_SPV}" # FEAT-T49
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_foamsim.frag" -o "${PS2X_WATER_FOAMSIM_FRAG_SPV}" # FEAT-T49
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_foamsim.frag" # FEAT-T49
            COMMENT "Compiling water_foamsim.frag -> water_foamsim.frag.spv" # FEAT-T49
            VERBATIM # FEAT-T49
        ) # FEAT-T49
        set(PS2X_CLOUDS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/clouds.frag.spv") # FEAT-T9
        add_custom_command( # FEAT-T9
            OUTPUT "${PS2X_CLOUDS_FRAG_SPV}" # FEAT-T9
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clouds.frag" -o "${PS2X_CLOUDS_FRAG_SPV}" # FEAT-T9
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clouds.frag" # FEAT-T9
            COMMENT "Compiling clouds.frag -> clouds.frag.spv" # FEAT-T9
            VERBATIM # FEAT-T9
        ) # FEAT-T9
        set(PS2X_CLOUDS_MS_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/clouds_ms.frag.spv") # FEAT-T9
        add_custom_command( # FEAT-T9
            OUTPUT "${PS2X_CLOUDS_MS_FRAG_SPV}" # FEAT-T9
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 -DENH_MSAA "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clouds.frag" -o "${PS2X_CLOUDS_MS_FRAG_SPV}" # FEAT-T9
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/clouds.frag" # FEAT-T9
            COMMENT "Compiling clouds.frag (MSAA) -> clouds_ms.frag.spv" # FEAT-T9
            VERBATIM # FEAT-T9
        ) # FEAT-T9
        set(PS2X_GROUND_TRAIL_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/ground_trail.frag.spv") # FEAT-T13
        add_custom_command( # FEAT-T13
            OUTPUT "${PS2X_GROUND_TRAIL_FRAG_SPV}" # FEAT-T13
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ground_trail.frag" -o "${PS2X_GROUND_TRAIL_FRAG_SPV}" # FEAT-T13
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ground_trail.frag" # FEAT-T13
            COMMENT "Compiling ground_trail.frag -> ground_trail.frag.spv" # FEAT-T13
            VERBATIM # FEAT-T13
        ) # FEAT-T13
        set(PS2X_WATER_SPLASH_VERT_SPV "${CMAKE_BINARY_DIR}/shaders/water_splash.vert.spv") # FEAT-T19
        add_custom_command( # FEAT-T19
            OUTPUT "${PS2X_WATER_SPLASH_VERT_SPV}" # FEAT-T19
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_splash.vert" -o "${PS2X_WATER_SPLASH_VERT_SPV}" # FEAT-T19
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_splash.vert" # FEAT-T19
            COMMENT "Compiling water_splash.vert -> water_splash.vert.spv" # FEAT-T19
            VERBATIM # FEAT-T19
        ) # FEAT-T19
        set(PS2X_WATER_SPLASH_FRAG_SPV "${CMAKE_BINARY_DIR}/shaders/water_splash.frag.spv") # FEAT-T19
        add_custom_command( # FEAT-T19
            OUTPUT "${PS2X_WATER_SPLASH_FRAG_SPV}" # FEAT-T19
            COMMAND "${PS2X_RD_GLSLC}" -O --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_splash.frag" -o "${PS2X_WATER_SPLASH_FRAG_SPV}" # FEAT-T19
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/water_splash.frag" # FEAT-T19
            COMMENT "Compiling water_splash.frag -> water_splash.frag.spv" # FEAT-T19
            VERBATIM # FEAT-T19
        ) # FEAT-T19
        add_custom_target(ps2x_rd_shaders DEPENDS "${PS2X_CS_SOFT_FRAG_SPV}" "${PS2X_CS_SOFT_COMP_FRAG_SPV}" "${PS2X_CS_BLUR_FRAG_SPV}" "${PS2X_CS_BLUR_MS_FRAG_SPV}" "${PS2X_RD_VERT_SPV}" "${PS2X_RD_FRAG_SPV}" "${PS2X_FX_FULL_VERT_SPV}" "${PS2X_FX_COMPOSITE_FRAG_SPV}" "${PS2X_FX_DEBUG_FRAG_SPV}" "${PS2X_FX_DEBUG_MS_FRAG_SPV}" "${PS2X_FX_EFFECTS_FRAG_SPV}" "${PS2X_FX_EFFECTS_MS_FRAG_SPV}" "${PS2X_FX_SHIST_FRAG_SPV}" "${PS2X_FX_SHIST_MS_FRAG_SPV}" "${PS2X_FOG_LIGHT_FRAG_SPV}" "${PS2X_FOG_INTEGRATE_FRAG_SPV}" "${PS2X_FX_BLOOM_FRAG_SPV}" "${PS2X_FX_SUN_VIS_FRAG_SPV}" "${PS2X_FX_SUN_APPLY_FRAG_SPV}" "${PS2X_FX_MOTION_FRAG_SPV}" "${PS2X_FX_MOTION_MS_FRAG_SPV}" "${PS2X_SCENERY_LINES_VERT_SPV}" "${PS2X_SCENERY_LINES_FRAG_SPV}" "${PS2X_SCENERY_SUN_VERT_SPV}" "${PS2X_SCENERY_CASTER_VERT_SPV}" "${PS2X_SCENERY_CASTER_FRAG_SPV}" "${PS2X_GRASS_VERT_SPV}" "${PS2X_GRASS_MS_VERT_SPV}" "${PS2X_GRASS_FRAG_SPV}" "${PS2X_GRASS_MASK_FRAG_SPV}" "${PS2X_GRASS_MASK_MS_FRAG_SPV}" "${PS2X_RELIEF_VERT_SPV}" "${PS2X_RELIEF_FRAG_SPV}" "${PS2X_RELIEF_MS_FRAG_SPV}" "${PS2X_DOF_FOCUS_FRAG_SPV}" "${PS2X_DOF_FOCUS_MS_FRAG_SPV}" "${PS2X_DOF_COC_FRAG_SPV}" "${PS2X_DOF_COC_MS_FRAG_SPV}" "${PS2X_DOF_GATHER_FRAG_SPV}" "${PS2X_DOF_SMOOTH_FRAG_SPV}" "${PS2X_DOF_COMP_FRAG_SPV}" "${PS2X_DOF_COMP_MS_FRAG_SPV}" "${PS2X_WATER_VERT_SPV}" "${PS2X_WATER_FRAG_SPV}" "${PS2X_WATER_MS_FRAG_SPV}" "${PS2X_WATER_DCOPY_FRAG_SPV}" "${PS2X_WATER_DCOPY_MS_FRAG_SPV}" "${PS2X_WATER_FOAM_FRAG_SPV}" "${PS2X_WATER_SURF_FRAG_SPV}" "${PS2X_WATER_MESH_VERT_SPV}" "${PS2X_CLONE_VERT_SPV}" "${PS2X_CLONE_FRAG_SPV}" "${PS2X_WATER_RIPPLE_FRAG_SPV}" "${PS2X_WATER_FOAMSIM_FRAG_SPV}" "${PS2X_CLOUDS_FRAG_SPV}" "${PS2X_CLOUDS_MS_FRAG_SPV}" "${PS2X_GROUND_TRAIL_FRAG_SPV}" "${PS2X_WATER_SPLASH_VERT_SPV}" "${PS2X_WATER_SPLASH_FRAG_SPV}") # RDG2 FEAT-ENH1 FEAT-SCN2 FEAT-SCN4 FEAT-SCN7 FIX-SCN22 FIX-SUN1 FIX-ATMO2 FEAT-GRASS FEAT-GRASSMASK FEAT-GRASSSOFT FEAT-VOLFOG FEAT-RELIEF FEAT-DOF1 FEAT-WATER1 FEAT-WATER2 FEAT-T5 FEAT-T6 FEAT-T9 FEAT-T13 FEAT-T19
        add_dependencies(ps2_runtime ps2x_rd_shaders) # RDG2
        add_custom_command( # RDG2
            TARGET ps2EntryRunner POST_BUILD # RDG2
            COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:ps2EntryRunner>/shaders" # RDG2
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PS2X_CS_SOFT_FRAG_SPV}" "${PS2X_CS_SOFT_COMP_FRAG_SPV}" "${PS2X_CS_BLUR_FRAG_SPV}" "${PS2X_CS_BLUR_MS_FRAG_SPV}" "${PS2X_RD_VERT_SPV}" "${PS2X_RD_FRAG_SPV}" "${PS2X_FX_FULL_VERT_SPV}" "${PS2X_FX_COMPOSITE_FRAG_SPV}" "${PS2X_FX_DEBUG_FRAG_SPV}" "${PS2X_FX_DEBUG_MS_FRAG_SPV}" "${PS2X_FX_EFFECTS_FRAG_SPV}" "${PS2X_FX_EFFECTS_MS_FRAG_SPV}" "${PS2X_FX_SHIST_FRAG_SPV}" "${PS2X_FX_SHIST_MS_FRAG_SPV}" "${PS2X_FOG_LIGHT_FRAG_SPV}" "${PS2X_FOG_INTEGRATE_FRAG_SPV}" "${PS2X_FX_BLOOM_FRAG_SPV}" "${PS2X_FX_SUN_VIS_FRAG_SPV}" "${PS2X_FX_SUN_APPLY_FRAG_SPV}" "${PS2X_FX_MOTION_FRAG_SPV}" "${PS2X_FX_MOTION_MS_FRAG_SPV}" "${PS2X_SCENERY_LINES_VERT_SPV}" "${PS2X_SCENERY_LINES_FRAG_SPV}" "${PS2X_SCENERY_SUN_VERT_SPV}" "${PS2X_SCENERY_CASTER_VERT_SPV}" "${PS2X_SCENERY_CASTER_FRAG_SPV}" "${PS2X_GRASS_VERT_SPV}" "${PS2X_GRASS_MS_VERT_SPV}" "${PS2X_GRASS_FRAG_SPV}" "${PS2X_GRASS_MASK_FRAG_SPV}" "${PS2X_GRASS_MASK_MS_FRAG_SPV}" "${PS2X_RELIEF_VERT_SPV}" "${PS2X_RELIEF_FRAG_SPV}" "${PS2X_RELIEF_MS_FRAG_SPV}" "${PS2X_DOF_FOCUS_FRAG_SPV}" "${PS2X_DOF_FOCUS_MS_FRAG_SPV}" "${PS2X_DOF_COC_FRAG_SPV}" "${PS2X_DOF_COC_MS_FRAG_SPV}" "${PS2X_DOF_GATHER_FRAG_SPV}" "${PS2X_DOF_SMOOTH_FRAG_SPV}" "${PS2X_DOF_COMP_FRAG_SPV}" "${PS2X_DOF_COMP_MS_FRAG_SPV}" "${PS2X_WATER_VERT_SPV}" "${PS2X_WATER_FRAG_SPV}" "${PS2X_WATER_MS_FRAG_SPV}" "${PS2X_WATER_DCOPY_FRAG_SPV}" "${PS2X_WATER_DCOPY_MS_FRAG_SPV}" "${PS2X_WATER_FOAM_FRAG_SPV}" "${PS2X_WATER_SURF_FRAG_SPV}" "${PS2X_WATER_MESH_VERT_SPV}" "${PS2X_CLONE_VERT_SPV}" "${PS2X_CLONE_FRAG_SPV}" "${PS2X_WATER_RIPPLE_FRAG_SPV}" "${PS2X_WATER_FOAMSIM_FRAG_SPV}" "${PS2X_CLOUDS_FRAG_SPV}" "${PS2X_CLOUDS_MS_FRAG_SPV}" "${PS2X_GROUND_TRAIL_FRAG_SPV}" "${PS2X_WATER_SPLASH_VERT_SPV}" "${PS2X_WATER_SPLASH_FRAG_SPV}" "$<TARGET_FILE_DIR:ps2EntryRunner>/shaders/" # RDG2 FEAT-ENH1 FEAT-SCN2 FEAT-SCN4 FEAT-SCN7 FIX-SCN22 FIX-SUN1 FIX-ATMO2 FEAT-GRASS FEAT-GRASSMASK FEAT-GRASSSOFT FEAT-VOLFOG FEAT-RELIEF FEAT-DOF1 FEAT-WATER1 FEAT-WATER2 FEAT-T5 FEAT-T6 FEAT-T9 FEAT-T13 FEAT-T19
            VERBATIM # RDG2
        ) # RDG2
    else() # RDG2
        message(WARNING "glslc not found; rd.vert.spv / rd.frag.spv will not be compiled") # RDG2
    endif() # RDG2
endif() # RDG2

if(PS2X_ENABLE_DEBUG_UI AND NOT PS2X_IS_VITA AND NOT PS2X_IS_ANDROID)
    target_sources(ps2EntryRunner PRIVATE
        src/lib/ps2_debug_panel.cpp
    )
    if(PS2X_ENABLE_SDL3 AND NOT PS2X_IS_ANDROID AND NOT PS2X_IS_VITA)
        set_property(SOURCE src/lib/ps2_debug_panel.cpp APPEND PROPERTY COMPILE_DEFINITIONS PS2X_HAS_SDL3=1) # FIX-T118
    endif()
    target_link_libraries(ps2EntryRunner PRIVATE rlImGui imgui)
    target_compile_definitions(ps2EntryRunner PRIVATE PS2X_ENABLE_DEBUG_UI=1)
endif()

ps2x_stage_ffmpeg_runtime_dlls(ps2EntryRunner)

# FEAT-FSR2
if(PS2X_ENABLE_SDL3 AND WIN32 AND EXISTS "${PS2X_FFX_SDK}/PrebuiltSignedDLL/amd_fidelityfx_vk.dll")
    add_custom_command(
        TARGET ps2EntryRunner POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PS2X_FFX_SDK}/PrebuiltSignedDLL/amd_fidelityfx_vk.dll" "$<TARGET_FILE_DIR:ps2EntryRunner>/"
        VERBATIM
    )
endif()

if(PS2X_IS_VITA)
    set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d PARENTAL_LEVEL=1") 
    set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")

    if(PS2X_VITA_CREATE_PACKAGE)
        set(PS2X_VITA_VPK_FILES "")

        foreach(PS2X_VITA_MODULE IN ITEMS
            libgpu_es4_ext.suprx
            libIMGEGL.suprx
            libGLESv2.suprx
            libpvrPSP2_WSEGL.suprx
            libGL.suprx)
            set(PS2X_VITA_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/vita/module/${PS2X_VITA_MODULE}")

            if(EXISTS "${PS2X_VITA_MODULE_PATH}")
                list(APPEND PS2X_VITA_VPK_FILES FILE "${PS2X_VITA_MODULE_PATH}" "module/${PS2X_VITA_MODULE}")
            else()
                message(WARNING
                    "Missing ${PS2X_VITA_MODULE_PATH}; the vpk will rely on ur0:data/external/ for it")
            endif()
        endforeach()

        vita_create_self(eboot.bin ps2EntryRunner UNSAFE)
        vita_create_vpk(ps2EntryRunner.vpk ${PS2X_VITA_TITLEID} eboot.bin
            VERSION ${PS2X_VITA_VERSION}
            NAME ${PS2X_VITA_APP_NAME}
            ${PS2X_VITA_VPK_FILES}
        )
    endif()
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    EnableFastReleaseMode(ps2_runtime)
    EnableFastReleaseMode(ps2EntryRunner)

    if(WIN32 AND NOT PS2X_SHOW_WINDOWS_CONSOLE)
        if(MSVC)
            target_link_options(ps2EntryRunner PRIVATE
                $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/SUBSYSTEM:WINDOWS>
                $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/ENTRY:mainCRTStartup>
            )
        elseif(MINGW)
            target_link_options(ps2EntryRunner PRIVATE
                $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-mwindows>
            )
        endif()
    endif()
endif()

# Work around WinAPI vs raylib symbol clash for CloseWindow on x64
if(MSVC)
    target_link_options(ps2EntryRunner PRIVATE "/FORCE:MULTIPLE")
elseif(MINGW OR (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND WIN32))
    target_link_options(ps2EntryRunner PRIVATE "-Wl,--allow-multiple-definition")
endif()

# Vita: Work around for GCC 10's LTO plugin
if(PS2X_IS_VITA)
    target_link_options(ps2EntryRunner PRIVATE "-Wl,--allow-multiple-definition")
    target_sources(ps2EntryRunner PRIVATE src/lib/ps2_vita_runtime.cpp)
    set_source_files_properties(src/lib/ps2_vita_runtime.cpp PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION TRUE
        COMPILE_OPTIONS "-fno-lto"
    )
endif()

if(PS2X_IS_ANDROID)
    target_sources(ps2EntryRunner PRIVATE src/lib/ps2_android_runtime.cpp)
endif()

install(TARGETS ps2_runtime ps2EntryRunner
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
)

if(WIN32 AND PS2X_ENABLE_FFMPEG)
    install(DIRECTORY "${FFMPEG_BIN_DIR}/"
        DESTINATION bin
        FILES_MATCHING
        PATTERN "*.dll"
    )
endif()

install(DIRECTORY include/
    DESTINATION include
)
