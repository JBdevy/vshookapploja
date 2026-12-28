#include "ui/SkiaView.h"

#include "include/core/SkImageInfo.h"
#include "include/core/SkRegion.h"
#include "include/core/SkSurface.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <vector>

namespace bk {

namespace {

/// Memória da tela (Display P3 com a curva do sRGB) → sRGB da janela. A tela é sempre opaca, então
/// cada pixel é só cor. Na matriz P3 → sRGB o vermelho e o verde de saída dependem só do vermelho e
/// do verde de entrada, e o azul é o azul de entrada menos um pouco de vermelho e verde: quatro
/// tabelas de 256 × 256 fazem a conversão inteira com quatro leituras por pixel (o readPixels do
/// Skia dobrava a CPU do neon do teclado).
class WorkingToWindow {
public:
  WorkingToWindow() : red_(65536), green_(65536), blueShift_(65536), blue_(65536) {
    auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    auto encoded = [](double v) {
      v = std::clamp(v, 0.0, 1.0);
      return static_cast<std::uint8_t>(std::lround((v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1.0 / 2.4) - 0.055) * 255.0));
    };
    // sRGB⁻¹ · P3 (as duas para o XYZ D50, as mesmas matrizes que o Skia usa).
    const auto& p3 = SkNamedGamut::kDisplayP3;
    const auto& srgb = SkNamedGamut::kSRGB;
    double s[3][3], inv[3][3], m[3][3];
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) s[r][c] = srgb.vals[r][c];
    const double det = s[0][0] * (s[1][1] * s[2][2] - s[1][2] * s[2][1]) - s[0][1] * (s[1][0] * s[2][2] - s[1][2] * s[2][0]) +
                       s[0][2] * (s[1][0] * s[2][1] - s[1][1] * s[2][0]);
    inv[0][0] = (s[1][1] * s[2][2] - s[1][2] * s[2][1]) / det;
    inv[0][1] = (s[0][2] * s[2][1] - s[0][1] * s[2][2]) / det;
    inv[0][2] = (s[0][1] * s[1][2] - s[0][2] * s[1][1]) / det;
    inv[1][0] = (s[1][2] * s[2][0] - s[1][0] * s[2][2]) / det;
    inv[1][1] = (s[0][0] * s[2][2] - s[0][2] * s[2][0]) / det;
    inv[1][2] = (s[0][2] * s[1][0] - s[0][0] * s[1][2]) / det;
    inv[2][0] = (s[1][0] * s[2][1] - s[1][1] * s[2][0]) / det;
    inv[2][1] = (s[0][1] * s[2][0] - s[0][0] * s[2][1]) / det;
    inv[2][2] = (s[0][0] * s[1][1] - s[0][1] * s[1][0]) / det;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) {
        m[r][c] = 0;
        for (int k = 0; k < 3; ++k) m[r][c] += inv[r][k] * p3.vals[k][c];
      }
    std::array<double, 256> lin{};
    for (int i = 0; i < 256; ++i) lin[static_cast<std::size_t>(i)] = linear(i / 255.0);
    // O quanto o vermelho e o verde tiram do azul (linear), em 256 degraus.
    const double maxShift = std::max(0.0, -m[2][0]) + std::max(0.0, -m[2][1]) + 1e-9;
    for (int g = 0; g < 256; ++g)
      for (int r = 0; r < 256; ++r) {
        const std::size_t index = static_cast<std::size_t>((g << 8) | r);
        const double rl = lin[static_cast<std::size_t>(r)], gl = lin[static_cast<std::size_t>(g)];
        red_[index] = encoded(m[0][0] * rl + m[0][1] * gl);  // m[0][2] e m[1][2] são zero (P3 e sRGB têm o mesmo azul)
        green_[index] = encoded(m[1][0] * rl + m[1][1] * gl);
        const double shift = -(m[2][0] * rl + m[2][1] * gl);
        blueShift_[index] = static_cast<std::uint8_t>(std::lround(std::clamp(shift / maxShift, 0.0, 1.0) * 255.0));
      }
    for (int k = 0; k < 256; ++k)
      for (int b = 0; b < 256; ++b)
        blue_[static_cast<std::size_t>((k << 8) | b)] = encoded(m[2][2] * lin[static_cast<std::size_t>(b)] - k / 255.0 * maxShift);
  }

  void row(const std::uint32_t* in, std::uint32_t* out, int count) const {
    const std::uint8_t* red = red_.data();
    const std::uint8_t* green = green_.data();
    const std::uint8_t* shift = blueShift_.data();
    const std::uint8_t* blue = blue_.data();
    for (int i = 0; i < count; ++i) {
      const std::uint32_t pixel = in[i];
      const std::uint32_t index = (pixel >> 8) & 0xFFFFu;  // BGRA na memória: G nos bits 8-15, R nos 16-23
      const std::uint32_t rg = ((index & 0xFFu) << 8) | (index >> 8);  // (g << 8) | r
      const std::uint32_t b = blue[(static_cast<std::uint32_t>(shift[rg]) << 8) | (pixel & 0xFFu)];
      out[i] = (pixel & 0xFF000000u) | (static_cast<std::uint32_t>(red[rg]) << 16) | (static_cast<std::uint32_t>(green[rg]) << 8) | b;
    }
  }

