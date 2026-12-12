# ======================================================================================================
#  third_party/CMakeLists.txt - libraries shipped with the source (see README.md in this folder)
# ======================================================================================================
#  Targets:
#    reborn::sdl2      SDL 2.30 (window, input, audio, OpenGL context) - vendored, or the system's
#    reborn::sdl2main  SDL's WinMain shim (Windows only; empty elsewhere)
#    reborn::lua50     Lua 5.0.x patched to load Gangland's 32-bit bytecode
#    reborn::stb       stb_image + stb_vorbis + stb_truetype + stb_dxt + stb_image_write
#    reborn::glslang   GLSL -> SPIR-V for the Vulkan renderer (milestone S.3)
#    reborn::vulkan_headers  Khronos' Vulkan headers (the copy inside SDL2; Vulkan itself is loaded at run time)
# ======================================================================================================

# ---------------------------------------------------------------------------------------------- SDL2
option(REBORN_USE_SYSTEM_SDL2 "Link the SDL2 installed on the system instead of the vendored copy" OFF)

add_library(reborn_sdl2 INTERFACE)
add_library(reborn_sdl2main INTERFACE)

if(REBORN_USE_SYSTEM_SDL2)
    find_package(SDL2 CONFIG REQUIRED)
    if(TARGET SDL2::SDL2)
        target_link_libraries(reborn_sdl2 INTERFACE SDL2::SDL2)
    else()
        target_link_libraries(reborn_sdl2 INTERFACE SDL2::SDL2-static)
    endif()
    if(TARGET SDL2::SDL2main)
        target_link_libraries(reborn_sdl2main INTERFACE SDL2::SDL2main)
    endif()
else()
    # static library: the game is a single executable without SDL2.dll next to it
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
    # SDL 2's scripts ask for an old CMake (3.0 ... 3.5); CMake 4 warns that this compatibility goes away. Its policies
    # are treated as 3.10's (CMake 4.0+; older versions ignore the variable) - no deprecation warnings in the build.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
    add_subdirectory(SDL2 EXCLUDE_FROM_ALL)
    unset(CMAKE_POLICY_VERSION_MINIMUM)
    target_link_libraries(reborn_sdl2 INTERFACE SDL2::SDL2-static)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(reborn_sdl2main INTERFACE SDL2::SDL2main)
    endif()
endif()

add_library(reborn::sdl2 ALIAS reborn_sdl2)
add_library(reborn::sdl2main ALIAS reborn_sdl2main)

# ---------------------------------------------------------------------------------------------- Lua 5.0
# Everything except the stand-alone interpreter (lua.c / luac.c are not shipped here).
file(GLOB LUA50_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lua-5.0/*.c)
add_library(reborn_lua50 STATIC ${LUA50_SOURCES})
target_include_directories(reborn_lua50 SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/lua-5.0)
set_target_properties(reborn_lua50 PROPERTIES C_STANDARD 99 LINKER_LANGUAGE C)
if(MSVC)
    target_compile_options(reborn_lua50 PRIVATE /W0)
    # MSVC 14.51 (Visual Studio 2026) miscompiles ltable.c's resize() when optimizing: the first table the
    # base library fills crashes (luaopen_base -> luaH_set -> resize). Unoptimized it is correct, and so is
    # clang/gcc at -O2. Table resizing is rare, so the cost is nil. The optimization is chosen per file here (the
    # C release flags of this folder lose their /O2), so /Od does not override a /O2 (warning D9025).
    foreach(config RELEASE RELWITHDEBINFO MINSIZEREL)
        string(REGEX REPLACE "/O[12x]" "" CMAKE_C_FLAGS_${config} "${CMAKE_C_FLAGS_${config}}")
    endforeach()
    set(optimized "$<$<NOT:$<CONFIG:Debug>>:/O2>")
    foreach(source ${LUA50_SOURCES})
        if(source MATCHES "ltable\\.c$")
            set_source_files_properties(${source} PROPERTIES COMPILE_OPTIONS /Od)
        else()
            set_source_files_properties(${source} PROPERTIES COMPILE_OPTIONS "${optimized}")
        endif()
    endforeach()
else()
    target_compile_options(reborn_lua50 PRIVATE -w)
endif()
add_library(reborn::lua50 ALIAS reborn_lua50)

# ---------------------------------------------------------------------------------------------- stb
add_library(reborn_stb STATIC ${CMAKE_CURRENT_SOURCE_DIR}/stb/stb_implementation.c)
target_include_directories(reborn_stb SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/stb)
if(MSVC)
    target_compile_options(reborn_stb PRIVATE /W0 $<$<NOT:$<CONFIG:Debug>>:/O2>)   # this folder's flags have no /O2 (Lua)
else()
    target_compile_options(reborn_stb PRIVATE -w)
endif()
add_library(reborn::stb ALIAS reborn_stb)

# ---------------------------------------------------------------------------------------------- glslang
# Milestone S.3: the Vulkan renderer compiles the same GLSL as the OpenGL one to SPIR-V when the game starts (Khronos'
# reference compiler; BSD / MIT / Apache-2.0, its grammar GPL-3.0 with the Bison exception - see glslang/LICENSE.txt).
# Only the compiler itself: no tools, tests, HLSL or SPIR-V optimizer.
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_JS OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
add_subdirectory(glslang EXCLUDE_FROM_ALL)
foreach(target glslang SPIRV GenericCodeGen MachineIndependent OSDependent glslang-default-resource-limits)
    if(TARGET ${target})
        if(MSVC)
            target_compile_options(${target} PRIVATE /W0)
        else()
            target_compile_options(${target} PRIVATE -w)
        endif()
    endif()
endforeach()
add_library(reborn_glslang INTERFACE)
target_link_libraries(reborn_glslang INTERFACE glslang SPIRV glslang-default-resource-limits)
add_library(reborn::glslang ALIAS reborn_glslang)

# ------------------------------------------------------------------------------------ Vulkan headers
add_library(reborn_vulkan_headers INTERFACE)
target_include_directories(reborn_vulkan_headers SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/SDL2/src/video/khronos)
add_library(reborn::vulkan_headers ALIAS reborn_vulkan_headers)

# ------------------------------------------------------------------------------------ AMD FidelityFX API (headers)
# milestone S.4: FSR 3.1 through AMD's FidelityFX API; the DLL (amd_fidelityfx_vk.dll) is loaded at run time
add_library(reborn_ffx_api INTERFACE)
target_include_directories(reborn_ffx_api SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/ffx_api/include)
add_library(reborn::ffx_api ALIAS reborn_ffx_api)

# ------------------------------------------------------------------------------------ Intel XeSS (headers)
# milestone S.4: XeSS super resolution; Intel's libxess.dll is not shipped, it is loaded at run time when it is there
add_library(reborn_xess INTERFACE)
target_include_directories(reborn_xess SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/xess/include)
add_library(reborn::xess ALIAS reborn_xess)

# ------------------------------------------------------------------------------------ NVIDIA Streamline (headers)
# milestone S.4: DLSS through Streamline; NVIDIA's sl.*.dll and nvngx_dlss.dll are not shipped, they are loaded at run
# time when they are there
add_library(reborn_streamline INTERFACE)
target_include_directories(reborn_streamline SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/streamline/include)
add_library(reborn::streamline ALIAS reborn_streamline)
