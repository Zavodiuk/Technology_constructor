cmake_minimum_required(VERSION 3.24)
project(zvd_120d LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ZVD_BUILD_MASTER "Build the 10-module master suite" ON)
option(ZVD_BUILD_TESTS "Build smoke tests" ON)
option(ZVD_BUILD_BENCHMARKS "Build benchmark binaries" ON)
option(ZVD_USE_OPENSSL "Link OpenSSL for the industry bridge" ON)
option(ZVD_USE_ZSTD "Link libzstd for benchmarks" OFF)
option(ZVD_ROUTER_USE_V2 "Use the independent router projection" ON)

if(ZVD_ROUTER_USE_V2)
  add_compile_definitions(ZVD_ROUTER_USE_V2=1)
else()
  add_compile_definitions(ZVD_ROUTER_USE_V2=0)
endif()

add_library(zvd_warnings INTERFACE)
if(MSVC)
  target_compile_options(zvd_warnings INTERFACE /W3)
else()
  target_compile_options(zvd_warnings INTERFACE
    -Wall -Wextra -Wno-unused-function -Wno-error)
endif()

find_package(OpenMP QUIET)
if(ZVD_USE_OPENSSL)
  find_package(OpenSSL REQUIRED)
endif()
if(ZVD_USE_ZSTD)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(ZSTD QUIET IMPORTED_TARGET libzstd)
  endif()
  if(NOT TARGET PkgConfig::ZSTD)
    find_library(ZSTD_LIBRARY NAMES zstd REQUIRED)
    add_library(zvd_zstd UNKNOWN IMPORTED)
    set_target_properties(zvd_zstd PROPERTIES IMPORTED_LOCATION "${ZSTD_LIBRARY}")
    add_library(ZvdZstd::zstd ALIAS zvd_zstd)
  else()
    add_library(ZvdZstd::zstd ALIAS PkgConfig::ZSTD)
  endif()
endif()

set(ZVD_GEN_DIR "${CMAKE_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${ZVD_GEN_DIR}")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/13.11_zvd_turbo_optic_v30.hpp" _turbo)
string(REGEX REPLACE "#endif // ZVD_TURBO_OPTIC_V30_HPP[^
]*
?" "" _turbo "${_turbo}")
file(WRITE "${ZVD_GEN_DIR}/turbo_optic_clean.hpp" "${_turbo}")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/13.11_zvd_radio_link_v10.hpp" _radio)
string(REGEX REPLACE "#endif // ZVD_RADIO_LINK_V10_HPP[^
]*
?" "" _radio "${_radio}")
file(WRITE "${ZVD_GEN_DIR}/radio_link_clean.hpp" "${_radio}")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/13.11_zvd_moire_radio_modem_v10.hpp" _moire)
string(REPLACE "13.11_zvd_radio_link_v10.hpp" "radio_link_clean.hpp" _moire "${_moire}")
file(WRITE "${ZVD_GEN_DIR}/moire_modem_clean.hpp" "${_moire}")

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/13.11_zvd_tactical_drone_v30.hpp" _drone)
string(REPLACE "13.11_zvd_radio_link_v10.hpp" "radio_link_clean.hpp" _drone "${_drone}")
file(WRITE "${ZVD_GEN_DIR}/drone_clean.hpp" "${_drone}")

function(zvd_link_common target)
  target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${ZVD_GEN_DIR})
  target_link_libraries(${target} PRIVATE zvd_warnings)
  if(OpenMP_CXX_FOUND)
    target_link_libraries(${target} PRIVATE OpenMP::OpenMP_CXX)
  endif()
  if(ZVD_USE_OPENSSL)
    target_link_libraries(${target} PRIVATE OpenSSL::SSL OpenSSL::Crypto)
  endif()
endfunction()

if(ZVD_BUILD_MASTER)
  add_executable(zvd_master_suite
    13.11_zvd_master_integration_suite_v30.cpp)
  zvd_link_common(zvd_master_suite)
endif()

if(ZVD_BUILD_TESTS)
  enable_testing()
  add_executable(zvd_smoke_test tests/smoke_test.cpp)
  zvd_link_common(zvd_smoke_test)
  add_test(NAME zvd_smoke COMMAND zvd_smoke_test)
  if(UNIX)
    add_test(NAME zvd_smoke_bigstack
      COMMAND bash -lc "ulimit -s 65536; $<TARGET_FILE:zvd_smoke_test>")
  endif()

  add_executable(zvd_router_v2_test tests/router_v2_test.cpp)
  zvd_link_common(zvd_router_v2_test)
  add_test(NAME zvd_router_v2 COMMAND zvd_router_v2_test)

  add_executable(zvd_qr_roundtrip_test tests/qr_roundtrip_test.cpp)
  zvd_link_common(zvd_qr_roundtrip_test)
  add_test(NAME zvd_qr_roundtrip COMMAND zvd_qr_roundtrip_test)
endif()

if(ZVD_BUILD_TESTS)
  set(ZVD_MODULE_TESTS android apple chromeos windows litho polymer fadec turbine ev ice optic radio modem drone quant)
  foreach(name IN LISTS ZVD_MODULE_TESTS)
    add_executable(zvd_module_${name} tests/modules/${name}_test.cpp)
    zvd_link_common(zvd_module_${name})
    add_test(NAME module_${name} COMMAND zvd_module_${name})
  endforeach()
endif()

if(ZVD_BUILD_BENCHMARKS)
  add_executable(zvd_router_bench benchmarks/router_bench.cpp)
  zvd_link_common(zvd_router_bench)
  if(UNIX)
    add_test(NAME zvd_router_bench
      COMMAND bash -lc "ulimit -s 65536; OMP_NUM_THREADS=1 $<TARGET_FILE:zvd_router_bench>")
  endif()

  if(ZVD_USE_ZSTD)
    add_executable(zvd_synergy_bench benchmarks/synergy_bench.cpp)
    zvd_link_common(zvd_synergy_bench)
    target_link_libraries(zvd_synergy_bench PRIVATE ZvdZstd::zstd)
    if(UNIX)
      add_test(NAME zvd_synergy_bench
        COMMAND bash -lc "ulimit -s 65536; OMP_NUM_THREADS=1 $<TARGET_FILE:zvd_synergy_bench>")
    endif()
  endif()
endif()
