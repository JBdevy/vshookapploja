#pragma once

// Trabalhos de rede da biblioteca, cada um na sua thread: o download de um SF2 (com progresso) e o
// pedido de desbloqueio. A tela não espera: o AppModel confere o estado no tick (30 Hz).

#include <juce_core/juce_core.h>

#include "model/AudioDecode.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace bk {

class CatalogDownloadJob final : public juce::Thread {
public:
  enum State { running, finished, failed, cancelled };

  CatalogDownloadJob(std::string soundID, juce::URL url, juce::File target)
      : juce::Thread("Bronze Keys download"), soundID_(std::move(soundID)), url_(std::move(url)), target_(std::move(target)) {}
  ~CatalogDownloadJob() override { stopThread(15000); }

  const std::string& soundID() const { return soundID_; }
  const juce::File& target() const { return target_; }
  State state() const { return state_.load(); }
  std::int64_t received() const { return received_.load(); }
  std::int64_t expected() const { return expected_.load(); }
  std::string error() const { std::lock_guard<std::mutex> lock(mutex_); return error_; }

  void run() override {
    int status = 0;
    juce::StringPairArray headers;
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                       .withConnectionTimeoutMs(25000)
                       .withStatusCode(&status)
                       .withResponseHeaders(&headers);
    std::unique_ptr<juce::InputStream> stream = url_.createInputStream(options);
    if (threadShouldExit()) return finish(cancelled, {});
    if (stream == nullptr) return finish(failed, "Sem conexão com o servidor do timbre. Confira a internet e tente de novo.");
    if (status != 200) return finish(failed, "O servidor do arquivo respondeu HTTP " + std::to_string(status) + ". Tente baixar novamente.");
    const auto total = stream->getTotalLength();
    expected_ = total > 0 ? total : 0;
    target_.getParentDirectory().createDirectory();
    target_.deleteFile();
    {
      juce::FileOutputStream output(target_);
      if (!output.openedOk()) return finish(failed, "Não foi possível gravar o timbre no disco.");
      juce::HeapBlock<char> buffer(1 << 20);
      while (!threadShouldExit()) {
        const int read = stream->read(buffer.get(), 1 << 20);
        if (read <= 0) break;
        if (!output.write(buffer.get(), static_cast<std::size_t>(read))) {
          target_.deleteFile();
          return finish(failed, "Não foi possível gravar o timbre no disco (sem espaço?).");
        }
        received_ += read;
      }
      output.flush();
    }
    if (threadShouldExit()) { target_.deleteFile(); return finish(cancelled, {}); }
    const auto size = target_.getSize();
    const auto encoding = headers.getValue("Content-Encoding", "identity").toLowerCase();
    if (size <= 12) { target_.deleteFile(); return finish(failed, "O arquivo recebido está vazio ou incompleto."); }
    if ((encoding.isEmpty() || encoding == "identity") && total > 0 && total != size) {
      target_.deleteFile();
      return finish(failed, "O download do timbre veio incompleto.");
    }
    // RIFF ... sfbk, e o tamanho do RIFF cabe no arquivo.
    juce::FileInputStream input(target_);
    char header[12] = {};
    if (input.read(header, 12) != 12 || std::string(header, 4) != "RIFF" || std::string(header + 8, 4) != "sfbk") {
      target_.deleteFile();
      return finish(failed, "O arquivo recebido não é um timbre SF2 válido.");
    }
    const auto riff = static_cast<std::uint64_t>(static_cast<std::uint8_t>(header[4])) |
                      static_cast<std::uint64_t>(static_cast<std::uint8_t>(header[5])) << 8 |
                      static_cast<std::uint64_t>(static_cast<std::uint8_t>(header[6])) << 16 |
                      static_cast<std::uint64_t>(static_cast<std::uint8_t>(header[7])) << 24;
    if (riff + 8 > static_cast<std::uint64_t>(size)) {
      target_.deleteFile();
      return finish(failed, "O download do timbre veio incompleto.");
    }
    received_ = size;
    finish(finished, {});
  }

private:
  void finish(State state, std::string message) {
    { std::lock_guard<std::mutex> lock(mutex_); error_ = std::move(message); }
    state_ = state;
  }

  std::string soundID_;
  juce::URL url_;
  juce::File target_;
  std::atomic<State> state_{running};
  std::atomic<std::int64_t> received_{0}, expected_{0};
  mutable std::mutex mutex_;
  std::string error_;
};

/// POST JSON simples (desbloqueio da biblioteca).
class LibraryRequest final : public juce::Thread {
public:
  LibraryRequest(juce::URL url, juce::String body) : juce::Thread("Bronze Keys biblioteca"), url_(std::move(url)), body_(std::move(body)) {}
  ~LibraryRequest() override { stopThread(30000); }

  bool done() const { return done_.load(); }
  int status() const { return status_; }
  juce::var response() const { return response_; }

  void run() override {
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inPostData)
                       .withExtraHeaders("Content-Type: application/json\r\nAccept: application/json")
                       .withConnectionTimeoutMs(25000)
                       .withStatusCode(&status_);
    auto stream = url_.withPOSTData(body_).createInputStream(options);
    if (stream != nullptr) response_ = juce::JSON::parse(stream->readEntireStreamAsString());
    done_ = true;
  }

