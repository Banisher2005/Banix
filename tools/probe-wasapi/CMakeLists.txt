add_executable(probe-wasapi main.cpp)
target_link_libraries(probe-wasapi PRIVATE banix_wasapi ole32)
target_compile_features(probe-wasapi PRIVATE cxx_std_20)
