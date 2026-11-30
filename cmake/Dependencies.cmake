include(FetchContent)

# Always build raylib from source as a SHARED library so EXE and GameLogic share
# the same RLGL state.
set(BUILD_SHARED_LIBS ON CACHE BOOL "Build shared libraries" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "Disable Raylib examples to speed up build" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "Disable Raylib tests" FORCE)
FetchContent_Declare(
    raylib
    URL https://github.com/raysan5/raylib/archive/refs/tags/6.0.tar.gz
    URL_HASH SHA256=2b3ee1e2120c7a0796b33062c7e9a694dd8a8caa56a96319ac8c8ecf54a90d0b
    DOWNLOAD_EXTRACT_TIMESTAMP True
)
set(CMAKE_C_FLAGS_BACKUP "${CMAKE_C_FLAGS}")
set(CMAKE_CXX_FLAGS_BACKUP "${CMAKE_CXX_FLAGS}")
set(RAYLIB_QUIET_FLAGS "-w")
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    string(APPEND RAYLIB_QUIET_FLAGS " -Wno-unused-command-line-argument")
endif()
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${RAYLIB_QUIET_FLAGS}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${RAYLIB_QUIET_FLAGS}")
FetchContent_MakeAvailable(raylib)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS_BACKUP}")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS_BACKUP}")
unset(CMAKE_C_FLAGS_BACKUP)
unset(CMAKE_CXX_FLAGS_BACKUP)
unset(RAYLIB_QUIET_FLAGS)

# GCC 13.3 miscompiles raylib 6.0's rlLoadTexture() at -O3 when the mipmap data
# pointer is NULL (the LoadRenderTexture() path): it emits
# glCompressedTexImage2D() for an uncompressed RGBA8 texture, leaving the FBO
# colour attachment without storage. The editor viewport then stays blank
# because every clear/draw into the render texture is discarded. Loop
# unswitching is the trigger; disable it for raylib on affected GCC releases.
if(CMAKE_C_COMPILER_ID STREQUAL "GNU" AND CMAKE_C_COMPILER_VERSION VERSION_LESS 14)
    target_compile_options(raylib PRIVATE -fno-unswitch-loops)
endif()

# raylib emits a versioned SONAME on Linux (libraylib.so.600). The linker
# name (libraylib.so) is used for linking, and the SONAME file is staged next
# to executables for the runtime loader.

# Vendored test framework, exposed as an interface target.
add_library(doctest INTERFACE)
target_include_directories(doctest INTERFACE "${CMAKE_SOURCE_DIR}/third_party")

# Stage raylib headers + import library alongside the executables so generated
# per-project CMakeLists.txt can find them with exe-relative paths.
#
# NOTE: raylib is built *after* this configure step, so on a clean build
# directory the import library does not exist yet here. The stage_raylib
# target below is what guarantees the staged lib/ directory is actually
# populated; without it, project GameLogic builds fail with
# "-lraylib not found".
set(RAYLIB_BUILD_DIR "${CMAKE_BINARY_DIR}/_deps/raylib-build/raylib")
set(RAYLIB_SOURCE_INCLUDE "${CMAKE_BINARY_DIR}/_deps/raylib-src/src")
set(RAYLIB_STAGEDIR "${CMAKE_BINARY_DIR}/raylib")
file(MAKE_DIRECTORY "${RAYLIB_STAGEDIR}/include" "${RAYLIB_STAGEDIR}/lib" "${RAYLIB_STAGEDIR}/bin")

set(RAYLIB_HEADER_DIR "${RAYLIB_BUILD_DIR}/include")
if(NOT EXISTS "${RAYLIB_HEADER_DIR}/raylib.h")
    set(RAYLIB_HEADER_DIR "${RAYLIB_SOURCE_INCLUDE}")
endif()

# Best-effort copy at configure time for build trees where raylib is already
# built (e.g. re-configuring an existing build directory).
foreach(HDR raylib.h raymath.h rcamera.h rlgl.h)
    if(EXISTS "${RAYLIB_HEADER_DIR}/${HDR}")
        file(COPY "${RAYLIB_HEADER_DIR}/${HDR}" DESTINATION "${RAYLIB_STAGEDIR}/include/")
    endif()
endforeach()

