#pragma once

// Leitura de arquivos de áudio (efeitos dos Pads - Efects e, depois, as músicas): o mesmo papel do
// decodeEffectFile do Mac (ExtAudioFile): estéreo intercalado já na taxa do motor.

#include <juce_audio_formats/juce_audio_formats.h>

#include "hook_keys/TrackPlayer.hpp"

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace bk {

/// Decodifica o arquivo inteiro em estéreo intercalado na taxa `sampleRate` (mono vira os dois lados).
/// Falso para arquivo ilegível, vazio ou com mais de 20 minutos, como no Mac.
bool decodeAudioFile(const juce::File& file, double sampleRate, std::vector<float>& stereo);

/// Música da playlist lida aos poucos pelo motor (o ExtAudioFileTrackDecoder do Mac): estéreo intercalado
/// na taxa `sampleRate`, mono nos dois lados. Nada para arquivo ilegível ou vazio.
std::unique_ptr<hook_keys::TrackDecoder> openTrackDecoder(const juce::File& file, double sampleRate);

/// Fila de leitura em segundo plano (uma por vez, em ordem, como a audioQueue do Mac). O resultado
/// volta pelo take(), chamado na thread da tela.
class EffectDecoder {
public:
  struct Item { int sample = 0; juce::File file; };
  struct Result { int sample = 0; bool ok = false; std::vector<float> stereo; };
  struct Batch {
    int tag = 0;          // o que pediu (efeitos de fábrica, banco, importação)
    int generation = 0;   // motor para o qual foi lido
    double sampleRate = 48000;
    std::vector<Result> results;
  };

  EffectDecoder();
  ~EffectDecoder();
  void request(int tag, int generation, double sampleRate, std::vector<Item> items);
  std::vector<Batch> take();

private:
  juce::ThreadPool pool_;
  std::mutex mutex_;
  std::vector<Batch> done_;
};

}  // namespace bk
