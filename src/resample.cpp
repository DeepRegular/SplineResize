// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// Based on the resampler of AviSynth 2.5, Copyright 2002 Ben Rudiak-Gould et al.
#include "resample.h"

#include <algorithm>
#include <cmath>

#include <emmintrin.h>

namespace {

double filter_step(double length, int target) { return std::min(target / length, 1.0); }

template <typename T>
const T* row(const T* p, ptrdiff_t bytes) {
  return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(p) + bytes);
}
template <typename T>
T* row(T* p, ptrdiff_t bytes) {
  return reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(p) + bytes);
}

__m128i load(const void* p) { return _mm_loadu_si128(static_cast<const __m128i*>(p)); }
void store(void* p, __m128i v) { _mm_storeu_si128(static_cast<__m128i*>(p), v); }

uint8_t clip8(int v) { return static_cast<uint8_t>(std::clamp(v, 0, 255)); }

uint16_t clip16(float v, float peak) {
  return static_cast<uint16_t>(
      _mm_cvtss_si32(_mm_set_ss(std::min(std::max(v, 0.0f), peak))));
}

int sum(__m128i v) {
  v = _mm_add_epi32(v, _mm_shuffle_epi32(v, _MM_SHUFFLE(1, 0, 3, 2)));
  v = _mm_add_epi32(v, _mm_shuffle_epi32(v, _MM_SHUFFLE(2, 3, 0, 1)));
  return _mm_cvtsi128_si32(v);
}

float sum(__m128 v) {
  v = _mm_add_ps(v, _mm_movehl_ps(v, v));
  v = _mm_add_ss(v, _mm_shuffle_ps(v, v, 1));
  return _mm_cvtss_f32(v);
}

int filter(const int16_t* s, const int16_t* c, int n) {
  __m128i acc = _mm_setzero_si128();
  for (int k = 0; k < n; k += 8)
    acc = _mm_add_epi32(acc, _mm_madd_epi16(load(s + k), load(c + k)));
  return sum(acc);
}

float filter(const float* s, const float* c, int n) {
  __m128 a = _mm_setzero_ps(), b = _mm_setzero_ps();
  for (int k = 0; k < n; k += 8) {
    a = _mm_add_ps(a, _mm_mul_ps(_mm_loadu_ps(s + k), _mm_loadu_ps(c + k)));
    b = _mm_add_ps(b, _mm_mul_ps(_mm_loadu_ps(s + k + 4), _mm_loadu_ps(c + k + 4)));
  }
  return sum(_mm_add_ps(a, b));
}

// One line of input, zero padded so that the filter may read whole vectors.
template <typename Wide>
std::vector<Wide> scratch(const Program& p) {
  return std::vector<Wide>(p.source + p.stride, Wide(0));
}

// Runs a horizontal program on every row. Each row is first widened into a
// scratch line.
template <typename Wide, typename T, typename Write>
void rows_h(const Program& p, const std::vector<Wide>& coeffs, T* dst, ptrdiff_t dst_pitch,
            const T* src, ptrdiff_t src_pitch, int height, int step, Write write) {
  std::vector<Wide> line = scratch<Wide>(p);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < p.source; ++x)
      line[x] = static_cast<Wide>(src[x * step]);
    const Wide* c = coeffs.data();
    for (int x = 0; x < p.target; ++x, c += p.stride)
      dst[x * step] = write(filter(line.data() + p.start[x], c, p.stride));
    src = row(src, src_pitch);
    dst = row(dst, dst_pitch);
  }
}

}  // namespace

bool Program::source_large_enough(int source, double length, int target, const Kernel& kernel) {
  return source > kernel.support() / filter_step(length, target);
}

