cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/vcpkg/scripts/buildsystems/vcpkg.cmake")
    set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vendors/vcpkg/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")
endif()

project(NoxUI VERSION 0.1.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_GENERATOR MATCHES "Visual Studio")
    set(CMAKE_VS_GLOBALS "UseMultiToolTask=true" "EnforceProcessCountAcrossBuilds=true")
endif()
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/MP>)
endif()

option(NOXUI_BUILD_SDL3_BACKEND   "Provide header-only SDL3 platform backend target (NoxUI::SDL3)" ON)
option(NOXUI_BUILD_NOXRHI_BACKEND "Provide header-only NoxRHI renderer backend target (NoxUI::NoxRHI)" ON)
option(NOXUI_BUILD_FFMPEG_VIDEO_BACKEND "Provide optional header-only FFmpeg (LGPL) video decoder backend target (NoxUI::VideoFFmpeg)" ON)
option(NOXUI_BUILD_EXAMPLES       "Build standalone NoxUI examples (UIDemo)" ON)
option(NOXUI_BUILD_EDITOR         "Build reusable NoxUI::EditorTools library" ON)
option(NOXUI_BUILD_EDITOR_APP     "Build standalone NoxUIEditor executable when NOXUI_BUILD_EDITOR=ON" ON)
option(NOXUI_BUILD_TESTS          "Build NoxUI's headless tests (UIFrameReplay)" ON)

