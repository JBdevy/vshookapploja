#include "model/CameraController.h"

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace bk {

namespace {

juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str()); }

constexpr const char* kQualityKey = "bronze.cam.quality";
constexpr const char* kFilterKey = "bronze.cam.filter";
constexpr const char* kMicKey = "bronze.cam.mic";
constexpr const char* kMicInputKey = "bronze.cam.micInput";
constexpr const char* kLayoutKey = "bronze.cam.layout";

int heightOf(const std::string& quality) { return quality == "720p" ? 720 : quality == "4K" ? 2160 : 1080; }
std::string qualityOf(int height) { return height >= 2160 ? "4K" : height >= 1080 ? "1080p" : "720p"; }
float longSideOf(const std::string& quality) { return quality == "720p" ? 1280.0f : quality == "4K" ? 3840.0f : 1920.0f; }
int bitRateOf(const std::string& quality) { return quality == "720p" ? 6000000 : quality == "4K" ? 40000000 : 12000000; }

}  // namespace

// MARK: filtros

const std::vector<CameraFilter>& CameraFilter::all() {
  static const std::vector<CameraFilter> list = [] {
    std::vector<CameraFilter> filters;
    auto add = [&](const char* label, double sepiaAmount, double saturationAmount, double contrastAmount, double brightnessAmount,
                   std::optional<std::array<double, 4>> color = std::nullopt) {
      filters.push_back({label, sepiaAmount, saturationAmount, contrastAmount, brightnessAmount, color});
    };
    add("Normal", 0, 1, 1, 1);
    add("P&B", 0, 0, 1.08, 1);
    add("Noir", 0, 0, 1.45, 0.92);
    add("S\xC3\xA9pia", 0.85, 1, 1, 1);
    add("V\xC3\xADvido", 0, 1.6, 1.12, 1.03);
    add("Quente", 0, 1.2, 1.04, 1.04, std::array<double, 4>{255, 140, 40, 0.12});
    add("Frio", 0, 0.95, 1.04, 1.04, std::array<double, 4>{40, 110, 255, 0.12});
    add("Fade", 0, 0.65, 0.82, 1.1);
    add("Neon", 0, 1.3, 1.15, 0.98, std::array<double, 4>{192, 77, 255, 0.14});
    return filters;
  }();
  return list;
}

const CameraFilter& CameraFilter::named(const std::string& name) {
  for (const auto& filter : all())
    if (filter.name == name) return filter;
  return all().front();
}

std::array<float, 20> CameraFilter::matrix() const {
  const double s = 1 - sepia;
  const double sepiaM[3][3] = {{0.393 + 0.607 * s, 0.769 - 0.769 * s, 0.189 - 0.189 * s},
                               {0.349 - 0.349 * s, 0.686 + 0.314 * s, 0.168 - 0.168 * s},
                               {0.272 - 0.272 * s, 0.534 - 0.534 * s, 0.131 + 0.869 * s}};
  const double v = saturation;
  const double saturateM[3][3] = {{0.213 + 0.787 * v, 0.715 - 0.715 * v, 0.072 - 0.072 * v},
                                  {0.213 - 0.213 * v, 0.715 + 0.285 * v, 0.072 - 0.072 * v},
                                  {0.213 - 0.213 * v, 0.715 - 0.715 * v, 0.072 + 0.928 * v}};
  // contrast: c·x + (0.5 − 0.5c); depois brightness: ·b.
  const double bias = (0.5 - 0.5 * contrast) * brightness;
  std::array<float, 20> m{};
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      double sum = 0;
      for (int k = 0; k < 3; ++k) sum += saturateM[i][k] * sepiaM[k][j];
      m[static_cast<std::size_t>(i * 5 + j)] = static_cast<float>(sum * contrast * brightness);
    }
    m[static_cast<std::size_t>(i * 5 + 4)] = static_cast<float>(bias);
  }
  m[18] = 1;
  return m;
}

// MARK: layout

CameraLayout::CameraLayout(juce::PropertiesFile& settings) : settings_(settings) { reload(); }

