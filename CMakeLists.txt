cmake_minimum_required(VERSION 3.20)

if(POLICY CMP0091)
    cmake_policy(SET CMP0091 NEW)
endif()

project(SonicLiteConverter
    VERSION 1.0.0
    DESCRIPTION "Lightweight native Windows audio converter"
    LANGUAGES C CXX
)

if(NOT WIN32)
    message(FATAL_ERROR "SonicLite Converter targets native Windows (Win32 API) only.")
endif()

# Architecture detection (never mix x86 and x64 dependencies)
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(SONICLITE_ARCH_DIR "win64")
    set(SONICLITE_ARCH_LABEL "x64")
    set(SONICLITE_ARCH_BITS 64)
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(SONICLITE_ARCH_DIR "win32")
    set(SONICLITE_ARCH_LABEL "x86")
    set(SONICLITE_ARCH_BITS 32)
else()
    message(FATAL_ERROR "Unsupported pointer size: ${CMAKE_SIZEOF_VOID_P}")
endif()

message(STATUS "SonicLite Converter v${PROJECT_VERSION} — Target architecture: ${SONICLITE_ARCH_LABEL} (${SONICLITE_ARCH_DIR})")

# Build options
option(SONICLITE_BUILD_TESTS "Build automated CTest unit and integration tests" ON)
option(SONICLITE_STATIC_CRT "Link MSVC C runtime statically (/MT)" ON)

# Configurable dependency directories (no hardcoded developer paths)
set(SONICLITE_FFMPEG_DIR
    "${CMAKE_SOURCE_DIR}/external/ffmpeg/${SONICLITE_ARCH_DIR}"
    CACHE PATH "Directory containing architecture-matching ffmpeg.exe and ffprobe.exe"
)
set(SONICLITE_SQLITE_DIR
    "${CMAKE_SOURCE_DIR}/external/sqlite/${SONICLITE_ARCH_DIR}"
    CACHE PATH "Directory containing SQLite source or architecture-matching library"
)

# C++20 configuration
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static CRT for MSVC when enabled
if(MSVC AND SONICLITE_STATIC_CRT)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Common compile definitions and options
add_library(soniclite_build_options INTERFACE)
target_compile_definitions(soniclite_build_options INTERFACE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    STRICT
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    SONICLITE_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
    SONICLITE_VERSION_MINOR=${PROJECT_VERSION_MINOR}
    SONICLITE_VERSION_PATCH=${PROJECT_VERSION_PATCH}
    SONICLITE_VERSION_STRING="${PROJECT_VERSION}"
)

