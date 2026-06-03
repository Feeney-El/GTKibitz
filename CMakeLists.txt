cmake_minimum_required(VERSION 3.20)
project(my_gtk_app CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 17) 
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED IMPORTED_TARGET gtkmm-4.0)

# 1. Gather ALL source files from their respective directories
set(SOURCES 
    main.cpp
    src/home_win/cb.cpp
)

add_executable(${PROJECT_NAME} ${SOURCES})

# 2. Tell CMake to look at the project root for header files
# This makes it easier to use paths like #include "src/home_tab/HomeTab.h"
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(${PROJECT_NAME} PRIVATE PkgConfig::GTKMM)
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/static" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")
