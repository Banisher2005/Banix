add_library(banix_rt INTERFACE)
target_include_directories(banix_rt INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(banix_rt INTERFACE cxx_std_20)

if(BANIX_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
  add_subdirectory(tests)
endif()
