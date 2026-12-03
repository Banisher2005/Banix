cmake_minimum_required(VERSION 3.25)
project(banix VERSION 0.4.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BANIX_BUILD_TESTS "Build Banix unit and simulation tests" ON)
option(BANIX_BUILD_WINDOWS_ONLY "Build Windows WASAPI/CLI components" ${WIN32})

if(MSVC)
  add_compile_options(/W4 /permissive- /EHsc /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

if(BANIX_BUILD_TESTS)
  enable_testing()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rnnoise_ffi/CMakeLists.txt")
  add_subdirectory(third_party/rnnoise_ffi)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/engine/CMakeLists.txt")
  add_subdirectory(engine)
endif()

if(BANIX_BUILD_WINDOWS_ONLY AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cli/CMakeLists.txt")
  add_subdirectory(cli)
endif()

if(BANIX_BUILD_WINDOWS_ONLY AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/daemon/CMakeLists.txt")
  add_subdirectory(daemon)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/CMakeLists.txt")
  add_subdirectory(tools)
endif()