private:
  std::vector<std::uint8_t> red_, green_, blueShift_, blue_;
};

const WorkingToWindow& workingToWindow() {
  static const WorkingToWindow converter;
  return converter;
}

}  // namespace

void Ui::add(const std::string& id, const SkRect& rect, Gesture gesture) {
  regions.push_back({id, rect, std::move(gesture)});
}

void Ui::tap(const std::string& id, const SkRect& rect, std::function<void()> onTap, std::function<void()> onHold) {
  Gesture gesture;
  gesture.tap = std::move(onTap);
  gesture.hold = std::move(onHold);
  add(id, rect, std::move(gesture));
}

void Ui::drag(const std::string& id, const SkRect& rect, std::function<void(const DragInfo&)> onDrag, float minimumDistance) {
  Gesture gesture;
  gesture.drag = std::move(onDrag);
  gesture.minimumDistance = minimumDistance;
  add(id, rect, std::move(gesture));
}

void Ui::block(const SkRect& rect, std::function<void()> onTap) {
  Gesture gesture;
  gesture.tap = onTap ? std::move(onTap) : [] {};
  add("block", rect, std::move(gesture));
}

SkiaView::SkiaView() {
  setOpaque(true);
  setWantsKeyboardFocus(true);
  // Como no UIKit: tocar num botão da tela não tira o teclado do campo de texto que está editando.
  setMouseClickGrabsKeyboardFocus(false);
  startTimerHz(60);
}

SkiaView::~SkiaView() { stopTimer(); }

void SkiaView::redrawAll() {
  fullPending_ = true;
  repaint();
}