if(MSVC)
    target_compile_options(soniclite_build_options INTERFACE
        /W4
        /permissive-
        /utf-8
        /EHsc
        $<$<CONFIG:Release>:/O2 /GL>
    )
    target_link_options(soniclite_build_options INTERFACE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
elseif(MINGW)
    target_compile_options(soniclite_build_options INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -municode
    )
    target_link_options(soniclite_build_options INTERFACE
        -municode
    )
endif()

# SQLite static library (built natively per architecture from official Public Domain amalgamation)
set(SONICLITE_SQLITE_AMALGAMATION_DIR "${CMAKE_SOURCE_DIR}/external/sqlite/amalgamation")
if(EXISTS "${SONICLITE_SQLITE_AMALGAMATION_DIR}/sqlite3.c")
    add_library(soniclite_sqlite3 STATIC
        "${SONICLITE_SQLITE_AMALGAMATION_DIR}/sqlite3.c"
        "${SONICLITE_SQLITE_AMALGAMATION_DIR}/sqlite3.h"
    )
    target_include_directories(soniclite_sqlite3 PUBLIC "${SONICLITE_SQLITE_AMALGAMATION_DIR}")
    target_compile_definitions(soniclite_sqlite3 PRIVATE
        SQLITE_THREADSAFE=1
        SQLITE_OMIT_LOAD_EXTENSION
        SQLITE_DEFAULT_FOREIGN_KEYS=1
    )
    if(MSVC)
        target_compile_options(soniclite_sqlite3 PRIVATE /W0)
    else()
        target_compile_options(soniclite_sqlite3 PRIVATE -w)
    endif()
else()
    message(FATAL_ERROR "SQLite amalgamation not found at ${SONICLITE_SQLITE_AMALGAMATION_DIR}")
endif()

# Core library (non-GUI logic, testable via CTest)
add_library(soniclite_core STATIC
    src/app/app_config.cpp
    src/app/app_config.h
    src/core/conversion_service.cpp
    src/core/conversion_service.h
    src/core/media_info.cpp
    src/core/media_info.h
    src/core/source_validator.cpp
    src/core/source_validator.h
    src/database/database.cpp
    src/database/database.h
    src/database/history_repository.cpp
    src/database/history_repository.h
    src/ffmpeg/ffmpeg_runner.cpp
    src/ffmpeg/ffmpeg_runner.h
    src/ffmpeg/ffprobe_runner.cpp
    src/ffmpeg/ffprobe_runner.h
    src/network/url_policy.cpp
    src/network/url_policy.h
    src/network/winhttp_client.cpp
    src/network/winhttp_client.h
    src/settings/settings.cpp
    src/settings/settings.h
    src/tasks/task.h
    src/tasks/task_queue.cpp
    src/tasks/task_queue.h
    src/tasks/worker_pool.cpp
    src/tasks/worker_pool.h
    src/utilities/logger.cpp
    src/utilities/logger.h
    src/utilities/path_utils.cpp
    src/utilities/path_utils.h
)
target_include_directories(soniclite_core PUBLIC
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/resources"
)
target_link_libraries(soniclite_core PUBLIC
    soniclite_build_options
    soniclite_sqlite3
    shell32
    ole32
    winhttp
    ws2_32
)

# Native Win32 GUI executable
add_executable(SonicLite WIN32
    src/main.cpp
    src/app/application.cpp
    src/app/application.h
    src/gui/controls.cpp
    src/gui/controls.h
    src/gui/dialogs.cpp
    src/gui/dialogs.h
    src/gui/main_window.cpp
    src/gui/main_window.h
    resources/app.rc
)

target_include_directories(SonicLite PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/resources"
)

target_link_libraries(SonicLite PRIVATE
    soniclite_core
    comctl32
    shell32
    ole32
    comdlg32
    shlwapi
    uuid
    winhttp
    ws2_32
)

# Prevent MSVC from generating a conflicting default manifest (embedded via app.rc)
if(MSVC)
    target_link_options(SonicLite PRIVATE /MANIFEST:NO)
endif()

set_target_properties(SonicLite PROPERTIES
    OUTPUT_NAME "SonicLite"
    WIN32_EXECUTABLE TRUE
)

# Copy bundled FFmpeg binaries alongside executable if present
if(EXISTS "${SONICLITE_FFMPEG_DIR}/ffmpeg.exe")
    add_custom_command(TARGET SonicLite POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:SonicLite>/ffmpeg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SONICLITE_FFMPEG_DIR}/ffmpeg.exe"
            "$<TARGET_FILE_DIR:SonicLite>/ffmpeg/ffmpeg.exe"
        COMMENT "Staging architecture-matching ffmpeg.exe (${SONICLITE_ARCH_LABEL})"
    )
endif()

if(EXISTS "${SONICLITE_FFMPEG_DIR}/ffprobe.exe")
    add_custom_command(TARGET SonicLite POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:SonicLite>/ffmpeg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SONICLITE_FFMPEG_DIR}/ffprobe.exe"
            "$<TARGET_FILE_DIR:SonicLite>/ffmpeg/ffprobe.exe"
        COMMENT "Staging architecture-matching ffprobe.exe (${SONICLITE_ARCH_LABEL})"
    )
endif()

if(EXISTS "${SONICLITE_FFMPEG_DIR}/LICENSE.txt")
    add_custom_command(TARGET SonicLite POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:SonicLite>/ffmpeg"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SONICLITE_FFMPEG_DIR}/LICENSE.txt"
            "$<TARGET_FILE_DIR:SonicLite>/ffmpeg/LICENSE.txt"
        COMMENT "Staging FFmpeg LICENSE.txt (${SONICLITE_ARCH_LABEL})"
    )
endif()

if(SONICLITE_BUILD_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_SOURCE_DIR}/tests/CMakeLists.txt")
        add_subdirectory(tests)
    endif()
endif()
