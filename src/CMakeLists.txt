# ======================================================================================================
#  Gangland Reborn - engine build
# ======================================================================================================
#  Everything needed to compile is inside this folder (src/): SDL2, Lua 5.0, stb and glslang, and the headers of
#  FSR 3, XeSS and Streamline, are in third_party/ (third_party/README.md). It can be built on its own:
#
#      cmake -S src -B build -DCMAKE_BUILD_TYPE=Release
#      cmake --build build --parallel
#
#  or through the CMakeLists.txt / CMakePresets.json at the repository root. See README.md.
# ======================================================================================================
cmake_minimum_required(VERSION 3.22)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(GanglandReborn VERSION 0.5.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# MSVC: the C/C++ runtime linked into the exe, so it starts on any Windows 10/11 PC without the Visual C++
# Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_subdirectory(third_party)

# ---------------------------------------------------------------------------------------------- engine
# One folder per module, with subfolders; see docs/architecture.md for what each one does.
set(REBORN_MODULES app audio core formats game hud modes render script ui)
set(REBORN_SOURCES main.cpp)
foreach(module IN LISTS REBORN_MODULES)
    file(GLOB_RECURSE module_sources CONFIGURE_DEPENDS
         ${CMAKE_CURRENT_SOURCE_DIR}/${module}/*.cpp
         ${CMAKE_CURRENT_SOURCE_DIR}/${module}/*.h)
    list(APPEND REBORN_SOURCES ${module_sources})
endforeach()

# The GLSL files (render/shaders/**/*.vert|frag|comp|glsl) built into the exe as char arrays
set(REBORN_SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/render/shaders)
set(REBORN_GENERATED ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(GLOB_RECURSE REBORN_SHADER_FILES CONFIGURE_DEPENDS
     ${REBORN_SHADER_DIR}/*.vert ${REBORN_SHADER_DIR}/*.frag ${REBORN_SHADER_DIR}/*.comp ${REBORN_SHADER_DIR}/*.glsl)
add_custom_command(
    OUTPUT ${REBORN_GENERATED}/render/shaders/embedded_shaders.cpp ${REBORN_GENERATED}/render/shaders/embedded_shaders.h
    COMMAND ${CMAKE_COMMAND} -DSHADER_DIR=${REBORN_SHADER_DIR} -DOUT_DIR=${REBORN_GENERATED}
            -P ${REBORN_SHADER_DIR}/embed_shaders.cmake
    DEPENDS ${REBORN_SHADER_FILES} ${REBORN_SHADER_DIR}/embed_shaders.cmake
    COMMENT "Embedding the shaders")
set(REBORN_EMBEDDED ${REBORN_GENERATED}/render/shaders/embedded_shaders.cpp
                    ${REBORN_GENERATED}/render/shaders/embedded_shaders.h)

# Game modes register themselves from static initialisers, so the sources are compiled straight
# into the executable (a static library would let the linker drop them).
add_executable(GanglandReborn ${REBORN_SOURCES} ${REBORN_SHADER_FILES} ${REBORN_EMBEDDED})
set_source_files_properties(${REBORN_SHADER_FILES} PROPERTIES HEADER_FILE_ONLY ON)
target_include_directories(GanglandReborn PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${REBORN_GENERATED})
target_link_libraries(GanglandReborn PRIVATE reborn::sdl2main reborn::sdl2 reborn::lua50 reborn::stb reborn::glslang reborn::vulkan_headers reborn::ffx_api reborn::xess reborn::streamline)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${REBORN_SOURCES} ${REBORN_SHADER_FILES})
source_group(generated FILES ${REBORN_EMBEDDED})

# builds are warning-free; CI turns every warning into an error (-DREBORN_WARNINGS_AS_ERRORS=ON)
option(REBORN_WARNINGS_AS_ERRORS "Treat compiler warnings in Reborn's own code as errors" OFF)
if(MSVC)
    target_compile_options(GanglandReborn PRIVATE /W4 /permissive- /utf-8 $<$<BOOL:${REBORN_WARNINGS_AS_ERRORS}>:/WX>)
    target_compile_definitions(GanglandReborn PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    # -Wextra's missing-field-initializers flags `VkXxxCreateInfo info{VK_STRUCTURE_TYPE_...}`: the rest zero-filled on
    # purpose, the way the code is written throughout (MSVC does not warn about it)
    target_compile_options(GanglandReborn PRIVATE -Wall -Wextra -Wno-missing-field-initializers
                           $<$<BOOL:${REBORN_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

if(WIN32)
    set_target_properties(GanglandReborn PROPERTIES WIN32_EXECUTABLE ON)
    # the icon (tools/icon/make_icon.py draws it) and the version information
    set(REBORN_ICON ${CMAKE_CURRENT_SOURCE_DIR}/app/resources/reborn.ico)
    configure_file(app/resources/reborn.rc.in ${REBORN_GENERATED}/reborn.rc @ONLY)
    target_sources(GanglandReborn PRIVATE ${REBORN_GENERATED}/reborn.rc)
    if(MINGW)   # no libstdc++/libgcc DLLs needed next to the exe
        target_link_options(GanglandReborn PRIVATE -static)
    endif()
endif()

# ---------------------------------------------------------------------------------------------- run layout
# The exe expects scenarios/ (and optionally mods/) next to it; it creates
# savefiles/ and settings.ini there itself. Copy the repository's scenarios
# into the build folder so the build can be started directly (with --game <Gangland folder>).
set(REBORN_DATA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. CACHE PATH "Folder that holds scenarios/ and mods/")
if(EXISTS ${REBORN_DATA_ROOT}/scenarios)
    add_custom_command(TARGET GanglandReborn POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${REBORN_DATA_ROOT}/scenarios $<TARGET_FILE_DIR:GanglandReborn>/scenarios
        COMMENT "Copying scenarios next to the executable")
endif()

# `cmake --install build --prefix <Gangland>/Reborn` produces the folder players use.
install(TARGETS GanglandReborn RUNTIME DESTINATION .)
if(EXISTS ${REBORN_DATA_ROOT}/scenarios)
    install(DIRECTORY ${REBORN_DATA_ROOT}/scenarios DESTINATION .)
endif()
if(EXISTS ${REBORN_DATA_ROOT}/mods)
    install(DIRECTORY ${REBORN_DATA_ROOT}/mods DESTINATION .)
endif()
# the third-party licenses travel with every copy (src/licenses/README.md)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/licenses DESTINATION .)
# Reborn's own license (GPL-3.0-or-later)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE DESTINATION . RENAME LICENSE.txt OPTIONAL)
# its additional permission (GPL section 7): combining with the closed DLSS and XeSS libraries
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE-ADDITIONAL-PERMISSION.txt DESTINATION . OPTIONAL)