void SkiaView::paint(juce::Graphics& g) {
  // Tudo é desenhado numa memória nossa (o tamanho da janela em pixels) e só os retângulos que
  // mudaram vão para a tela, cada um numa imagem nova: o CoreGraphics pode ler a imagem depois do
  // drawImage, então nunca se reescreve uma imagem já entregue a ele.
  const float pixelScale = std::max(1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
  const int pixelWidth = std::max(1, juce::roundToInt(static_cast<float>(getWidth()) * pixelScale));
  const int pixelHeight = std::max(1, juce::roundToInt(static_cast<float>(getHeight()) * pixelScale));
  if (backing_.width() != pixelWidth || backing_.height() != pixelHeight || backingScale_ != pixelScale) {
    backing_.allocPixels(workingInfo(pixelWidth, pixelHeight));
    backingScale_ = pixelScale;
    fullPending_ = true;
  }
  const auto clip = g.getClipBounds().getIntersection(getLocalBounds());
  if (clip.isEmpty()) return;
  auto toPixels = [pixelScale, pixelWidth, pixelHeight](const juce::Rectangle<int>& r) {
    const int left = std::max(0, static_cast<int>(std::floor(static_cast<float>(r.getX()) * pixelScale)));
    const int top = std::max(0, static_cast<int>(std::floor(static_cast<float>(r.getY()) * pixelScale)));
    const int right = std::min(pixelWidth, static_cast<int>(std::ceil(static_cast<float>(r.getRight()) * pixelScale)));
    const int bottom = std::min(pixelHeight, static_cast<int>(std::ceil(static_cast<float>(r.getBottom()) * pixelScale)));
    return SkIRect::MakeLTRB(left, top, right, bottom);
  };
  ui_.now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
  // Quanto da janela fica acima desta área (barra de título): os alertas do Mac centram na janela inteira.
  if (auto* top = getTopLevelComponent()) {
    const int frame = top->getPeer() != nullptr ? top->getPeer()->getFrameSize().getTop() : 0;
    ui_.windowTop = static_cast<float>(getScreenY() - top->getScreenY() + frame) / kUiScale;
  }

  // Caminho rápido: só quadros de animação que sabem se redesenhar sozinhos (o neon do teclado).
  if (!fullPending_ && pending_.empty() && !fastPending_.empty()) {
    juce::Rectangle<int> box = fastPending_.front().first;
    for (const auto& entry : fastPending_) box = box.getUnion(entry.first);
    bool valid = box.contains(clip);
    for (const auto& entry : fastPending_) valid = valid && entry.second < ui_.animated.size() && ui_.animated[entry.second].redraw;
    if (valid) {
      std::vector<juce::Rectangle<int>> rects;
      std::set<std::size_t> done;
      for (const auto& [area, index] : fastPending_) {
        const auto part = area.getIntersection(clip);
        if (part.isEmpty() || !done.insert(index).second) continue;
        rects.push_back(part);
        SkCanvas canvas(backing_);
        canvas.clipIRect(toPixels(part));
        canvas.scale(pixelScale * kUiScale, pixelScale * kUiScale);
        ui_.animated[index].redraw(canvas, ui_);
      }
      fastPending_.clear();
      present(g, rects, pixelScale);
      return;
    }
  }

  for (const auto& entry : fastPending_) pending_.push_back(entry.first);
  fastPending_.clear();
  std::vector<juce::Rectangle<int>> rects;
  if (!fullPending_ && !pending_.empty()) {
    juce::Rectangle<int> box = pending_.front();
    for (const auto& r : pending_) box = box.getUnion(r);
    if (box.contains(clip) || box == clip) {
      for (const auto& r : pending_) {
        const auto part = r.getIntersection(clip);
        if (!part.isEmpty()) rects.push_back(part);
      }
    }
  }
  if (rects.empty()) rects.push_back(clip);
  pending_.clear();
  fullPending_ = false;

  SkRegion region;
  for (const auto& r : rects) region.op(toPixels(r), SkRegion::kUnion_Op);
  {
    SkCanvas canvas(backing_);
    canvas.clipRegion(region);
    canvas.clear(SK_ColorBLACK);
    canvas.scale(pixelScale * kUiScale, pixelScale * kUiScale);
    ui_.regions.clear();
    ui_.animated.clear();
    ui_.live.clear();
    ui_.paintRegion = region;
    render(canvas, ui_, logicalSize());
  }
  present(g, rects, pixelScale);
}

void SkiaView::present(juce::Graphics& g, const std::vector<juce::Rectangle<int>>& rects, float pixelScale) {

  g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
  const SkIRect bounds = SkIRect::MakeWH(backing_.width(), backing_.height());
  for (const auto& r : rects) {
    SkIRect pixels = SkIRect::MakeLTRB(static_cast<int>(std::floor(static_cast<float>(r.getX()) * pixelScale)),
                                       static_cast<int>(std::floor(static_cast<float>(r.getY()) * pixelScale)),
                                       static_cast<int>(std::ceil(static_cast<float>(r.getRight()) * pixelScale)),
                                       static_cast<int>(std::ceil(static_cast<float>(r.getBottom()) * pixelScale)));
    if (!pixels.intersect(bounds)) continue;
#if JUCE_MAC
    juce::Image piece(juce::Image::ARGB, pixels.width(), pixels.height(), false, juce::NativeImageType());
#else
    juce::Image piece(juce::Image::ARGB, pixels.width(), pixels.height(), false, juce::SoftwareImageType());
#endif
    {
      // Do espaço de trabalho (P3) para o sRGB da janela.
      juce::Image::BitmapData data(piece, juce::Image::BitmapData::writeOnly);
      const auto& convert = workingToWindow();
      for (int row = 0; row < pixels.height(); ++row)
        convert.row(backing_.getAddr32(pixels.left(), pixels.top() + row), reinterpret_cast<std::uint32_t*>(data.getLinePointer(row)), pixels.width());
    }
    g.drawImage(piece, juce::Rectangle<float>(static_cast<float>(pixels.left()) / pixelScale, static_cast<float>(pixels.top()) / pixelScale,
                                              static_cast<float>(pixels.width()) / pixelScale, static_cast<float>(pixels.height()) / pixelScale));
  }
}

const Region* SkiaView::hit(SkPoint point) const {
  for (auto it = ui_.regions.rbegin(); it != ui_.regions.rend(); ++it) {
    if (it->rect.contains(point.x(), point.y())) return &*it;
  }
  return nullptr;
}

juce::Rectangle<int> SkiaView::componentArea(const SkRect& rect, float outset) const {
  const auto r = rect.makeOutset(outset, outset);
  return juce::Rectangle<float>(r.left() * kUiScale, r.top() * kUiScale, r.width() * kUiScale, r.height() * kUiScale)
      .getSmallestIntegerContainer()
      .getIntersection(getLocalBounds());
}

void SkiaView::repaintLogical(const SkRect& rect, float outset) {
  const auto area = componentArea(rect, outset);
  if (area.isEmpty()) return;
  pending_.push_back(area);
  repaint(area);
}

void SkiaView::mouseDown(const juce::MouseEvent& event) {
  const auto point = toLogical(event.position);
  const Region* region = hit(point);
  ui_.pointer = point;
  if (event.mods.isPopupMenu()) {
    // Clique direito do Mac = segurar (o mesmo do app Catalyst).
    if (region && region->gesture.hold && (!region->gesture.holdStill || region->gesture.rightClick)) {
      auto hold = region->gesture.hold;
      hold();
      redrawAll();
    }
    return;
  }
  hasActive_ = false;
  dragging_ = false;
  if (!region) return;
  active_ = *region;
  hasActive_ = true;
  held_ = false;
  downPoint_ = point;
  lastPoint_ = point;
  downTime_ = juce::Time::getMillisecondCounterHiRes();
  ui_.pressedId = active_.id;
  if (active_.gesture.drag && active_.gesture.minimumDistance <= 0) {
    dragging_ = true;
    active_.gesture.drag({point, point, {0, 0}, DragPhase::began, active_.rect});
  }
  redrawAll();
}

void SkiaView::mouseDrag(const juce::MouseEvent& event) {
  if (!hasActive_ || held_) return;
  const auto point = toLogical(event.position);
  lastPoint_ = point;
  const SkPoint translation = point - downPoint_;
  if (active_.gesture.drag) {
    if (!dragging_ && translation.length() >= active_.gesture.minimumDistance) {
      dragging_ = true;
      active_.gesture.drag({point, downPoint_, translation, DragPhase::began, active_.rect});
    }
    if (dragging_) active_.gesture.drag({point, downPoint_, translation, DragPhase::changed, active_.rect});
  }
  const bool inside = active_.rect.contains(point.x(), point.y());
  ui_.pressedId = inside ? active_.id : std::string();
  redrawAll();
}

void SkiaView::mouseUp(const juce::MouseEvent& event) {
  if (held_) {
    // Já segurou (abriu o Learn): soltar não toca nem arrasta.
    held_ = false;
    hasActive_ = false;
    ui_.pressedId.clear();
    redrawAll();
    return;
  }
  if (!hasActive_) return;
  const auto point = toLogical(event.position);
  const SkPoint translation = point - downPoint_;
  hasActive_ = false;
  ui_.pressedId.clear();
  if (dragging_) {
    dragging_ = false;
    active_.gesture.drag({point, downPoint_, translation, DragPhase::ended, active_.rect});
    // Um controle que só arrasta não recebe toque; os que têm os dois (knob) recebem se não andou.
    if (active_.gesture.tap && translation.length() < 6) active_.gesture.tap();
  } else if (active_.gesture.tap && active_.rect.contains(point.x(), point.y())) {
    active_.gesture.tap();
  }
  redrawAll();
}

void SkiaView::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) {
  const auto point = toLogical(event.position);
#if JUCE_MAC
  // O JUCE divide os pixels do trackpad por 512 (e as linhas da roda por 25,6): volta para pixels da tela.
  const float pixels = wheel.deltaY * 512.0f;
#else
  // Windows: um dente da roda (120) vira 120/256; cada dente anda 100 pixels, como nos navegadores.
  const float pixels = wheel.deltaY * (256.0f / 120.0f) * 100.0f;
#endif
  for (auto it = ui_.regions.rbegin(); it != ui_.regions.rend(); ++it) {
    if (it->rect.contains(point.x(), point.y()) && it->gesture.wheel) {
      it->gesture.wheel(pixels / kUiScale);  // positivo = rolar para cima
      redrawAll();
      return;
    }
  }
}

