#pragma once

#include "hook_keys/RealtimeCommandQueue.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace hook_keys {

// The bank owns only the attack pages. A sounding preset borrows those pages
// and owns its additional PCM until the last voice/layer releases that preset.
class ProgressiveSamples {
public:
  static constexpr std::size_t pageFrames = 2048;
  static constexpr std::size_t pageBytes = pageFrames * sizeof(short);
  using Page = std::array<short, pageFrames>;
  struct Attack { std::size_t start, end, loopStart, loopEnd; }; // end is exclusive

  struct File {
    explicit File(std::FILE* handle) : handle(handle) {}
    ~File() { if (handle) std::fclose(handle); }
    static int seek(std::FILE* file, std::int64_t offset, int origin) {
#if defined(_WIN32)
      return _fseeki64(file, offset, origin);
#else
      return fseeko(file, static_cast<off_t>(offset), origin);
#endif
    }
    static std::int64_t position(std::FILE* file) {
#if defined(_WIN32)
      return _ftelli64(file);
#else
      return ftello(file);
#endif
    }
    bool read(std::uint64_t offset, short* dst, std::size_t frames) {
      std::lock_guard lock(mutex);
      if (seek(handle, static_cast<std::int64_t>(offset), SEEK_SET)) return false;
      return std::fread(dst, sizeof(short), frames, handle) == frames;
    }
    std::FILE* handle;
    std::mutex mutex;
  };

  // The continuous pads hold a small immutable attack/loop cache and a fixed
  // read-ahead cache. Only the audio thread owns the index and chooses slots.
  // A slot is inaccessible to render while the I/O worker fills it.
  class PadStream {
  public:
    PadStream(File& file, std::uint64_t offset, std::size_t frames)
        : file_(file), offset_(offset), frames_(frames),
          pinned_((frames + chunkFrames - 1) / chunkFrames),
          mapping_(pinned_.size(), -1), slots_(std::make_unique<Slot[]>(slotCount)) {}

    ~PadStream() {
      stopping_.store(true, std::memory_order_release);
      if (worker_.joinable()) worker_.join();
    }

    bool pin(std::size_t first, std::size_t last) {
      if (first >= frames_) return false;
      last = std::min(last, frames_ - 1);
      for (auto index = first / chunkFrames; index <= last / chunkFrames; ++index) {
        if (pinned_[index]) continue;
        auto chunk = std::make_unique<Chunk>();
        if (!read(index, *chunk)) return false;
        pinned_[index] = std::move(chunk);
        pinnedBytes_ += sizeof(Chunk);
      }
      return true;
    }

    void start() { worker_ = std::thread([this] { refill(); }); }

    void prefetch(std::size_t position, std::size_t end, std::size_t loopStart, std::size_t loopEnd) noexcept {
      ++age_;
      const bool looping = loopStart < loopEnd && position <= loopEnd;
      const std::size_t horizon = position + 2 * chunkFrames;
      const std::size_t last = looping ? loopEnd : end;
      requestRange(position ? position - 1 : 0, std::min(horizon, last));
      if (looping && horizon > loopEnd) {
        requestRange(loopStart, std::min(loopEnd, loopStart + (horizon - loopEnd)));
      }
    }

    const short* page(std::size_t index) const noexcept {
      const auto chunk = index / pagesPerChunk;
      if (chunk >= pinned_.size()) return nullptr;
      const std::size_t offset = (index % pagesPerChunk) * pageFrames;
      if (pinned_[chunk]) return pinned_[chunk]->data() + offset;
      const int slot = mapping_[chunk];
      if (slot < 0 || slots_[slot].status.load(std::memory_order_acquire) != Status::ready) return nullptr;
      return slots_[slot].data.data() + offset;
    }

    std::size_t sampleBytes() const noexcept { return pinnedBytes_ + slotCount * sizeof(Chunk); }

  private:
    static constexpr std::size_t pagesPerChunk = 16;
    static constexpr std::size_t chunkFrames = pagesPerChunk * pageFrames;
    static constexpr std::size_t slotCount = 64;
    using Chunk = std::array<short, chunkFrames>;
    enum class Status : std::uint8_t { empty, reading, ready, failed };

