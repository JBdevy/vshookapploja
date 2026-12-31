// REC: grava o WAV L/R do motor em UserMedia e guarda na playlist My Record (MARK: Rec do
// BronzeNativeAppModel.swift); Exportar em WAV ou MP3 · 320 kbps (encodeMP3FromWav do Mac, com o LAME).

#include "model/AppModel.h"

#include <hook_keys/NativeEngineRuntime.hpp>
#include <lame.h>

#include <algorithm>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

namespace bk {

namespace {

constexpr int kAllRecordSources = 31;

juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str()); }

/// encodeMP3FromWav do Mac: 320 kbps CBR, joint stereo, qualidade 0, tag LAME no começo (gapless).
bool encodeMP3(const juce::File& source, const juce::File& destination) {
  juce::WavAudioFormat wav;
  std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(source.createInputStream().release(), true));
  if (!reader) return false;
  const int channels = static_cast<int>(reader->numChannels);
  if (channels < 1 || channels > 2 || reader->lengthInSamples <= 0) return false;
  const int inputRate = static_cast<int>(std::lround(reader->sampleRate));
  const int outputRate = inputRate == 32000 || inputRate == 44100 ? inputRate : 48000;
  lame_t encoder = lame_init();
  if (encoder == nullptr) return false;
  lame_set_in_samplerate(encoder, inputRate);
  lame_set_out_samplerate(encoder, outputRate);
  lame_set_num_channels(encoder, channels);
  lame_set_VBR(encoder, vbr_off);
  lame_set_brate(encoder, 320);
  lame_set_quality(encoder, 0);
  lame_set_mode(encoder, channels == 1 ? MONO : JOINT_STEREO);
  lame_set_bWriteVbrTag(encoder, 1);
  lame_set_write_id3tag_automatic(encoder, 0);
  bool ok = lame_init_params(encoder) >= 0 && lame_get_brate(encoder) == 320;
  std::unique_ptr<juce::FileOutputStream> output;
  if (ok) {
    destination.deleteFile();
    output = destination.createOutputStream();
    ok = output != nullptr && output->openedOk();
  }
  constexpr int kBlock = 4096;
  juce::AudioBuffer<float> buffer(channels, kBlock);
  std::vector<unsigned char> encoded(static_cast<std::size_t>(1.25 * kBlock + 7200));
  juce::int64 position = 0;
  while (ok && position < reader->lengthInSamples) {
    const int count = static_cast<int>(std::min<juce::int64>(kBlock, reader->lengthInSamples - position));
    if (!reader->read(&buffer, 0, count, position, true, channels > 1)) { ok = false; break; }
    position += count;
    const int bytes = lame_encode_buffer_ieee_float(encoder, buffer.getReadPointer(0), buffer.getReadPointer(channels > 1 ? 1 : 0), count,
                                                    encoded.data(), static_cast<int>(encoded.size()));
    if (bytes < 0 || !output->write(encoded.data(), static_cast<std::size_t>(bytes))) ok = false;
  }
  if (ok) {
    const int bytes = lame_encode_flush(encoder, encoded.data(), static_cast<int>(encoded.size()));
    ok = bytes >= 0 && output->write(encoded.data(), static_cast<std::size_t>(bytes));
  }
  if (ok) {
    // Tag LAME no começo: os players tiram o atraso do codificador.
    const auto bytes = lame_get_lametag_frame(encoder, encoded.data(), encoded.size());
    ok = bytes > 0 && bytes <= encoded.size() && output->setPosition(0) && output->write(encoded.data(), bytes);
  }
  if (output) {
    output->flush();
    if (output->getStatus().failed()) ok = false;
    output.reset();
  }
  lame_close(encoder);
  if (!ok) destination.deleteFile();
  return ok;
}

}  // namespace

// MARK: fontes da Config Rec

const std::array<AppModel::RecordSource, 5>& AppModel::recordSourceList() {
  static const std::array<RecordSource, 5> list{{
      {1, "Playlist", "M\xC3\xBAsica tocando na playlist"},
      {2, "Pads", "Pads de ambiente"},
      {4, "Efects", "Pads de efeito (FX)"},
      {8, "Click", "Metr\xC3\xB4nomo"},
      {16, "M\xC3\xB3" "dulos", "Teclados: m\xC3\xB3" "dulos, Organ e Synth"},
  }};
  return list;
}

