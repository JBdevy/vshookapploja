#pragma once

// Caminho rápido do MIDI do Bronze Drummer (BronzeDrummerRealtime do Mac): a nota toca o motor direto
// na thread do MIDI, sem esperar a tela. A tela recebe depois só o que acender e o estado do pedal.
// O retrato dos kits (mapas, teclas, ON/Solo) é montado na tela a cada mudança.

#include "hook_keys/NativeEngineRuntime.hpp"
#include "model/Drummer.h"

#include <map>
#include <mutex>
#include <vector>

namespace bk {

class DrummerRealtime {
public:
  /// Pedal do hihat: decide a tecla do próximo toque do hihat (módulo sem pedal = aberto).
  enum class Stage { closed, semiOpen, open };
  struct Piece {
    int channel = 0;
    drummer::Mapping map;
    bool hihat = false;
    /// Tecla de cada abertura do hihat; nas outras peças só a normal (WAV = 60, toca inteiro).
    std::map<drummer::Articulation, int> keys;
  };
  struct Module {
    bool receives = false;
    std::vector<Piece> pieces;
    std::vector<drummer::Mapping> pedal;
    std::vector<int> hihatChannels;
  };
  struct Hit {
    int module = 0, channel = 0, velocity = 0;
    drummer::Articulation articulation = drummer::Articulation::normal;
  };
  struct Result {
    std::vector<Hit> hits;
    std::map<int, Stage> stages;
    bool empty() const { return hits.empty() && stages.empty(); }
  };

  /// Valor do CC (já passado pela curva do slot): 85-127 fechado, 43-84 semi-open, 0-42 aberto.
  static Stage stage(int controlValue) { return controlValue >= 85 ? Stage::closed : controlValue >= 43 ? Stage::semiOpen : Stage::open; }

  void update(std::map<int, Module> modules) {
    std::scoped_lock lock(mutex_);
    modules_ = std::move(modules);
    for (auto it = stages_.begin(); it != stages_.end();) it = modules_.count(it->first) ? std::next(it) : stages_.erase(it);
  }

  /// Nota do controlador (velocity 0 = solta): pedal por nota e peças mapeadas. Thread do MIDI.
  void note(hook_keys::NativeEngineRuntime* runtime, int channel, int note, int velocity) {
    std::scoped_lock lock(mutex_);
    if (modules_.empty()) return;
    pedal(runtime, false, note, channel, velocity);
    if (velocity > 0) trigger(runtime, false, note, channel, velocity);
  }

  /// CC: pedal de expressão e peças mapeadas (toca quando o valor sai do zero, com o valor como velocity).
  void control(hook_keys::NativeEngineRuntime* runtime, int channel, int cc, int value) {
    std::scoped_lock lock(mutex_);
    if (modules_.empty()) return;
    const int key = channel * 128 + cc;
    const int previous = controlValues_.count(key) ? controlValues_[key] : 0;
    controlValues_[key] = value;
    pedal(runtime, true, cc, channel, value);
    if (value > 0 && previous == 0) trigger(runtime, true, cc, channel, value);
  }

  /// O que tocou desde a última vez (thread da tela).
  Result take() {
    std::scoped_lock lock(mutex_);
    Result out;
    std::swap(out, pending_);
    return out;
  }

private:
  void pedal(hook_keys::NativeEngineRuntime* runtime, bool cc, int number, int channel, int value) {
    for (auto& [module, info] : modules_) {
      const drummer::Mapping* map = nullptr;
      for (const auto& item : info.pedal) if (item.matches(cc, number, channel)) { map = &item; break; }
      if (map == nullptr) continue;
      // Inverter: nota apertada abre e solta fecha; no CC o valor (depois da curva) vira 127 − valor.
      const bool inverted = map->velocity.inverted.value_or(false);
      const int curved = value > 0 ? map->velocity.apply(value) : 0;
      const Stage next = !cc ? (((value > 0) != inverted) ? Stage::closed : Stage::open) : stage(inverted ? 127 - curved : curved);
      const Stage previous = stages_.count(module) ? stages_[module] : Stage::open;
      stages_[module] = next;
      if (pending_.hits.size() < 512) pending_.stages[module] = next;
      // Pedal fechando corta o hihat aberto (e o semiaberto) que ainda soa.
      if (next != previous && next != Stage::open)
        for (int index : info.hihatChannels) choke(runtime, module, index, next == Stage::semiOpen);
    }
  }

  void trigger(hook_keys::NativeEngineRuntime* runtime, bool cc, int number, int channel, int velocity) {
    for (auto& [module, info] : modules_) {
      if (!info.receives) continue;
      for (const auto& piece : info.pieces) {
        if (!piece.map.matches(cc, number, channel)) continue;
        const int level = std::clamp(piece.map.velocity.apply(velocity), 1, 127);
        auto articulation = drummer::Articulation::normal;
        if (piece.hihat) {
          // Sem pedal mapeado o hihat toca fechado.
          auto byPedal = drummer::Articulation::hihatClosed;
          if (!info.pedal.empty()) {
            switch (stages_.count(module) ? stages_[module] : Stage::open) {
              case Stage::closed: byPedal = drummer::Articulation::hihatClosed; break;
              case Stage::semiOpen: byPedal = drummer::Articulation::hihatSemiOpen; break;
              case Stage::open: byPedal = drummer::Articulation::hihatOpen; break;
            }
          }
          articulation = piece.map.articulation.value_or(byPedal);
          // Hihat fechado corta o aberto e o semiaberto; o semiaberto corta o aberto.
          if (articulation == drummer::Articulation::hihatClosed) choke(runtime, module, piece.channel, false);
          else if (articulation == drummer::Articulation::hihatSemiOpen) choke(runtime, module, piece.channel, true);
        }
        if (pending_.hits.size() < 512) pending_.hits.push_back({module, piece.channel, level, articulation});
        // Sem peça carregada no canal: só acende na tela.
        auto key = piece.keys.find(articulation);
        if (key == piece.keys.end() || runtime == nullptr) continue;
        (void)runtime->triggerDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(piece.channel), static_cast<std::uint8_t>(key->second),
                                      static_cast<std::uint8_t>(level));
      }
    }
  }

  static void choke(hook_keys::NativeEngineRuntime* runtime, int module, int channel, bool keepSemiOpen) {
    if (runtime == nullptr) return;
    (void)runtime->chokeDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(channel), drummer::kHihatOpenKey);
    if (!keepSemiOpen) (void)runtime->chokeDrummer(static_cast<std::size_t>(module), static_cast<std::size_t>(channel), drummer::kHihatSemiOpenKey);
  }

  std::mutex mutex_;
  std::map<int, Module> modules_;
  std::map<int, Stage> stages_;
  std::map<int, int> controlValues_;
  Result pending_;
};

}  // namespace bk
