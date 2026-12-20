cmake_minimum_required(VERSION 3.15)

project(GtkmmApp LANGUAGES CXX)

# ============================================================
# C++ configuration
# ============================================================

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_INCLUDES OFF)

# ============================================================
# Rust crates
#
# Cargo must run on every build, not only when the .a is missing:
# the archive's timestamp says nothing about whether the Rust
# sources changed. cargo itself is a no-op when nothing changed.
# ============================================================

find_program(CARGO_EXECUTABLE cargo)
if(NOT CARGO_EXECUTABLE)
    message(FATAL_ERROR "cargo not found in PATH (needed for the Rust engine libraries)")
endif()

set(RUST_CRATE_DIR
    ${CMAKE_SOURCE_DIR}/src/logic/piece_location/location_lib
)
set(RUST_LIB
    ${RUST_CRATE_DIR}/target/release/libchess_engine.a
)

set(RUST_ENGINE_CRATE_DIR
    ${CMAKE_SOURCE_DIR}/src/logic/engine_communicate
)
set(RUST_ENGINE_LIB
    ${RUST_ENGINE_CRATE_DIR}/target/release/libchess_engine_bridge.a
)


add_custom_target(rust_chess_engine ALL
    COMMAND ${CARGO_EXECUTABLE} build --release
    WORKING_DIRECTORY ${RUST_CRATE_DIR}
    BYPRODUCTS ${RUST_LIB}
    COMMENT "Building Rust chess engine library"
    VERBATIM
)

add_custom_target(chess_engine_bridge ALL
    COMMAND ${CARGO_EXECUTABLE} build --release
    WORKING_DIRECTORY ${RUST_ENGINE_CRATE_DIR}
    BYPRODUCTS ${RUST_ENGINE_LIB}
    COMMENT "Building Rust chess engine bridge"
    VERBATIM
)


# ============================================================
# GTKMM
# ============================================================

find_package(PkgConfig REQUIRED)

pkg_check_modules(
    GTKMM
    REQUIRED
    IMPORTED_TARGET
    gtkmm-4.0
)


# ============================================================
# C++ source files
# ============================================================

file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
)

set(SOURCES
    main.cpp
    ${APP_SOURCES}
    src/home_win/chess_logic_rs.h
)

list(REMOVE_ITEM SOURCES "")   # guard against an empty glob

message(STATUS "Sources: ${SOURCES}")


# ============================================================
# Executable
# ============================================================

add_executable(GtkmmApp
    ${SOURCES}
    src/home_win/chess_logic_rs.h
)

option(WIN32_GUI_SUBSYSTEM "Hide the Windows console window when launching the app" OFF)

if(WIN32)
    enable_language(RC)
    set(APP_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/static/logo/logo.ico")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app_icon.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc"
        @ONLY
    )
    target_sources(GtkmmApp PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app_icon.rc")
    if(WIN32_GUI_SUBSYSTEM)
        set_target_properties(GtkmmApp PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
endif()


# ============================================================
# Build dependencies
# ============================================================

add_dependencies(
    GtkmmApp
    rust_chess_engine
    chess_engine_bridge
)


# ============================================================
# Include directories
# ============================================================

target_include_directories(GtkmmApp PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/home_win
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party   # nlohmann/json.hpp
)


# ============================================================
# Link libraries
# ============================================================

target_link_libraries(GtkmmApp PRIVATE
    PkgConfig::GTKMM
    ${RUST_LIB}
    ${RUST_ENGINE_LIB}
)

# Rust std and the Windows-specific code (winsock, Media Foundation + waveOut sound) need these
# system libraries; they only exist on Windows.
if(WIN32)
    target_link_libraries(GtkmmApp PRIVATE
        ws2_32
        ntdll
        synchronization
        userenv
        bcrypt
        advapi32
        winmm
        mfplat
        mfreadwrite
        mfuuid
        ole32
    )
endif()


# ============================================================
# Copy static resources
# ============================================================

# After every link, not once at configure time: a newly added asset (a sound, a board image) has to
# reach the build tree without a re-configure, which is exactly what file(COPY) would not do.
add_custom_command(TARGET GtkmmApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/static
        ${CMAKE_CURRENT_BINARY_DIR}/static
    COMMENT "Copying static resources"
    VERBATIM
)