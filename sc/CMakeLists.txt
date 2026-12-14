 
 
 

cmake_minimum_required(VERSION 3.25)
project(nfsps LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NFSPS_TU2_ROMFS AND NOT DEFINED REXGLUE_ARTIFACT_ROOT)
    set(REXGLUE_ARTIFACT_ROOT "${CMAKE_BINARY_DIR}/sdk-artifacts" CACHE PATH
        "Isolated TU2 SDK build outputs")
endif()

if(REXGLUE_PLATFORM_SWITCH AND NOT REXSDK_DIR)
    set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rexglue-sdk"
        CACHE PATH "Pinned SDK source for the Switch cross build" FORCE)
endif()

include(cmake/rexglue.cmake)

 
 
 
 
 
if(DEFINED CACHE{REXGLUE_ENTRYPOINT_INCLUDE_DIR})
    file(TO_CMAKE_PATH "$CACHE{REXGLUE_ENTRYPOINT_INCLUDE_DIR}" NFSPS_GENERATED_DIR)
    if(NOT EXISTS "${NFSPS_GENERATED_DIR}/sources.cmake")
        message(FATAL_ERROR "REXGLUE_ENTRYPOINT_INCLUDE_DIR=${NFSPS_GENERATED_DIR} has no sources.cmake")
    endif()
    include("${NFSPS_GENERATED_DIR}/sources.cmake")
    set(REXGLUE_ENTRYPOINT_GENERATED_SOURCES ${GENERATED_SOURCES})
    set(REXGLUE_ENTRYPOINT_INCLUDE_DIR "${NFSPS_GENERATED_DIR}")
    set_source_files_properties(${REXGLUE_ENTRYPOINT_GENERATED_SOURCES}
        PROPERTIES COMPILE_OPTIONS "${REXGLUE_RECOMP_OPTIONS}")
    message(STATUS "nfsps: compiling generated code from ${NFSPS_GENERATED_DIR}")
endif()

 
set(NFSPS_SOURCES
    src/main.cpp
    src/nfsps_vp6_diagnostics.cpp
    src/nfsps_vp6_native.cpp
    src/nfsps_worker_wait.cpp
    src/nfsps_audio_leaves.cpp
    src/nfsps_audio_float.cpp
    src/nfsps_audio_server.cpp
    src/nfsps_pgo.cpp
    src/nfsps_merged_entries.cpp
    src/nfsps_collision_native.cpp
)

if(WIN32)
    add_executable(nfsps WIN32 ${NFSPS_SOURCES})
else()
    add_executable(nfsps ${NFSPS_SOURCES})
endif()
 
target_link_libraries(nfsps PRIVATE libavcodec)

rexglue_setup_target(nfsps GPU_PLUGINS xenos)

 
 
set_property(SOURCE src/nfsps_audio_float.cpp APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)

