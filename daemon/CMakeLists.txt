add_executable(banixd
  src/main.cpp
)
target_include_directories(banixd PRIVATE "${CMAKE_SOURCE_DIR}/ipc")
target_link_libraries(banixd
  PRIVATE banix_runtime banix_ipc banix_platform banix_graph ole32 shell32 user32 advapi32
)
target_compile_features(banixd PRIVATE cxx_std_20)
