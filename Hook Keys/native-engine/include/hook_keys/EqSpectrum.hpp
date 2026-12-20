#pragma once

#include <array>
#include <cstddef>
#include <memory>

namespace hook_keys {

// The graph receives input, then output, normalized from -96 to +6 dBFS.
class EqSpectrum final {
public:
  static constexpr std::size_t frames = 2048;
  static constexpr std::size_t bandCount = 384;
  using Levels = std::array<float, bandCount * 2>;

  EqSpectrum();
  ~EqSpectrum();

  // channel >= 0: Bronze Drummer (o canal do kit dentro do módulo, ou o Master).
  Levels read(int module, double sampleRate, int channel = -1);
  // These three methods have a single producer, the audio callback.
  int captureModule(int* channel = nullptr) noexcept;
  void captureInput(const float* left, const float* right, std::size_t count) noexcept;
  void append(const float* left, const float* right, std::size_t count) noexcept;

private:
  struct State;
  std::unique_ptr<State> state_;
};

} // namespace hook_keys
