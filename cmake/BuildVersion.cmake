include_guard(GLOBAL)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_LIST_DIR}/../VERSION")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../VERSION" SS_PROJECT_VERSION)
string(STRIP "${SS_PROJECT_VERSION}" SS_PROJECT_VERSION)
if(NOT SS_PROJECT_VERSION MATCHES "^[0-9]+\\.[0-9]+(\\.[0-9]+)?$")
  message(FATAL_ERROR "VERSION must contain major.minor or major.minor.patch.")
endif()

set(SS_BUILD_NUMBER "0" CACHE STRING "CI build number (0 for local builds)")
if(NOT SS_BUILD_NUMBER MATCHES "^(0|[1-9][0-9]*)$")
  message(FATAL_ERROR "SS_BUILD_NUMBER must be a non-negative integer.")
endif()
set(SS_BUILD_REVISION "unknown" CACHE STRING "Source commit for this build")
set(SS_FULL_VERSION "${SS_PROJECT_VERSION}.${SS_BUILD_NUMBER}")

configure_file("${CMAKE_CURRENT_LIST_DIR}/build-info.txt.in"
  "${CMAKE_BINARY_DIR}/build-info.txt" @ONLY NEWLINE_STYLE UNIX)
message(STATUS "Sound Shapes ${SS_FULL_VERSION}")
