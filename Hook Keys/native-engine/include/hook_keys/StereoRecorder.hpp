#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#include "hook_keys/Utf8File.hpp"

namespace hook_keys {

// Gravação L/R da saída do Bronze Keys num WAV PCM de 24 bits.
// A thread de áudio só copia amostras para um anel sem trava; uma thread
// própria esvazia o anel e escreve no disco. Nada aloca nem bloqueia no áudio.
class StereoRecorder final {
public:
  // Fontes que o usuário escolhe em Config Rec.
  enum Source : std::uint32_t {
    kPlaylist = 1u << 0,
    kPads = 1u << 1,
    kEffects = 1u << 2,
    kClick = 1u << 3,
    kModules = 1u << 4,
    kAllSources = 0x1fu,
  };

  StereoRecorder() = default;
  ~StereoRecorder() { stop(); }
  StereoRecorder(const StereoRecorder&) = delete;
  StereoRecorder& operator=(const StereoRecorder&) = delete;

  // Thread de controle. Cria o arquivo e começa a aceitar áudio.
  [[nodiscard]] bool start(const char* utf8Path, double sampleRate, std::uint32_t sources) {
    stop();
    if (utf8Path == nullptr || *utf8Path == '\0' || !(sampleRate >= 8000.0 && sampleRate <= 384000.0)) return false;
    sources &= kAllSources;
    if (sources == 0) return false;
    file_ = openUtf8File(utf8Path, "wb");
    if (file_ == nullptr) return false;
    sampleRate_ = static_cast<std::uint32_t>(std::lround(sampleRate));
    // Oito segundos de folga: o disco pode engasgar sem perder áudio.
    const auto capacity = static_cast<std::size_t>(sampleRate_) * 8u;
    if (ring_.size() != capacity * 2u) ring_.assign(capacity * 2u, 0.0f);
    capacityFrames_ = capacity;
    readFrames_.store(0, std::memory_order_relaxed);
    writeFrames_.store(0, std::memory_order_relaxed);
    droppedFrames_.store(0, std::memory_order_relaxed);
    writtenFrames_ = 0;
    failed_ = !writeHeader(0);
    if (failed_) {
      std::fclose(file_);
      file_ = nullptr;
      std::remove(utf8Path);
      return false;
    }
    sources_.store(sources, std::memory_order_relaxed);
    running_.store(true, std::memory_order_relaxed);
    writer_ = std::thread([this] { drain(); });
    active_.store(true, std::memory_order_release);
    return true;
  }

  // Thread de controle. Fecha o arquivo e devolve a duração gravada em segundos.
  double stop() {
    const bool wasActive = active_.exchange(false, std::memory_order_seq_cst);
    // Um bloco de áudio que já leu "ativo" termina de copiar antes do fim.
    while (pushing_.load(std::memory_order_seq_cst)) std::this_thread::yield();
    running_.store(false, std::memory_order_release);
    if (writer_.joinable()) writer_.join();
    if (file_ == nullptr) return 0.0;
    if (!failed_) failed_ = !writeHeader(writtenFrames_);
    if (std::fclose(file_) != 0) failed_ = true;
    file_ = nullptr;
    if (!wasActive || failed_ || sampleRate_ == 0) return failed_ ? -1.0 : 0.0;
    return static_cast<double>(writtenFrames_) / static_cast<double>(sampleRate_);
  }

  // Thread de áudio: fontes escolhidas, ou 0 quando não está gravando.
  [[nodiscard]] std::uint32_t activeSources() const noexcept {
    return active_.load(std::memory_order_acquire) ? sources_.load(std::memory_order_relaxed) : 0u;
  }
  [[nodiscard]] bool active() const noexcept { return active_.load(std::memory_order_acquire); }
  [[nodiscard]] std::uint64_t droppedFrames() const noexcept { return droppedFrames_.load(std::memory_order_relaxed); }
  [[nodiscard]] double recordedSeconds() const noexcept {
    return sampleRate_ == 0 ? 0.0
        : static_cast<double>(writeFrames_.load(std::memory_order_relaxed)) / static_cast<double>(sampleRate_);
  }

