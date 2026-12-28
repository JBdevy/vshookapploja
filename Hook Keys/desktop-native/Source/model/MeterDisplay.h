#pragma once

// BronzeMeterDisplay do Swift: posição do medidor pela escala em dB e a queda suave do pico.

#include <algorithm>
#include <cmath>

namespace bk {

struct MeterDisplay {
  static double position(double peak) {
    if (!std::isfinite(peak) || peak <= 0) return 0;
    const double db = std::min(0.0, std::max(-90.0, 20 * std::log10(peak)));
    static const double points[][2] = {{-90, 0}, {-60, 0.06}, {-36, 0.18}, {-18, 0.37}, {-9, 0.65}, {0, 1}};
    for (int i = 1; i < 6; ++i) {
      if (db <= points[i][0]) {
        const auto* a = points[i - 1];
        const auto* b = points[i];
        return a[1] + (db - a[0]) / (b[0] - a[0]) * (b[1] - a[1]);
      }
    }
    return 1;
  }

  static double smooth(double peak, double previous, double elapsed) {
    const double input = std::isfinite(peak) ? std::max(0.0, peak) : 0;
    const double old = std::isfinite(previous) ? std::max(0.0, previous) : 0;
    const double dt = std::isfinite(elapsed) ? std::min(1.0, std::max(0.0, elapsed)) : 1.0 / 30;
    const double releaseDbPerSecond = 3.0 / 0.09;
    const double value = std::max(input, old * std::pow(10.0, -releaseDbPerSecond * dt / 20));
    return value < std::pow(10.0, -90.0 / 20) ? 0 : value;
  }
};

}  // namespace bk
