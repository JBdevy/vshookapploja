#pragma once

// Controles do Bronze Keys no visual estúdio, copiados do app Swift:
// BronzeGlassButtonStyle, BronzeModuleKeyStyle, BronzeDeckButtonStyle, BronzeEncoder,
// BronzeMiniMeter, BronzeFireMeter, BronzeModuleFader, BronzeStudioPanel e os ícones (SF Symbols).

#include "model/MeterDisplay.h"
#include "ui/Gfx.h"
#include "ui/SkiaView.h"

#include <array>
#include <functional>
#include <optional>
#include <string>

namespace bk {

// MARK: tema (BronzeTheme, BronzeModuleLook, cores do Swift)

namespace theme {
inline Color surface() { return hex(0x0A0C11); }
inline Color playerPanel() { return hex(0x131722); }
inline Color panelBorder() { return hex(0x262C3B); }
inline Color bronze() { return {0.80f, 0.42f, 0.18f, 1}; }
inline Color bronzeLight() { return {0.94f, 0.68f, 0.40f, 1}; }
inline Color secondary() { return {0.92f, 0.92f, 0.96f, 0.6f}; }  // .foregroundStyle(.secondary) no escuro
inline Color primary() { return white(0.88f); }  // Text sem cor (.primary) no Catalyst: branco a 88% (medido)
constexpr float buttonCornerRadius = 9;
}  // namespace theme

namespace moduleLook {
inline Color on() { return hex(0x3ee07a); }
inline Color off() { return hex(0xff5a5a); }
inline Color octave() { return hex(0xffb02e); }
inline Color transpose() { return hex(0xb18cff); }
inline Color bend() { return hex(0x5ec8ff); }
inline Color learn() { return hex(0xffd60a); }
inline Color settings() { return hex(0xffa040); }
constexpr std::uint32_t noSound = 0x3ee07a;
}  // namespace moduleLook

/// BronzeDeckPalette no visual novo: topo, base e contorno.
enum class Palette { bronze, blue, green, red, music, yellow, purple, cyan, pink, grey, presetGrey, dark, modOrange };
std::array<Color, 3> paletteColors(Palette palette);

// MARK: ícones (SF Symbols usados no player)

enum class Icon { play, stop, gear, metronome, sliders, chevronDown, downloadCircle, plus, minus, xmark, checkmark, lock, star, pencil, trash, folder, pianokeys,
                  musicNoteHouse, recordCircle, loopArrows, musicNote, musicNoteList, chevronLeft, chevronRight, checkmarkCircle, repeatArrows, grip,
                  micFill, micSlash, cameraFilters, cameraRotate };
/// `size` = tamanho da fonte do SF Symbol.
void drawIcon(SkCanvas& c, Icon icon, SkPoint center, float size, Color color);

// MARK: estilos de botão

struct GlassStyle {
  Color tint = theme::bronzeLight();
  bool active = false;
  float size = 12;
  float radius = 10;
  bool led = false;
  bool filled = false;
  bool idleTint = false;
};

/// Fundo + contorno do BronzeGlassButtonStyle. Devolve a cor do texto/ícone. Aceso, quem chama põe o botão
/// inteiro num ShadowLayer(tint 35%, raio 6).
Color glassBackground(SkCanvas& c, const SkRect& r, const GlassStyle& style, bool pressed);
/// Botão de vidro com texto (ou ícone, se `icon` vier).
void glassButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const GlassStyle& style,
                 std::function<void()> tap, std::function<void()> hold = {}, bool enabled = true,
                 std::optional<Icon> icon = std::nullopt, float iconSize = 0);

struct ModuleKeyStyle {
  Color tint = moduleLook::on();
  bool active = false;
  std::optional<Color> offTint;
  bool filled = false;
  bool led = false;
  float size = 9;
  float radius = 4;  // bronzeButtonRadius dos módulos
};

/// BronzeModuleKeyStyle (ON/OFF, faixa, OCT/TRS, HLD, MOD/BEND). `detail` = segunda linha.
void moduleKey(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const ModuleKeyStyle& style,
               std::function<void()> tap, std::function<void()> hold = {}, const std::string& detail = {}, bool visible = true);

struct DeckStyle {
  Palette palette = Palette::bronze;
  bool selected = false;
  float size = 12;
  std::optional<Color> textColor;
  float radius = theme::buttonCornerRadius;
};
void deckButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const DeckStyle& style,
                std::function<void()> tap, std::function<void()> hold = {}, bool enabled = true);

/// BronzeConfigActionStyle: Voltar (cinza), ON (verde), OFF (vermelho) e Reset (escuro com texto bronze).
enum class ConfigAction { back, on, off, reset };
void configActionButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label,
                        std::function<void()> tap, ConfigAction kind = ConfigAction::back);

// MARK: painéis

/// BronzeStudioPanel: degradê escuro com borda fina.
void studioPanel(SkCanvas& c, const SkRect& r, float radius = 16);
/// BronzeHeaderPanel no Mac: o painel do transporte e do cabeçalho do mixer.
void headerPanel(SkCanvas& c, const SkRect& r, float radius = 16);

// MARK: medidores e controles contínuos


void miniMeter(SkCanvas& c, const SkRect& r, double left, double right);
/// BronzeLiteMeter (Modo Lite): uma pista só com a soma L+R, na cor do timbre; sem ela, verde/amarelo/laranja.
void liteMeter(SkCanvas& c, const SkRect& r, double left, double right, std::optional<std::uint32_t> tint);
/// BronzeFireMeter (mono = uma pista só com L+R). `tint` = cor do timbre; sem ela, fogo laranja.
void fireMeter(SkCanvas& c, Ui& ui, const SkRect& r, double left, double right, std::optional<std::uint32_t> tint, bool mono);

/// BronzeEncoder: anel de LEDs (300°). `value` 0..1. Devolve a área do knob.
struct EncoderState { std::optional<double> dragStart; bool dragged = false; };
void encoder(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, Color tint, double step,
             std::function<void(double)> change, std::function<void()> tap, std::function<void()> hold = {},
             double origin = 0, bool showsText = false, const std::string& text = {}, bool enabled = true);

/// BronzeModuleFader: "VOLUME", alça, trilho com a linha laranja, medidor de fogo e o dB embaixo.
void moduleFader(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, double maximum,
                 double levelLeft, double levelRight, std::optional<std::uint32_t> tint, std::uint32_t faderColor,
                 std::function<void(double)> change, std::function<void()> hold, bool dragOnly = false,
                 std::function<void()> tap = {}, bool lite = false);

/// Contorno arco-íris girando (BronzePresetHighlight).
void rainbowBorder(SkCanvas& c, Ui& ui, const SkRect& r, float radius);

}  // namespace bk