    struct Slot {
      Chunk data{};
      std::size_t chunk = 0, age = 0;
      std::atomic<Status> status{Status::empty};
    };

    bool read(std::size_t index, Chunk& chunk) {
      const auto first = index * chunkFrames;
      const auto count = std::min(chunkFrames, frames_ - first);
      std::fill(chunk.begin() + count, chunk.end(), 0);
      return file_.read(offset_ + first * sizeof(short), chunk.data(), count);
    }

    void requestRange(std::size_t first, std::size_t last) noexcept {
      if (first >= frames_) return;
      for (auto chunk = first / chunkFrames; chunk <= std::min(last, frames_ - 1) / chunkFrames; ++chunk) {
        if (pinned_[chunk]) continue;
        const int present = mapping_[chunk];
        if (present >= 0) {
          slots_[present].age = age_;
          continue;
        }
        int choice = -1;
        for (std::size_t i = 0; i < slotCount; ++i) {
          auto& slot = slots_[i];
          const auto state = slot.status.load(std::memory_order_acquire);
          if (state == Status::empty) { choice = static_cast<int>(i); break; }
          if (state != Status::reading && slot.age < age_ &&
              (choice < 0 || slot.age < slots_[choice].age)) choice = static_cast<int>(i);
        }
        if (choice < 0) continue;
        auto& slot = slots_[choice];
        if (slot.status.load(std::memory_order_relaxed) != Status::empty) mapping_[slot.chunk] = -1;
        slot.chunk = chunk;
        slot.age = age_;
        slot.status.store(Status::reading, std::memory_order_relaxed);
        mapping_[chunk] = choice;
        if (!requests_.tryPush(static_cast<std::size_t>(choice))) {
          mapping_[chunk] = -1;
          slot.status.store(Status::empty, std::memory_order_relaxed);
        }
      }
    }

    void refill() {
      while (!stopping_.load(std::memory_order_acquire)) {
        std::size_t index;
        if (!requests_.tryPop(index)) {
          std::this_thread::sleep_for(std::chrono::milliseconds(6));
          continue;
        }
        auto& slot = slots_[index];
        const bool ok = read(slot.chunk, slot.data);
        slot.status.store(ok ? Status::ready : Status::failed, std::memory_order_release);
      }
    }

    File& file_;
    const std::uint64_t offset_;
    const std::size_t frames_;
    std::vector<std::unique_ptr<Chunk>> pinned_;
    std::vector<int> mapping_;
    std::unique_ptr<Slot[]> slots_;
    std::size_t pinnedBytes_ = 0, age_ = 0;
    RealtimeCommandQueue<std::size_t, slotCount * 2> requests_;
    std::atomic<bool> stopping_{false};
    std::thread worker_;
  };

  struct PadRegion { std::size_t start, end, loopStart, loopEnd; };

  ProgressiveSamples(std::shared_ptr<File> file, std::uint64_t offset, std::size_t frames)
      : file_(std::move(file)), offset_(offset), frames_(frames),
        owned_((frames + pageFrames - 1) / pageFrames),
        pages_(std::make_unique<std::atomic<const short*>[]>(owned_.size())) {
    for (std::size_t i = 0; i < owned_.size(); ++i) pages_[i].store(nullptr, std::memory_order_relaxed);
  }

  bool startPadStream(const std::vector<PadRegion>& regions) {
    if (regions.empty()) return false;
    auto pad = std::make_unique<PadStream>(*file_, offset_, frames_);
    for (const auto& region : regions) {
      // Reserve at least 0.37 s at 44.1 kHz and the pages touched by loop interpolation.
      if (!pad->pin(region.start ? region.start - 1 : 0, std::min(region.end, region.start + 16384))) return false;
      if (region.loopStart < region.loopEnd &&
          (!pad->pin(region.loopStart, std::min(region.loopEnd, region.loopStart + 16384)) ||
           !pad->pin(region.loopEnd - 1, std::min(region.end, region.loopEnd + 16384)))) return false;
    }
    pad->start();
    pad_ = std::move(pad);
    return true;
  }

  void prefetch(std::size_t position, std::size_t end, std::size_t loopStart, std::size_t loopEnd) noexcept {
    if (pad_) pad_->prefetch(position, end, loopStart, loopEnd);
  }