juce::var CameraLayout::sanitized(const juce::var& source) {
  auto* value = new juce::DynamicObject();
  juce::var result(value);
  if (!source.isObject()) return result;
  auto number = [](const juce::var& item) -> std::optional<double> {
    if (!(item.isInt() || item.isInt64() || item.isDouble())) return std::nullopt;
    const double x = static_cast<double>(item);
    return std::isfinite(x) ? std::optional<double>(x) : std::nullopt;
  };
  for (const char* box : {"keyboard", "chord"}) {
    for (const char* side : {"Landscape", "Portrait"}) {
      const juce::String key = juce::String(box) + side;
      const auto point = source.getProperty(key, juce::var());
      const auto x = number(point.getProperty("x", juce::var())), y = number(point.getProperty("y", juce::var()));
      if (!point.isObject() || !x || !y) continue;
      auto* entry = new juce::DynamicObject();
      entry->setProperty("x", std::min(1.0, std::max(0.0, *x)));
      entry->setProperty("y", std::min(1.0, std::max(0.0, *y)));
      value->setProperty(key, juce::var(entry));
    }
  }
  for (const char* flag : {"showKeyboard", "showChords"}) {
    const auto item = source.getProperty(flag, juce::var());
    if (item.isBool()) value->setProperty(flag, static_cast<bool>(item));
  }
  if (const auto scale = number(source.getProperty("keyboardScale", juce::var())))
    value->setProperty("keyboardScale", std::min(maxKeyboardScale, std::max(minKeyboardScale, *scale)));
  if (const auto scale = number(source.getProperty("chordScale", juce::var())))
    value->setProperty("chordScale", std::min(maxChordScale, std::max(minChordScale, *scale)));
  return result;
}

void CameraLayout::reload() {
  const auto value = sanitized(juce::JSON::parse(settings_.getValue(kLayoutKey, "{}")));
  positions_.clear();
  if (auto* object = value.getDynamicObject()) {
    for (const auto& property : object->getProperties()) {
      const auto& point = property.value;
      if (point.isObject())
        positions_[property.name.toString().toStdString()] = {static_cast<float>(static_cast<double>(point.getProperty("x", 0.5))),
                                                              static_cast<float>(static_cast<double>(point.getProperty("y", 0.5)))};
    }
  }
  showKeyboard_ = static_cast<bool>(value.getProperty("showKeyboard", true));
  showChords_ = static_cast<bool>(value.getProperty("showChords", true));
  keyboardScale_ = static_cast<double>(value.getProperty("keyboardScale", 1.0));
  chordScale_ = static_cast<double>(value.getProperty("chordScale", 1.0));
}

std::optional<SkPoint> CameraLayout::center(const std::string& box, bool portrait) const {
  const auto found = positions_.find(box + (portrait ? "Portrait" : "Landscape"));
  return found == positions_.end() ? std::nullopt : std::optional<SkPoint>(found->second);
}

void CameraLayout::setCenter(SkPoint point, const std::string& box, bool portrait) {
  positions_[box + (portrait ? "Portrait" : "Landscape")] = {std::min(1.0f, std::max(0.0f, point.x())), std::min(1.0f, std::max(0.0f, point.y()))};
  save();
}

void CameraLayout::setKeyboardScale(double scale) {
  keyboardScale_ = std::min(maxKeyboardScale, std::max(minKeyboardScale, scale));
  save();
}

void CameraLayout::setChordScale(double scale) {
  chordScale_ = std::min(maxChordScale, std::max(minChordScale, scale));
  save();
}

void CameraLayout::save() {
  auto* value = new juce::DynamicObject();
  value->setProperty("showKeyboard", showKeyboard_);
  value->setProperty("showChords", showChords_);
  value->setProperty("keyboardScale", keyboardScale_);
  value->setProperty("chordScale", chordScale_);
  for (const auto& [key, point] : positions_) {
    auto* entry = new juce::DynamicObject();
    entry->setProperty("x", static_cast<double>(point.x()));
    entry->setProperty("y", static_cast<double>(point.y()));
    value->setProperty(utf8(key), juce::var(entry));
  }
  settings_.setValue(kLayoutKey, juce::JSON::toString(juce::var(value), true));
  settings_.saveIfNeeded();
}

// MARK: microfone

/// Grava o microfone num arquivo mono (BronzeMicFile): os canais com sinal são somados, os vazios não
/// baixam o volume. A entrada abre só para ler (a saída do Bronze Keys continua no motor).
class CameraController::Mic final : private juce::AudioIODeviceCallback, private juce::AudioIODeviceType::Listener {
public:
  explicit Mic(std::function<void()> listChanged) : listChanged_(std::move(listChanged)) {
#if JUCE_MAC
    type_.reset(juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
#elif JUCE_WINDOWS
    type_.reset(juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared));
#elif JUCE_ANDROID
    type_.reset(juce::AudioIODeviceType::createAudioIODeviceType_Oboe());
#endif
    if (type_) {
      type_->scanForDevices();
      type_->addListener(this);
    }
    thread_.startThread();
  }

