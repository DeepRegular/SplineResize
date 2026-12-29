// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// Vector versions of the loops in resample.cpp, compiled for SSE4.1, AVX and AVX2 + FMA3.
#pragma once

#include <cstddef>
#include <cstdint>

// What the loops need of a Program. No standard containers in this interface: the linker
// could pick a template compiled for AVX2 for the rest of the plugin.
struct ProgramView {
  int source, target, size, stride;
  const int* start;
  const int16_t* fixed;
  const float* real;
};

// Arguments as in resample.h. `line`: room for source + stride samples, zero at the end.
struct ResampleKernel {
  void (*v8)(const ProgramView& p, uint8_t* dst, ptrdiff_t dst_pitch,
             const uint8_t* src, ptrdiff_t src_pitch, int width);
  void (*v16)(const ProgramView& p, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int width, int peak);
  void (*v32)(const ProgramView& p, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int width);
  void (*h8)(const ProgramView& p, uint8_t* dst, ptrdiff_t dst_pitch,
             const uint8_t* src, ptrdiff_t src_pitch, int height, int step, bool round, int16_t* line);
  void (*h16)(const ProgramView& p, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int height, int step, int peak, float* line);
  void (*h32)(const ProgramView& p, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int height, float* line);
};
extern const ResampleKernel resample_sse41, resample_avx, resample_avx2;
