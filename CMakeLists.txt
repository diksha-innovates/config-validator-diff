cmake_minimum_required(VERSION 3.16)

if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()

project(config_validator_diff CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()

# Strict warnings apply only to our own targets (via target_compile_options
# below), not to third-party code pulled in via FetchContent — e.g.
# googletest's own sources trip -Wcharacter-conversion on some compilers,
# which isn't ours to fix.
set(CVD_WARNING_FLAGS -Wall -Wextra -Wpedantic -Werror)

option(ENABLE_ASAN "Build with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)
option(ENABLE_UBSAN "Build with UndefinedBehaviorSanitizer" OFF)
option(BUILD_TESTS "Build unit tests" ON)

if(ENABLE_ASAN)
  add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address)
endif()

if(ENABLE_UBSAN)
  add_compile_options(-fsanitize=undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=undefined)
endif()

include(FetchContent)

FetchContent_Declare(
  json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
)
FetchContent_MakeAvailable(json)

add_library(cvd_core STATIC
  src/json_loader.cpp
  src/json_pointer.cpp
  src/schema.cpp
  src/diff.cpp
  src/policy.cpp
  src/report.cpp
)
target_include_directories(cvd_core PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(cvd_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_options(cvd_core PRIVATE ${CVD_WARNING_FLAGS})

add_executable(config-validator-diff src/main.cpp)
target_link_libraries(config-validator-diff PRIVATE cvd_core)
target_compile_options(config-validator-diff PRIVATE ${CVD_WARNING_FLAGS})

if(BUILD_TESTS)
  enable_testing()

  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/releases/download/v1.15.2/googletest-1.15.2.tar.gz
    URL_HASH SHA256=7b42b4d6ed48810c5362c265a17faebe90dc2373c885e5216439d37927f02926
  )
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  add_subdirectory(tests)
endif()