  ~Mic() override {
    finish();
    close();
    if (type_) type_->removeListener(this);
    thread_.stopThread(2000);
  }

  /// Entradas: as do aparelho primeiro.
  std::vector<MicInput> inputs() {
    std::vector<MicInput> list, others;
    if (!type_) return list;
    for (const auto& name : type_->getDeviceNames(true)) {
      const bool builtIn = cam::builtInAudioInput(name);
#if JUCE_MAC
      const juce::String shown = builtIn ? juce::String::fromUTF8("Microfone do Mac") : name;
#elif JUCE_ANDROID
      const juce::String shown = builtIn ? juce::String::fromUTF8("Microfone do aparelho") : name;
#else
      const juce::String shown = builtIn ? juce::String::fromUTF8("Microfone do PC") : name;
#endif
      (builtIn ? list : others).push_back({name.toStdString(), shown.toStdString(), builtIn});
    }
    list.insert(list.end(), others.begin(), others.end());
    return list;
  }

  bool open(const juce::String& name, bool force) {
    if (!force && device_ && device_->getName() == name) return true;
    close();
    if (!type_ || name.isEmpty()) return false;
    std::unique_ptr<juce::AudioIODevice> device(type_->createDevice({}, name));
    if (!device) return false;
    const int count = std::min(8, device->getInputChannelNames().size());
    if (count < 1) return false;
    juce::BigInteger channels;
    channels.setRange(0, count, true);
    const auto rates = device->getAvailableSampleRates();
    const double rate = rates.contains(48000.0) || rates.isEmpty() ? 48000.0 : rates[rates.size() - 1];
    if (device->open(channels, {}, rate, device->getDefaultBufferSize()).isNotEmpty()) return false;
    device_ = std::move(device);
    device_->start(this);
    return true;
  }

  void close() {
    if (!device_) return;
    device_->stop();
    device_->close();
    device_.reset();
  }

  bool isOpen() const { return device_ != nullptr && device_->isOpen(); }

  /// Prepara o arquivo; só grava depois de setStart (o primeiro quadro do vídeo).
  bool begin(const juce::File& file) {
    finish();
    if (!isOpen()) return false;
    const double rate = device_->getCurrentSampleRate();
    auto stream = file.createOutputStream();
    if (!stream || !stream->openedOk()) return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), rate, 1, 32, {}, 0));
    if (!writer) return false;
    stream.release();
    auto threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter>(writer.release(), thread_, 1 << 17);
    after_ = std::numeric_limits<double>::infinity();
    start_ = -1;
    const juce::SpinLock::ScopedLockType lock(lock_);
    writer_ = std::move(threaded);
    return true;
  }

  void setStart(double time) { after_ = time; }

  /// Fecha o arquivo; devolve o início (relógio do sistema) se gravou algo.
  std::optional<double> finish() {
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    {
      const juce::SpinLock::ScopedLockType lock(lock_);
      writer = std::move(writer_);
    }
    writer.reset();  // grava o que falta e fecha o arquivo
    const double start = start_;
    start_ = -1;
    return start >= 0 ? std::optional<double>(start) : std::nullopt;
  }

private:
  void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
    mono_.assign(static_cast<std::size_t>(std::max(4096, device->getCurrentBufferSizeSamples() * 2)), 0.0f);
    rate_ = device->getCurrentSampleRate();
    latency_ = device->getInputLatencyInSamples();
  }

  void audioDeviceStopped() override {}

  void audioDeviceIOCallbackWithContext(const float* const* input, int inputs, float* const* output, int outputs, int frames,
                                        const juce::AudioIODeviceCallbackContext&) override {
    for (int channel = 0; channel < outputs; ++channel)
      if (output[channel] != nullptr) juce::FloatVectorOperations::clear(output[channel], frames);
    const juce::SpinLock::ScopedTryLockType lock(lock_);
    if (!lock.isLocked() || !writer_ || frames <= 0 || static_cast<std::size_t>(frames) > mono_.size() || rate_ <= 0) return;
    // Hora do começo do bloco (o que já estava no buffer da entrada).
    const double time = cam::hostSeconds() - static_cast<double>(frames + latency_) / rate_;
    if (time < after_) return;
    // Canal vazio (nada ligado naquela entrada da placa) não entra na média.
    int active = 0;
    for (int channel = 0; channel < inputs; ++channel) {
      if (input[channel] == nullptr) continue;
      double energy = 0;
      for (int i = 0; i < frames; ++i) energy += static_cast<double>(input[channel][i]) * input[channel][i];
      if (std::sqrt(energy / frames) > 0.0005) ++active;
    }
    const float gain = 1.0f / static_cast<float>(std::max(1, active));
    float* out = mono_.data();
    for (int i = 0; i < frames; ++i) {
      float sum = 0;
      for (int channel = 0; channel < inputs; ++channel)
        if (input[channel] != nullptr) sum += input[channel][i];
      out[i] = std::max(-1.0f, std::min(1.0f, sum * gain));
    }
    const float* lanes[1] = {out};
    if (writer_->write(lanes, frames) && start_ < 0) start_ = time;
  }

  void audioDeviceListChanged() override {
    if (listChanged_) listChanged_();
  }

  std::function<void()> listChanged_;
  std::unique_ptr<juce::AudioIODeviceType> type_;
  std::unique_ptr<juce::AudioIODevice> device_;
  juce::TimeSliceThread thread_{"Bronze CAM mic"};
  juce::SpinLock lock_;
  std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer_;
  std::vector<float> mono_;
  double rate_ = 0;
  int latency_ = 0;
  std::atomic<double> after_{std::numeric_limits<double>::infinity()};
  std::atomic<double> start_{-1};
};

