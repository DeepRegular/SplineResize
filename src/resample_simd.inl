// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// See resample_simd.h. SSE4.1 and AVX add in the same order as resample.cpp and give the
// same output. FMA3 skips a rounding, so there the last bit of a float can differ; 8-bit
// video is computed in integers and is the same everywhere.
#include "resample_simd.h"
#include "simd256.h"

#include <cstring>

namespace {

constexpr int kFixedBits = 14;

#if SIMD_LEVEL == 3
inline __m256 muladd(__m256 a, __m256 b, __m256 c) { return _mm256_fmadd_ps(a, b, c); }
inline float muladd(float a, float b, float c) { return _mm_cvtss_f32(_mm_fmadd_ss(_mm_set_ss(a), _mm_set_ss(b), _mm_set_ss(c))); }
#else
inline __m256 muladd(__m256 a, __m256 b, __m256 c) { return _mm256_add_ps(_mm256_mul_ps(a, b), c); }
inline float muladd(float a, float b, float c) { return a * b + c; }
#endif

template <typename T>
const T* row(const T* p, ptrdiff_t bytes) {
  return reinterpret_cast<const T*>(reinterpret_cast<const uint8_t*>(p) + bytes);
}
template <typename T>
T* row(T* p, ptrdiff_t bytes) {
  return reinterpret_cast<T*>(reinterpret_cast<uint8_t*>(p) + bytes);
}

inline __m256i load(const void* p) { return _mm256_loadu_si256(static_cast<const __m256i*>(p)); }
inline __m128i load128(const void* p) { return _mm_loadu_si128(static_cast<const __m128i*>(p)); }

// Calls f for every whole vector, and once more for the last pixels, overlapping the ones
// before. Returns the first pixel that is still to do: 0 if the row is shorter than a vector.
template <int N, typename F>
inline int whole(int width, F f) {
  if (width < N) return 0;
  int x = 0;
  for (; x + N <= width; x += N) f(x);
  if (x < width) f(width - N);
  return width;
}

void v8(const ProgramView& p, uint8_t* dst, ptrdiff_t dst_pitch,
        const uint8_t* src, ptrdiff_t src_pitch, int width) {
  const int16_t* c = p.fixed;
  for (int y = 0; y < p.target; ++y, c += p.stride, dst += dst_pitch) {
    const uint8_t* top = src + p.start[y] * src_pitch;
    int x = whole<32>(width, [&](int x) {
      const __m256i zero = _mm256_setzero_si256();
      __m256i a0 = _mm256_set1_epi32(1 << (kFixedBits - 1)), a1 = a0, a2 = a0, a3 = a0;
      const uint8_t* s = top + x;
      for (int k = 0; k < p.size; k += 2, s += 2 * src_pitch) {
        const bool pair = k + 1 < p.size;
        const __m256i a = load(s), b = pair ? load(s + src_pitch) : zero;
        const __m256i cc = _mm256_set1_epi32(int(uint32_t(uint16_t(c[k])) | uint32_t(uint16_t(pair ? c[k + 1] : 0)) << 16));
        const __m256i lo = _mm256_unpacklo_epi8(a, b), hi = _mm256_unpackhi_epi8(a, b);
        a0 = _mm256_add_epi32(a0, _mm256_madd_epi16(_mm256_unpacklo_epi8(lo, zero), cc));
        a1 = _mm256_add_epi32(a1, _mm256_madd_epi16(_mm256_unpackhi_epi8(lo, zero), cc));
        a2 = _mm256_add_epi32(a2, _mm256_madd_epi16(_mm256_unpacklo_epi8(hi, zero), cc));
        a3 = _mm256_add_epi32(a3, _mm256_madd_epi16(_mm256_unpackhi_epi8(hi, zero), cc));
      }
      const __m256i l = _mm256_packs_epi32(_mm256_srai_epi32(a0, kFixedBits), _mm256_srai_epi32(a1, kFixedBits));
      const __m256i h = _mm256_packs_epi32(_mm256_srai_epi32(a2, kFixedBits), _mm256_srai_epi32(a3, kFixedBits));
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + x), _mm256_packus_epi16(l, h));
    });
    for (; x < width; ++x) {
      int v = 1 << (kFixedBits - 1);
      for (int k = 0; k < p.size; ++k)
        v += top[x + k * src_pitch] * c[k];
      v >>= kFixedBits;
      dst[x] = uint8_t(v < 0 ? 0 : v > 255 ? 255 : v);
    }
  }
}

