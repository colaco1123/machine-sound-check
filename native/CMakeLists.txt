cmake_minimum_required(VERSION 3.16)
project(machine_sound_check_dsp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Same floating point rules as the WebAssembly build: no fused multiply-add,
# no fast-math reassociation.
add_compile_options(-Wall -Wextra -Werror -ffp-contract=off)

add_library(msc_dsp STATIC
  src/msc_math.c
  src/msc_arena.c
  src/msc_fft.c
  src/msc_fingerprint.c
  src/msc_wasm_api.c)
target_include_directories(msc_dsp PUBLIC include)
# Natively the floor/ceil/sqrt builtins may become libm calls.
target_link_libraries(msc_dsp PUBLIC m)

enable_testing()
add_executable(msc_dsp_tests tests/test_dsp.c)
target_link_libraries(msc_dsp_tests PRIVATE msc_dsp)
add_test(NAME msc_dsp_tests COMMAND msc_dsp_tests)

# Optional: `cmake --build build --target wasm` writes ../dsp.wasm.
add_custom_target(wasm
  COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/build-wasm.sh
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
  COMMENT "Building dsp.wasm")
