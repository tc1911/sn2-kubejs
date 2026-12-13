cmake_minimum_required(VERSION 3.20)
project(sn2-kubejs VERSION 0.2.2 LANGUAGES C CXX)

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
  # One source of truth for the version string: it used to be hard-coded in
  # plugin.cpp as "0.1.0" while mod.json said 0.2.2, so the log could not be
  # used to tell which build was actually running.
  target_compile_definitions(kubejs PRIVATE SN2KJS_VERSION="${PROJECT_VERSION}")
  set_target_properties(kubejs PROPERTIES OUTPUT_NAME "kubejs")
endif()
