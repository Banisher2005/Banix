add_executable(probe-process-loopback main.cpp)
target_link_libraries(probe-process-loopback PRIVATE banix_wasapi ole32 mmdevapi)
target_compile_features(probe-process-loopback PRIVATE cxx_std_20)
