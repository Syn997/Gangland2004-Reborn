cmake_minimum_required(VERSION 3.16)
project(GanglandReborn C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- SDL2 -------------------------------------------------------------------
# Windows/Visual Studio: either set SDL2_DIR to an SDL2 "devel" package, or leave
# REBORN_FETCH_SDL2=ON to download SDL2 from GitHub at configure time.
option(REBORN_FETCH_SDL2 "Download and build SDL2 if not found" ON)
find_package(SDL2 CONFIG QUIET)
if(NOT SDL2_FOUND AND REBORN_FETCH_SDL2)
    include(FetchContent)
    FetchContent_Declare(SDL2 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-2.30.9 GIT_SHALLOW TRUE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(SDL2)
endif()

# OpenGL entry points are all loaded at runtime through SDL (no link-time GL dependency).

# ---- Lua 5.0 (original version used by Gangland; see third_party/lua-5.0/REBORN_PATCHES.md)
file(GLOB LUA_SOURCES third_party/lua-5.0/*.c)
list(FILTER LUA_SOURCES EXCLUDE REGEX ".*/lua\\.c$")
add_library(lua50 STATIC ${LUA_SOURCES})
target_include_directories(lua50 PUBLIC third_party/lua-5.0)
if(MSVC)
    target_compile_options(lua50 PRIVATE /wd4244 /wd4267 /wd4996)
endif()

# ---- Engine -------------------------------------------------------------------
file(GLOB_RECURSE REBORN_SOURCES src/*.cpp src/*.c)
add_executable(reborn ${REBORN_SOURCES})
target_include_directories(reborn PRIVATE src)
if(TARGET SDL2::SDL2main)
    target_link_libraries(reborn PRIVATE SDL2::SDL2main)
endif()
if(TARGET SDL2::SDL2)
    target_link_libraries(reborn PRIVATE SDL2::SDL2)
else()
    target_link_libraries(reborn PRIVATE SDL2::SDL2-static)
endif()
target_link_libraries(reborn PRIVATE lua50)
if(WIN32)
    set_target_properties(reborn PROPERTIES WIN32_EXECUTABLE ON OUTPUT_NAME "GanglandReborn")
endif()
if(MSVC)
    target_compile_definitions(reborn PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# copy SDL2.dll next to the exe on Windows
if(WIN32 AND TARGET SDL2::SDL2)
    add_custom_command(TARGET reborn POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:reborn>)
endif()
