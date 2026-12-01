cmake_minimum_required(VERSION 3.20)
project(kijin LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_executable(kijin src/main.cpp src/core.cpp src/json.cpp src/search.cpp src/eval.cpp src/protocol.cpp src/binfmt.cpp src/dfpn.cpp)
find_package(Threads REQUIRED)
target_link_libraries(kijin PRIVATE Threads::Threads)

if(MSVC)
  target_link_options(kijin PRIVATE /STACK:67108864)
  target_compile_options(kijin PRIVATE /W4 /permissive- /EHsc /arch:AVX2 $<$<CONFIG:Release>:/O2 /Oi /DNDEBUG>)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(kijin PRIVATE -mavx2 -mbmi -mbmi2 -mpopcnt -mlzcnt)
  endif()
else()
  target_compile_options(kijin PRIVATE -Wall -Wextra -O3 -mavx2 -mbmi2 -mpopcnt)
endif()

# AddressSanitizer + UndefinedBehaviorSanitizer build (clang-cl only; tools\build.bat asan -> build-asan).
# Run the exe with KIJIN_CLANG_RT_DIR on PATH (it holds clang_rt.asan_dynamic-x86_64.dll).
option(KIJIN_SANITIZE "Build with -fsanitize=address,undefined (clang-cl)" OFF)
set(KIJIN_CLANG_RT_DIR "C:/Program Files/LLVM/lib/clang/23/lib/windows" CACHE PATH "clang runtime libraries")
if(KIJIN_SANITIZE)
  # the Build Tools install has no stl_asan.lib: build without the MSVC STL container annotations
  target_compile_options(kijin PRIVATE -fsanitize=address,undefined -fno-sanitize-recover=undefined -D_DISABLE_STL_ANNOTATION)
  target_link_options(kijin PRIVATE /NODEFAULTLIB:stl_asan.lib)
  target_link_directories(kijin PRIVATE "${KIJIN_CLANG_RT_DIR}")
  target_link_libraries(kijin PRIVATE clang_rt.asan_dynamic-x86_64 clang_rt.asan_dynamic_runtime_thunk-x86_64)
endif()

# Profile-guided / link-time optimisation (clang-cl only; driven by toolsuild_pgo.bat).
#   KIJIN_PGO_GEN=ON  -> instrumented exe; run `bench`, then llvm-profdata merge
#   KIJIN_PGO_USE=<merged .profdata> -> optimised exe
#   KIJIN_LTO=ON      -> thin LTO
option(KIJIN_PGO_GEN "Instrumented build for PGO (clang-cl)" OFF)
set(KIJIN_PGO_USE "" CACHE FILEPATH "Merged .profdata to optimise with (clang-cl)")
option(KIJIN_LTO "Thin LTO (clang-cl)" OFF)
if(KIJIN_PGO_GEN)
  target_compile_options(kijin PRIVATE -fprofile-instr-generate)
  target_link_options(kijin PRIVATE -fprofile-instr-generate)
endif()
if(KIJIN_PGO_USE)
  target_compile_options(kijin PRIVATE -fprofile-instr-use=${KIJIN_PGO_USE} -Wno-profile-instr-unprofiled -Wno-profile-instr-out-of-date)
endif()
if(KIJIN_LTO)
  target_compile_options(kijin PRIVATE -flto=thin)
  target_link_options(kijin PRIVATE -flto=thin -fuse-ld=lld)
endif()

# NNUE switch (reserved: the evaluator interface is EvalAcc in search.h; no network is loaded yet)
option(KIJIN_NNUE "Build the NNUE evaluator (not implemented yet)" OFF)
if(KIJIN_NNUE)
  target_compile_definitions(kijin PRIVATE KIJIN_NNUE=1)
endif()

# ctest: developer-command checks (perft, bench signatures, selfcheck, evalsym, acccheck)
enable_testing()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME dev_checks COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/dev_checks.py $<TARGET_FILE:kijin>)
endif()
