// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// Filter programs and the loops that run them. Independent of AviSynth.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "kernel.h"
#include "resample_simd.h"

constexpr int kFixedBits = 14;  // 8-bit video uses 2.14 fixed point coefficients

// For every output sample: the first input sample and `size` coefficients.
struct Program {
  int source = 0;  // input length
  int target = 0;  // output length
  int size = 0;    // coefficients that carry weight
  int stride = 0;  // coefficients stored per output sample, zero padded
  std::vector<int> start;
  std::vector<int16_t> fixed;  // 8-bit input
  std::vector<float> real;     // 10..16-bit and float input

  // Check source_large_enough() first.
  Program(int source, double offset, double length, int target, const Kernel& kernel);
  static bool source_large_enough(int source, double length, int target, const Kernel& kernel);
  ProgramView view() const {
    return {source, target, size, stride, start.data(), fixed.data(), real.data()};
  }
};

// `simd` replaces the SSE2 loops; null keeps them. Pitches are in bytes. `peak` is the largest code value of uint16_t samples.

// Vertical: `width` samples per row.
void resize_v(const Program& p, const ResampleKernel* simd, uint8_t* dst, ptrdiff_t dst_pitch,
              const uint8_t* src, ptrdiff_t src_pitch, int width);
void resize_v(const Program& p, const ResampleKernel* simd, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int width, int peak);
void resize_v(const Program& p, const ResampleKernel* simd, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int width);

// Horizontal: one component whose samples are `step` elements apart.
void resize_h(const Program& p, const ResampleKernel* simd, uint8_t* dst, ptrdiff_t dst_pitch,
              const uint8_t* src, ptrdiff_t src_pitch, int height, int step, bool round);
void resize_h(const Program& p, const ResampleKernel* simd, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int height, int step, int peak);
void resize_h(const Program& p, const ResampleKernel* simd, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int height);
