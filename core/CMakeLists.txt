# Platform-independent VTR conversion core. Built into the Quest mod and,
# on Linux/macOS, into the unit tests and the vtr-parity test harness.
file(GLOB VTR_CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(vtr_core STATIC ${VTR_CORE_SOURCES})
target_include_directories(vtr_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(vtr_core PUBLIC cxx_std_20)
set_target_properties(vtr_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(NOT MSVC)
  target_compile_options(vtr_core PRIVATE -Wall -Wextra)
endif()
# Parity: ARM64 (Quest) and x86-64 (CI) must produce bit-identical floats, so
# forbid fused multiply-add contraction, which differs between targets.
if(NOT MSVC)
  target_compile_options(vtr_core PRIVATE -ffp-contract=off)
endif()
# zlib (system library on Android and Linux/macOS): inflating QMOD zips for the updater.
if(ANDROID)
  target_link_libraries(vtr_core PUBLIC z)
else()
  find_package(ZLIB REQUIRED)
  target_link_libraries(vtr_core PUBLIC ZLIB::ZLIB)
endif()
