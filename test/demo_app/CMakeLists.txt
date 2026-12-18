cmake_minimum_required(VERSION 3.16)

# TEST ONLY: links every component of this repository into one image, so a
# change that only breaks the ESP-IDF side is noticed here.
set(E4X ${CMAKE_CURRENT_LIST_DIR}/../..)
list(APPEND EXTRA_COMPONENT_DIRS ${E4X}/components ${E4X}/test/demo)
set(PROJECT_VER "0.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(e4x_demo)