inline uint16_t clip16(float v, float peak) {
  v = v > 0.0f ? v : 0.0f;
  return uint16_t(_mm_cvtss_si32(_mm_set_ss(v < peak ? v : peak)));
}

void v16(const ProgramView& p, uint16_t* dst, ptrdiff_t dst_pitch,
         const uint16_t* src, ptrdiff_t src_pitch, int width, int peak) {
  const float* c = p.real;
  for (int y = 0; y < p.target; ++y, c += p.stride, dst = row(dst, dst_pitch)) {
    const uint16_t* top = row(src, p.start[y] * src_pitch);
    int x = whole<16>(width, [&](int x) {
      const __m256i none = _mm256_setzero_si256();
      const __m256 zero = _mm256_setzero_ps(), most = _mm256_set1_ps(float(peak));
      __m256 lo = zero, hi = zero;
      const uint16_t* s = top + x;
      for (int k = 0; k < p.size; ++k, s = row(s, src_pitch)) {
        const __m256i v = load(s);
        const __m256 cc = _mm256_set1_ps(c[k]);
        lo = muladd(_mm256_cvtepi32_ps(_mm256_unpacklo_epi16(v, none)), cc, lo);
        hi = muladd(_mm256_cvtepi32_ps(_mm256_unpackhi_epi16(v, none)), cc, hi);
      }
      lo = _mm256_min_ps(_mm256_max_ps(lo, zero), most);
      hi = _mm256_min_ps(_mm256_max_ps(hi, zero), most);
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + x),
                          _mm256_packus_epi32(_mm256_cvtps_epi32(lo), _mm256_cvtps_epi32(hi)));
    });
    for (; x < width; ++x) {
      float v = 0.0f;
      for (int k = 0; k < p.size; ++k)
        v = muladd(float(*row(top + x, k * src_pitch)), c[k], v);
      dst[x] = clip16(v, float(peak));
    }
  }
}

void v32(const ProgramView& p, float* dst, ptrdiff_t dst_pitch,
         const float* src, ptrdiff_t src_pitch, int width) {
  const float* c = p.real;
  for (int y = 0; y < p.target; ++y, c += p.stride, dst = row(dst, dst_pitch)) {
    const float* top = row(src, p.start[y] * src_pitch);
    int x = whole<16>(width, [&](int x) {
      __m256 lo = _mm256_setzero_ps(), hi = lo;
      const float* s = top + x;
      for (int k = 0; k < p.size; ++k, s = row(s, src_pitch)) {
        const __m256 cc = _mm256_set1_ps(c[k]);
        lo = muladd(_mm256_loadu_ps(s), cc, lo);
        hi = muladd(_mm256_loadu_ps(s + 8), cc, hi);
      }
      _mm256_storeu_ps(dst + x, lo);
      _mm256_storeu_ps(dst + x + 8, hi);
    });
    for (; x < width; ++x) {
      float v = 0.0f;
      for (int k = 0; k < p.size; ++k)
        v = muladd(*row(top + x, k * src_pitch), c[k], v);
      dst[x] = v;
    }
  }
}

// One output sample as four partial sums. n is a multiple of 8.
inline __m128 partial(const float* s, const float* c, int n) {
  __m256 v = _mm256_mul_ps(_mm256_loadu_ps(s), _mm256_loadu_ps(c));
  for (int k = 8; k < n; k += 8)
    v = muladd(_mm256_loadu_ps(s + k), _mm256_loadu_ps(c + k), v);
  return _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
}
inline __m128i partial(const int16_t* s, const int16_t* c, int n) {
  if (n == 8) return _mm_madd_epi16(load128(s), load128(c));
  __m256i v = _mm256_madd_epi16(load(s), load(c));
  int k = 16;
  for (; k + 16 <= n; k += 16)
    v = _mm256_add_epi32(v, _mm256_madd_epi16(load(s + k), load(c + k)));
  __m128i r = _mm_add_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
  if (k < n) r = _mm_add_epi32(r, _mm_madd_epi16(load128(s + k), load128(c + k)));
  return r;
}
// The totals of four of them, each as (0 + 2) + (1 + 3).
inline __m128 total(const __m128 r[4]) {
  const __m128 a = _mm_add_ps(_mm_movelh_ps(r[0], r[1]), _mm_movehl_ps(r[1], r[0]));
  const __m128 b = _mm_add_ps(_mm_movelh_ps(r[2], r[3]), _mm_movehl_ps(r[3], r[2]));
  return _mm_add_ps(_mm_shuffle_ps(a, b, 0x88), _mm_shuffle_ps(a, b, 0xDD));
}
inline __m128i total(const __m128i r[4]) {
  return _mm_hadd_epi32(_mm_hadd_epi32(r[0], r[1]), _mm_hadd_epi32(r[2], r[3]));
}