set(NOXRHI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendors/NoxRHI" CACHE PATH "Path to NoxRHI repository")

# -----------------------------------------------------------------------------
# Third-Party Dependencies for Core NoxUI
# -----------------------------------------------------------------------------
find_package(Threads REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(yaml-cpp CONFIG REQUIRED)
find_package(Freetype REQUIRED)

if(NOT WIN32)
    find_package(PkgConfig QUIET)
endif()

# Optional ThorVG (MIT) for full SVG 1.1/2.0 & Lottie JSON vector animation rendering.
set(NOXUI_HAS_THORVG OFF)
set(THORVG_DLL_RELEASE "")
set(THORVG_DLL_DEBUG "")
if(NOT WIN32 AND PKG_CONFIG_FOUND)
    pkg_check_modules(NOXUI_THORVG QUIET IMPORTED_TARGET thorvg)
    if(NOXUI_THORVG_FOUND)
        set(NOXUI_HAS_THORVG ON)
        add_library(ThorVG::ThorVG INTERFACE IMPORTED)
        target_link_libraries(ThorVG::ThorVG INTERFACE PkgConfig::NOXUI_THORVG)
        message(STATUS "NoxUI: ThorVG enabled via pkg-config (${NOXUI_THORVG_INCLUDE_DIRS}) — full SVG & Lottie support active")
    endif()
endif()
if(NOT NOXUI_HAS_THORVG)
    find_path(THORVG_INCLUDE_DIR NAMES thorvg.h PATH_SUFFIXES thorvg-1 thorvg)
    set(_thorvg_prefix "")
    if(THORVG_INCLUDE_DIR)
        get_filename_component(_tvg_inc_parent "${THORVG_INCLUDE_DIR}" DIRECTORY)
        get_filename_component(_thorvg_prefix "${_tvg_inc_parent}" DIRECTORY)
    endif()
    find_library(THORVG_LIBRARY_RELEASE NAMES thorvg-1 thorvg
        HINTS "${_thorvg_prefix}/lib"
        NO_DEFAULT_PATH
    )
    if(NOT THORVG_LIBRARY_RELEASE)
        find_library(THORVG_LIBRARY_RELEASE NAMES thorvg-1 thorvg)
    endif()
    find_library(THORVG_LIBRARY_DEBUG NAMES thorvg-1 thorvg
        HINTS "${_thorvg_prefix}/debug/lib"
        NO_DEFAULT_PATH
    )
    if(NOT THORVG_LIBRARY_DEBUG)
        find_library(THORVG_LIBRARY_DEBUG NAMES thorvg-1 thorvg PATH_SUFFIXES debug/lib)
    endif()
    if(THORVG_INCLUDE_DIR AND (THORVG_LIBRARY_RELEASE OR THORVG_LIBRARY_DEBUG))
        set(NOXUI_HAS_THORVG ON)
        if(NOT THORVG_LIBRARY_RELEASE)
            set(THORVG_LIBRARY_RELEASE "${THORVG_LIBRARY_DEBUG}")
        endif()
        if(NOT THORVG_LIBRARY_DEBUG)
            set(THORVG_LIBRARY_DEBUG "${THORVG_LIBRARY_RELEASE}")
        endif()
        if(WIN32)
            get_filename_component(_tvg_rel_dir "${THORVG_LIBRARY_RELEASE}" DIRECTORY)
            get_filename_component(_tvg_dbg_dir "${THORVG_LIBRARY_DEBUG}" DIRECTORY)
            if(EXISTS "${_tvg_rel_dir}/../bin/thorvg-1.dll")
                set(THORVG_DLL_RELEASE "${_tvg_rel_dir}/../bin/thorvg-1.dll")
            endif()
            if(EXISTS "${_tvg_dbg_dir}/../bin/thorvg-1.dll")
                set(THORVG_DLL_DEBUG "${_tvg_dbg_dir}/../bin/thorvg-1.dll")
            elseif(THORVG_DLL_RELEASE)
                set(THORVG_DLL_DEBUG "${THORVG_DLL_RELEASE}")
            endif()
        endif()
        add_library(ThorVG::ThorVG UNKNOWN IMPORTED)
        set_target_properties(ThorVG::ThorVG PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${THORVG_INCLUDE_DIR}"
            IMPORTED_LOCATION_RELEASE "${THORVG_LIBRARY_RELEASE}"
            IMPORTED_LOCATION_RELWITHDEBINFO "${THORVG_LIBRARY_RELEASE}"
            IMPORTED_LOCATION_MINSIZEREL "${THORVG_LIBRARY_RELEASE}"
            IMPORTED_LOCATION_DEBUG "${THORVG_LIBRARY_DEBUG}"
        )
        message(STATUS "NoxUI: ThorVG enabled (${THORVG_INCLUDE_DIR}) — full SVG & Lottie support active")
    endif()
endif()

function(noxui_copy_thorvg_dll TARGET_NAME)
    if(WIN32 AND NOXUI_HAS_THORVG AND (THORVG_DLL_RELEASE OR THORVG_DLL_DEBUG))
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<IF:$<CONFIG:Debug>,${THORVG_DLL_DEBUG},${THORVG_DLL_RELEASE}>"
                $<TARGET_FILE_DIR:${TARGET_NAME}>
        )
    endif()
endfunction()

if(NOT TARGET msdf-atlas-gen::msdf-atlas-gen)
    set(MSDF_ATLAS_BUILD_STANDALONE OFF CACHE BOOL "" FORCE)
    set(MSDF_ATLAS_USE_VCPKG OFF CACHE BOOL "" FORCE)
    set(MSDF_ATLAS_USE_SKIA OFF CACHE BOOL "" FORCE)
    set(MSDF_ATLAS_NO_ARTERY_FONT ON CACHE BOOL "" FORCE)
    set(MSDF_ATLAS_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE)
    set(MSDFGEN_DYNAMIC_RUNTIME ON CACHE BOOL "" FORCE)
    set(MSDFGEN_DISABLE_SVG ON CACHE BOOL "" FORCE)
    set(MSDFGEN_DISABLE_PNG ON CACHE BOOL "" FORCE)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/vendors/msdf-atlas-gen/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/vendors/msdf-atlas-gen" EXCLUDE_FROM_ALL)
        if(TARGET msdfgen-core)
            target_compile_definitions(msdfgen-core PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        if(TARGET msdfgen-ext)
            target_compile_definitions(msdfgen-ext PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
        if(TARGET msdf-atlas-gen)
            target_compile_definitions(msdf-atlas-gen PUBLIC _CRT_SECURE_NO_WARNINGS)
            target_include_directories(msdf-atlas-gen SYSTEM INTERFACE
                "${CMAKE_CURRENT_SOURCE_DIR}/vendors/msdf-atlas-gen"
                "${CMAKE_CURRENT_SOURCE_DIR}/vendors/msdf-atlas-gen/msdfgen"
            )
        endif()
    else()
        message(FATAL_ERROR "msdf-atlas-gen not found in vendors/msdf-atlas-gen. Run scripts/install_dependencies.bat (Windows) or scripts/install_dependencies.sh (macOS) first.")
    endif()
endif()

# -----------------------------------------------------------------------------
# Layer 1: Core NoxUI Library (Zero SDL3 / Zero GPU API dependencies)
# -----------------------------------------------------------------------------
file(GLOB_RECURSE NOXUI_CORE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/NoxUI/*.h"
)
list(FILTER NOXUI_CORE_HEADERS EXCLUDE REGEX ".*/Backends/.*")

file(GLOB_RECURSE NOXUI_CORE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
)
list(FILTER NOXUI_CORE_SOURCES EXCLUDE REGEX ".*/Backends/.*")

add_library(NoxUI STATIC ${NOXUI_CORE_HEADERS} ${NOXUI_CORE_SOURCES})
add_library(NoxUI::Core ALIAS NoxUI)

target_include_directories(NoxUI
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_compile_features(NoxUI PUBLIC cxx_std_20)
target_compile_definitions(NoxUI
    PUBLIC
        GLM_FORCE_EXPLICIT_CTOR
        GLM_FORCE_RADIANS
        GLM_FORCE_DEPTH_ZERO_TO_ONE
        GLM_ENABLE_EXPERIMENTAL
    PRIVATE
        $<$<BOOL:${WIN32}>:NOMINMAX>
        $<$<BOOL:${WIN32}>:WIN32_LEAN_AND_MEAN>
        _CRT_SECURE_NO_WARNINGS
)
target_link_libraries(NoxUI
    PUBLIC
        glm::glm
    PRIVATE
        yaml-cpp::yaml-cpp
        msdf-atlas-gen::msdf-atlas-gen
        Freetype::Freetype # (UIGlyphCache rasterizes small text with it)
        Threads::Threads
)
if(NOXUI_HAS_THORVG)
    target_link_libraries(NoxUI PRIVATE ThorVG::ThorVG)
    target_compile_definitions(NoxUI PUBLIC NOXUI_HAS_THORVG=1)
endif()

# -----------------------------------------------------------------------------
# Layer 2: Optional Platform & Renderer Backends (ImGui-style header-only)
# -----------------------------------------------------------------------------
if(NOXUI_BUILD_SDL3_BACKEND)
    find_package(SDL3 CONFIG REQUIRED)
    add_library(NoxUI_SDL3 INTERFACE)
    add_library(NoxUI::SDL3 ALIAS NoxUI_SDL3)
    target_include_directories(NoxUI_SDL3 INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(NoxUI_SDL3 INTERFACE NoxUI::Core SDL3::SDL3)
    target_compile_features(NoxUI_SDL3 INTERFACE cxx_std_20)
endif()

if(NOXUI_BUILD_NOXRHI_BACKEND)
    if(NOT TARGET NoxRHI::HPP)
        if(EXISTS "${NOXRHI_DIR}/CMakeLists.txt")
            set(NRI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
            set(NRI_ENABLE_STREAMLINE OFF CACHE BOOL "" FORCE)
            set(NRI_ENABLE_NRD OFF CACHE BOOL "" FORCE)
            add_subdirectory("${NOXRHI_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/NoxRHI" EXCLUDE_FROM_ALL)
        else()
            message(FATAL_ERROR "NoxRHI not found at NOXRHI_DIR='${NOXRHI_DIR}'. Run scripts/install_dependencies.bat (Windows), scripts/install_dependencies.sh (macOS), or pass -DNOXRHI_DIR=<path> to CMake.")
        endif()
    endif()

    add_library(NoxUI_NoxRHI INTERFACE)
    add_library(NoxUI::NoxRHI ALIAS NoxUI_NoxRHI)
    target_include_directories(NoxUI_NoxRHI INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_link_libraries(NoxUI_NoxRHI INTERFACE NoxUI::Core NoxRHI::HPP)
    target_compile_features(NoxUI_NoxRHI INTERFACE cxx_std_20)
endif()

set(NOXUI_HAS_FFMPEG OFF)
set(NOXUI_FFMPEG_DLLS_RELEASE "")
set(NOXUI_FFMPEG_DLLS_DEBUG "")
if(NOXUI_BUILD_FFMPEG_VIDEO_BACKEND)
    if(NOT WIN32 AND PKG_CONFIG_FOUND)
        pkg_check_modules(NOXUI_FFMPEG QUIET IMPORTED_TARGET libavformat libavcodec libswscale libavutil)
        if(NOXUI_FFMPEG_FOUND)
            set(NOXUI_HAS_FFMPEG ON)
            add_library(NoxUI_VideoFFmpeg INTERFACE)
            add_library(NoxUI::VideoFFmpeg ALIAS NoxUI_VideoFFmpeg)
            target_include_directories(NoxUI_VideoFFmpeg INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
            target_link_libraries(NoxUI_VideoFFmpeg INTERFACE NoxUI::Core PkgConfig::NOXUI_FFMPEG)
            target_compile_definitions(NoxUI_VideoFFmpeg INTERFACE NOXUI_HAS_FFMPEG=1)
            target_compile_features(NoxUI_VideoFFmpeg INTERFACE cxx_std_20)
            message(STATUS "NoxUI: FFmpeg (LGPL) video backend enabled via pkg-config — NoxUI::VideoFFmpeg active")
        endif()
    elseif(APPLE AND NOT PKG_CONFIG_FOUND)
        message(STATUS "NoxUI: pkg-config not found on macOS; skipping optional static FFmpeg backend (install pkg-config via Homebrew to enable).")
    endif()

    if(NOT NOXUI_HAS_FFMPEG AND NOT APPLE)
    find_path(FFMPEG_INCLUDE_DIR NAMES libavformat/avformat.h)
    set(_ffmpeg_prefix "")
    if(FFMPEG_INCLUDE_DIR)
        get_filename_component(_ffmpeg_prefix "${FFMPEG_INCLUDE_DIR}" DIRECTORY)
    endif()

    set(_ffmpeg_libs_ok TRUE)
    set(_ffmpeg_targets "")
    foreach(_ff_comp avformat avcodec swscale avutil)
        string(TOUPPER "${_ff_comp}" _ff_upper)
        find_library(FFMPEG_${_ff_upper}_LIB_RELEASE NAMES ${_ff_comp} HINTS "${_ffmpeg_prefix}/lib" NO_DEFAULT_PATH)
        if(NOT FFMPEG_${_ff_upper}_LIB_RELEASE)
            find_library(FFMPEG_${_ff_upper}_LIB_RELEASE NAMES ${_ff_comp})
        endif()
        find_library(FFMPEG_${_ff_upper}_LIB_DEBUG NAMES ${_ff_comp} HINTS "${_ffmpeg_prefix}/debug/lib" NO_DEFAULT_PATH)
        if(NOT FFMPEG_${_ff_upper}_LIB_DEBUG)
            find_library(FFMPEG_${_ff_upper}_LIB_DEBUG NAMES ${_ff_comp} PATH_SUFFIXES debug/lib)
        endif()
        if(NOT FFMPEG_${_ff_upper}_LIB_RELEASE AND NOT FFMPEG_${_ff_upper}_LIB_DEBUG)
            set(_ffmpeg_libs_ok FALSE)
        else()
            if(NOT FFMPEG_${_ff_upper}_LIB_RELEASE)
                set(FFMPEG_${_ff_upper}_LIB_RELEASE "${FFMPEG_${_ff_upper}_LIB_DEBUG}")
            endif()
            if(NOT FFMPEG_${_ff_upper}_LIB_DEBUG)
                set(FFMPEG_${_ff_upper}_LIB_DEBUG "${FFMPEG_${_ff_upper}_LIB_RELEASE}")
            endif()
            add_library(FFmpeg::${_ff_comp} UNKNOWN IMPORTED)
            set_target_properties(FFmpeg::${_ff_comp} PROPERTIES
                INTERFACE_INCLUDE_DIRECTORIES "${FFMPEG_INCLUDE_DIR}"
                IMPORTED_LOCATION_RELEASE "${FFMPEG_${_ff_upper}_LIB_RELEASE}"
                IMPORTED_LOCATION_RELWITHDEBINFO "${FFMPEG_${_ff_upper}_LIB_RELEASE}"
                IMPORTED_LOCATION_MINSIZEREL "${FFMPEG_${_ff_upper}_LIB_RELEASE}"
                IMPORTED_LOCATION_DEBUG "${FFMPEG_${_ff_upper}_LIB_DEBUG}"
            )
            list(APPEND _ffmpeg_targets FFmpeg::${_ff_comp})
        endif()
    endforeach()

    if(FFMPEG_INCLUDE_DIR AND _ffmpeg_libs_ok)
        set(NOXUI_HAS_FFMPEG ON)
        add_library(NoxUI_VideoFFmpeg INTERFACE)
        add_library(NoxUI::VideoFFmpeg ALIAS NoxUI_VideoFFmpeg)
        target_include_directories(NoxUI_VideoFFmpeg INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include" "${FFMPEG_INCLUDE_DIR}")
        target_link_libraries(NoxUI_VideoFFmpeg INTERFACE NoxUI::Core ${_ffmpeg_targets})
        target_compile_definitions(NoxUI_VideoFFmpeg INTERFACE NOXUI_HAS_FFMPEG=1)
        target_compile_features(NoxUI_VideoFFmpeg INTERFACE cxx_std_20)

        if(WIN32 AND _ffmpeg_prefix)
            file(GLOB NOXUI_FFMPEG_DLLS_RELEASE
                "${_ffmpeg_prefix}/bin/avcodec*.dll"
                "${_ffmpeg_prefix}/bin/avformat*.dll"
                "${_ffmpeg_prefix}/bin/avutil*.dll"
                "${_ffmpeg_prefix}/bin/swscale*.dll"
                "${_ffmpeg_prefix}/bin/swresample*.dll"
                "${_ffmpeg_prefix}/bin/dav1d*.dll"
            )
            file(GLOB NOXUI_FFMPEG_DLLS_DEBUG
                "${_ffmpeg_prefix}/debug/bin/avcodec*.dll"
                "${_ffmpeg_prefix}/debug/bin/avformat*.dll"
                "${_ffmpeg_prefix}/debug/bin/avutil*.dll"
                "${_ffmpeg_prefix}/debug/bin/swscale*.dll"
                "${_ffmpeg_prefix}/debug/bin/swresample*.dll"
                "${_ffmpeg_prefix}/debug/bin/dav1d*.dll"
            )
        endif()
        message(STATUS "NoxUI: FFmpeg (LGPL) video backend enabled (${FFMPEG_INCLUDE_DIR}) — NoxUI::VideoFFmpeg active")
    endif()
    endif()
endif()

function(noxui_copy_ffmpeg_dlls TARGET_NAME)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/THIRD_PARTY_NOTICES.md"
        )
    endif()
    if(NOXUI_HAS_FFMPEG AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/LGPL-2.1.txt")
        add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/LICENSES/LGPL-2.1.txt"
                "$<TARGET_FILE_DIR:${TARGET_NAME}>/LGPL-2.1.txt"
        )
    endif()
    if(WIN32 AND NOXUI_HAS_FFMPEG)
        foreach(_dll ${NOXUI_FFMPEG_DLLS_RELEASE})
            get_filename_component(_dll_name "${_dll}" NAME)
            set(_dbg_dll "${_ffmpeg_prefix}/debug/bin/${_dll_name}")
            if(NOT EXISTS "${_dbg_dll}")
                set(_dbg_dll "${_dll}")
            endif()
            add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<IF:$<CONFIG:Debug>,${_dbg_dll},${_dll}>"
                    $<TARGET_FILE_DIR:${TARGET_NAME}>
            )
        endforeach()
    endif()
endfunction()

# -----------------------------------------------------------------------------
# Layer 3: Standalone Examples (examples/UIDemo)
# -----------------------------------------------------------------------------
if(NOXUI_BUILD_EXAMPLES)
    if(NOT NOXUI_BUILD_SDL3_BACKEND OR NOT NOXUI_BUILD_NOXRHI_BACKEND)
        message(FATAL_ERROR "NOXUI_BUILD_EXAMPLES requires NOXUI_BUILD_SDL3_BACKEND=ON and NOXUI_BUILD_NOXRHI_BACKEND=ON")
    endif()

    find_package(Stb QUIET)

    add_executable(UIDemo examples/UIDemo/main.cpp)
    if(Stb_FOUND OR DEFINED Stb_INCLUDE_DIR)
        target_include_directories(UIDemo SYSTEM PRIVATE ${Stb_INCLUDE_DIR})
        target_compile_definitions(UIDemo PRIVATE NOXUI_HAS_STB=1 _CRT_SECURE_NO_WARNINGS)
    endif()
    target_link_libraries(UIDemo PRIVATE
        NoxUI::Core
        NoxUI::SDL3
        NoxUI::NoxRHI
        NoxRHI::RenderGraph
    )
    if(NOXUI_HAS_FFMPEG)
        target_link_libraries(UIDemo PRIVATE NoxUI::VideoFFmpeg)
    endif()

    if(WIN32)
        if(TARGET NoxRHI AND NOT NRI_STATIC_LIBRARY)
            add_custom_command(TARGET UIDemo POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:NoxRHI>
                    $<TARGET_FILE_DIR:UIDemo>
            )
        endif()
        add_custom_command(TARGET UIDemo POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:SDL3::SDL3>
                $<TARGET_FILE_DIR:UIDemo>
        )
        if(EXISTS "${NOXRHI_DIR}/vendors/slang/bin/slang.dll")
            add_custom_command(TARGET UIDemo POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${NOXRHI_DIR}/vendors/slang/bin/slang.dll"
                    $<TARGET_FILE_DIR:UIDemo>
            )
            file(GLOB SLANG_STD_MODULES LIST_DIRECTORIES true "${NOXRHI_DIR}/vendors/slang/bin/slang-standard-module-*")
            foreach(SLANG_MOD_DIR ${SLANG_STD_MODULES})
                get_filename_component(SLANG_MOD_NAME "${SLANG_MOD_DIR}" NAME)
                add_custom_command(TARGET UIDemo POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                        "${SLANG_MOD_DIR}"
                        "$<TARGET_FILE_DIR:UIDemo>/${SLANG_MOD_NAME}"
                )
            endforeach()
        endif()
    endif()

    add_custom_command(TARGET UIDemo POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            "$<TARGET_FILE_DIR:UIDemo>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
            "$<TARGET_FILE_DIR:UIDemo>/shaders"
    )
    noxui_copy_thorvg_dll(UIDemo)
    noxui_copy_ffmpeg_dlls(UIDemo)
endif()

# -----------------------------------------------------------------------------
# Layer 4: Visual UI Editor (Reusable NoxUI::EditorTools + Standalone NoxUIEditor)
# -----------------------------------------------------------------------------
if(NOXUI_BUILD_EDITOR)
    add_library(NoxUI_EditorTools STATIC
        tools/NoxUIEditorLib/include/NoxUIEditor/UIEditorWorkspace.h
        tools/NoxUIEditorLib/src/UIEditorWorkspace.cpp
    )
    add_library(NoxUI::EditorTools ALIAS NoxUI_EditorTools)
    target_include_directories(NoxUI_EditorTools PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/tools/NoxUIEditorLib/include")
    target_link_libraries(NoxUI_EditorTools PUBLIC NoxUI::Core)
    target_compile_features(NoxUI_EditorTools PUBLIC cxx_std_20)

    if(NOXUI_BUILD_EDITOR_APP AND NOXUI_BUILD_SDL3_BACKEND AND NOXUI_BUILD_NOXRHI_BACKEND)
        find_package(Stb QUIET)
        add_executable(NoxUIEditor tools/NoxUIEditor/main.cpp)
        if(Stb_FOUND OR DEFINED Stb_INCLUDE_DIR)
            target_include_directories(NoxUIEditor SYSTEM PRIVATE ${Stb_INCLUDE_DIR})
            target_compile_definitions(NoxUIEditor PRIVATE NOXUI_HAS_STB=1 _CRT_SECURE_NO_WARNINGS)
        endif()
        target_link_libraries(NoxUIEditor PRIVATE
            NoxUI::Core
            NoxUI::EditorTools
            NoxUI::SDL3
            NoxUI::NoxRHI
            NoxRHI::RenderGraph
        )
        if(NOXUI_HAS_FFMPEG)
            target_link_libraries(NoxUIEditor PRIVATE NoxUI::VideoFFmpeg)
        endif()
        if(WIN32)
            if(TARGET NoxRHI AND NOT NRI_STATIC_LIBRARY)
                add_custom_command(TARGET NoxUIEditor POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:NoxRHI> $<TARGET_FILE_DIR:NoxUIEditor>)
            endif()
            add_custom_command(TARGET NoxUIEditor POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL3::SDL3> $<TARGET_FILE_DIR:NoxUIEditor>)
            if(EXISTS "${NOXRHI_DIR}/vendors/slang/bin/slang.dll")
                add_custom_command(TARGET NoxUIEditor POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${NOXRHI_DIR}/vendors/slang/bin/slang.dll" $<TARGET_FILE_DIR:NoxUIEditor>)
            endif()
        endif()
        add_custom_command(TARGET NoxUIEditor POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:NoxUIEditor>/assets"
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:NoxUIEditor>/shaders"
        )
        noxui_copy_thorvg_dll(NoxUIEditor)
        noxui_copy_ffmpeg_dlls(NoxUIEditor)
    endif()

    # UIDemo hosts the same UI Studio as a dockable tab (the way an engine editor embeds it).
    if(TARGET UIDemo)
        target_link_libraries(UIDemo PRIVATE NoxUI::EditorTools)
        target_compile_definitions(UIDemo PRIVATE NOXUI_DEMO_HAS_STUDIO=1)
        if(Stb_FOUND OR DEFINED Stb_INCLUDE_DIR)
            target_compile_definitions(UIDemo PRIVATE NOXUI_DEMO_HAS_STB_IMAGE=1)
        endif()
    endif()
endif()

# -----------------------------------------------------------------------------
# Tests (headless: no window, no GPU)
# -----------------------------------------------------------------------------
if(NOXUI_BUILD_TESTS)
    enable_testing()
    add_executable(UIFrameReplay tests/UIFrameReplay.cpp)
    target_link_libraries(UIFrameReplay PRIVATE NoxUI::Core)
    target_compile_definitions(UIFrameReplay PRIVATE NOXUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    noxui_copy_thorvg_dll(UIFrameReplay)

    add_executable(NoxUITests tests/NoxUITests.cpp)
    target_link_libraries(NoxUITests PRIVATE NoxUI::Core)
    target_compile_definitions(NoxUITests PRIVATE NOXUI_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}") # (the repository's fonts for measuring tests)
    if(NOXUI_HAS_FFMPEG)
        target_link_libraries(NoxUITests PRIVATE NoxUI::VideoFFmpeg)
    endif()
    noxui_copy_thorvg_dll(NoxUITests)
    noxui_copy_ffmpeg_dlls(NoxUITests)
    if(NOXUI_BUILD_EDITOR)
        target_link_libraries(NoxUITests PRIVATE NoxUI::EditorTools)
        target_compile_definitions(NoxUITests PRIVATE NOXUI_HAS_EDITOR_TESTS=1)
    endif()
    # The SDL3 backend's key translation is header-only and uses SDL's constants only: SDL's headers, not its library.
    if(NOXUI_BUILD_SDL3_BACKEND AND TARGET SDL3::Headers)
        target_link_libraries(NoxUITests PRIVATE SDL3::Headers)
        target_compile_definitions(NoxUITests PRIVATE NOXUI_HAS_SDL3_TESTS=1)
    endif()
    add_test(NAME NoxUITests COMMAND NoxUITests)
endif()
