cmake_minimum_required(VERSION 3.20)
project(sn2-kubejs VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/sn2-plugin.cmake)

if(WIN32)
  add_library(kubejs SHARED
    src/plugin.cpp
    third_party/duktape/duktape.c
  )
  sn2_add_plugin(kubejs)
  target_include_directories(kubejs PRIVATE src sdk/include third_party/duktape)
  target_compile_options(kubejs PRIVATE -Wno-cast-function-type)
  set_target_properties(kubejs PROPERTIES OUTPUT_NAME "kubejs")
endif()
