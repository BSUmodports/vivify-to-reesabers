# Host (Linux/macOS) build of VTR's platform-independent core, its unit tests
# and the vtr-parity test harness. This is a testing build only; the product is
# the Quest mod built by the top-level CMakeLists.txt.
#
#   cmake -S host -B build-host -G Ninja && cmake --build build-host
#   ctest --test-dir build-host --output-on-failure
cmake_minimum_required(VERSION 3.22)
project(vtr_host LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Debug)
endif()
option(VTR_SANITIZE "Build with address/undefined sanitizers" ON)
if(VTR_SANITIZE AND NOT APPLE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../core ${CMAKE_CURRENT_BINARY_DIR}/core)

add_executable(vtr_core_tests ${CMAKE_CURRENT_SOURCE_DIR}/../tests/test_core.cpp)
target_link_libraries(vtr_core_tests PRIVATE vtr_core)

add_executable(vtr-parity ${CMAKE_CURRENT_SOURCE_DIR}/../cli/vtr_parity.cpp)
target_link_libraries(vtr-parity PRIVATE vtr_core)

enable_testing()
add_test(NAME core-unit-tests COMMAND vtr_core_tests)
add_test(NAME parity-fixtures COMMAND vtr-parity run ${CMAKE_CURRENT_SOURCE_DIR}/../fixtures)
