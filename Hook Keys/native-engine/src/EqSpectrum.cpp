#include "hook_keys/EqSpectrum.hpp"
#include "hook_keys/EngineTypes.hpp"
#include "../../../JarasLive/Core/Include/EQAnalysis.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <mutex>

namespace hook_keys {
namespace analysis = catlive::analysis;
static_assert(EqSpectrum::frames == analysis::sampleCount && EqSpectrum::bandCount == analysis::binCount);

struct EqSpectrum::State {
  // The hardware rate is attached to each coherent snapshot on the reader side.
  analysis::Capture capture{48000};
  std::atomic<unsigned> requested{0}, published{0}, heartbeat{0};

  // Audio thread only. Stop copying PCM when the editor stops polling.
  unsigned writing = 0, lastHeartbeat = 0;
  std::size_t validFrames = 0, leaseFrames = 0;

  // Analysis thread only. A fresh selection gets a new generation even when
  // two edits switch away from a module and back within a single audio block.
  std::mutex readMutex;
  std::unique_ptr<analysis::Analyzer> analyzer;
  analysis::Frame frame;
  std::chrono::steady_clock::time_point lastRead{};
  unsigned generation = 0;
  std::uint64_t lastSerial = 0;
  double rate = 0;

  State() { capture.addReader(); }
};

EqSpectrum::EqSpectrum() : state_(std::make_unique<State>()) {}
EqSpectrum::~EqSpectrum() = default;

EqSpectrum::Levels EqSpectrum::read(int module, double sampleRate, int channel) {
  auto& s = *state_;
  std::lock_guard<std::mutex> lock(s.readMutex);
  if (module < 0 || module >= static_cast<int>(kModuleCount) || channel < -1 || channel > 14 ||
      !std::isfinite(sampleRate) || sampleRate < 8000) {
    s.requested.store(0, std::memory_order_release);
    return {};
  }

  const auto now = std::chrono::steady_clock::now();
  // Módulo nos 4 bits de baixo, canal do drummer (+1, 0 = módulo inteiro) nos 4 seguintes.
  const auto tag = static_cast<unsigned>(module + 1) | (static_cast<unsigned>(channel + 1) << 4);
  auto ticket = s.requested.load(std::memory_order_relaxed);
  if ((ticket & 255u) != tag || s.rate != sampleRate) {
    if (!s.analyzer) s.analyzer = std::make_unique<analysis::Analyzer>();
    else s.analyzer->reset();
    s.rate = sampleRate;
    s.lastRead = now;
    s.lastSerial = 0;
    ticket = (++s.generation << 8) | tag;
    s.requested.store(ticket, std::memory_order_release);
  }
  s.heartbeat.fetch_add(1, std::memory_order_relaxed);

  const bool fresh = s.published.load(std::memory_order_acquire) == ticket &&
                     s.capture.serial() != s.lastSerial && s.capture.read(s.frame) &&
                     s.frame.serial != s.lastSerial;
  if (fresh) {
    s.frame.sampleRate = sampleRate;
    s.lastSerial = s.frame.serial;
  }
  const auto elapsed = std::chrono::duration<double>(now - s.lastRead).count();
  s.lastRead = now;
  const auto spectrum = s.analyzer->analyze(fresh ? &s.frame : nullptr, fresh ? 1 : 0, elapsed);
  Levels result;
  const auto normalize = [](float db) { return std::clamp((db + 96.f) / 102.f, 0.f, 1.f); };
  std::transform(spectrum.input.begin(), spectrum.input.end(), result.begin(), normalize);
  std::transform(spectrum.output.begin(), spectrum.output.end(), result.begin() + bandCount, normalize);
  return result;
}

int EqSpectrum::captureModule(int* channel) noexcept {
  auto& s = *state_;
  if (channel) *channel = -1;
  const auto ticket = s.requested.load(std::memory_order_acquire);
  if (!ticket) return -1;
  const auto pulse = s.heartbeat.load(std::memory_order_relaxed);
  if (ticket != s.writing || pulse != s.lastHeartbeat) {
    if (ticket != s.writing || !s.leaseFrames) {
      s.validFrames = 0;
      s.published.store(0, std::memory_order_release);
    }
    s.writing = ticket;
    s.lastHeartbeat = pulse;
    s.leaseFrames = frames * 16;
  }
  if (!s.leaseFrames) return -1;
  if (channel) *channel = static_cast<int>((ticket >> 4) & 15u) - 1;
  return static_cast<int>(ticket & 15u) - 1;
}

void EqSpectrum::captureInput(const float* left, const float* right, std::size_t count) noexcept {
  state_->capture.begin(left, right, static_cast<int>(count));
}

void EqSpectrum::append(const float* left, const float* right, std::size_t count) noexcept {
  auto& s = *state_;
  if (left) {
    s.capture.finish(left, right);
  } else {
    static constexpr std::array<float, frames> silence{};
    s.capture.begin(silence.data(), nullptr, static_cast<int>(std::min(count, frames)));
    s.capture.finish(silence.data(), nullptr);
  }
  s.validFrames = std::min(frames, s.validFrames + count);
  s.leaseFrames -= std::min(s.leaseFrames, count);
  if (!s.leaseFrames || s.validFrames == frames)
    s.published.store(s.leaseFrames ? s.writing : 0, std::memory_order_release);
}

} // namespace hook_keys