// MARK: mixagem

namespace {

/// Áudio do Bronze Keys (WAV do motor) e o microfone, a 48 kHz estéreo, no tempo do vídeo
/// (BronzeCameraMux: o motor começa um pouco antes do primeiro quadro; o microfone, depois).
class VideoAudioMix {
public:
  VideoAudioMix(const juce::File& engine, double offset, const juce::File& mic, double micOffset, double duration)
      : total_(static_cast<juce::int64>(std::max(0.0, duration) * 48000)) {
    formats_.registerBasicFormats();
    // offset > 0: o áudio começou antes do vídeo (corta o começo); < 0: começou depois (espera).
    open(engine_, engine, offset >= 0 ? offset : 0, offset < 0 ? -offset : 0);
    if (mic != juce::File()) open(mic_, mic, 0, std::max(0.0, micOffset));
    lane_.setSize(2, 4096);
    sum_.setSize(2, 4096);
  }

  int read(float* interleaved, int frames) {
    const int count = static_cast<int>(std::min<juce::int64>(std::min(frames, 4096), total_ - position_));
    if (count <= 0) return 0;
    sum_.clear(0, count);
    for (Lane* lane : {&engine_, &mic_}) {
      if (!lane->resampler) continue;
      lane_.clear(0, count);
      int at = 0;
      if (position_ < lane->delay) at = static_cast<int>(std::min<juce::int64>(count, lane->delay - position_));
      if (at < count) {
        juce::AudioSourceChannelInfo info(&lane_, at, count - at);
        lane->resampler->getNextAudioBlock(info);
      }
      for (int channel = 0; channel < 2; ++channel) sum_.addFrom(channel, 0, lane_, channel, 0, count);
    }
    const float* left = sum_.getReadPointer(0);
    const float* right = sum_.getReadPointer(1);
    for (int i = 0; i < count; ++i) {
      interleaved[i * 2] = std::max(-1.0f, std::min(1.0f, left[i]));
      interleaved[i * 2 + 1] = std::max(-1.0f, std::min(1.0f, right[i]));
    }
    position_ += count;
    return count;
  }

private:
  struct Lane {
    std::unique_ptr<juce::AudioFormatReaderSource> source;
    std::unique_ptr<juce::ResamplingAudioSource> resampler;
    juce::int64 delay = 0;
  };

  void open(Lane& lane, const juce::File& file, double skip, double delay) {
    auto* reader = formats_.createReaderFor(file);
    if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0) {
      delete reader;
      return;
    }
    const double rate = reader->sampleRate;
    lane.source = std::make_unique<juce::AudioFormatReaderSource>(reader, true);
    lane.source->setNextReadPosition(static_cast<juce::int64>(skip * rate));
    lane.resampler = std::make_unique<juce::ResamplingAudioSource>(lane.source.get(), false, 2);
    lane.resampler->setResamplingRatio(rate / 48000.0);
    lane.resampler->prepareToPlay(4096, 48000.0);
    lane.delay = static_cast<juce::int64>(delay * 48000);
  }

  juce::AudioFormatManager formats_;
  Lane engine_, mic_;
  juce::AudioBuffer<float> lane_, sum_;
  juce::int64 position_ = 0, total_ = 0;
};

}  // namespace

// MARK: controlador

