find_path(SOXR_INCLUDE_DIR NAMES soxr.h REQUIRED)
find_library(SOXR_LIBRARY NAMES soxr REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

add_library(banix_rt INTERFACE)
target_include_directories(banix_rt INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(banix_rt INTERFACE cxx_std_20)

add_library(banix_dsp STATIC
  src/resampler.cpp
  src/dsp/mic_chain.cpp
)
target_include_directories(banix_dsp
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE ${SOXR_INCLUDE_DIR}
)
target_link_libraries(banix_dsp
  PUBLIC banix_rt
  PRIVATE ${SOXR_LIBRARY} banix_rnnoise
)
target_compile_features(banix_dsp PUBLIC cxx_std_20)

add_library(banix_graph STATIC
  src/graph/m1_mixer.cpp
  src/graph/matrix_mixer.cpp
)
target_include_directories(banix_graph
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(banix_graph
  PUBLIC banix_dsp banix_rt
)
target_compile_features(banix_graph PUBLIC cxx_std_20)

if(WIN32)
  add_library(banix_wasapi STATIC
    src/wasapi/device_enum.cpp
    src/wasapi/process_loopback.cpp
  )
  target_include_directories(banix_wasapi
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_link_libraries(banix_wasapi
    PUBLIC banix_rt
    PRIVATE ole32 avrt mmdevapi
  )
  target_compile_features(banix_wasapi PUBLIC cxx_std_20)

  add_library(banix_platform STATIC
    src/platform/policy_config.cpp
    src/platform/default_device_guard.cpp
    src/platform/supervisor.cpp
  )
  target_include_directories(banix_platform
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  )
  target_link_libraries(banix_platform
    PUBLIC banix_wasapi nlohmann_json::nlohmann_json
    PRIVATE ole32 runtimeobject powrprof
  )
  target_compile_features(banix_platform PUBLIC cxx_std_20)
endif()

if(BANIX_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/CMakeLists.txt")
  add_subdirectory(tests)
endif()
