// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// Based on the resizers of AviSynth 2.5, Copyright 2002 Ben Rudiak-Gould et al.,
// and on SplineResize v0.2 by Wilbert Dijkhof.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <memory>

#include "avisynth.h"
#include "resample.h"

const AVS_Linkage* AVS_linkage = nullptr;

namespace {

bool subsampled(const VideoInfo& vi) { return vi.IsPlanar() && !vi.IsRGB() && vi.NumComponents() >= 3; }

// log2 of the chroma subsampling
int chroma_shift_h(const VideoInfo& vi) {
  return vi.IsYUY2() ? 1 : subsampled(vi) ? vi.GetPlaneWidthSubsampling(PLANAR_U) : 0;
}
int chroma_shift_v(const VideoInfo& vi) {
  return subsampled(vi) ? vi.GetPlaneHeightSubsampling(PLANAR_U) : 0;
}

const ResampleKernel* pick(int cpu) {
  if ((cpu & CPUF_AVX2) && (cpu & CPUF_FMA3)) return &resample_avx2;
  return cpu & CPUF_AVX ? &resample_avx : cpu & CPUF_SSE4_1 ? &resample_sse41 : nullptr;
}

class Resize : public GenericVideoFilter {
public:
  Resize(PClip child, bool horizontal, double offset, double length, int target,
         const Kernel& kernel, IScriptEnvironment* env)
      : GenericVideoFilter(child), horizontal_(horizontal), simd_(pick(env->GetCPUFlags())) {
    try {
      env->CheckVersion(8);
      has_properties_ = true;
    } catch (const AvisynthError&) {
    }

    const char* const name = horizontal ? "width" : "height";
    int& size = horizontal ? vi.width : vi.height;
    const int shift = horizontal ? chroma_shift_h(vi) : chroma_shift_v(vi);
    if (target < 4)
      env->ThrowError("SplineResize: %s must be bigger than or equal to 4.", name);
    if (target & ((1 << shift) - 1))
      env->ThrowError("SplineResize: %s must be a multiple of %d.", name, 1 << shift);
    if (!(length > 0.0))
      env->ThrowError("SplineResize: source %s must be positive.", name);

    // Packed RGB is stored bottom-up; planar RGB is not.
    if (!horizontal && vi.IsRGB() && !vi.IsPlanar())
      offset = size - offset - length;

    luma_ = program(size, offset, length, target, kernel, env);
    if (shift) {
      const double scale = 1 << shift;
      chroma_ = program(size >> shift, offset / scale, length / scale, target >> shift, kernel, env);
    }
    size = target;
  }

  PVideoFrame __stdcall GetFrame(int n, IScriptEnvironment* env) override {
    PVideoFrame src = child->GetFrame(n, env);
    PVideoFrame dst = has_properties_ ? env->NewVideoFrameP(vi, &src) : env->NewVideoFrame(vi);

    if (vi.IsPlanar()) {
      static const int yuv[] = {PLANAR_Y, PLANAR_U, PLANAR_V, PLANAR_A};
      static const int rgb[] = {PLANAR_G, PLANAR_B, PLANAR_R, PLANAR_A};
      static const int ya[] = {PLANAR_Y, PLANAR_A};
      const int* planes = vi.IsRGB() ? rgb : vi.IsYA() ? ya : yuv;
      for (int i = 0; i < vi.NumComponents(); ++i) {
        const bool is_chroma = planes[i] == PLANAR_U || planes[i] == PLANAR_V;
        plane(dst, src, planes[i], is_chroma && chroma_ ? *chroma_ : *luma_);
      }
    } else if (!horizontal_) {
      plane(dst, src, 0, *luma_);
    } else if (vi.IsYUY2()) {
      component(dst, src, 0, 0, 2, *luma_);
      component(dst, src, 0, 1, 4, *chroma_);
      component(dst, src, 0, 3, 4, *chroma_);
    } else {
      const int step = vi.NumComponents();
      for (int i = 0; i < step; ++i)
        component(dst, src, 0, i, step, *luma_);
    }
    return dst;
  }

  int __stdcall SetCacheHints(int hints, int) override {
    return hints == CACHE_GET_MTMODE ? MT_NICE_FILTER : 0;
  }

private:
  static std::unique_ptr<Program> program(int source, double offset, double length, int target,
                                          const Kernel& kernel, IScriptEnvironment* env) {
    if (!Program::source_large_enough(source, length, target, kernel))
      env->ThrowError("SplineResize: Source image too small for this resize method");
    return std::make_unique<Program>(source, offset, length, target, kernel);
  }

  void plane(PVideoFrame& dst, PVideoFrame& src, int id, const Program& p) const {
    if (horizontal_)
      return component(dst, src, id, 0, 1, p);
    BYTE* d = dst->GetWritePtr(id);
    const BYTE* s = src->GetReadPtr(id);
    const int dp = dst->GetPitch(id), sp = src->GetPitch(id);
    const int width = dst->GetRowSize(id) / vi.ComponentSize();
    switch (vi.ComponentSize()) {
    case 1: resize_v(p, simd_, d, dp, s, sp, width); break;
    case 2: resize_v(p, simd_, reinterpret_cast<uint16_t*>(d), dp,
                     reinterpret_cast<const uint16_t*>(s), sp, width, peak()); break;
    default: resize_v(p, simd_, reinterpret_cast<float*>(d), dp,
                      reinterpret_cast<const float*>(s), sp, width); break;
    }
  }

