# ======================================================================================================
#  Gangland Reborn - engine build
# ======================================================================================================
#  Everything needed to compile is inside this folder (src/), including SDL2, Lua 5.0 and stb in
#  third_party/. It can be built on its own:
#
#      cmake -S src -B build -DCMAKE_BUILD_TYPE=Release
#      cmake --build build --parallel
#
#  or through the CMakeLists.txt / CMakePresets.json at the repository root. See README.md.
# ======================================================================================================
cmake_minimum_required(VERSION 3.20)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(GanglandReborn VERSION 0.3.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_subdirectory(third_party)

# ---------------------------------------------------------------------------------------------- engine
# One folder per module; see docs/architecture.md for what each one does.
set(REBORN_MODULES app audio core formats game modes render script ui ui/hud)
set(REBORN_SOURCES main.cpp)
foreach(module IN LISTS REBORN_MODULES)
    file(GLOB module_sources CONFIGURE_DEPENDS
         ${CMAKE_CURRENT_SOURCE_DIR}/${module}/*.cpp
         ${CMAKE_CURRENT_SOURCE_DIR}/${module}/*.h)
    list(APPEND REBORN_SOURCES ${module_sources})
endforeach()

# Game modes register themselves from static initialisers, so the sources are compiled straight
# into the executable (a static library would let the linker drop them).
add_executable(GanglandReborn ${REBORN_SOURCES})
target_include_directories(GanglandReborn PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(GanglandReborn PRIVATE reborn::sdl2main reborn::sdl2 reborn::lua50 reborn::stb)
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${REBORN_SOURCES})

if(MSVC)
    target_compile_options(GanglandReborn PRIVATE /W4 /permissive- /utf-8)
    target_compile_definitions(GanglandReborn PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(GanglandReborn PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    set_target_properties(GanglandReborn PROPERTIES WIN32_EXECUTABLE ON)
    if(MINGW)   # no libstdc++/libgcc DLLs needed next to the exe
        target_link_options(GanglandReborn PRIVATE -static)
    endif()
endif()

# ---------------------------------------------------------------------------------------------- run layout
# The exe expects scenarios/ and campaign.ini (and optionally mods/) next to it; it creates
# savefiles/ and settings.ini there itself. Copy the repository's scenarios
# into the build folder so the build can be started directly (with --game <Gangland folder>).
set(REBORN_DATA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. CACHE PATH "Folder that holds scenarios/ and mods/")
if(EXISTS ${REBORN_DATA_ROOT}/scenarios)
    add_custom_command(TARGET GanglandReborn POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${REBORN_DATA_ROOT}/scenarios $<TARGET_FILE_DIR:GanglandReborn>/scenarios
        COMMENT "Copying scenarios next to the executable")
endif()
if(EXISTS ${REBORN_DATA_ROOT}/campaign.ini)
    add_custom_command(TARGET GanglandReborn POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${REBORN_DATA_ROOT}/campaign.ini $<TARGET_FILE_DIR:GanglandReborn>/campaign.ini)
endif()

# `cmake --install build --prefix <Gangland>/Reborn` produces the folder players use.
install(TARGETS GanglandReborn RUNTIME DESTINATION .)
if(EXISTS ${REBORN_DATA_ROOT}/scenarios)
    install(DIRECTORY ${REBORN_DATA_ROOT}/scenarios DESTINATION .)
endif()
if(EXISTS ${REBORN_DATA_ROOT}/campaign.ini)
    install(FILES ${REBORN_DATA_ROOT}/campaign.ini DESTINATION .)
endif()
if(EXISTS ${REBORN_DATA_ROOT}/mods)
    install(DIRECTORY ${REBORN_DATA_ROOT}/mods DESTINATION .)
endif()
