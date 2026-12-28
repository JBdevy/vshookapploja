#include "platform/WaveOut_win.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace bk {

namespace {

constexpr const char* kTypeName = "WaveOut";
// Fila mínima: o WaveOut do Windows 10/11 passa pelo misturador do sistema, que trabalha em blocos de 10 ms.
constexpr double kQueueSeconds = 0.04;

juce::String waveError(MMRESULT result) {
  WCHAR message[MAXERRORLENGTH]{};
  if (waveOutGetErrorTextW(result, message, MAXERRORLENGTH) == MMSYSERR_NOERROR) return juce::String(message);
  return "WaveOut: erro " + juce::String(static_cast<int>(result));
}

class WaveOutDevice final : public juce::AudioIODevice, private juce::Thread {
public:
  WaveOutDevice(const juce::String& name, UINT device, int channels)
      : juce::AudioIODevice(name, kTypeName), juce::Thread("Bronze WaveOut"), device_(device), channels_(channels) {}
  ~WaveOutDevice() override { close(); }

  juce::StringArray getOutputChannelNames() override {
    juce::StringArray names;
    for (int channel = 0; channel < channels_; ++channel) names.add("Output " + juce::String(channel + 1));
    return names;
  }
  juce::StringArray getInputChannelNames() override { return {}; }
  juce::Array<double> getAvailableSampleRates() override { return {44100.0, 48000.0}; }
  juce::Array<int> getAvailableBufferSizes() override { return {64, 128, 256, 512, 1024}; }
  int getDefaultBufferSize() override { return 512; }

  juce::String open(const juce::BigInteger&, const juce::BigInteger& outputs, double sampleRate, int bufferSize) override {
    close();
    lastError_.clear();
    rate_ = sampleRate > 0 ? sampleRate : 48000.0;
    frames_ = std::clamp(bufferSize, 64, 1024);
    active_.clear();
    active_.setRange(0, channels_, true);
    active_ &= outputs;
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event_ == nullptr) return lastError_ = "WaveOut: sem recursos do sistema";
    // Primeiro em float (sem perda); placa que não aceita recebe 16 bits.
    auto result = openWave(true);
    if (result != MMSYSERR_NOERROR) result = openWave(false);
    if (result != MMSYSERR_NOERROR) {
      wave_ = nullptr;
      closeEvent();
      return lastError_ = waveError(result);
    }
    const int queue = std::max(4, static_cast<int>(std::ceil(kQueueSeconds * rate_ / frames_)));
    const auto bytes = static_cast<std::size_t>(frames_ * channels_) * static_cast<std::size_t>(float_ ? 4 : 2);
    planar_.assign(static_cast<std::size_t>(frames_ * channels_), 0.0f);
    blocks_.assign(static_cast<std::size_t>(queue), {});
    headers_.assign(static_cast<std::size_t>(queue), WAVEHDR{});
    for (std::size_t index = 0; index < headers_.size(); ++index) {
      blocks_[index].assign(bytes, 0);
      headers_[index].lpData = blocks_[index].data();
      headers_[index].dwBufferLength = static_cast<DWORD>(bytes);
      result = waveOutPrepareHeader(wave_, &headers_[index], sizeof(WAVEHDR));
      if (result != MMSYSERR_NOERROR) {
        close();
        return lastError_ = waveError(result);
      }
      headers_[index].dwFlags |= WHDR_DONE;  // livre para o primeiro bloco
    }
    open_ = true;
    if (!startRealtimeThread(juce::Thread::RealtimeOptions{}.withPriority(8))) startThread(juce::Thread::Priority::highest);
    return {};
  }

  void close() override {
    stop();
    signalThreadShouldExit();
    if (event_ != nullptr) SetEvent(event_);
    stopThread(3000);
    if (wave_ != nullptr) {
      waveOutReset(wave_);
      for (auto& header : headers_)
        if ((header.dwFlags & WHDR_PREPARED) != 0) waveOutUnprepareHeader(wave_, &header, sizeof(WAVEHDR));
      waveOutClose(wave_);
      wave_ = nullptr;
    }
    headers_.clear();
    blocks_.clear();
    closeEvent();
    open_ = false;
  }

  bool isOpen() override { return open_; }

  void start(juce::AudioIODeviceCallback* callback) override {
    if (!open_ || callback == nullptr || callback == callback_) return;
    stop();
    callback->audioDeviceAboutToStart(this);
    const juce::ScopedLock lock(callbackLock_);
    callback_ = callback;
  }

  void stop() override {
    juce::AudioIODeviceCallback* previous = nullptr;
    {
      const juce::ScopedLock lock(callbackLock_);
      std::swap(previous, callback_);
    }
    if (previous != nullptr) previous->audioDeviceStopped();
  }

  bool isPlaying() override { return callback_ != nullptr; }
  juce::String getLastError() override { return lastError_; }
  int getCurrentBufferSizeSamples() override { return frames_; }
  double getCurrentSampleRate() override { return rate_; }
  int getCurrentBitDepth() override { return float_ ? 32 : 16; }
  juce::BigInteger getActiveOutputChannels() const override { return active_; }
  juce::BigInteger getActiveInputChannels() const override { return {}; }
  int getOutputLatencyInSamples() override { return frames_ * static_cast<int>(headers_.size()); }
  int getInputLatencyInSamples() override { return 0; }

private:
  MMRESULT openWave(bool floating) {
    WAVEFORMATEX format{};
    format.wFormatTag = static_cast<WORD>(floating ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM);
    format.nChannels = static_cast<WORD>(channels_);
    format.nSamplesPerSec = static_cast<DWORD>(rate_);
    format.wBitsPerSample = static_cast<WORD>(floating ? 32 : 16);
    format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    float_ = floating;
    return waveOutOpen(&wave_, device_, &format, reinterpret_cast<DWORD_PTR>(event_), 0, CALLBACK_EVENT);
  }

