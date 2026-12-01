add_executable(probe-policy-config main.cpp)
target_link_libraries(probe-policy-config PRIVATE ole32 runtimeobject)
target_compile_features(probe-policy-config PRIVATE cxx_std_20)