Program::Program(int source, double offset, double length, int target, const Kernel& kernel)
    : source(source), target(target) {
  const double step = filter_step(length, target);
  const double support = kernel.support() / step;
  // A kernel wider than the picture would read past its end, so stop there; the
  // weights are normalised over what is left, as they are at any other edge.
  size = std::min(static_cast<int>(std::ceil(support * 2)), source);
  stride = (size + 7) & ~7;

  start.resize(target);
  fixed.assign(size_t(target) * stride, 0);
  real.assign(size_t(target) * stride, 0.0f);
  std::vector<double> weight(size);

  // Keeps the centre of the picture where it is.
  double pos = offset + (length - target) / (target * 2.0);

  for (int i = 0; i < target; ++i, pos += length / target) {
    const double centre = std::clamp(pos, 0.0, source - 1.0);
    // Clamped before the conversion: pos can be far outside of int.
    const int end = static_cast<int>(std::clamp(pos + support, 0.0, source - 1.0));
    const int first = std::max(end - size + 1, 0);
    start[i] = first;

    double total = 0.0;
    for (int k = 0; k < size; ++k)
      total += weight[k] = kernel((first + k - centre) * step);
    if (total == 0.0)
      total = 1.0;

    // Rounding the running sum makes the coefficients add up to exactly 1.
    constexpr double one = 1 << kFixedBits;
    double before = 0.0;
    for (int k = 0; k < size; ++k) {
      const double after = before + weight[k] / total;
      const size_t at = size_t(i) * stride + k;
      fixed[at] = static_cast<int16_t>(int(after * one + 0.5) - int(before * one + 0.5));
      real[at] = static_cast<float>(weight[k] / total);
      before = after;
    }
  }
}

void resize_v(const Program& p, const ResampleKernel* simd, uint8_t* dst, ptrdiff_t dst_pitch,
              const uint8_t* src, ptrdiff_t src_pitch, int width) {
  if (simd) return simd->v8(p.view(), dst, dst_pitch, src, src_pitch, width);
  const __m128i zero = _mm_setzero_si128();
  const __m128i half = _mm_set1_epi32(1 << (kFixedBits - 1));
  const int16_t* c = p.fixed.data();

  for (int y = 0; y < p.target; ++y, c += p.stride, dst += dst_pitch) {
    const uint8_t* top = src + p.start[y] * src_pitch;
    int x = 0;
    for (; x + 16 <= width; x += 16) {
      __m128i acc[4] = {half, half, half, half};
      const uint8_t* s = top + x;
      for (int k = 0; k < p.size; k += 2, s += 2 * src_pitch) {
        const bool pair = k + 1 < p.size;
        const __m128i a = load(s);
        const __m128i b = pair ? load(s + src_pitch) : zero;
        const __m128i cc = _mm_unpacklo_epi16(_mm_set1_epi16(c[k]),
                                              _mm_set1_epi16(pair ? c[k + 1] : int16_t(0)));
        const __m128i lo = _mm_unpacklo_epi8(a, b), hi = _mm_unpackhi_epi8(a, b);
        acc[0] = _mm_add_epi32(acc[0], _mm_madd_epi16(_mm_unpacklo_epi8(lo, zero), cc));
        acc[1] = _mm_add_epi32(acc[1], _mm_madd_epi16(_mm_unpackhi_epi8(lo, zero), cc));
        acc[2] = _mm_add_epi32(acc[2], _mm_madd_epi16(_mm_unpacklo_epi8(hi, zero), cc));
        acc[3] = _mm_add_epi32(acc[3], _mm_madd_epi16(_mm_unpackhi_epi8(hi, zero), cc));
      }
      for (__m128i& v : acc)
        v = _mm_srai_epi32(v, kFixedBits);
      store(dst + x, _mm_packus_epi16(_mm_packs_epi32(acc[0], acc[1]),
                                      _mm_packs_epi32(acc[2], acc[3])));
    }
    for (; x < width; ++x) {
      int v = 1 << (kFixedBits - 1);
      for (int k = 0; k < p.size; ++k)
        v += top[x + k * src_pitch] * c[k];
      dst[x] = clip8(v >> kFixedBits);
    }
  }
}