CameraController::CameraController(juce::PropertiesFile& settings)
    : settings_(settings),
      quality_(settings.getValue(kQualityKey, "1080p").toStdString()),
      filter_(&CameraFilter::named(settings.getValue(kFilterKey, "Normal").toStdString())),
      activeFilter_(filter_),
      microphone_(settings.getBoolValue(kMicKey, false)) {
  if (quality_ != "720p" && quality_ != "1080p" && quality_ != "4K") quality_ = "1080p";
  worker_ = std::thread([this] {
    for (;;) {
      std::function<void()> job;
      {
        std::unique_lock<std::mutex> lock(workMutex_);
        workSignal_.wait(lock, [this] { return stopping_ || !work_.empty(); });
        if (work_.empty()) return;
        job = std::move(work_.front());
        work_.pop_front();
      }
      job();
    }
  });
}

CameraController::~CameraController() {
  stop();
  if (finisher_.joinable()) finisher_.join();
  {
    std::lock_guard<std::mutex> lock(workMutex_);
    stopping_ = true;
  }
  workSignal_.notify_all();
  if (worker_.joinable()) worker_.join();
  *alive_ = false;
  capture_.reset();
  mic_.reset();
}

void CameraController::post(std::function<void()> work) {
  {
    std::lock_guard<std::mutex> lock(workMutex_);
    work_.push_back(std::move(work));
  }
  workSignal_.notify_one();
}

void CameraController::runOnMain(std::function<void()> work) {
  auto alive = alive_;
  juce::MessageManager::callAsync([alive, job = std::move(work)] {
    if (*alive) job();
  });
}

void CameraController::start() {
  if (started_) return;
  started_ = true;
  switch (cam::cameraAccess()) {
    case cam::Access::granted: configure(); break;
    case cam::Access::unknown: {
      auto alive = alive_;
      cam::requestCameraAccess([this, alive](bool granted) {
        if (!*alive || !started_) return;
        if (granted) configure();
        else { access_ = Access::denied; if (changed) changed(); }
      });
      break;
    }
    case cam::Access::denied:
      access_ = Access::denied;
      if (changed) changed();
      break;
  }
}

void CameraController::stop() {
  if (!started_) return;
  started_ = false;
  // Fecha a câmera na thread dela, depois de abrir o que estava na fila.
  post([this] { if (capture_) capture_->close(); });
  if (microphone_) releaseMicrophoneInputs();
  if (mic_) mic_->close();
}

void CameraController::configure() {
  if (!capture_) {
    capture_ = cam::Capture::create();
    capture_->onFrame = [this](const cam::Frame& frame) { deliver(frame); };
  }
  const auto cameras = capture_->cameras();
  if (cameras.empty()) {
    access_ = Access::unavailable;
    if (changed) changed();
    return;
  }
  access_ = Access::granted;
  cameraNames_.clear();
  for (const auto& camera : cameras) cameraNames_.push_back(camera.name);
  useDevice(0, quality_);
  if (microphone_) setMicrophone(true);
  if (changed) changed();
}

void CameraController::selectCamera(int index) {
  if (index < 0 || index >= static_cast<int>(cameraNames_.size()) || recording_ || finishing_) return;
  useDevice(index, quality_);
}

void CameraController::selectQuality(const std::string& next) {
  if (recording_ || finishing_) return;
  settings_.setValue(kQualityKey, utf8(next));
  settings_.saveIfNeeded();
  quality_ = next;
  if (cameraIndex_ >= 0 && cameraIndex_ < static_cast<int>(cameraNames_.size())) useDevice(cameraIndex_, next);
  if (changed) changed();
}

void CameraController::selectFilter(const std::string& name) {
  settings_.setValue(kFilterKey, utf8(name));
  settings_.saveIfNeeded();
  filter_ = &CameraFilter::named(name);
  activeFilter_ = filter_;
  if (changed) changed();
}

float CameraController::longSide() const { return longSideOf(quality_); }

void CameraController::useDevice(int index, const std::string& wanted) {
  lastFrame_ = cam::hostSeconds();
  post([this, index, wanted] {
    if (!capture_) return;
    // Só as qualidades que esta câmera tem; se a escolhida não existir, fica a maior abaixo dela.
    std::vector<std::string> supported;
    for (const int height : capture_->qualities(index)) supported.push_back(qualityOf(height));
    std::string quality;
    if (std::find(supported.begin(), supported.end(), wanted) != supported.end()) quality = wanted;
    else {
      for (const auto& item : supported)
        if (longSideOf(item) < longSideOf(wanted)) quality = item;
      if (quality.empty() && !supported.empty()) quality = supported.front();
    }
    const bool ok = capture_->open(index, heightOf(quality.empty() ? wanted : quality));
    const bool denied = !ok && capture_->denied();
    runOnMain([this, index, supported, quality, denied] {
      cameraIndex_ = index;
      qualities_ = supported;
      if (!quality.empty()) quality_ = quality;
      if (denied) access_ = Access::denied;
      if (changed) changed();
    });
  });
}