  void component(PVideoFrame& dst, PVideoFrame& src, int id, int first, int step,
                 const Program& p) const {
    BYTE* d = dst->GetWritePtr(id);
    const BYTE* s = src->GetReadPtr(id);
    const int dp = dst->GetPitch(id), sp = src->GetPitch(id), height = dst->GetHeight(id);
    switch (vi.ComponentSize()) {
    case 1: {
      // SplineResize v0.2 truncates RGB24/RGB32 here instead of rounding. Kept,
      // so that existing scripts give the same picture.
      const bool round = !(vi.IsRGB24() || vi.IsRGB32());
      resize_h(p, simd_, d + first, dp, s + first, sp, height, step, round);
      break;
    }
    case 2: resize_h(p, simd_, reinterpret_cast<uint16_t*>(d) + first, dp,
                     reinterpret_cast<const uint16_t*>(s) + first, sp, height, step, peak()); break;
    default: resize_h(p, simd_, reinterpret_cast<float*>(d), dp,
                      reinterpret_cast<const float*>(s), sp, height); break;
    }
  }

  int peak() const { return (1 << vi.BitsPerComponent()) - 1; }

  bool horizontal_;
  bool has_properties_ = false;
  const ResampleKernel* const simd_;  // null: SSE2
  std::unique_ptr<Program> luma_, chroma_;
};

// Resizes one direction. Plain crops go to AviSynth's own Crop.
PClip resize(PClip clip, bool horizontal, double offset, double length, int target,
             const Kernel& kernel, IScriptEnvironment* env) {
  const VideoInfo& vi = clip->GetVideoInfo();
  const int size = horizontal ? vi.width : vi.height;
  if (length == target) {
    if (offset == 0 && length == size)
      return clip;
    const int mask = (1 << (horizontal ? chroma_shift_h(vi) : chroma_shift_v(vi))) - 1;
    if (target > 0 && offset >= 0 && offset + length <= size && offset == int(offset) &&
        ((int(offset) | target) & mask) == 0) {
      const int at = int(offset);
      const AVSValue args[] = {clip, horizontal ? at : 0, horizontal ? 0 : at,
                               horizontal ? target : vi.width, horizontal ? vi.height : target};
      return env->Invoke("Crop", AVSValue(args, 5)).AsClip();
    }
  }
  return new Resize(clip, horizontal, offset, length, target, kernel, env);
}

// args: clip, target_width, target_height, src_left, src_top, src_width, src_height
AVSValue create(const AVSValue& args, const Kernel& kernel, IScriptEnvironment* env) {
  PClip clip = args[0].AsClip();
  const VideoInfo& vi = clip->GetVideoInfo();
  if (!vi.HasVideo())
    env->ThrowError("SplineResize: clip has no video.");

  const int target_width = args[1].AsInt(), target_height = args[2].AsInt();
  const double left = args[3].AsFloat(0), top = args[4].AsFloat(0);
  double width = args[5].AsFloat(float(vi.width)), height = args[6].AsFloat(float(vi.height));
  // Crop style syntax
  if (width <= 0.0) width += vi.width - left;
  if (height <= 0.0) height += vi.height - top;

  // The direction that leaves the larger intermediate picture goes first.
  const bool vertical_first = height * target_width < width * target_height;
  for (int pass = 0; pass < 2; ++pass) {
    if ((pass == 0) == vertical_first)
      clip = resize(clip, false, top, height, target_height, kernel, env);
    else
      clip = resize(clip, true, left, width, target_width, kernel, env);
  }
  return clip;
}

AVSValue __cdecl create_spline100(AVSValue args, void*, IScriptEnvironment* env) {
  return create(args, Spline100(), env);
}

AVSValue __cdecl create_spline144(AVSValue args, void*, IScriptEnvironment* env) {
  return create(args, Spline144(), env);
}

AVSValue __cdecl create_spline(AVSValue args, void*, IScriptEnvironment* env) {
  return create(args, NaturalSpline(args[7].AsInt(4)), env);
}

}  // namespace

extern "C" __declspec(dllexport) const char* __stdcall
AvisynthPluginInit3(IScriptEnvironment* env, const AVS_Linkage* const vectors) {
  AVS_linkage = vectors;
  env->AddFunction("Spline100Resize", "cii[src_left]f[src_top]f[src_width]f[src_height]f",
                   create_spline100, nullptr);
  env->AddFunction("Spline144Resize", "cii[src_left]f[src_top]f[src_width]f[src_height]f",
                   create_spline144, nullptr);
  env->AddFunction("SplineResize", "cii[src_left]f[src_top]f[src_width]f[src_height]f[taps]i",
                   create_spline, nullptr);
  return "SplineResize for AviSynth+";
}
