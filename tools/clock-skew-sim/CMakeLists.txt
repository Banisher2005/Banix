add_executable(clock-skew-sim main.cpp)
target_link_libraries(clock-skew-sim PRIVATE banix_graph)
target_compile_features(clock-skew-sim PRIVATE cxx_std_20)