template <typename Wide, typename Part, typename T, typename Write>
inline void rows_h(const ProgramView& p, const Wide* coeffs, Part none, T* dst, ptrdiff_t dst_pitch,
                   const T* src, ptrdiff_t src_pitch, int height, int step, Wide* line, Write write) {
  for (int y = 0; y < height; ++y) {
    if (step == 1)
      for (int x = 0; x < p.source; ++x) line[x] = static_cast<Wide>(src[x]);
    else
      for (int x = 0; x < p.source; ++x) line[x] = static_cast<Wide>(src[x * step]);
    const Wide* c = coeffs;
    int x = 0;
    for (; x + 4 <= p.target; x += 4, c += 4 * p.stride) {
      Part r[4];
      for (int i = 0; i < 4; ++i) r[i] = partial(line + p.start[x + i], c + i * p.stride, p.stride);
      T out[4];
      write(out, total(r));
      if (step == 1) memcpy(dst + x, out, sizeof out);
      else for (int i = 0; i < 4; ++i) dst[(x + i) * step] = out[i];
    }
    if (x < p.target) {
      Part r[4] = {none, none, none, none};
      for (int i = 0; x + i < p.target; ++i) r[i] = partial(line + p.start[x + i], c + i * p.stride, p.stride);
      T out[4];
      write(out, total(r));
      for (int i = 0; x + i < p.target; ++i) dst[(x + i) * step] = out[i];
    }
    src = row(src, src_pitch);
    dst = row(dst, dst_pitch);
  }
}

void h8(const ProgramView& p, uint8_t* dst, ptrdiff_t dst_pitch, const uint8_t* src,
        ptrdiff_t src_pitch, int height, int step, bool round, int16_t* line) {
  const __m128i bias = _mm_set1_epi32(round ? 1 << (kFixedBits - 1) : 0);
  rows_h(p, p.fixed, _mm_setzero_si128(), dst, dst_pitch, src, src_pitch, height, step, line,
         [bias](uint8_t* out, __m128i v) {
           v = _mm_srai_epi32(_mm_add_epi32(v, bias), kFixedBits);
           v = _mm_packs_epi32(v, v);
           const int four = _mm_cvtsi128_si32(_mm_packus_epi16(v, v));
           memcpy(out, &four, 4);
         });
}

void h16(const ProgramView& p, uint16_t* dst, ptrdiff_t dst_pitch, const uint16_t* src,
         ptrdiff_t src_pitch, int height, int step, int peak, float* line) {
  const __m128 most = _mm_set1_ps(float(peak));
  rows_h(p, p.real, _mm_setzero_ps(), dst, dst_pitch, src, src_pitch, height, step, line,
         [most](uint16_t* out, __m128 v) {
           const __m128i i = _mm_cvtps_epi32(_mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), most));
           _mm_storel_epi64(reinterpret_cast<__m128i*>(out), _mm_packus_epi32(i, i));
         });
}

void h32(const ProgramView& p, float* dst, ptrdiff_t dst_pitch, const float* src,
         ptrdiff_t src_pitch, int height, float* line) {
  rows_h(p, p.real, _mm_setzero_ps(), dst, dst_pitch, src, src_pitch, height, 1, line,
         [](float* out, __m128 v) { _mm_storeu_ps(out, v); });
}

}  // namespace

extern const ResampleKernel KERNEL = {v8, v16, v32, h8, h16, h32};
