cmake_minimum_required(VERSION 3.18)
# The single place where the product version is set
project(SlimDLNA VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Generate version header before build
execute_process(
    COMMAND ${CMAKE_SOURCE_DIR}/generate_version.sh ${PROJECT_VERSION}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE VERSION_OUTPUT
    RESULT_VARIABLE VERSION_RESULT
)
if(VERSION_RESULT EQUAL 0)
    message(STATUS "${VERSION_OUTPUT}")
endif()

# Find required packages
find_package(PkgConfig REQUIRED)

# FFmpeg libraries
pkg_check_modules(AVFORMAT REQUIRED libavformat)
pkg_check_modules(AVCODEC REQUIRED libavcodec)
pkg_check_modules(AVUTIL REQUIRED libavutil)

# libmicrohttpd for HTTP server
pkg_check_modules(MICROHTTPD REQUIRED libmicrohttpd)

find_package(Threads REQUIRED)

# Embed the icons and the web interface, so the server finds them from any directory
include(cmake/EmbedIcons.cmake)
include(cmake/EmbedWeb.cmake)

# Source files
set(SOURCES
    src/main.cpp
    src/utils.cpp
    src/media.cpp
    src/scanner.cpp
    src/http_server.cpp
    src/ssdp.cpp
    src/device.cpp
    src/content_directory.cpp
    src/transcoder.cpp
    src/delivery.cpp
    src/soap.cpp
    src/cli.cpp
    src/tui.cpp
    src/ffmpeg_process.cpp
    src/server_state.cpp
    src/thumbnails.cpp
    src/web_server.cpp
)

# Headers
set(HEADERS
    src/utils.h
    src/media.h
    src/scanner.h
    src/http_server.h
    src/ssdp.h
    src/device.h
    src/content_directory.h
    src/transcoder.h
    src/delivery.h
    src/soap.h
    src/cli.h
    src/tui.h
    src/ffmpeg_process.h
    src/server_state.h
    src/thumbnails.h
    src/control.h
    src/web_server.h
)

# Create executable
add_executable(slimdlna ${SOURCES} ${HEADERS})

# Include directories
target_include_directories(slimdlna PRIVATE
    ${CMAKE_BINARY_DIR}/generated
    ${AVFORMAT_INCLUDE_DIRS}
    ${AVCODEC_INCLUDE_DIRS}
    ${AVUTIL_INCLUDE_DIRS}
    ${MICROHTTPD_INCLUDE_DIRS}
)

# Add library directories to linker search path
target_link_directories(slimdlna PRIVATE
    ${AVFORMAT_LIBRARY_DIRS}
    ${AVCODEC_LIBRARY_DIRS}
    ${AVUTIL_LIBRARY_DIRS}
    ${MICROHTTPD_LIBRARY_DIRS}
)

# Link libraries
target_link_libraries(slimdlna PRIVATE
    ${AVFORMAT_LIBRARIES}
    ${AVCODEC_LIBRARIES}
    ${AVUTIL_LIBRARIES}
    ${MICROHTTPD_LIBRARIES}
    Threads::Threads
)

# Compiler flags
target_compile_options(slimdlna PRIVATE
    -Wall
    -Wextra
    -O3
    -march=native
)

# Installation
install(TARGETS slimdlna DESTINATION bin)

# Tests: run with "ctest -j3" in the build directory
enable_testing()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    foreach(TEST_CLASS ServerTest PanelTest WebTest)
        add_test(NAME ${TEST_CLASS} COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/integration_test.py
                 $<TARGET_FILE:slimdlna> ${TEST_CLASS})
        set_tests_properties(${TEST_CLASS} PROPERTIES TIMEOUT 120)
    endforeach()
endif()
