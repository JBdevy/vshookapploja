#pragma once

// BronzeParameterCard (stackedLayout) do Mac: LED + nome em caixa alta (ou um botão no topo) e o
// encoder no meio; tocar no encoder abre o modal do knob. Usado no editor dos módulos e no Synth.

#include "ui/Overlay.h"
#include "ui/Param.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace bk {

struct ParameterCard {
  std::string id, title, text;
  double value = 0;
  Color tint;
  std::optional<ParamDef> definition;
  double step = 0.01;
  double origin = 0;
  std::function<void(double)> change;
  bool enabled = true;
  bool locked = false;    // valor fixo: o nome também fica apagado (use com enabled = false)
  bool plain = false;     // sem a placa de fundo (já está dentro de outra)
  bool expanded = false;  // nome maior e anel de até 260 (painel do Synth)
  /// Botão no topo no lugar do nome (o "Auto" do Glide do Synth): cinza desligado, roxo ligado.
  std::string topAction;
  std::optional<bool> topSelected;
  std::function<void()> action;
  /// Alvo do MIDI Learn (BronzeConfigLearn): segurar o knob parado abre o Learn. Vazio = sem Learn.
  std::string learn;
};

/// O modal do knob aberto por um cartão: a cada quadro o cartão com o mesmo id atualiza o valor e o texto dele.
struct CardFocus {
  std::weak_ptr<KnobFocus> focus;
  std::string id;
};

/// Quem abre o MIDI Learn de um alvo (o player registra na abertura).
void setLearnHandler(std::function<void(const std::string&)> handler);
/// Segurar um controle com alvo: abre o Learn dele (vazio se não houver alvo ou quem abra).
std::function<void()> learnHold(const std::string& target);

/// BronzeEncoderTile: vidro escuro, cantos de 14.
void encoderTile(SkCanvas& c, const SkRect& r);

void parameterCard(SkCanvas& c, Ui& ui, const SkRect& r, const ParameterCard& card, CardFocus& focus,
                   const std::function<void(std::shared_ptr<KnobFocus>)>& openKnob);
/// Só o encoder do cartão, no quadrado `knob` (o Rotary do Organ tem o próprio título): tocar abre o modal do knob.
void cardEncoder(SkCanvas& c, Ui& ui, const SkRect& knob, const ParameterCard& card, CardFocus& focus,
                 const std::function<void(std::shared_ptr<KnobFocus>)>& openKnob);

}  // namespace bk