bool SkiaView::keyPressed(const juce::KeyPress& key) {
  const bool used = keyDown(key);
  if (used) redrawAll();
  return used;
}

void SkiaView::repaintLive() {
  for (const auto& area : ui_.live)
    if (!area.changed || area.changed()) repaintLogical(area.rect);
}

void SkiaView::timerCallback() {
  ++frame_;
  // Segurar parado (holdStill): depois de 0,6 s sem andar 6 pontos, chama o hold uma vez.
  if (hasActive_ && !held_ && active_.gesture.holdStill && active_.gesture.hold &&
      juce::Time::getMillisecondCounterHiRes() - downTime_ >= 600 && (lastPoint_ - downPoint_).length() <= 6) {
    held_ = true;
    ui_.pressedId.clear();
    if (dragging_) {
      dragging_ = false;
      active_.gesture.drag({lastPoint_, downPoint_, lastPoint_ - downPoint_, DragPhase::ended, active_.rect});
    }
    auto hold = active_.gesture.hold;
    hold();
    redrawAll();
  }
  for (std::size_t index = 0; index < ui_.animated.size(); ++index) {
    const auto& animation = ui_.animated[index];
    if (frame_ % static_cast<unsigned>(std::max(1, animation.every)) != 0) continue;
    if (animation.redraw) {
      const auto area = componentArea(animation.rect, animation.outset);
      if (area.isEmpty()) continue;
      fastPending_.push_back({area, index});
      repaint(area);
    } else {
      repaintLogical(animation.rect, animation.outset);
    }
  }
}

} // namespace bk