  // Thread de áudio. Amostras L/R intercaladas.
  void push(const float* stereo, std::size_t frames) noexcept {
    if (stereo == nullptr || frames == 0) return;
    pushing_.store(true, std::memory_order_seq_cst);
    if (!active_.load(std::memory_order_seq_cst)) {
      pushing_.store(false, std::memory_order_release);
      return;
    }
    const auto write = writeFrames_.load(std::memory_order_relaxed);
    const auto read = readFrames_.load(std::memory_order_acquire);
    const auto room = capacityFrames_ - static_cast<std::size_t>(write - read);
    const auto count = std::min(frames, room);
    for (std::size_t frame = 0; frame < count; ++frame) {
      const auto slot = static_cast<std::size_t>((write + frame) % capacityFrames_) * 2u;
      ring_[slot] = stereo[frame * 2u];
      ring_[slot + 1u] = stereo[frame * 2u + 1u];
    }
    writeFrames_.store(write + count, std::memory_order_release);
    if (count < frames) droppedFrames_.fetch_add(frames - count, std::memory_order_relaxed);
    pushing_.store(false, std::memory_order_release);
  }

private:
  void drain() {
    std::vector<unsigned char> bytes;
    bytes.reserve(4096u * 6u);
    for (;;) {
      const bool keepRunning = running_.load(std::memory_order_acquire);
      const auto read = readFrames_.load(std::memory_order_relaxed);
      const auto write = writeFrames_.load(std::memory_order_acquire);
      auto available = static_cast<std::size_t>(write - read);
      if (available == 0) {
        if (!keepRunning) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        continue;
      }
      available = std::min<std::size_t>(available, 4096u);
      bytes.clear();
      for (std::size_t frame = 0; frame < available; ++frame) {
        const auto slot = static_cast<std::size_t>((read + frame) % capacityFrames_) * 2u;
        appendSample(bytes, ring_[slot]);
        appendSample(bytes, ring_[slot + 1u]);
      }
      readFrames_.store(read + available, std::memory_order_release);
      if (!failed_ && std::fwrite(bytes.data(), 1, bytes.size(), file_) != bytes.size()) failed_ = true;
      if (!failed_) writtenFrames_ += available;
    }
  }

  static void appendSample(std::vector<unsigned char>& bytes, float sample) {
    if (!std::isfinite(sample)) sample = 0.0f;
    sample = std::clamp(sample, -1.0f, 1.0f);
    const auto value = static_cast<std::int32_t>(std::lround(static_cast<double>(sample) * 8388607.0));
    bytes.push_back(static_cast<unsigned char>(value & 0xff));
    bytes.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
    bytes.push_back(static_cast<unsigned char>((value >> 16) & 0xff));
  }

  bool writeHeader(std::uint64_t frames) {
    constexpr std::uint16_t channels = 2;
    constexpr std::uint16_t bits = 24;
    const std::uint32_t blockAlign = channels * bits / 8;
    const auto dataBytes = static_cast<std::uint32_t>(std::min<std::uint64_t>(frames * blockAlign, 0xffffffffu - 36u));
    unsigned char header[44];
    const auto put32 = [&](std::size_t at, std::uint32_t value) {
      for (int i = 0; i < 4; ++i) header[at + i] = static_cast<unsigned char>((value >> (8 * i)) & 0xff);
    };
    const auto put16 = [&](std::size_t at, std::uint16_t value) {
      header[at] = static_cast<unsigned char>(value & 0xff);
      header[at + 1] = static_cast<unsigned char>((value >> 8) & 0xff);
    };
    std::copy_n("RIFF", 4, header);
    put32(4, 36u + dataBytes);
    std::copy_n("WAVEfmt ", 8, header + 8);
    put32(16, 16);
    put16(20, 1);
    put16(22, channels);
    put32(24, sampleRate_);
    put32(28, sampleRate_ * blockAlign);
    put16(32, static_cast<std::uint16_t>(blockAlign));
    put16(34, bits);
    std::copy_n("data", 4, header + 36);
    put32(40, dataBytes);
    if (std::fseek(file_, 0, SEEK_SET) != 0) return false;
    if (std::fwrite(header, 1, sizeof(header), file_) != sizeof(header)) return false;
    return std::fseek(file_, 0, SEEK_END) == 0 && std::fflush(file_) == 0;
  }

  std::FILE* file_ = nullptr;
  std::thread writer_;
  std::vector<float> ring_;
  std::size_t capacityFrames_ = 0;
  std::uint32_t sampleRate_ = 0;
  std::uint64_t writtenFrames_ = 0; // writer thread, then control thread after join
  bool failed_ = false;
  std::atomic<std::uint64_t> readFrames_{0};
  std::atomic<std::uint64_t> writeFrames_{0};
  std::atomic<std::uint64_t> droppedFrames_{0};
  std::atomic<std::uint32_t> sources_{0};
  std::atomic<bool> active_{false};
  std::atomic<bool> running_{false};
  std::atomic<bool> pushing_{false};
};

} // namespace hook_keys