  void closeEvent() {
    if (event_ != nullptr) CloseHandle(event_);
    event_ = nullptr;
  }

  void renderBlock(char* destination) {
    std::fill(planar_.begin(), planar_.end(), 0.0f);
    float* all[2] = {planar_.data(), planar_.data() + (channels_ > 1 ? frames_ : 0)};
    float* outputs[2]{};
    int count = 0;
    for (int channel = 0; channel < channels_; ++channel)
      if (active_[channel]) outputs[count++] = all[channel];
    {
      const juce::ScopedLock lock(callbackLock_);
      if (callback_ != nullptr) callback_->audioDeviceIOCallbackWithContext(nullptr, 0, outputs, count, frames_, {});
    }
    for (int channel = 0; channel < channels_; ++channel) {
      const float* source = all[channel];
      if (float_) {
        auto* target = reinterpret_cast<float*>(destination) + channel;
        for (int frame = 0; frame < frames_; ++frame) target[frame * channels_] = source[frame];
      } else {
        auto* target = reinterpret_cast<std::int16_t*>(destination) + channel;
        for (int frame = 0; frame < frames_; ++frame)
          target[frame * channels_] = static_cast<std::int16_t>(std::lrint(std::clamp(source[frame], -1.0f, 1.0f) * 32767.0f));
      }
    }
  }

  void run() override {
    const juce::ScopedNoDenormals noDenormals;
    std::size_t next = 0;
    while (!threadShouldExit()) {
      auto& header = headers_[next];
      if ((static_cast<const volatile WAVEHDR&>(header).dwFlags & WHDR_DONE) == 0) {
        WaitForSingleObject(event_, 100);
        continue;
      }
      renderBlock(header.lpData);
      header.dwFlags &= ~static_cast<DWORD>(WHDR_DONE);
      if (waveOutWrite(wave_, &header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
        // Aparelho desligado: segue tentando sem prender o processador, até outro ser escolhido.
        header.dwFlags |= WHDR_DONE;
        wait(100);
        continue;
      }
      next = (next + 1) % headers_.size();
    }
  }

  const UINT device_;
  const int channels_;
  HWAVEOUT wave_ = nullptr;
  HANDLE event_ = nullptr;
  bool float_ = true, open_ = false;
  double rate_ = 48000;
  int frames_ = 512;
  std::vector<float> planar_;
  std::vector<std::vector<char>> blocks_;
  std::vector<WAVEHDR> headers_;
  juce::BigInteger active_;
  juce::CriticalSection callbackLock_;
  juce::AudioIODeviceCallback* callback_ = nullptr;
  juce::String lastError_;
};

class WaveOutType final : public juce::AudioIODeviceType {
public:
  WaveOutType() : juce::AudioIODeviceType(kTypeName) {}

  void scanForDevices() override {
    names_.clear();
    channels_.clear();
    const UINT count = waveOutGetNumDevs();
    for (UINT index = 0; index < count; ++index) {
      WAVEOUTCAPSW caps{};
      const bool known = waveOutGetDevCapsW(index, &caps, sizeof caps) == MMSYSERR_NOERROR;
      // O índice da lista é o número do aparelho no Windows: nenhum pode ser pulado.
      names_.add(known ? juce::String(caps.szPname) : "WaveOut " + juce::String(static_cast<int>(index) + 1));
      channels_.push_back(known && caps.wChannels == 1 ? 1 : 2);
    }
    names_.appendNumbersToDuplicates(false, true);
  }

  juce::StringArray getDeviceNames(bool input) const override { return input ? juce::StringArray{} : names_; }

  int getDefaultDeviceIndex(bool input) const override {
    if (input || names_.isEmpty()) return -1;
    constexpr UINT kPreferredGet = 0x2000 + 21;  // DRVM_MAPPER_PREFERRED_GET
    DWORD preferred = 0, flags = 0;
    if (waveOutMessage(reinterpret_cast<HWAVEOUT>(static_cast<UINT_PTR>(WAVE_MAPPER)), kPreferredGet, reinterpret_cast<DWORD_PTR>(&preferred),
                       reinterpret_cast<DWORD_PTR>(&flags)) == MMSYSERR_NOERROR &&
        preferred < static_cast<DWORD>(names_.size()))
      return static_cast<int>(preferred);
    return 0;
  }

  int getIndexOfDevice(juce::AudioIODevice* device, bool input) const override {
    return device == nullptr || input ? -1 : names_.indexOf(device->getName());
  }

  bool hasSeparateInputsAndOutputs() const override { return true; }

  juce::AudioIODevice* createDevice(const juce::String& output, const juce::String&) override {
    const int index = names_.indexOf(output);
    if (index < 0) return nullptr;
    return new WaveOutDevice(output, static_cast<UINT>(index), channels_[static_cast<std::size_t>(index)]);
  }

private:
  juce::StringArray names_;
  std::vector<int> channels_;
};

}  // namespace

std::unique_ptr<juce::AudioIODeviceType> createWaveOutDeviceType() { return std::make_unique<WaveOutType>(); }

}  // namespace bk
