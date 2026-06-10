cmake_minimum_required(VERSION 3.10)
project(GtkApp CXX)

# Enforce modern C++ standards
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Locate PkgConfig tool within the environment
find_package(PkgConfig REQUIRED)

# Check for GTKmm dependencies (using gtkmm-4.0 for GTK4)
pkg_check_modules(GTKMM REQUIRED IMPORTED_TARGET gtkmm-4.0)

# Define all your C++ source files in one place
# Make sure "src/home_win/cb.cpp" is the file that contains ChessboardTab::ChessboardTab()
set(SOURCES 
    main.cpp
    src/home_win/cb.cpp
)

# Define the executable target ONCE
add_executable(${PROJECT_NAME} ${SOURCES})

# Tell CMake to look at the project root for header files
target_include_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Link the GTKmm targets to your application
target_link_libraries(${PROJECT_NAME} PRIVATE PkgConfig::GTKMM)

# Copy static assets to the build folder
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/static" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}")

