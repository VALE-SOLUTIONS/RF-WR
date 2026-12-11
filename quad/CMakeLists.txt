cmake_minimum_required(VERSION 3.16)

set(ENV{IDF_COMPONENT_MANAGER} "0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
set(scout_version_header "${CMAKE_CURRENT_SOURCE_DIR}/main/families/c5_c6_c61/scout_version.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${scout_version_header}")
file(STRINGS "${scout_version_header}" scout_version_line
    REGEX "^#define SCOUT_BUILD_VERSION \"[0-9.]+\"$")
string(REGEX MATCH "[0-9.]+" PROJECT_VER "${scout_version_line}")
project(fpv_scout)
