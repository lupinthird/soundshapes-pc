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

# GameMonkey 1.29.4. C++14 keeps the `register` keyword in the generated
# scanner and interpreter. The rest of this project stays C++20.
set(GM_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../gamemonkeyengine_win/gmsrc/src)
file(GLOB GM_SOURCES ${GM_ROOT}/gm/*.cpp)
list(REMOVE_ITEM GM_SOURCES ${GM_ROOT}/gm/gmDebugger.cpp)

add_library(gm STATIC ${GM_SOURCES} ${GM_ROOT}/binds/gmStringLib.cpp ${GM_ROOT}/binds/gmMathLib.cpp
  ${GM_ROOT}/binds/gmHelpers.cpp)
set_target_properties(gm PROPERTIES
  CXX_STANDARD 14
  CXX_STANDARD_REQUIRED ON
  CXX_EXTENSIONS ON
)
target_include_directories(gm PUBLIC
  ${GM_ROOT}/platform/linux64
  ${GM_ROOT}/gm
  ${GM_ROOT}/binds
)
# Generated gmParser.cpp stores small integers in a pointer-typed bison slot
# and casts them back. g++ rejects that cast; MSVC accepts it.
target_compile_options(gm PRIVATE -fpermissive)
target_link_libraries(gm PUBLIC m)

add_executable(gm_smoke src/gm_smoke.cpp)
target_link_libraries(gm_smoke PRIVATE gm)

add_executable(gm_run src/gm_run.cpp src/vfs.cpp src/draw.cpp src/fsa.cpp src/audio.cpp)
target_include_directories(gm_run PRIVATE
  ${SDL3_INCLUDE_DIRS}
  ${PNG_INCLUDE_DIRS}
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(gm_run PRIVATE
  gm
  ${SDL3_LIBRARIES}
  ${PNG_LIBRARIES}
  OpenGL::GL
  ZLIB::ZLIB
  m
)
if(SDL3_LIBRARY_DIRS)
  target_link_directories(gm_run PRIVATE ${SDL3_LIBRARY_DIRS})
endif()

add_executable(psarc_extract src/psarc_extract.cpp src/vfs.cpp)
target_include_directories(psarc_extract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(psarc_extract PRIVATE ZLIB::ZLIB)
