add_executable(banixctl
  src/main.cpp
)
target_link_libraries(banixctl
  PRIVATE banix_graph banix_wasapi ole32
)
target_compile_features(banixctl PRIVATE cxx_std_20)
