add_executable(banixctl
  src/main.cpp
)
target_include_directories(banixctl PRIVATE "${CMAKE_SOURCE_DIR}/ipc")
target_link_libraries(banixctl
  PRIVATE banix_ipc banix_platform banix_wasapi banix_graph ole32
)
target_compile_features(banixctl PRIVATE cxx_std_20)
