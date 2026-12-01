add_executable(e2e-audio-helper
  main.cpp
)
target_include_directories(e2e-audio-helper PRIVATE "${CMAKE_SOURCE_DIR}/ipc")
target_link_libraries(e2e-audio-helper
  PRIVATE banix_ipc banix_wasapi banix_platform ole32 mmdevapi
)
target_compile_features(e2e-audio-helper PRIVATE cxx_std_20)
