// All source/cache operations are serialized with soundFontMutex_. The worker
// drops that lock before parsing or reading a file. Rendering only sees pages.
struct NativeEngineRuntime::SampleLoader {
  explicit SampleLoader(NativeEngineRuntime& owner) : runtime(owner), worker([this] { run(); }) {}
  ~SampleLoader() {
    { std::lock_guard lock(queueMutex); stopping = true; }
    wake.notify_one();
    worker.join();
  }

  void refreshLocked() {
    std::vector<std::string> wanted;
    if (runtime.seamlessPresetSwitching_) {
      wanted = bank;
      if (bankUsesOrgan)
        for (const auto& path : organPaths) if (!path.empty()) wanted.push_back(path);
    }
    std::sort(wanted.begin(), wanted.end());
    wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
    const auto share = budget / std::max<std::size_t>(1, wanted.size());
    for (auto it = sources.begin(); it != sources.end();) {
      if (!std::binary_search(wanted.begin(), wanted.end(), it->first) || it->second->sampleBytes() > share)
        it = sources.erase(it);
      else ++it;
    }
    ++generation;
    perSound = share;
    std::deque<std::string> missing;
    for (const auto& path : wanted) if (!sources.count(path)) missing.push_back(path);
    {
      std::lock_guard lock(queueMutex);
      queuedBank = std::move(missing);
      queuedGeneration = generation;
      organDirty = true;
    }
    wake.notify_one();
  }

  std::unique_ptr<TinySoundFontModule> open(const std::string& path, std::size_t bytes) const {
    auto source = std::make_unique<TinySoundFontModule>(runtime.sampleRate_, 1, 1);
    if (!source->prepareBankSource(path.c_str(), bytes)) return nullptr;
    return source;
  }

  bool prepare(const std::string& path, std::uint64_t expected, bool manual = false) {
    std::size_t bytes;
    {
      std::scoped_lock lock(runtime.soundFontMutex_);
      if (!runtime.seamlessPresetSwitching_ || (!manual && expected != generation)) return false;
      if (sources.count(path)) return true;
      expected = generation;
      bytes = perSound;
    }
    auto source = open(path, bytes);
    if (!source) return false;
    std::scoped_lock lock(runtime.soundFontMutex_);
    if (expected != generation || !runtime.seamlessPresetSwitching_) return false;
    if (manual) {
      std::size_t used = 0;
      for (const auto& entry : sources) used += entry.second->sampleBytes();
      if (used + source->sampleBytes() > budget) return false;
    }
    sources.try_emplace(path, std::move(source));
    return true;
  }

  void finish(std::shared_ptr<ProgressiveSamples> samples) {
    if (!samples) return;
    { std::lock_guard lock(queueMutex);
      for (const auto& queued : filling)
        if (!queued.owner_before(samples) && !samples.owner_before(queued)) return;
      filling.emplace_back(samples);
    }
    wake.notify_one();
  }

  void setOrganEnabled(bool enabled) {
    { std::lock_guard lock(queueMutex);
      if (organEnabled == enabled) return;
      organEnabled = enabled;
      organDirty = true;
    }
    wake.notify_one();
  }

  // Called only by the worker. Load one drawbar at a time and recheck demand
  // before handing it to the shared Organ. Keep its old voices through release.
  void serviceOrgan() {
    std::unique_lock soundLock(runtime.soundFontMutex_);
    std::unique_lock workLock(queueMutex);
    if (!organEnabled) {
      if (!liveOrgan.any()) return;
      if (runtime.seamlessPresetSwitching_ && runtime.organModule_->sounding()) return;
      liveOrgan.reset();
      workLock.unlock();
      runtime.organModule_->unloadBankVoices();
      return;
    }
    for (std::size_t i = 0; i < organPaths.size(); ++i) {
      if (liveOrgan[i] || organPaths[i].empty()) continue;
      const std::string path = organPaths[i];
      const auto gen = generation;
      workLock.unlock();
      auto found = sources.find(path);
      std::unique_ptr<TinySoundFontModule> cold;
      if (found == sources.end()) {
        soundLock.unlock();
        cold = open(path, 32 * 1024);
        soundLock.lock();
      }
      workLock.lock();
      if (gen != generation || !organEnabled || path != organPaths[i]) return;
      found = sources.find(path);
      auto* source = found == sources.end() ? cold.get() : found->second.get();
      if (source) {
        auto pages = runtime.organModule_->playBankVoice(i, *source);
        if (pages) filling.emplace_back(pages);
      }
      // Do not spin on missing/corrupt media. A fresh registration retries it.
      liveOrgan.set(i);
      organDirty = true;
      return;
    }
  }

  void run() {
    std::unique_lock lock(queueMutex);
    while (!stopping) {
      if (!organDirty && filling.empty() && queuedBank.empty()) {
        wake.wait_for(lock, std::chrono::milliseconds(200), [this] {
          return stopping || organDirty || !filling.empty() || !queuedBank.empty();
        });
        if (stopping) return;
        if (!organDirty && filling.empty() && queuedBank.empty()) {
          organDirty = liveOrgan.any() && !organEnabled;
          lock.unlock();
          runtime.collectRetiredSoundFonts();
          lock.lock();
          continue;
        }
      }
      // First attach missing drawbars, then finish foreground PCM a bounded
      // chunk at a time, ahead of optional standby work.
      if (organDirty) {
        organDirty = false;
        lock.unlock();
        try { serviceOrgan(); } catch (...) {}
        lock.lock();
      } else if (!filling.empty()) {
        auto weak = filling.front();
        filling.pop_front();
        lock.unlock();
        bool more = false;
        try { if (auto sample = weak.lock()) more = sample->fillStep(); } catch (...) {}
        lock.lock();
        if (more) filling.push_back(std::move(weak));
      } else if (!queuedBank.empty()) {
        const auto gen = queuedGeneration;
        auto path = std::move(queuedBank.front());
        queuedBank.pop_front();
        lock.unlock();
        try { prepare(path, gen); } catch (...) {}
        lock.lock();
      }
    }
  }

  NativeEngineRuntime& runtime;
  std::unordered_map<std::string, std::unique_ptr<TinySoundFontModule>> sources;
  std::vector<std::string> bank;
  std::array<std::string, OrganModule::kDrawbarCount> organPaths{};
  bool bankUsesOrgan = false;
  std::size_t budget = kDefaultSoundFontCacheBytes;
  std::size_t perSound = 256 * 1024;
  std::uint64_t generation = 0;
  std::mutex queueMutex;
  std::condition_variable wake;
  std::deque<std::weak_ptr<ProgressiveSamples>> filling;
  std::deque<std::string> queuedBank;
  std::uint64_t queuedGeneration = 0;
  std::bitset<OrganModule::kDrawbarCount> liveOrgan;
  bool organEnabled = false, organDirty = false, stopping = false;
  std::thread worker; // constructed last and joined before the members above are destroyed
};
