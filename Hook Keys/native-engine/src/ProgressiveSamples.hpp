#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <mutex>
#include <vector>

namespace hook_keys {

// The bank owns only the attack pages. A sounding preset borrows those pages
// and owns its additional PCM until the last voice/layer releases that preset.
class ProgressiveSamples {
public:
  static constexpr std::size_t pageFrames = 2048;
  static constexpr std::size_t pageBytes = pageFrames * sizeof(short);
  using Page = std::array<short, pageFrames>;
  struct Attack { std::size_t start, end; }; // end is exclusive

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

  ProgressiveSamples(std::shared_ptr<File> file, std::uint64_t offset, std::size_t frames)
      : file_(std::move(file)), offset_(offset), frames_(frames),
        owned_((frames + pageFrames - 1) / pageFrames),
        pages_(std::make_unique<std::atomic<const short*>[]>(owned_.size())) {
    for (std::size_t i = 0; i < owned_.size(); ++i) pages_[i].store(nullptr, std::memory_order_relaxed);
  }

  void prioritizeAttacks(const std::vector<Attack>& standby, const std::vector<Attack>& other) {
    std::vector<bool> seen(owned_.size());
    auto add = [&](std::size_t page) {
      if (page >= seen.size() || seen[page]) return;
      seen[page] = true;
      attacks_.push_back(page);
    };
    auto onsets = [&](const std::vector<Attack>& zones) {
      for (const auto& zone : zones) add(zone.start / pageFrames);
      for (const auto& zone : zones) {
        // First render block plus the neighbours used by cubic interpolation.
        if (zone.start && zone.start % pageFrames == 0) add(zone.start / pageFrames - 1);
        add((zone.start + std::min<std::size_t>(zone.end - zone.start - 1, 513)) / pageFrames);
      }
    };
    auto ahead = [&](const std::vector<Attack>& zones) {
      for (std::size_t step = 1; step < 16384 / pageFrames; ++step) {
        for (const auto& zone : zones) {
          const auto page = zone.start / pageFrames + step;
          if (page <= (zone.end - 1) / pageFrames) add(page);
        }
      }
    };
    onsets(standby);
    onsetPages_ = attacks_.size();
    ahead(standby);
    standbyPages_ = attacks_.size();
    onsets(other);
    ahead(other);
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

  // Called by the loader before publication. Even a one-zone SF2 only
  // contributes a fraction of its sample pool to the standby bank.
  bool warm(std::size_t budget) {
    const auto extra = std::min<std::size_t>(256 * 1024 / pageBytes, owned_.size() / 8);
    const auto count = std::min({standbyPages_, budget / pageBytes, std::max(onsetPages_, extra)});
    while (nextAttack_ < count) if (!readPage(attacks_[nextAttack_++])) return false;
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
    return i < owned_.size() ? pages_[i].load(std::memory_order_acquire) : nullptr;
  }
  std::size_t sampleBytes() const noexcept {
    return bytes_.load(std::memory_order_relaxed) + (bank_ ? bank_->sampleBytes() : 0);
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
  std::size_t onsetPages_ = 0, standbyPages_ = 0;
  std::size_t nextAttack_ = 0, next_ = 0;
  std::atomic<std::size_t> bytes_{0};
};

} // namespace hook_keys
