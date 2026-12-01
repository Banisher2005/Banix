find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(banix_rt_tests
  test_spsc_ring.cpp
)
target_link_libraries(banix_rt_tests PRIVATE banix_rt GTest::gtest_main)
gtest_discover_tests(banix_rt_tests)