if(WIN32)
    if(EXISTS "${RAYLIB_BUILD_DIR}/libraylib.dll.a")
        file(COPY "${RAYLIB_BUILD_DIR}/libraylib.dll.a" DESTINATION "${RAYLIB_STAGEDIR}/lib/")
        if(EXISTS "${RAYLIB_STAGEDIR}/lib/libraylib.dll.a" AND NOT EXISTS "${RAYLIB_STAGEDIR}/lib/libraylib.a")
            file(RENAME "${RAYLIB_STAGEDIR}/lib/libraylib.dll.a" "${RAYLIB_STAGEDIR}/lib/libraylib.a")
        endif()
    endif()
else()
    if(EXISTS "${RAYLIB_BUILD_DIR}/libraylib.so")
        file(COPY "${RAYLIB_BUILD_DIR}/libraylib.so" DESTINATION "${RAYLIB_STAGEDIR}/lib/")
    endif()
    file(GLOB RAYLIB_SONAME_FILES "${RAYLIB_BUILD_DIR}/libraylib.so.*")
    foreach(SONAME_FILE ${RAYLIB_SONAME_FILES})
        file(COPY "${SONAME_FILE}" DESTINATION "${RAYLIB_STAGEDIR}/lib/")
    endforeach()
endif()

# Stage again after every raylib build. This is required for clean build
# directories, where the configure-time copy above finds nothing.
#
# A custom target is used instead of add_custom_command(TARGET raylib ...)
# because raylib is created in the FetchContent subdirectory, and CMake
# rejects POST_BUILD hooks on targets created in another directory.
if(WIN32)
    add_custom_target(stage_raylib
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${RAYLIB_STAGEDIR}/include" "${RAYLIB_STAGEDIR}/lib" "${RAYLIB_STAGEDIR}/bin"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_LINKER_FILE:raylib>" "${RAYLIB_STAGEDIR}/lib/libraylib.a"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:raylib>" "${RAYLIB_STAGEDIR}/bin/libraylib.dll"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/raylib.h" "${RAYLIB_STAGEDIR}/include/raylib.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/raymath.h" "${RAYLIB_STAGEDIR}/include/raymath.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/rcamera.h" "${RAYLIB_STAGEDIR}/include/rcamera.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/rlgl.h" "${RAYLIB_STAGEDIR}/include/rlgl.h"
        COMMENT "Staging raylib for generated project builds"
        VERBATIM
    )
else()
    add_custom_target(stage_raylib
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${RAYLIB_STAGEDIR}/include" "${RAYLIB_STAGEDIR}/lib" "${RAYLIB_STAGEDIR}/bin"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_LINKER_FILE:raylib>" "${RAYLIB_STAGEDIR}/lib/libraylib.so"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_SONAME_FILE:raylib>" "${RAYLIB_STAGEDIR}/lib/$<TARGET_SONAME_FILE_NAME:raylib>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_SONAME_FILE:raylib>" "${RAYLIB_STAGEDIR}/bin/$<TARGET_SONAME_FILE_NAME:raylib>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/raylib.h" "${RAYLIB_STAGEDIR}/include/raylib.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/raymath.h" "${RAYLIB_STAGEDIR}/include/raymath.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/rcamera.h" "${RAYLIB_STAGEDIR}/include/rcamera.h"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${RAYLIB_HEADER_DIR}/rlgl.h" "${RAYLIB_STAGEDIR}/include/rlgl.h"
        COMMENT "Staging raylib for generated project builds"
        VERBATIM
    )
endif()
add_dependencies(stage_raylib raylib)

# Copy runtime assets next to the executables.
if(EXISTS "${CMAKE_SOURCE_DIR}/EngineContent")
  file(COPY ${CMAKE_SOURCE_DIR}/EngineContent DESTINATION ${CMAKE_BINARY_DIR})
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/EngineContent/config.ini")
  file(COPY ${CMAKE_SOURCE_DIR}/EngineContent/config.ini DESTINATION ${CMAKE_BINARY_DIR})
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/templates/SlimeQuest/Assets")
  file(COPY ${CMAKE_SOURCE_DIR}/templates/SlimeQuest/Assets DESTINATION ${CMAKE_BINARY_DIR})
endif()
