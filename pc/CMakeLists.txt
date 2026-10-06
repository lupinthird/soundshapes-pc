cmake_minimum_required(VERSION 3.16)
project(soundshapes LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL3 REQUIRED sdl3)
pkg_check_modules(PNG REQUIRED libpng)
pkg_check_modules(FREETYPE REQUIRED freetype2)
find_package(OpenGL REQUIRED)
find_package(ZLIB REQUIRED)

add_executable(soundshapes
  src/main.cpp
  src/vfs.cpp
  src/gm.cpp
  src/draw.cpp
  src/fsa.cpp
  src/audio.cpp
  src/host.cpp
)

target_include_directories(soundshapes PRIVATE
  ${SDL3_INCLUDE_DIRS}
  ${PNG_INCLUDE_DIRS}
  ${FREETYPE_INCLUDE_DIRS}
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(soundshapes PRIVATE
  ${SDL3_LIBRARIES}
  ${PNG_LIBRARIES}
  ${FREETYPE_LIBRARIES}
  OpenGL::GL
  ZLIB::ZLIB
  m
  pthread
)

if(SDL3_LIBRARY_DIRS)
  target_link_directories(soundshapes PRIVATE ${SDL3_LIBRARY_DIRS})
endif()