int AppModel::recordSources() const {
  const auto value = session_.getProperty("workspace", juce::var()).getProperty("recordSources", juce::var());
  const int sources = value.isInt() || value.isInt64() || value.isDouble() ? static_cast<int>(value) : kAllRecordSources;
  return sources >= 1 && sources <= kAllRecordSources ? sources : kAllRecordSources;
}

void AppModel::setRecordSource(int bit, bool enabled) {
  const int next = enabled ? (recordSources() | bit) : (recordSources() & ~bit);
  if (next == 0 || recording_) return;
  // Todas ligadas = o padrão (o Mac não guarda).
  if (next == kAllRecordSources) workspace().removeProperty("recordSources");
  else workspace().setProperty("recordSources", next);
  scheduleSave();
  notify();
}

std::string AppModel::recordSourceNames() const {
  juce::StringArray names;
  for (const auto& source : recordSourceList())
    if (recordSources() & source.bit) names.add(utf8(source.name));
  return names.joinIntoString(", ").toStdString();
}

std::string AppModel::nextRecordingName() const {
  int used = 0;
  if (const auto records = playlist(myRecordPlaylistID))
    for (const auto& track : records->tracks) {
      const auto parts = juce::StringArray::fromTokens(utf8(track.name).toLowerCase().removeCharacters(" "), "-", "");
      if (parts.size() == 2 && parts[0] == "rec" && parts[1].containsOnly("0123456789") && parts[1].isNotEmpty())
        used = std::max(used, parts[1].getIntValue());
    }
  char name[32];
  std::snprintf(name, sizeof name, "Rec - %03d", used + 1);
  return name;
}

// MARK: gravar

void AppModel::toggleRecordingFromMIDI() {
  // REC mapeado no MIDI: arma e para direto, sem a confirmação da tela. Com o CAM aberto, é o vídeo.
  if (cameraRecordToggle && !recording_) { cameraRecordToggle(); return; }
  if (recording_) { stopRecording(); return; }
  if (!recordingAvailable() || recordingToName_ || !persistenceAvailable_) return;
  startRecording();
}

void AppModel::startRecording() {
  if (!recordingAvailable() || recording_ || recordingToName_ || !persistenceAvailable_) return;
  auto* runtime = engine_.runtime();
  const std::string key = juce::Uuid().toDashedString().toUpperCase().toStdString() + "/Recording.wav";
  const auto file = userMediaDirectory().getChildFile(utf8(key));
  if (runtime == nullptr || !file.getParentDirectory().createDirectory() ||
      !runtime->startRecording(file.getFullPathName().toRawUTF8(), static_cast<std::uint32_t>(recordSources()))) {
    file.getParentDirectory().deleteRecursively();
    controlError = "N\xC3\xA3o foi poss\xC3\xADvel iniciar a grava\xC3\xA7\xC3\xA3o. Confira se o \xC3\xA1udio est\xC3\xA1 ativo.";
    notify();
    return;
  }
  recordingKey_ = key;
  recording_ = true;
  notify();
}

bool AppModel::startCameraAudio(const juce::File& file) {
  if (!recordingAvailable() || recording_) return false;
  auto* runtime = engine_.runtime();
  return runtime != nullptr && runtime->startRecording(file.getFullPathName().toRawUTF8(), static_cast<std::uint32_t>(recordSources()));
}

void AppModel::stopCameraAudio() {
  if (auto* runtime = engine_.runtime()) (void)runtime->stopRecording();
}

bool AppModel::cameraAudioRunning() const {
  auto* runtime = engine_.runtime();
  return runtime != nullptr && runtime->recording();
}

void AppModel::stopRecording() {
  if (!recording_) return;
  auto* runtime = engine_.runtime();
  finishRecording(runtime != nullptr ? std::optional<double>(runtime->stopRecording()) : std::nullopt);
}

void AppModel::finishRecording(std::optional<double> seconds) {
  recording_ = false;
  if (recordingKey_.empty()) { notify(); return; }
  const auto key = recordingKey_;
  recordingKey_.clear();
  const auto file = userMediaDirectory().getChildFile(utf8(key));
  if (seconds.value_or(0) < 0 || file.getSize() <= 44) {
    file.getParentDirectory().deleteRecursively();
    controlError = "A grava\xC3\xA7\xC3\xA3o falhou e n\xC3\xA3o foi salva.";
    notify();
    return;
  }
  recordingToName_ = key;
  notify();
}

