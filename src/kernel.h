// SplineResize for AviSynth+ -- GPL v2 or later, see COPYING.txt.
// The spline kernels, unchanged from Wilbert Dijkhof's SplineResize v0.2.
#pragma once

#include <vector>

class Kernel {
public:
  virtual ~Kernel() = default;
  virtual double support() const = 0;
  virtual double operator()(double x) const = 0;
};

// Panorama Tools style splines through 10 and 12 sample points.
class Spline100 final : public Kernel {
public:
  double support() const override { return 5.0; }
  double operator()(double x) const override;
};

class Spline144 final : public Kernel {
public:
  double support() const override { return 6.0; }
  double operator()(double x) const override;
};

// Natural cubic spline over 2*taps sample points; taps is clamped to 1..100.
class NaturalSpline final : public Kernel {
public:
  explicit NaturalSpline(int taps);
  double support() const override { return taps_; }
  double operator()(double x) const override;

private:
  struct Cubic { double a, b, c, d; };
  int taps_;
  std::vector<Cubic> pieces_;  // pieces_[j] covers j <= |x| < j+1
};