private:
  juce::URL url_;
  juce::String body_;
  std::atomic<bool> done_{false};
  int status_ = 0;
  juce::var response_;
};

/// Loop do R2 (23-Loops) baixado direto para UserMedia/<UUID>/<arquivo>.wav (fetchCatalogLoop do Mac):
/// confere HTTP 200 e o cabeçalho RIFF…WAVE. Falhou: a pasta é apagada.
class LoopDownloadJob final : public juce::Thread {
public:
  enum State { running, finished, failed };

  LoopDownloadJob(juce::URL url, juce::File target, std::string key, std::string name)
      : juce::Thread("Bronze Keys loop"), url_(std::move(url)), target_(std::move(target)), key_(std::move(key)), name_(std::move(name)) {}
  ~LoopDownloadJob() override { stopThread(15000); }

  State state() const { return state_.load(); }
  const std::string& key() const { return key_; }
  const std::string& name() const { return name_; }

  void run() override {
    int status = 0;
    auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress).withConnectionTimeoutMs(25000).withStatusCode(&status);
    std::unique_ptr<juce::InputStream> stream = url_.createInputStream(options);
    if (stream == nullptr || status != 200 || threadShouldExit()) return fail();
    if (!target_.getParentDirectory().createDirectory()) return fail();
    {
      juce::FileOutputStream output(target_);
      if (!output.openedOk()) return fail();
      juce::HeapBlock<char> buffer(1 << 18);
      while (!threadShouldExit()) {
        const int read = stream->read(buffer.get(), 1 << 18);
        if (read <= 0) break;
        if (!output.write(buffer.get(), static_cast<std::size_t>(read))) return fail();
      }
      output.flush();
    }
    if (threadShouldExit()) return fail();
    juce::FileInputStream input(target_);
    char header[12] = {};
    if (input.read(header, 12) != 12 || std::string(header, 4) != "RIFF" || std::string(header + 8, 4) != "WAVE") return fail();
    state_ = finished;
  }

private:
  void fail() {
    target_.getParentDirectory().deleteRecursively();
    state_ = failed;
  }

  juce::URL url_;
  juce::File target_;
  std::string key_, name_;
  std::atomic<State> state_{running};
};

/// Abre a música escolhida fora da tela (o audioQueue do Mac); o resultado volta pelo take().
class TrackLoader {
public:
  struct Result { int ticket = 0; std::unique_ptr<hook_keys::TrackDecoder> decoder; };

  TrackLoader() : pool_(juce::ThreadPoolOptions{}.withThreadName("Bronze track").withNumberOfThreads(1)) {}
  ~TrackLoader() { pool_.removeAllJobs(true, 4000); }

  void request(int ticket, const juce::File& file, double sampleRate) {
    pool_.addJob([this, ticket, file, sampleRate] {
      auto decoder = openTrackDecoder(file, sampleRate);
      std::scoped_lock lock(mutex_);
      done_.push_back({ticket, std::move(decoder)});
    });
  }

  std::vector<Result> take() {
    std::scoped_lock lock(mutex_);
    std::vector<Result> out;
    out.swap(done_);
    return out;
  }

private:
  juce::ThreadPool pool_;
  std::mutex mutex_;
  std::vector<Result> done_;
};

/// Copia as músicas escolhidas para UserMedia/<UUID>/<arquivo> (BronzeUserMediaStore.importFile).
class MediaImporter final : public juce::Thread {
public:
  struct Item { std::string key, name; };

  MediaImporter(juce::Array<juce::File> files, juce::File directory, std::function<bool(const std::string&)> validKey)
      : juce::Thread("Bronze Keys import"), files_(std::move(files)), directory_(std::move(directory)), validKey_(std::move(validKey)) {}
  ~MediaImporter() override { stopThread(30000); }

  bool done() const { return done_.load(); }
  const std::vector<Item>& imported() const { return imported_; }
  int failures() const { return failures_; }

  void run() override {
    for (const auto& file : files_) {
      if (threadShouldExit()) break;
      const std::string key = juce::Uuid().toDashedString().toUpperCase().toStdString() + "/" + file.getFileName().toStdString();
      const juce::File destination = validKey_(key) ? directory_.getChildFile(key) : juce::File();
      if (destination == juce::File() || !file.existsAsFile() || file.getSize() <= 0 || !destination.getParentDirectory().createDirectory() ||
          !file.copyFileTo(destination)) {
        if (destination != juce::File()) destination.getParentDirectory().deleteRecursively();
        ++failures_;
        continue;
      }
      imported_.push_back({key, file.getFileNameWithoutExtension().toStdString()});
    }
    done_ = true;
  }

private:
  juce::Array<juce::File> files_;
  juce::File directory_;
  std::function<bool(const std::string&)> validKey_;
  std::vector<Item> imported_;
  int failures_ = 0;
  std::atomic<bool> done_{false};
};

}  // namespace bk
