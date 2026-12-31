#pragma once

// Desenho do Bronze Keys desktop: tudo em Skia, nas mesmas medidas (pontos) do app Swift do Mac.
// As funções aqui imitam os blocos do SwiftUI que o app usa (gradiente, sombra, stroke, texto
// com minimumScaleFactor), para a tela sair igual à do Mac.

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"
#include "include/core/SkTypeface.h"

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace bk {

/// A ordem das cores de uma juce::Image ARGB: no Android o vermelho vem antes do azul.
#if JUCE_ANDROID
constexpr SkColorType kJuceColorType = kRGBA_8888_SkColorType;
#else
constexpr SkColorType kJuceColorType = kBGRA_8888_SkColorType;
#endif


using Color = SkColor4f;

/// Espaço em que a tela é desenhada: o Display P3 com a curva do sRGB, como o Catalyst. As cores
/// continuam sendo sRGB; só as transparências se misturam neste espaço (é o que deixa o degradê
/// dos efeitos igual ao do Mac). A memória da tela volta para o sRGB ao ir para a janela.
sk_sp<SkColorSpace> workingColorSpace();
/// BGRA premultiplicado no espaço de trabalho: a memória da tela e as cópias que se misturam nela.
SkImageInfo workingInfo(int width, int height);

/// 0xRRGGBB, como o `Color(bronzeHex:)` do Swift.
inline Color hex(std::uint32_t value, float alpha = 1.0f) {
  return {((value >> 16) & 255) / 255.0f, ((value >> 8) & 255) / 255.0f, (value & 255) / 255.0f, alpha};
}
inline Color white(float alpha = 1.0f) { return {1, 1, 1, alpha}; }
inline Color black(float alpha = 1.0f) { return {0, 0, 0, alpha}; }
inline Color clear() { return {0, 0, 0, 0}; }
/// `.opacity(x)` do SwiftUI: multiplica o alfa.
inline Color opacity(Color color, float alpha) { color.fA *= alpha; return color; }
/// Cor sRGB ⇄ a mesma cor no espaço de trabalho (P3 com a curva do sRGB), sem cortar.
Color toWorking(Color color);
Color fromWorking(Color color);
/// `.brightness(x)` do SwiftUI: soma x em cada canal (no espaço de trabalho, como o Catalyst).
Color brightness(Color color, float amount);
/// `.saturation(x)` do SwiftUI (no espaço de trabalho).
Color saturation(Color color, float amount);
/// `.saturation(0)`: tons de cinza.
Color grayscale(Color color);
/// BronzeAppearance.shade: mistura com branco (amount > 0) ou preto (amount < 0).
Color shade(std::uint32_t hexValue, float amount);
/// Cor de destaque do sistema (a dos Menu/Toggle do SwiftUI no app do Mac): a dos Ajustes do Mac, azul no Windows.
Color systemAccent();

struct Stop { Color color; float location; };

// MARK: formas

inline SkRect rect(float x, float y, float w, float h) { return SkRect::MakeXYWH(x, y, w, h); }
SkRRect rounded(const SkRect& r, float radius);
SkRRect capsule(const SkRect& r);
inline SkRect inset(const SkRect& r, float dx, float dy) { return r.makeInset(dx, dy); }
inline SkRect inset(const SkRect& r, float d) { return r.makeInset(d, d); }
/// Padding do SwiftUI (top, leading, bottom, trailing).
inline SkRect pad(const SkRect& r, float top, float leading, float bottom, float trailing) {
  return SkRect::MakeLTRB(r.left() + leading, r.top() + top, r.right() - trailing, r.bottom() - bottom);
}
SkRect centered(const SkRect& in, float w, float h);

// MARK: pintura

void fill(SkCanvas& c, const SkRRect& shape, Color color);
void fill(SkCanvas& c, const SkRect& shape, Color color);
void fill(SkCanvas& c, const SkPath& shape, Color color);
/// LinearGradient de cima para baixo (startPoint .top, endPoint .bottom).
void fillVertical(SkCanvas& c, const SkRRect& shape, std::initializer_list<Color> colors);
void fillVertical(SkCanvas& c, const SkRRect& shape, const std::vector<Stop>& stops);
void fillGradient(SkCanvas& c, const SkRRect& shape, SkPoint from, SkPoint to, const std::vector<Stop>& stops);
void fillGradient(SkCanvas& c, const SkPath& shape, SkPoint from, SkPoint to, const std::vector<Stop>& stops);
void fillRadial(SkCanvas& c, const SkRRect& shape, SkPoint center, float radius, const std::vector<Stop>& stops);
/// `.stroke(color, lineWidth:)` do SwiftUI: a linha fica centrada no contorno.
void stroke(SkCanvas& c, const SkRRect& shape, Color color, float width = 1.0f);
void stroke(SkCanvas& c, const SkPath& path, Color color, float width = 1.0f, bool round = false);
/// `.strokeBorder`: a linha fica por dentro do contorno.
void strokeBorder(SkCanvas& c, const SkRRect& shape, Color color, float width = 1.0f);
void dashedStroke(SkCanvas& c, const SkRRect& shape, Color color, float width, float on, float off);
/// `.shadow(color:radius:x:y:)` de uma forma cheia: a cópia desfocada vai atrás.
void shadow(SkCanvas& c, const SkRRect& shape, Color color, float radius, float dx = 0, float dy = 0);
void shadow(SkCanvas& c, const SkPath& shape, Color color, float radius, float dx = 0, float dy = 0);
/// Sombra de um contorno (stroke) desfocado.
/// Sombra de uma forma pintada com degradê vertical (a sombra acompanha a opacidade do degradê).
void shadowVertical(SkCanvas& c, const SkRRect& shape, const std::vector<Stop>& stops, float radius);
/// .shadow do SwiftUI num conjunto: tudo o que for desenhado enquanto existir faz sombra conforme a própria
/// opacidade (um fundo translúcido faz pouca sombra; o texto e o contorno também fazem). Cor transparente = nada.
class ShadowLayer {
public:
  ShadowLayer(SkCanvas& c, const SkRect& bounds, Color color, float radius, float dx = 0, float dy = 0);
  ~ShadowLayer();
  ShadowLayer(const ShadowLayer&) = delete;
  ShadowLayer& operator=(const ShadowLayer&) = delete;
private:
  SkCanvas& canvas_;
  bool open_ = false;
};
void strokeShadow(SkCanvas& c, const SkRRect& shape, Color color, float width, float radius);
void line(SkCanvas& c, SkPoint a, SkPoint b, Color color, float width, bool round = true);
void image(SkCanvas& c, const sk_sp<SkImage>& image, const SkRect& box, bool fit = true);

// MARK: texto

enum class Align { leading, center, trailing };

struct TextStyle {
  float size = 12;
  Color color = white();
  Align align = Align::center;
  float minScale = 1.0f;   // .minimumScaleFactor
  float tracking = 0.0f;   // .tracking
  int lines = 1;           // .lineLimit
  float lineSpacing = 0;   // .lineSpacing (entre as linhas)
  Color shadowColor = clear();
  float shadowRadius = 0;
  /// Text do SwiftUI sem .multilineTextAlignment: com mais de uma linha, elas ficam à esquerda
  /// dentro de um bloco que é centrado (ou encostado) pelo `align`.
  bool leadingLines = false;
};

/// Fonte do app (JetBrains Mono ExtraBold), carregada da pasta de recursos.
void loadFonts(const std::string& fontFile);
/// Fonte dos avisos do sistema: SF no Mac, Segoe UI no Windows. As mono (.monospaced do SwiftUI):
/// SF Mono no Mac, Consolas no Windows.
enum class Face { app, system, systemBold, monoSemibold, monoBold };
/// Troca a fonte de text(), textWidth() e lineHeight() enquanto existir.
class FaceScope {
public:
  explicit FaceScope(Face face);
  ~FaceScope();
  FaceScope(const FaceScope&) = delete;
  FaceScope& operator=(const FaceScope&) = delete;
private:
  sk_sp<SkTypeface> previous_;
};
/// O arquivo da fonte carregada (para os campos de texto do JUCE usarem a mesma).
const std::string& fontFile();
/// Altura do texto quebrado em linhas na largura pedida (com as quebras \n do texto).
float textHeight(const std::string& utf8, float size, float width, int lines = 100);
/// As linhas do texto quebrado na largura pedida.
std::vector<std::string> wrappedLines(const std::string& utf8, float size, float width, int lines = 100);
/// Largura em que a última linha não fica com uma palavra só (lineBreakStrategy .standard da Apple).
float pushOutWidth(const std::string& utf8, float size, float width, int lines = 100);
/// Largura do texto em uma linha, no tamanho pedido.
float textWidth(const std::string& utf8, float size, float tracking = 0);
/// Texto centrado na vertical dentro de `box`, como um Text do SwiftUI com .frame(...).
void text(SkCanvas& c, const std::string& utf8, const SkRect& box, const TextStyle& style);
/// Altura da linha (ascent + descent) da fonte no tamanho pedido.
float lineHeight(float size);
/// Texto com cores diferentes em partes (ex.: "Bronze" laranja + " Keys" branco).
void textRuns(SkCanvas& c, const std::vector<std::pair<std::string, Color>>& runs, const SkRect& box, float size, Align align);

} // namespace bk