  void prioritizeAttacks(const std::vector<Attack>& regions) {
    std::vector<bool> seen(owned_.size());
    const auto add = [&](std::size_t page) {
      if (seen[page]) return;
      seen[page] = true;
      attacks_.push_back(page);
    };
    // Guarantee the first 8192 frames, plus interpolation neighbours, for
    // every region including stereo samples and velocity layers.
    constexpr std::size_t warmFrames = 8192;
    for (const auto& region : regions) {
      const auto first = (region.start ? region.start - 1 : 0) / pageFrames;
      const auto end = std::min({frames_ - 1, region.end + 1, region.start + warmFrames + 1});
      for (auto page = first; page <= end / pageFrames; ++page) add(page);
      if (region.loopStart < region.loopEnd && region.loopStart <= end && region.loopEnd < frames_)
        add(region.loopEnd / pageFrames);
    }
    std::sort(attacks_.begin(), attacks_.end());
    warmPageCount_ = attacks_.size();
    // Once selected, extend all attacks in order before completing the SF2.
    for (std::size_t ahead = warmFrames / pageFrames + 1; ahead < 32768 / pageFrames; ++ahead) {
      for (const auto& region : regions) {
        const auto page = region.start / pageFrames + ahead;
        if (page <= (region.end - 1) / pageFrames) add(page);
      }
    }
  }

  static std::shared_ptr<ProgressiveSamples> forPlayback(std::shared_ptr<ProgressiveSamples> bank) {
    auto active = std::make_shared<ProgressiveSamples>(bank->file_, bank->offset_, bank->frames_);
    active->bank_ = std::move(bank);
    active->attacks_ = active->bank_->attacks_;
    for (std::size_t i = 0; i < active->owned_.size(); ++i) {
      active->pages_[i].store(active->bank_->page(i), std::memory_order_relaxed);
    }
    return active;
  }

  // Called before publication. Every playable region gets its attack; a
  // shared cache budget must never remove the first buffer of some notes.
  bool warmAttacks() {
    while (nextAttack_ < warmPageCount_)
      if (!readPage(attacks_[nextAttack_++])) return false;
    return true;
  }

  // One bounded step, so a new selection cannot queue behind a whole SF2.
  bool fillStep() {
    std::size_t reads = 0;
    while (reads < 32768 / pageFrames) {
      std::size_t i;
      if (nextAttack_ < attacks_.size()) i = attacks_[nextAttack_++];
      else if (next_ < owned_.size()) i = next_++;
      else return false;
      if (page(i)) continue;
      if (!readPage(i)) return false;
      ++reads;
    }
    return true;
  }

  const short* page(std::size_t i) const noexcept {
    return pad_ ? pad_->page(i) : i < owned_.size() ? pages_[i].load(std::memory_order_acquire) : nullptr;
  }
  std::size_t sampleBytes() const noexcept {
    return pad_ ? pad_->sampleBytes() : bytes_.load(std::memory_order_relaxed) + (bank_ ? bank_->sampleBytes() : 0);
  }

private:
  bool readPage(std::size_t i) {
    const auto first = i * pageFrames;
    const auto count = std::min(pageFrames, frames_ - first);
    auto data = std::make_unique<Page>();
    if (!file_->read(offset_ + first * sizeof(short), data->data(), count)) return false;
    owned_[i] = std::move(data);
    pages_[i].store(owned_[i]->data(), std::memory_order_release);
    bytes_.fetch_add(pageBytes, std::memory_order_relaxed);
    return true;
  }
  std::shared_ptr<File> file_;
  std::shared_ptr<ProgressiveSamples> bank_;
  std::uint64_t offset_;
  std::size_t frames_;
  std::vector<std::unique_ptr<Page>> owned_;
  std::unique_ptr<std::atomic<const short*>[]> pages_;
  std::vector<std::size_t> attacks_;
  std::size_t warmPageCount_ = 0, nextAttack_ = 0, next_ = 0;
  std::atomic<std::size_t> bytes_{0};
  std::unique_ptr<PadStream> pad_;
};

} // namespace hook_keys
