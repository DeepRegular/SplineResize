// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
#include "kernel.h"

#include <algorithm>
#include <cmath>

double Spline100::operator()(double x) const {
  x = std::fabs(x);
  if (x < 1.0)
    return (( 61.0/51.0 * (x    ) - 9893.0/4505.0) * (x    ) -    1.0/13515.0) * (x    ) + 1.0;
  if (x < 2.0)
    return ((-10.0/17.0 * (x-1.0) +  1254.0/901.0) * (x-1.0) -    724.0/901.0) * (x-1.0);
  if (x < 3.0)
    return ((  8.0/51.0 * (x-2.0) - 1672.0/4505.0) * (x-2.0) + 2896.0/13515.0) * (x-2.0);
  if (x < 4.0)
    return (( -2.0/51.0 * (x-3.0) +  418.0/4505.0) * (x-3.0) -  724.0/13515.0) * (x-3.0);
  if (x < 5.0)
    return (( 1.0/153.0 * (x-4.0) - 209.0/13515.0) * (x-4.0) +  362.0/40545.0) * (x-4.0);
  return 0.0;
}

double Spline144::operator()(double x) const {
  x = std::fabs(x);
  if (x < 1.0)
    return (( 683.0/571.0 * (x    ) - 1240203.0/564719.0) * (x    ) -      3.0/564719.0) * (x    ) + 1.0;
  if (x < 2.0)
    return ((-336.0/571.0 * (x-1.0) +  786240.0/564719.0) * (x-1.0) - 453936.0/564719.0) * (x-1.0);
  if (x < 3.0)
    return ((  90.0/571.0 * (x-2.0) -  210600.0/564719.0) * (x-2.0) + 121590.0/564719.0) * (x-2.0);
  if (x < 4.0)
    return ((- 24.0/571.0 * (x-3.0) +   56160.0/564719.0) * (x-3.0) -  32424.0/564719.0) * (x-3.0);
  if (x < 5.0)
    return ((   6.0/571.0 * (x-4.0) -   14040.0/564719.0) * (x-4.0) +   8106.0/564719.0) * (x-4.0);
  if (x < 6.0)
    return ((  -1.0/571.0 * (x-5.0) +    2340.0/564719.0) * (x-5.0) -   1351.0/564719.0) * (x-5.0);
  return 0.0;
}

// The spline takes the value 1 at the middle of 2*taps+1 knots and 0 at the
// others. Its second derivatives m solve the tridiagonal system
// [1 4 1] * m = f, done here by LU decomposition (see splineresize.htm).
NaturalSpline::NaturalSpline(int taps) : taps_(std::clamp(taps, 1, 100)) {
  const int t = taps_;
  const int n = 2 * t - 1;  // unknowns: the ends of a natural spline are 0

  std::vector<double> y(2 * t + 1, 0.0), f(n, 0.0), w(n), z(n), m(2 * t + 1, 0.0);
  y[t] = 1.0;
  f[t - 1] = -12.0;
  if (t > 1)
    f[t - 2] = f[t] = 6.0;

  w[0] = 4.0;
  z[0] = f[0] / w[0];
  for (int j = 1; j < n; ++j) {
    w[j] = 4.0 - 1.0 / w[j - 1];
    z[j] = (f[j] - z[j - 1]) / w[j];
  }
  for (int j = n; j > 0; --j)
    m[j] = z[j - 1] - m[j + 1] / w[j - 1];

  // Symmetric, so only the right half is kept.
  for (int j = t; j < 2 * t; ++j)
    pieces_.push_back({(m[j + 1] - m[j]) / 6.0,
                       m[j] / 2.0,
                       (y[j + 1] - y[j]) - (m[j + 1] + 2 * m[j]) / 6.0,
                       y[j]});
}

double NaturalSpline::operator()(double x) const {
  x = std::fabs(x);
  if (!(x < taps_))
    return 0.0;
  const int j = static_cast<int>(x);
  const Cubic& p = pieces_[j];
  const double u = x - j;
  return ((p.a * u + p.b) * u + p.c) * u + p.d;
}
