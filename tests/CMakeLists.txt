add_executable(cvd_tests
  test_json_pointer.cpp
  test_json_loader.cpp
  test_schema.cpp
  test_diff.cpp
  test_policy.cpp
)
target_link_libraries(cvd_tests PRIVATE cvd_core GTest::gtest_main)
target_compile_options(cvd_tests PRIVATE ${CVD_WARNING_FLAGS})

include(GoogleTest)
gtest_discover_tests(cvd_tests)