// MARK: microfone

void CameraController::setMicrophone(bool on) {
  if (recording_ || finishing_) return;
  if (!on) { applyMicrophone(false); return; }
  switch (cam::microphoneAccess()) {
    case cam::Access::granted: applyMicrophone(true); break;
    case cam::Access::unknown: {
      auto alive = alive_;
      cam::requestMicrophoneAccess([this, alive](bool granted) {
        if (!*alive) return;
        if (granted) applyMicrophone(true);
        else { microphoneDenied_ = true; if (changed) changed(); }
      });
      break;
    }
    case cam::Access::denied:
      microphoneDenied_ = true;
      if (changed) changed();
      break;
  }
}

bool CameraController::takeMicrophoneDenied() {
  const bool denied = microphoneDenied_;
  microphoneDenied_ = false;
  return denied;
}

void CameraController::applyMicrophone(bool on) {
  if (on != microphone_) {
    settings_.setValue(kMicKey, on);
    settings_.saveIfNeeded();
  }
  microphone_ = on;
  if (!on) {
    releaseMicrophoneInputs();
    if (mic_) mic_->close();
    if (changed) changed();
    return;
  }
  if (!mic_) {
    auto alive = alive_;
    // Placa ligada ou desligada com a câmera aberta: refaz a lista e volta para a entrada escolhida.
    mic_ = std::make_unique<Mic>([this, alive] {
      runOnMain([this] {
        if (microphone_ && started_ && !recording_ && !finishing_) refreshMicrophoneInputs(true);
      });
    });
  }
  refreshMicrophoneInputs(false);
}

void CameraController::selectMicrophoneInput(const std::string& id) {
  if (!microphone_ || recording_ || finishing_) return;
  const auto input = std::find_if(microphoneInputs_.begin(), microphoneInputs_.end(), [&](const MicInput& item) { return item.id == id; });
  if (input == microphoneInputs_.end()) return;
  settings_.setValue(kMicInputKey, input->builtIn ? "device" : "external");
  settings_.saveIfNeeded();
  refreshMicrophoneInputs(true);
}

void CameraController::refreshMicrophoneInputs(bool reattach) {
  if (!microphone_ || !mic_) return;
  const bool external = settings_.getValue(kMicInputKey, "device") == "external";
  microphoneInputs_ = mic_->inputs();
  const MicInput* pick = nullptr;
  for (const auto& input : microphoneInputs_)
    if (input.builtIn != external) { pick = &input; break; }
  if (pick == nullptr && !microphoneInputs_.empty()) pick = &microphoneInputs_.front();
  microphoneInputID_ = pick != nullptr ? pick->id : std::string();
  if (pick != nullptr) mic_->open(utf8(pick->id), reattach);
  else mic_->close();
  if (changed) changed();
}

void CameraController::releaseMicrophoneInputs() {
  microphoneInputs_.clear();
  microphoneInputID_.clear();
}

// MARK: quadros

bool CameraController::stalled() const {
  return started_ && access_ == Access::granted && !finishing_ && lastFrame_ > 0 && cam::hostSeconds() - lastFrame_ > 2.5;
}

void CameraController::reopen() {
  lastFrame_ = cam::hostSeconds();
  useDevice(cameraIndex_, quality_);
}

sk_sp<SkImage> CameraController::latestFrame(bool* mirrored) {
  std::lock_guard<std::mutex> lock(previewMutex_);
  if (mirrored != nullptr) *mirrored = previewMirrored_;
  return preview_;
}

void CameraController::setOverlays(std::vector<Overlay> next) {
  const double now = cam::hostSeconds();
  std::lock_guard<std::mutex> lock(overlayMutex_);
  if (next.empty()) {
    overlays_.clear();
    return;
  }
  overlays_.emplace_back(now, std::move(next));
  // Meio segundo de histórico: o quadro da câmera chega atrasado e recebe o teclado do instante em que foi filmado.
  while (overlays_.size() > 1 && overlays_[1].first <= now - 0.5) overlays_.pop_front();
}

