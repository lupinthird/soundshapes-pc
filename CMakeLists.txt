cmake_minimum_required(VERSION 3.21)
include(cmake/BuildVersion.cmake)
project(soundshapes VERSION "${SS_PROJECT_VERSION}" LANGUAGES CXX)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
include(CTest)
add_subdirectory(pc)
