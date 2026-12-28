#pragma once

// Menus e alertas desenhados em Skia, no lugar dos do sistema do app Catalyst (Menu do compasso,
// .alert de colar preset etc.), para Windows e Mac antigo ficarem iguais ao Mac.

#include "ui/Param.h"
#include "ui/SkiaView.h"
#include "ui/Widgets.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace bk {

struct MenuOverlay {
  SkRect anchor;
  std::vector<std::string> items;
  int selected = -1;
  std::function<void(int)> choose;
  /// Menu de contexto (clique direito): abre com o primeiro item embaixo do ponteiro (anchor = o ponto).
  bool atPointer = false;
  /// Menu { } do SwiftUI (compasso, CAM, Drummer): no Catalyst ele sai com contorno escuro de 1 px, uma sombra leve e
  /// o vidro mais claro; o menu do UIButton (BronzeStableMenu) e o de contexto não têm contorno nem sombra.
  bool swiftUI = false;
};

struct AlertButton {
  enum class Role { normal, cancel, destructive };
  std::string label;
  Role role = Role::normal;
  std::function<void()> action;
  /// Alerta com campo: o botão recebe o texto digitado.
  std::function<void(const std::string&)> withText = {};
};

struct AlertOverlay {
  std::string title;
  std::string message;
  std::vector<AlertButton> buttons;
  /// .alert com TextField (UIAlertController do Catalyst): o texto inicial do campo.
  std::optional<std::string> field = std::nullopt;
  std::string placeholder = {};
};

class TextField;

/// Cores do SwiftUI no modo escuro (.pink, .green…), as que o app do Mac usa nos parâmetros.
// Cores do sistema no modo escuro do macOS 26 / iPadOS 26 (medidas no app do Mac).
namespace swiftui {
inline Color pink() { return hex(0xff375f); }
inline Color green() { return hex(0x30d158); }
inline Color purple() { return hex(0xdb33f2); }
inline Color cyan() { return hex(0x3cd3fe); }
inline Color orange() { return hex(0xff9230); }
inline Color yellow() { return hex(0xffd702); }
inline Color red() { return hex(0xff4246); }
inline Color blue() { return hex(0x0091ff); }
}  // namespace swiftui

/// O modal flutuante do knob (BronzeKnobFocusCard): nome, +/−, knob grande, fader e valor.
/// Fecha tocando fora ou depois de 2 s parado.
struct KnobFocus {
  std::string label;
  Color tint = hex(0xf0ad66);
  std::function<double()> read;        // valor atual 0..1 (sempre o do modelo)
  std::function<void(double)> write;   // grava 0..1
  std::optional<ParamDef> definition;
  double step = 0.01;
  std::function<std::string(double)> format;  // texto próprio do valor (sem definition)
  struct Toggle { std::string title; std::function<bool()> isOn; std::function<void(bool)> set; };
  std::optional<Toggle> toggle;
  // estado do cartão
  double lastTouch = 0;
  std::optional<double> slidingFrom;
  int repeatDirection = 0;
  double repeatAt = 0;

  std::string text(double value) const;
  void setValue(double value) const;
  void adjust(int direction) const;
};

/// Knob simples do cartão (BronzeDialFace): arco do valor e o ponteiro.
void dialFace(SkCanvas& c, const SkRect& r, double value, Color tint);
/// Tamanho do cartão do knob (BronzeKnobFocusCard) para o nome dele.
SkSize knobFocusCardSize(const KnobFocus& focus, float maxWidth);
/// Só o cartão, em `card` (o Filter dos pads mostra dois, lado a lado, sem fechar sozinhos). `id` separa
/// os controles de cada cartão. Devolve true enquanto o +/− ou o fader estão em uso.
bool drawKnobFocusCard(SkCanvas& c, Ui& ui, const SkRect& card, const std::shared_ptr<KnobFocus>& focus,
                       const std::function<void()>& redraw, const std::string& id);
/// Desenha o cartão; devolve false quando ele deve fechar (2 s sem mexer).
bool drawKnobFocus(SkCanvas& c, Ui& ui, SkSize size, const std::shared_ptr<KnobFocus>& focus, const std::function<void()>& close,
                   const std::function<void()>& redraw);

/// BronzeEditDialog: fundo escuro na tela toda, cartão de até 540 x `height` no meio, título bronze 20,
/// o conteúdo e a fileira das ações (44) embaixo. Devolve as áreas do conteúdo e das ações.
struct DialogFrame { SkRect panel, content, actions; };
/// overScreen: aberto de dentro de outra tela cheia (Config Rec no Settings): ela continua atrás, a 37% (medido no Mac).
DialogFrame editDialog(SkCanvas& c, Ui& ui, SkSize size, const std::string& title, float height, bool overScreen = false);

/// BronzeStableMenu: botão com o nome escolhido que abre a lista. Fundo azulado (configurationField) nas telas
/// de configuração; fora delas (Map Keyboard do Organ), cinza 0,17.
void stableMenu(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title, std::vector<std::string> choices,
                int selected, std::function<void(int)> select, std::function<void(MenuOverlay)> open, bool enabled = true,
                bool configuration = true);

/// Menu do macOS (escuro), aberto embaixo de `anchor`. Clique fora fecha.
void drawMenu(SkCanvas& c, Ui& ui, SkSize size, const MenuOverlay& menu, const std::function<void()>& close);
/// Alerta do macOS: título, mensagem e os botões lado a lado.
void drawAlert(SkCanvas& c, Ui& ui, SkSize size, const AlertOverlay& alert, const sk_sp<SkImage>& icon,
               const std::function<void()>& close, TextField* field = nullptr);

}  // namespace bk