std::vector<CameraController::Overlay> CameraController::overlaysAt(double time) {
  std::lock_guard<std::mutex> lock(overlayMutex_);
  if (overlays_.empty()) return {};
  const std::vector<Overlay>* found = &overlays_.front().second;
  for (const auto& entry : overlays_)
    if (entry.first <= time) found = &entry.second;
  return *found;
}

void CameraController::drawCamera(SkCanvas& c, const sk_sp<SkImage>& image, bool mirrored, const CameraFilter& filter, const SkRect& area) {
  SkPaint black;
  black.setColor(SK_ColorBLACK);
  c.drawRect(area, black);
  if (!image || image->width() <= 0 || image->height() <= 0) return;
  // Preenche a área (como a prévia do Mac) e corta o que sobra.
  const float width = static_cast<float>(image->width()), height = static_cast<float>(image->height());
  const float scale = std::max(area.width() / width, area.height() / height);
  const SkRect dest = SkRect::MakeXYWH(area.centerX() - width * scale / 2, area.centerY() - height * scale / 2, width * scale, height * scale);
  c.save();
  c.clipRect(area);
  if (mirrored) {
    c.translate(area.centerX(), 0);
    c.scale(-1, 1);
    c.translate(-area.centerX(), 0);
  }
  SkPaint paint;
  if (filter.name != "Normal") paint.setColorFilter(SkColorFilters::Matrix(filter.matrix().data()));
  c.drawImageRect(image, dest, SkSamplingOptions(SkFilterMode::kLinear), &paint);
  c.restore();
  if (filter.tint) {
    const auto& tint = *filter.tint;
    SkPaint over;
    over.setColor4f({static_cast<float>(tint[0] / 255), static_cast<float>(tint[1] / 255), static_cast<float>(tint[2] / 255),
                     static_cast<float>(tint[3])});
    c.drawRect(area, over);
  }
}