if(REXGLUE_PLATFORM_SWITCH)
     
     
    enable_language(C)
    target_sources(nfsps PRIVATE src/native/frame_capture.cpp src/native/graphics.cpp
        src/native/vulkan_resources.cpp src/native/original_shaders.cpp src/native/shader_hooks.cpp
        src/native/render_tiling_hooks.cpp
        src/native/shader_library.cpp src/native/vulkan_pipeline_probe.cpp
        src/native/pipeline_probe_exit.c)
    target_sources(nfsps PRIVATE src/native/frame_gpu.cpp src/native/frame_processor.cpp
        src/nfsps_quick_settings.cpp src/nfsps_guest_draw_fetch.cpp)
    set_property(SOURCE src/native/frame_processor.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
        "${REXSDK_DIR}/thirdparty/xxHash")
    set_property(SOURCE src/native/graphics.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
        "${REXSDK_DIR}/thirdparty/xxHash" "${REXSDK_DIR}/thirdparty/glslang")
    set_property(SOURCE src/native/original_shaders.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
        "${REXSDK_DIR}/thirdparty/xxHash")
    set_property(SOURCE src/native/shader_library.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
        "${REXSDK_DIR}/thirdparty/xxHash")
     
     
    option(NFSPS_MWPORT "Build the NFSMW-NX ring renderer port (src/mwport)" ON)
    if(NFSPS_MWPORT)
        file(GLOB NFSPS_MWPORT_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/mwport/*.cpp")
        target_sources(nfsps PRIVATE ${NFSPS_MWPORT_SOURCES})
        target_compile_definitions(nfsps PRIVATE NFSPS_MWPORT=1)
        set_property(SOURCE ${NFSPS_MWPORT_SOURCES} APPEND PROPERTY INCLUDE_DIRECTORIES
            "${CMAKE_CURRENT_SOURCE_DIR}/src/mwport" "${REXSDK_DIR}/src/ui/shaders" "${REXSDK_DIR}/src"
            "${REXSDK_DIR}/thirdparty/xxHash")
    endif()
     
     
     
    set_property(SOURCE "${REXGLUE_ENTRYPOINT_INCLUDE_DIR}/nfsps_register.cpp"
        APPEND PROPERTY COMPILE_OPTIONS -O0)
    set_source_files_properties("${REXGLUE_ENTRYPOINT_INCLUDE_DIR}/nfsps_register.cpp"
        PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    option(NFSPS_SWITCH_LTO "Use GCC LTO for the title and recompiled game" OFF)
    if(NFSPS_SWITCH_LTO)
        target_compile_options(nfsps PRIVATE -flto -fno-fat-lto-objects)
        target_compile_options(nfsps_recomp PRIVATE -flto -fno-fat-lto-objects)
        target_compile_definitions(nfsps PRIVATE XXH_FORCE_MEMORY_ACCESS=0)
         
        set(NFSPS_SWITCH_LTO_JOBS "2" CACHE STRING "Parallel GCC LTO link jobs (-flto=N)")
        target_link_options(nfsps PRIVATE -flto=${NFSPS_SWITCH_LTO_JOBS} -flto-partition=balanced)
         
         
        set_property(SOURCE src/nfsps_vp6_diagnostics.cpp src/nfsps_worker_wait.cpp src/nfsps_audio_leaves.cpp
            src/nfsps_audio_float.cpp src/nfsps_audio_server.cpp
            src/native/shader_hooks.cpp src/native/render_tiling_hooks.cpp src/mwport/nfsps_mw_hooks.cpp
            src/nfsps_guest_draw_fetch.cpp
            "${REXGLUE_ENTRYPOINT_INCLUDE_DIR}/nfsps_init.cpp"
            "${REXGLUE_ENTRYPOINT_INCLUDE_DIR}/nfsps_register.cpp"
            APPEND PROPERTY COMPILE_OPTIONS -fno-lto)
        set_property(SOURCE "${REXGLUE_ENTRYPOINT_INCLUDE_DIR}/nfsps_init.cpp"
            PROPERTY SKIP_PRECOMPILE_HEADERS ON)
    endif()
     
     
     
     
     
     
     
     
     
     
     
    get_filename_component(NFSPS_PGO_DIR "${CMAKE_CURRENT_SOURCE_DIR}/pgo" ABSOLUTE)
    set(NFSPS_PGO "" CACHE STRING "Profile-guided optimization: empty, generate or use")
    if(NFSPS_PGO)
        file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}" NFSPS_PGO_PREFIX)
        if(NFSPS_PGO STREQUAL "generate")
            set(NFSPS_PGO_OPTIONS -fprofile-generate=${NFSPS_PGO_DIR} "-fprofile-prefix-path=${NFSPS_PGO_PREFIX}"
                                  -fprofile-update=single -fno-profile-values)
            target_link_options(nfsps PRIVATE -fprofile-generate -Wl,--wrap=fopen)
            target_compile_definitions(nfsps PRIVATE NFSPS_PGO_GENERATE=1 "NFSPS_PGO_DIR=\"${NFSPS_PGO_DIR}\"")
        elseif(NFSPS_PGO STREQUAL "use")
            if(NOT EXISTS "${NFSPS_PGO_DIR}")
                message(FATAL_ERROR "NFSPS_PGO=use needs the recorded .gcda files in ${NFSPS_PGO_DIR}")
            endif()
            set(NFSPS_PGO_OPTIONS -fprofile-use=${NFSPS_PGO_DIR} "-fprofile-prefix-path=${NFSPS_PGO_PREFIX}"
                                  -fprofile-partial-training -fno-profile-values -fprofile-correction
                                  -Wno-missing-profile -Wno-error=coverage-mismatch)
            target_link_options(nfsps PRIVATE -fprofile-use -fprofile-partial-training -fprofile-correction)
        else()
            message(FATAL_ERROR "NFSPS_PGO must be empty, generate or use (it is '${NFSPS_PGO}')")
        endif()
        foreach(pgo_target nfsps_recomp nfsps)
            if(TARGET ${pgo_target})
                target_compile_options(${pgo_target} PRIVATE ${NFSPS_PGO_OPTIONS})
            endif()
        endforeach()
        message(STATUS "NFSPS_PGO=${NFSPS_PGO}: profile folder ${NFSPS_PGO_DIR}, prefix ${NFSPS_PGO_PREFIX}")
    endif()
     
     
     
    option(NFSPS_FUNCTION_ORDER "Group the hot functions at the start of .text" ON)
    if(NFSPS_FUNCTION_ORDER)
        target_link_options(nfsps PRIVATE
            "-Wl,--section-ordering-file,${CMAKE_CURRENT_SOURCE_DIR}/config/function_order.ld")
        set_property(TARGET nfsps APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/config/function_order.ld")
    endif()
    set(NFSPS_TU2_ROMFS "" CACHE PATH "Title update files embedded in the NRO (staged by scripts/build_switch.py)")
    foreach(_file default.xexp 50BOOST.BIN NAMES.HOO ZDIR.BIN)
        set(_update_file "${NFSPS_TU2_ROMFS}/update/${_file}")
        if(NOT EXISTS "${_update_file}")
            message(FATAL_ERROR "Missing title update file ${_update_file}. Run scripts/build_switch.py --tu.")
        endif()
        set_property(TARGET nfsps APPEND PROPERTY LINK_DEPENDS "${_update_file}")
    endforeach()
    target_compile_definitions(nfsps PRIVATE NFSPS_EMBED_TU2=1)
    rexglue_switch_add_nro(nfsps NAME "Need For Speed: ProStreet"
        AUTHOR "Wivi2013" VERSION "1.0.0" ROMFS_DIR "${NFSPS_TU2_ROMFS}")
endif()

if(WIN32)
    set(NFSPS_DXC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/dxc/bin/x64"
        CACHE PATH "Pinned DirectX Shader Compiler runtime")
    foreach(_dll dxcompiler.dll dxil.dll)
        if(NOT EXISTS "${NFSPS_DXC_DIR}/${_dll}")
            message(FATAL_ERROR "Missing DXC runtime: ${NFSPS_DXC_DIR}/${_dll}")
        endif()
        add_custom_command(TARGET nfsps POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${NFSPS_DXC_DIR}/${_dll}" "$<TARGET_FILE_DIR:nfsps>"
            VERBATIM)
    endforeach()
endif()
