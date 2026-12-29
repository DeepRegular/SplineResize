# Visual Studio 2017 or later:
#   cmake -B build -A x64 (or -A Win32) && cmake --build build --config Release
# Linux cross build with clang and the MSVC SDK: see build-linux-cross.sh
cmake_minimum_required(VERSION 3.15)
project(SplineResize LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static runtime, so that no Visual C++ redistributable is needed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_library(SplineResize SHARED src/plugin.cpp src/kernel.cpp src/resample.cpp
  src/resample_sse41.cpp src/resample_avx.cpp src/resample_avx2.cpp)
target_include_directories(SplineResize PRIVATE include/avisynth)
if(NOT MSVC)
  message(FATAL_ERROR "The AviSynth C++ interface needs an MSVC compatible compiler")
endif()
target_compile_options(SplineResize PRIVATE /W4 /EHsc)
set_source_files_properties(src/resample_avx.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX")
set_source_files_properties(src/resample_avx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
