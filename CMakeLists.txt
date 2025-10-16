cmake_minimum_required(VERSION 3.15)
project(SlimDLNA VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Generate version header before build
execute_process(
    COMMAND ${CMAKE_SOURCE_DIR}/generate_version.sh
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
)

# Create executable
add_executable(slimdlna ${SOURCES} ${HEADERS})

# Include directories
target_include_directories(slimdlna PRIVATE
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