void CameraController::deliver(const cam::Frame& frame) {
  lastFrame_ = cam::hostSeconds();
  const SkImageInfo info = SkImageInfo::Make(frame.width, frame.height, kBGRA_8888_SkColorType, kOpaque_SkAlphaType, SkColorSpace::MakeSRGB());
  const SkPixmap pixmap(info, frame.pixels, static_cast<std::size_t>(frame.stride));
  // Prévia: uma cópia do quadro (no 4K, pela metade: a tela não precisa de mais).
  sk_sp<SkImage> copy;
  if (frame.width > 2560) {
    SkBitmap half;
    if (half.tryAllocPixels(info.makeWH(frame.width / 2, frame.height / 2)) &&
        pixmap.scalePixels(half.pixmap(), SkSamplingOptions(SkFilterMode::kLinear))) {
      half.setImmutable();
      copy = half.asImage();
    }
  } else {
    copy = SkImages::RasterFromPixmapCopy(pixmap);
  }
  {
    std::lock_guard<std::mutex> lock(previewMutex_);
    preview_ = copy;
    previewMirrored_ = frame.mirrored;
  }

  std::lock_guard<std::mutex> lock(recordMutex_);
  if (!writer_) return;
  if (!videoStart_) {
    videoStart_ = frame.time;
    // O microfone começa junto com o vídeo.
    if (mic_) mic_->setStart(frame.time);
  }
  const double seconds = frame.time - *videoStart_;
  if (seconds <= lastSeconds_) return;
  std::uint8_t* pixels = nullptr;
  std::ptrdiff_t stride = 0;
  if (!writer_->begin(&pixels, &stride)) return;
  const SkImageInfo target = SkImageInfo::Make(renderWidth_, renderHeight_, kBGRA_8888_SkColorType, kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  const SkRect area = SkRect::MakeWH(static_cast<float>(renderWidth_), static_cast<float>(renderHeight_));
  // Sem cópia: o quadro da câmera vale até o fim desta chamada.
  const auto image = SkImages::RasterFromPixmap(pixmap, nullptr, nullptr);
  const auto overlays = overlaysAt(frame.time);
  const auto& filter = *activeFilter_.load();
  // No celular o quadro é montado em faixas, vários núcleos ao mesmo tempo.
  cam::parallelRows(renderHeight_, [&](int first, int last) {
    const auto surface = SkSurfaces::WrapPixels(target.makeWH(renderWidth_, last - first), pixels + first * stride, static_cast<std::size_t>(stride));
    if (!surface) return;
    SkCanvas& c = *surface->getCanvas();
    c.translate(0, -static_cast<float>(first));
    drawCamera(c, image, frame.mirrored, filter, area);
    // Por cima, o teclado e o display de quando o quadro foi filmado.
    const float k = static_cast<float>(renderWidth_) / std::max(1.0f, stage_.width());
    for (const auto& overlay : overlays) {
      if (!overlay.image) continue;
      const SkRect placed = SkRect::MakeXYWH(overlay.frame.left() * k, overlay.frame.top() * k, overlay.frame.width() * k, overlay.frame.height() * k);
      c.drawImageRect(overlay.image, placed, SkSamplingOptions(SkFilterMode::kLinear));
    }
  });
  if (writer_->commit(seconds)) {
    lastSeconds_ = seconds;
    ++frames_;
  }
}

// MARK: gravação

bool CameraController::startRecording(SkSize stage, const std::function<bool(const juce::File&)>& startAudio) {
  if (recording_ || finishing_ || access_ != Access::granted || stage.width() <= 0 || stage.height() <= 0) return false;
  const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("BronzeCam-" + juce::Uuid().toDashedString());
  if (!folder.createDirectory()) return false;
  // Vídeo do formato da tela, com o lado maior na qualidade escolhida.
  const float scale = longSide() / std::max(stage.width(), stage.height());
  const int width = static_cast<int>(stage.width() * scale / 2) * 2, height = static_cast<int>(stage.height() * scale / 2) * 2;
#if JUCE_MAC
  const auto videoFile = folder.getChildFile("video.mov");
#else
  const auto videoFile = folder.getChildFile("video.mp4");
#endif
  auto writer = cam::VideoWriter::create(videoFile, width, height, bitRateOf(quality_));
  if (!writer) {
    folder.deleteRecursively();
    return false;
  }
  // Microfone ligado: vai para um arquivo mono à parte (mesmo relógio da câmera).
  const bool withMic = microphone_ && mic_ && mic_->isOpen() && mic_->begin(folder.getChildFile("mic.wav"));
  audioStartHost_ = cam::hostSeconds();
  if (!startAudio(folder.getChildFile("audio.wav"))) {
    if (withMic) mic_->finish();
    writer.reset();
    folder.deleteRecursively();
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(recordMutex_);
    writer_ = std::move(writer);
    videoStart_.reset();
    lastSeconds_ = -1;
    frames_ = 0;
    renderWidth_ = width;
    renderHeight_ = height;
    stage_ = stage;
    folder_ = folder;
  }
  recording_ = true;
  recordStart_ = juce::Time::getMillisecondCounterHiRes();
  if (changed) changed();
  return true;
}

void CameraController::stopRecording(const std::function<void()>& stopAudio, std::function<void(std::optional<juce::File>)> done) {
  if (!recording_) return;
  stopAudio();
  recording_ = false;
  recordStart_.reset();
  finishing_ = true;
  std::unique_ptr<cam::VideoWriter> writer;
  std::optional<double> start;
  double last = 0;
  int frames = 0;
  juce::File folder;
  {
    std::lock_guard<std::mutex> lock(recordMutex_);
    writer = std::move(writer_);
    start = videoStart_;
    last = lastSeconds_;
    frames = frames_;
    folder = folder_;
    videoStart_.reset();
  }
  const auto micStart = mic_ ? mic_->finish() : std::nullopt;
  setOverlays({});
  const double audioStart = audioStartHost_;
  if (changed) changed();
  if (finisher_.joinable()) finisher_.join();
  finisher_ = std::thread([this, video = std::move(writer), start, last, frames, folder, micStart, audioStart, finished = std::move(done)]() mutable {
    std::optional<juce::File> result;
#if JUCE_MAC
    const auto videoFile = folder.getChildFile("video.mov");
#else
    const auto videoFile = folder.getChildFile("video.mp4");
#endif
    if (video && start && frames > 0 && video->finish()) {
      video.reset();
      // Quanto o vídeo começou depois do áudio; o microfone entra no ponto em que começou.
      const double offset = *start - audioStart;
      const double micOffset = micStart ? std::max(0.0, *micStart - *start) : 0.0;
      VideoAudioMix mix(folder.getChildFile("audio.wav"), std::isfinite(offset) ? offset : 0.0,
                        micStart ? folder.getChildFile("mic.wav") : juce::File(), micOffset, last + 1.0 / 30.0);
      const auto output = folder.getChildFile("Bronze Keys " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S") + ".mp4");
      if (cam::mux(videoFile, [&mix](float* interleaved, int count) { return mix.read(interleaved, count); }, output)) result = output;
    }
    video.reset();
    if (!result) folder.deleteRecursively();
    runOnMain([this, result, finished] {
      finishing_ = false;
      if (changed) changed();
      if (finished) finished(result);
    });
  });
}

}  // namespace bk
