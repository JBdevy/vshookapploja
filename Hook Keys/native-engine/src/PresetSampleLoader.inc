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
      if (bankUsesOrgan && !runtime.organModule_->suspended())
        for (const auto& path : organPaths) if (!path.empty()) wanted.push_back(path);
    }
    std::sort(wanted.begin(), wanted.end());
    wanted.erase(std::unique(wanted.begin(), wanted.end()), wanted.end());
    for (auto it = sources.begin(); it != sources.end();) {
      if (!std::binary_search(wanted.begin(), wanted.end(), it->first))
        it = sources.erase(it);
      else ++it;
    }
    ++generation;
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

  std::unique_ptr<TinySoundFontModule> open(const std::string& path) const {
    auto source = std::make_unique<TinySoundFontModule>(runtime.sampleRate_, 1, 1);
    if (!source->prepareBankSource(path.c_str())) return nullptr;
    return source;
  }

  bool prepare(const std::string& path, std::uint64_t expected, bool manual = false) {
    {
      std::scoped_lock lock(runtime.soundFontMutex_);
      if (!runtime.seamlessPresetSwitching_ || (!manual && expected != generation)) return false;
      if (sources.count(path)) return true;
      expected = generation;
    }
    auto source = open(path);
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

  void forgetOrganVoices() {
    std::lock_guard lock(queueMutex);
    liveOrgan.reset();
  }

  // Called only by the worker. Load one drawbar at a time and recheck demand
  // before handing it to the shared Organ. Keep its old voices through release.
  void serviceOrgan() {
    std::unique_lock soundLock(runtime.soundFontMutex_);
    std::unique_lock workLock(queueMutex);
    if (!organEnabled || runtime.organModule_->suspended()) {
      if (!liveOrgan.any()) return;
      if (!runtime.organModule_->suspended() && runtime.seamlessPresetSwitching_ && runtime.organModule_->sounding()) return;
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
        cold = open(path);
        soundLock.lock();
      }
      workLock.lock();
      if (gen != generation || !organEnabled || runtime.organModule_->suspended() || path != organPaths[i]) return;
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
    auto nextRetirement = std::chrono::steady_clock::now();
    unsigned foregroundSteps = 0;
    while (!stopping) {
      if (std::chrono::steady_clock::now() >= nextRetirement) {
        lock.unlock();
        runtime.collectRetiredSoundFonts();
        lock.lock();
        nextRetirement = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
      }
      if (!organDirty && filling.empty() && queuedBank.empty()) {
        wake.wait_for(lock, std::chrono::milliseconds(200), [this] {
          return stopping || organDirty || !filling.empty() || !queuedBank.empty();
        });
        if (stopping) return;
        if (!organDirty && filling.empty() && queuedBank.empty()) {
          organDirty = liveOrgan.any() && !organEnabled;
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
      } else if (!filling.empty() && (queuedBank.empty() || foregroundSteps < 8)) {
        ++foregroundSteps;
        auto weak = filling.front();
        filling.pop_front();
        lock.unlock();
        bool more = false;
        try { if (auto sample = weak.lock()) more = sample->fillStep(); } catch (...) {}
        lock.lock();
        if (more) filling.push_back(std::move(weak));
      } else if (!queuedBank.empty()) {
        foregroundSteps = 0;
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