void AppModel::pollRecording() {
  // O áudio pode reiniciar (troca de placa): a gravação termina sozinha e o arquivo fica fechado.
  if (!recording_) return;
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->recording()) finishRecording(std::nullopt);
}

void AppModel::saveRecording(const std::string& key, const std::string& name) {
  if (!recordingToName_ || *recordingToName_ != key) return;
  const auto fallback = nextRecordingName();
  // `key` pode ser a própria recordingToName_: guarda uma cópia antes de limpar.
  const auto saved = key;
  recordingToName_.reset();
  ensureMyRecord();
  auto* records = playlistObject(myRecordPlaylistID);
  if (records == nullptr) return;
  auto tracks = records->getProperty("tracks");
  if (!tracks.isArray()) {
    records->setProperty("tracks", juce::Array<juce::var>());
    tracks = records->getProperty("tracks");
  }
  tracks.getArray()->add(trackVar({juce::Uuid().toDashedString().toUpperCase().toStdString(),
                                   cleanName(utf8(name).substring(0, 80).toStdString(), fallback), saved}));
  saveNow();
  notify();
}

void AppModel::deleteRecording(const std::string& trackID) {
  const auto records = playlist(myRecordPlaylistID);
  if (!records || loadingLoop_ || importingMedia_) return;
  const auto track = std::find_if(records->tracks.begin(), records->tracks.end(), [&](const Track& item) { return item.id == trackID; });
  if (track == records->tracks.end()) return;
  const std::string key = track->key;
  removeTrack(trackID, myRecordPlaylistID);
  if (validMediaKey(key)) userMediaDirectory().getChildFile(utf8(key)).getParentDirectory().deleteRecursively();
  saveNow();
  notify();
}

// MARK: exportar

struct AppModel::RecordingExportWork {
  std::string origin;
  juce::File output;
  std::atomic<bool> done{false}, ok{false};
  std::thread worker;
  ~RecordingExportWork() { if (worker.joinable()) worker.join(); }
};

void AppModel::exportRecording(const std::string& trackID, bool mp3, const std::string& origin) {
  if (recordingExport_ || readyExport_) return;
  const auto records = playlist(myRecordPlaylistID);
  if (!records) return;
  const auto track = std::find_if(records->tracks.begin(), records->tracks.end(), [&](const Track& item) { return item.id == trackID; });
  if (track == records->tracks.end() || !validMediaKey(track->key)) return;
  const auto source = userMediaDirectory().getChildFile(utf8(track->key));
  if (!source.existsAsFile()) return;
  // O nome da gravação, sem os caracteres que o sistema de arquivos não aceita.
  juce::String safe = utf8(track->name);
  for (const auto character : juce::String("/\\:?%*|\"<>")) safe = safe.replaceCharacter(character, '-');
  const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("BronzeKeysExport").getChildFile(juce::Uuid().toDashedString());
  auto work = std::make_shared<RecordingExportWork>();
  work->origin = origin;
  work->output = folder.getChildFile(safe + (mp3 ? ".mp3" : ".wav"));
  recordingExport_ = work;
  RecordingExportWork* raw = work.get();
  work->worker = std::thread([raw, source, folder, mp3] {
    bool ok = folder.createDirectory().wasOk();
    if (ok) ok = mp3 ? encodeMP3(source, raw->output) : source.copyFileTo(raw->output);
    if (!ok) folder.deleteRecursively();
    raw->ok = ok;
    raw->done = true;
  });
  notify();
}

std::optional<std::string> AppModel::recordingExportBusy() const {
  return recordingExport_ ? std::optional<std::string>(recordingExport_->origin) : std::nullopt;
}

void AppModel::pollRecordingExport() {
  if (!recordingExport_ || !recordingExport_->done) return;
  auto work = recordingExport_;
  recordingExport_.reset();
  if (work->worker.joinable()) work->worker.join();
  if (work->ok) readyExport_ = ReadyExport{work->output, ReadyExport::Kind::recording};
  else controlError = "N\xC3\xA3o foi poss\xC3\xADvel exportar a grava\xC3\xA7\xC3\xA3o.";
  notify();
}

}  // namespace bk
