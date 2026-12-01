find_package(GTest CONFIG REQUIRED)
include(GoogleTest)

add_executable(banix_rt_tests
  test_spsc_ring.cpp
  test_rt_guard.cpp
  test_drift_controller.cpp
  test_resampler.cpp
  test_mic_chain.cpp
  test_m1_mixer.cpp
  test_matrix_mixer.cpp
  test_ipc_protocol.cpp
  test_pitfalls_audit.cpp
)
target_link_libraries(banix_rt_tests PRIVATE banix_ipc_core GTest::gtest_main)
if(WIN32)
  target_link_libraries(banix_rt_tests PRIVATE banix_wasapi ole32 avrt)
endif()
gtest_discover_tests(banix_rt_tests)

if(NOT CMAKE_CXX_FLAGS MATCHES "fsanitize=")
  add_executable(banix_rt_alloc_test
    test_rt_alloc.cpp
  )
  target_link_libraries(banix_rt_alloc_test PRIVATE banix_graph)
  if(WIN32)
    target_link_libraries(banix_rt_alloc_test PRIVATE avrt)
  endif()
  add_test(NAME BanixRtZeroAllocTest COMMAND banix_rt_alloc_test)
endif()

if(WIN32)
  add_executable(banix_wasapi_tests
    test_wasapi_streams.cpp
    test_driver_endpoints.cpp
    test_process_loopback.cpp
    test_policy_config.cpp
    test_supervisor.cpp
    test_ipc_integration.cpp
  )
  add_dependencies(banix_wasapi_tests banixd)
  target_compile_definitions(banix_wasapi_tests PRIVATE
    BANIXD_EXE_PATH_W=L"$<TARGET_FILE:banixd>"
  )
  target_link_libraries(banix_wasapi_tests PRIVATE banix_runtime banix_ipc banix_platform banix_wasapi ole32 mmdevapi authz advapi32 GTest::gtest_main)
  gtest_discover_tests(banix_wasapi_tests)
endif()
