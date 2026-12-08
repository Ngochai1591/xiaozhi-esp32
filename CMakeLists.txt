# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

# Add this line to disable the specific warning
add_compile_options(-Wno-missing-field-initializers)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)

set(PROJECT_VER "2.6.0")
# CI sets a growing version (2.6.<run number>) on main so devices can update over the air
if(DEFINED ENV{XIAOZHI_FW_VERSION} AND NOT "$ENV{XIAOZHI_FW_VERSION}" STREQUAL "")
    set(PROJECT_VER "$ENV{XIAOZHI_FW_VERSION}")
endif()
project(xiaozhi)