void resize_v(const Program& p, const ResampleKernel* simd, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int width, int peak) {
  if (simd) return simd->v16(p.view(), dst, dst_pitch, src, src_pitch, width, peak);
  const __m128i zero = _mm_setzero_si128();
  const __m128i bias32 = _mm_set1_epi32(32768);
  const __m128i bias16 = _mm_set1_epi16(-32768);
  const __m128 top_code = _mm_set1_ps(float(peak));
  const float* c = p.real.data();

  for (int y = 0; y < p.target; ++y, c += p.stride, dst = row(dst, dst_pitch)) {
    const uint16_t* top = row(src, p.start[y] * src_pitch);
    int x = 0;
    for (; x + 8 <= width; x += 8) {
      __m128 lo = _mm_setzero_ps(), hi = _mm_setzero_ps();
      const uint16_t* s = top + x;
      for (int k = 0; k < p.size; ++k, s = row(s, src_pitch)) {
        const __m128i v = load(s);
        const __m128 cc = _mm_set1_ps(c[k]);
        lo = _mm_add_ps(lo, _mm_mul_ps(_mm_cvtepi32_ps(_mm_unpacklo_epi16(v, zero)), cc));
        hi = _mm_add_ps(hi, _mm_mul_ps(_mm_cvtepi32_ps(_mm_unpackhi_epi16(v, zero)), cc));
      }
      lo = _mm_min_ps(_mm_max_ps(lo, _mm_setzero_ps()), top_code);
      hi = _mm_min_ps(_mm_max_ps(hi, _mm_setzero_ps()), top_code);
      // SSE2 can only pack signed, so shift the range down and back up.
      const __m128i packed = _mm_packs_epi32(_mm_sub_epi32(_mm_cvtps_epi32(lo), bias32),
                                             _mm_sub_epi32(_mm_cvtps_epi32(hi), bias32));
      store(dst + x, _mm_xor_si128(packed, bias16));
    }
    for (; x < width; ++x) {
      float v = 0.0f;
      for (int k = 0; k < p.size; ++k)
        v += float(*row(top + x, k * src_pitch)) * c[k];
      dst[x] = clip16(v, float(peak));
    }
  }
}

void resize_v(const Program& p, const ResampleKernel* simd, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int width) {
  if (simd) return simd->v32(p.view(), dst, dst_pitch, src, src_pitch, width);
  const float* c = p.real.data();
  for (int y = 0; y < p.target; ++y, c += p.stride, dst = row(dst, dst_pitch)) {
    const float* top = row(src, p.start[y] * src_pitch);
    int x = 0;
    for (; x + 8 <= width; x += 8) {
      __m128 lo = _mm_setzero_ps(), hi = _mm_setzero_ps();
      const float* s = top + x;
      for (int k = 0; k < p.size; ++k, s = row(s, src_pitch)) {
        const __m128 cc = _mm_set1_ps(c[k]);
        lo = _mm_add_ps(lo, _mm_mul_ps(_mm_loadu_ps(s), cc));
        hi = _mm_add_ps(hi, _mm_mul_ps(_mm_loadu_ps(s + 4), cc));
      }
      _mm_storeu_ps(dst + x, lo);
      _mm_storeu_ps(dst + x + 4, hi);
    }
    for (; x < width; ++x) {
      float v = 0.0f;
      for (int k = 0; k < p.size; ++k)
        v += *row(top + x, k * src_pitch) * c[k];
      dst[x] = v;
    }
  }
}

void resize_h(const Program& p, const ResampleKernel* simd, uint8_t* dst, ptrdiff_t dst_pitch,
              const uint8_t* src, ptrdiff_t src_pitch, int height, int step, bool round) {
  if (simd) return simd->h8(p.view(), dst, dst_pitch, src, src_pitch, height, step, round, scratch<int16_t>(p).data());
  const int bias = round ? 1 << (kFixedBits - 1) : 0;
  rows_h(p, p.fixed, dst, dst_pitch, src, src_pitch, height, step,
         [bias](int v) { return clip8((v + bias) >> kFixedBits); });
}

void resize_h(const Program& p, const ResampleKernel* simd, uint16_t* dst, ptrdiff_t dst_pitch,
              const uint16_t* src, ptrdiff_t src_pitch, int height, int step, int peak) {
  if (simd) return simd->h16(p.view(), dst, dst_pitch, src, src_pitch, height, step, peak, scratch<float>(p).data());
  rows_h(p, p.real, dst, dst_pitch, src, src_pitch, height, step,
         [peak](float v) { return clip16(v, float(peak)); });
}

void resize_h(const Program& p, const ResampleKernel* simd, float* dst, ptrdiff_t dst_pitch,
              const float* src, ptrdiff_t src_pitch, int height) {
  if (simd) return simd->h32(p.view(), dst, dst_pitch, src, src_pitch, height, scratch<float>(p).data());
  rows_h(p, p.real, dst, dst_pitch, src, src_pitch, height, 1, [](float v) { return v; });
}
