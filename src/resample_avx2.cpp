// compiled with -mavx2 -mfma
#define SIMD_LEVEL 3
#define KERNEL resample_avx2
#include "resample_simd.inl"
