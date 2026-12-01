find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(banix_rt_tests
  test_spsc_ring.cpp
  test_rt_guard.cpp
  test_drift_controller.cpp
  test_resampler.cpp
)
target_link_libraries(banix_rt_tests PRIVATE banix_dsp GTest::gtest_main)
if(WIN32)
  target_link_libraries(banix_rt_tests PRIVATE avrt)
endif()
gtest_discover_tests(banix_rt_tests)
