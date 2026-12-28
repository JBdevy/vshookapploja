#include "ui/Widgets.h"
#include "ui/Overlay.h"

#include "include/core/SkBitmap.h"
#include "include/core/SkBlendMode.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkImage.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkPathBuilder.h"
#include "include/effects/SkGradient.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {
constexpr float kPi = 3.14159265358979f;

float radians(float degrees) { return degrees * kPi / 180.0f; }

/// `.brightness(0.12)` do SwiftUI quando o botão está apertado: soma luz por cima da forma.
void pressedGlow(SkCanvas& c, const SkRRect& shape, float amount) {
  SkPaint paint(white(amount));
  paint.setAntiAlias(true);
  paint.setBlendMode(SkBlendMode::kPlus);
  c.drawRRect(shape, paint);
}

void rgbToHsv(float r, float g, float b, float& h, float& s, float& v) {
  const float maxValue = std::max({r, g, b}), minValue = std::min({r, g, b});
  v = maxValue;
  const float delta = maxValue - minValue;
  s = maxValue <= 0 ? 0 : delta / maxValue;
  if (delta <= 0) { h = 0; return; }
  if (maxValue == r) h = (g - b) / delta;
  else if (maxValue == g) h = 2 + (b - r) / delta;
  else h = 4 + (r - g) / delta;
  h /= 6;
  if (h < 0) h += 1;
}

void hsvToRgb(float h, float s, float v, float& r, float& g, float& b) {
  const float i = std::floor(h * 6), f = h * 6 - i;
  const float p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
  switch (static_cast<int>(i) % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
  }
}

struct FirePalette {
  std::vector<Stop> outer, core;
  Color glow, spark, lane;
};

FirePalette firePalette(std::optional<std::uint32_t> tint) {
  if (!tint) {
    return {{{hex(0xff6a00), 0}, {hex(0xff4300), 0.55f}, {hex(0xd61f0a), 1}},
            {{hex(0xfff7d1), 0}, {hex(0xffd54a), 0.5f}, {hex(0xff9a1a), 1}},
            hex(0xff5a00), hex(0xffc04a), hex(0x140705)};
  }
  const Color base = hex(*tint);
  float h, s, v;
  rgbToHsv(base.fR, base.fG, base.fB, h, s, v);
  float r, g, b;
  hsvToRgb(h, s, std::max(v, 0.82f), r, g, b);
  auto shadeTo = [&](float t, float target) {
    return Color{r + (target - r) * t, g + (target - g) * t, b + (target - b) * t, 1};
  };
  return {{{shadeTo(0.18f, 1), 0}, {shadeTo(0, 1), 0.55f}, {shadeTo(0.3f, 0), 1}},
          {{shadeTo(0.85f, 1), 0}, {shadeTo(0.5f, 1), 0.5f}, {shadeTo(0.15f, 1), 1}},
          shadeTo(0, 1), shadeTo(0.45f, 1), shadeTo(0.92f, 0)};
}

SkPath flame(const SkRect& r, float top, float amplitude, double time, double phase) {
  SkPathBuilder path;
  path.moveTo(r.left(), r.bottom());
  const int steps = 8;
  for (int step = 0; step <= steps; ++step) {
    const double u = static_cast<double>(step) / steps;
    const double tongue = std::max(0.0, std::sin(time * 8.3 + u * 7 + phase)) * 0.6 +
                          std::max(0.0, std::sin(time * 12.7 + u * 11 + phase * 2)) * 0.4;
    const double edge = 1 - std::abs(u - 0.5) * 1.2;
    path.lineTo(r.left() + static_cast<float>(u) * r.width(), top - amplitude * static_cast<float>(tongue * edge));
  }
  path.lineTo(r.right(), r.bottom());
  path.close();
  return path.detach();
}

void drawFireLane(SkCanvas& c, const SkRect& r, double fill, const FirePalette& palette, bool clipping, double time) {
  const SkRRect lane = SkRRect::MakeRectXY(r, r.width() / 2, r.width() / 2);
  bk::fill(c, lane, palette.lane);
  if (fill > 0.002) {
    const float height = r.height() * static_cast<float>(std::min(1.0, fill));
    const float top = r.bottom() - height;
    const float amplitude = std::min(14.0f, std::max(2.0f, height * 0.16f));
    const SkPath outer = flame(r, top, amplitude, time, 0);
    {
      SkPaint glow(opacity(palette.glow, 0.55f));
      glow.setAntiAlias(true);
      glow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 3));  // .blur(radius: 3)
      c.drawPath(outer, glow);
    }
    c.save();
    c.clipRRect(lane, true);
    fillGradient(c, outer, {r.centerX(), r.bottom()}, {r.centerX(), top - amplitude}, palette.outer);
    const SkRect coreRect = r.makeInset(r.width() * 0.22f, 0);
    const float coreTop = top + height * 0.28f;
    const SkPath core = flame(coreRect, coreTop, amplitude * 0.8f, time, 2.1);
    fillGradient(c, core, {r.centerX(), r.bottom()}, {r.centerX(), coreTop - amplitude}, palette.core);
    if (fill > 0.12) {
      for (int spark = 0; spark < 3; ++spark) {
        const double progress = std::fmod(time * 0.9 + spark / 3.0, 1.0);
        const float y = top - amplitude - static_cast<float>(progress) * std::min(36.0f, r.height() * 0.25f);
        const float x = r.centerX() + static_cast<float>(std::sin(time * 3.1 + spark * 2.3)) * r.width() * 0.3f;
        const float radius = std::max(0.6f, r.width() * 0.12f);
        SkPaint paint(opacity(palette.spark, static_cast<float>((1 - progress) * 0.9)));
        paint.setAntiAlias(true);
        c.drawCircle(x, y, radius, paint);
      }
    }
    if (clipping) bk::fill(c, SkRect::MakeXYWH(r.left(), r.top(), r.width(), 4), white(0.95f));
    c.restore();
  }
  stroke(c, lane, black(0.7f), 0.5f);
}

}  // namespace

std::array<Color, 3> paletteColors(Palette palette) {
  switch (palette) {
    case Palette::bronze: return {hex(0xf6b467), hex(0xb8642a), hex(0xffd29a)};
    case Palette::modOrange: return {hex(0xffad45), hex(0xe95b08), hex(0xffc477)};
    case Palette::blue: return {hex(0x3b6fe0), hex(0x1a3478), hex(0x7fa4ff)};
    case Palette::music: return {hex(0x2A1430), hex(0x2A1430), hex(0x2A1430)};
    case Palette::green: return {hex(0x23b26d), hex(0x0d6b3f), hex(0x6fe0a6)};
    case Palette::red: return {hex(0xf0544c), hex(0x9a1e1a), hex(0xff9a92)};
    case Palette::yellow: return {hex(0xffd84d), hex(0xd08a0c), hex(0xfff0a0)};
    case Palette::purple: return {hex(0x9b6cff), hex(0x4b2aa8), hex(0xc7b0ff)};
    case Palette::cyan: return {hex(0x22c7d6), hex(0x0a6470), hex(0x9cf2fb)};
    case Palette::pink: return {hex(0xff6aa6), hex(0x9a1d5a), hex(0xffb3d1)};
    case Palette::grey: return {hex(0x2b3346), hex(0x181d29), hex(0x4a5570)};
    case Palette::presetGrey: return {hex(0x3a4052), hex(0x262b38), hex(0x4d5468)};
    case Palette::dark: return {hex(0x1d2230), hex(0x10131b), hex(0x343c50)};
  }
  return {hex(0xf6b467), hex(0xb8642a), hex(0xffd29a)};
}

// MARK: ícones

void drawIcon(SkCanvas& c, Icon icon, SkPoint center, float size, Color color) {
  const float s = size;
  const float x = center.x(), y = center.y();
  SkPaint fillPaint(color);
  fillPaint.setAntiAlias(true);
  SkPaint strokePaint(color);
  strokePaint.setAntiAlias(true);
  strokePaint.setStyle(SkPaint::kStroke_Style);
  strokePaint.setStrokeCap(SkPaint::kRound_Cap);
  strokePaint.setStrokeJoin(SkPaint::kRound_Join);
  switch (icon) {
    case Icon::play: {
      // play.fill: triângulo com os cantos arredondados.
      const float h = s * 0.82f, w = h * 0.86f;
      SkPathBuilder p;
      p.moveTo(x - w * 0.42f, y - h * 0.5f);
      p.lineTo(x + w * 0.58f, y);
      p.lineTo(x - w * 0.42f, y + h * 0.5f);
      p.close();
      strokePaint.setStrokeWidth(s * 0.12f);
      c.drawPath(p.detach(), fillPaint);
      SkPathBuilder q;
      q.moveTo(x - w * 0.42f, y - h * 0.5f);
      q.lineTo(x + w * 0.58f, y);
      q.lineTo(x - w * 0.42f, y + h * 0.5f);
      q.close();
      c.drawPath(q.detach(), strokePaint);
      break;
    }
    case Icon::stop: {
      const float side = s * 0.74f;
      c.drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x - side / 2, y - side / 2, side, side), s * 0.12f, s * 0.12f), fillPaint);
      break;
    }
    case Icon::gear: {
      // gearshape: engrenagem vazada com o furo no meio.
      const int teeth = 8;
      const float outer = s * 0.52f, inner = s * 0.40f, hole = s * 0.17f;
      SkPathBuilder p;
      for (int i = 0; i < teeth * 4; ++i) {
        const float a = radians(-90.0f + i * (360.0f / (teeth * 4)) - 360.0f / (teeth * 8));
        const bool tooth = (i % 4) == 1 || (i % 4) == 2;
        const float r = tooth ? outer : inner;
        const SkPoint pt{x + std::cos(a) * r, y + std::sin(a) * r};
        if (i == 0) p.moveTo(pt); else p.lineTo(pt);
      }
      p.close();
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.085f));
      c.drawPath(p.detach(), strokePaint);
      c.drawCircle(x, y, hole, strokePaint);
      break;
    }
    case Icon::metronome: {
      // metronome (SF Symbols): triângulo de cantos redondos, base fechada, marca no
      // topo e o pêndulo inclinado, que abre um vão na lateral esquerda ao cruzá-la.
      const float stroke = std::max(1.0f, s * 0.082f);
      const SkPoint apex{x, y - s * 0.518f};
      const SkPoint left{x - s * 0.536f, y + s * 0.428f}, right{x + s * 0.536f, y + s * 0.428f};
      SkPathBuilder body;
      body.moveTo({x, y + s * 0.428f});
      body.arcTo(right, apex, s * 0.075f);
      body.arcTo(apex, left, s * 0.097f);
      body.arcTo(left, right, s * 0.075f);
      body.close();
      const SkRect bounds = SkRect::MakeLTRB(x - s * 0.62f, y - s * 0.62f, x + s * 0.62f, y + s * 0.52f);
      c.saveLayer(bounds, nullptr);
      strokePaint.setStrokeWidth(stroke);
      c.drawPath(body.detach(), strokePaint);
      c.drawLine(x - s * 0.407f, y + s * 0.2f, x + s * 0.407f, y + s * 0.2f, strokePaint);
      c.drawLine(x, y - s * 0.213f, x, y + s * 0.015f, strokePaint);
      const SkPoint armTop{x - s * 0.419f, y - s * 0.227f}, armEnd{x - s * 0.034f, y + s * 0.2f};
      SkPaint gap(strokePaint);
      gap.setStrokeWidth(stroke + s * 0.09f);
      gap.setBlendMode(SkBlendMode::kClear);
      const float t0 = 0.1f, t1 = 0.62f;
      c.drawLine(armTop.x() + (armEnd.x() - armTop.x()) * t0, armTop.y() + (armEnd.y() - armTop.y()) * t0,
                 armTop.x() + (armEnd.x() - armTop.x()) * t1, armTop.y() + (armEnd.y() - armTop.y()) * t1, gap);
      c.drawLine(armTop, armEnd, strokePaint);
      c.restore();
      break;
    }
    case Icon::sliders: {
      // slider.horizontal.3 (medido no Mac): três trilhos de ponta redonda, cada um com um anel vazado
      // (o trilho não passa por dentro) — em cima e embaixo à direita, no meio à esquerda.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.13f));
      strokePaint.setStrokeCap(SkPaint::kRound_Cap);
      const float w = s * 1.02f, gap = s * 0.32f;
      const float knobs[3] = {0.69f, 0.29f, 0.69f};
      const float ringWidth = s * 0.31f, ringHeight = s * 0.27f, ringStroke = std::max(1.0f, s * 0.09f);
      for (int row = 0; row < 3; ++row) {
        const float ly = y + static_cast<float>(row - 1) * gap;
        const float kx = x - w / 2 + w * knobs[row];
        c.drawLine(x - w / 2, ly, kx - ringWidth / 2, ly, strokePaint);
        c.drawLine(kx + ringWidth / 2, ly, x + w / 2, ly, strokePaint);
        SkPaint ring(color);
        ring.setAntiAlias(true);
        ring.setStyle(SkPaint::kStroke_Style);
        ring.setStrokeWidth(ringStroke);
        c.drawOval(SkRect::MakeXYWH(kx - (ringWidth - ringStroke) / 2, ly - (ringHeight - ringStroke) / 2, ringWidth - ringStroke,
                                    ringHeight - ringStroke),
                   ring);
      }
      break;
    }
    case Icon::chevronDown: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.2f));
      SkPathBuilder p;
      p.moveTo(x - s * 0.38f, y - s * 0.18f);
      p.lineTo(x, y + s * 0.2f);
      p.lineTo(x + s * 0.38f, y - s * 0.18f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::downloadCircle: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.08f));
      c.drawCircle(x, y, s * 0.45f, strokePaint);
      c.drawLine(x, y - s * 0.22f, x, y + s * 0.2f, strokePaint);
      SkPathBuilder p;
      p.moveTo(x - s * 0.16f, y + s * 0.04f);
      p.lineTo(x, y + s * 0.2f);
      p.lineTo(x + s * 0.16f, y + s * 0.04f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::plus:
    case Icon::minus: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.12f));
      c.drawLine(x - s * 0.38f, y, x + s * 0.38f, y, strokePaint);
      if (icon == Icon::plus) c.drawLine(x, y - s * 0.38f, x, y + s * 0.38f, strokePaint);
      break;
    }
    case Icon::xmark: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.12f));
      c.drawLine(x - s * 0.3f, y - s * 0.3f, x + s * 0.3f, y + s * 0.3f, strokePaint);
      c.drawLine(x + s * 0.3f, y - s * 0.3f, x - s * 0.3f, y + s * 0.3f, strokePaint);
      break;
    }
    case Icon::checkmark: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.13f));
      SkPathBuilder p;
      p.moveTo(x - s * 0.34f, y + s * 0.02f);
      p.lineTo(x - s * 0.08f, y + s * 0.28f);
      p.lineTo(x + s * 0.36f, y - s * 0.3f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::lock: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.1f));
      c.drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x - s * 0.32f, y - s * 0.05f, s * 0.64f, s * 0.48f), s * 0.08f, s * 0.08f), fillPaint);
      SkPathBuilder p;
      p.moveTo(x - s * 0.2f, y - s * 0.05f);
      p.lineTo(x - s * 0.2f, y - s * 0.2f);
      p.arcTo(SkRect::MakeXYWH(x - s * 0.2f, y - s * 0.42f, s * 0.4f, s * 0.44f), 180, 180, false);
      p.lineTo(x + s * 0.2f, y - s * 0.05f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::star: {
      SkPathBuilder p;
      for (int i = 0; i < 10; ++i) {
        const float a = radians(-90.0f + i * 36.0f);
        const float r = (i % 2 == 0) ? s * 0.48f : s * 0.2f;
        const SkPoint pt{x + std::cos(a) * r, y + std::sin(a) * r};
        if (i == 0) p.moveTo(pt); else p.lineTo(pt);
      }
      p.close();
      c.drawPath(p.detach(), fillPaint);
      break;
    }
    case Icon::pencil: {
      // pencil (SF Symbols): corpo inclinado com a ponta afinada e a borracha separada.
      const SkPoint tip{x - s * 0.40f, y + s * 0.41f}, end{x + s * 0.195f, y - s * 0.18f};
      const float len = SkPoint::Distance(tip, end);
      const SkPoint dir{(end.x() - tip.x()) / len, (end.y() - tip.y()) / len};
      const SkPoint n{-dir.y(), dir.x()};
      const float hw = std::max(0.6f, s * 0.056f), taper = s * 0.17f;
      const SkPoint neck{tip.x() + dir.x() * taper, tip.y() + dir.y() * taper};
      SkPathBuilder p;
      p.moveTo(tip);
      p.lineTo({neck.x() + n.x() * hw, neck.y() + n.y() * hw});
      p.lineTo({end.x() + n.x() * hw, end.y() + n.y() * hw});
      p.lineTo({end.x() - n.x() * hw, end.y() - n.y() * hw});
      p.lineTo({neck.x() - n.x() * hw, neck.y() - n.y() * hw});
      p.close();
      c.drawPath(p.detach(), fillPaint);
      c.drawCircle(end, hw, fillPaint);
      c.drawCircle(x + s * 0.30f, y - s * 0.29f, std::max(0.6f, s * 0.068f), fillPaint);
      break;
    }
    case Icon::trash: {
      // trash (SF Symbols): tampa com a alça, corpo afinando para baixo e três frisos.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.075f));
      c.drawLine(x - s * 0.43f, y - s * 0.36f, x + s * 0.43f, y - s * 0.36f, strokePaint);
      SkPathBuilder handle;
      handle.moveTo(x - s * 0.19f, y - s * 0.36f);
      handle.lineTo(x - s * 0.19f, y - s * 0.5f);
      handle.lineTo(x + s * 0.19f, y - s * 0.5f);
      handle.lineTo(x + s * 0.19f, y - s * 0.36f);
      c.drawPath(handle.detach(), strokePaint);
      SkPathBuilder body;
      body.moveTo(x - s * 0.35f, y - s * 0.3f);
      body.lineTo(x - s * 0.29f, y + s * 0.4f);
      body.quadTo(x - s * 0.28f, y + s * 0.47f, x - s * 0.2f, y + s * 0.47f);
      body.lineTo(x + s * 0.2f, y + s * 0.47f);
      body.quadTo(x + s * 0.28f, y + s * 0.47f, x + s * 0.29f, y + s * 0.4f);
      body.lineTo(x + s * 0.35f, y - s * 0.3f);
      c.drawPath(body.detach(), strokePaint);
      for (const float dx : {-0.13f, 0.0f, 0.13f}) c.drawLine(x + s * dx, y - s * 0.14f, x + s * dx * 0.92f, y + s * 0.33f, strokePaint);
      break;
    }
    case Icon::folder: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.08f));
      c.drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(x - s * 0.45f, y - s * 0.3f, x + s * 0.45f, y + s * 0.34f), s * 0.07f, s * 0.07f), strokePaint);
      break;
    }
    case Icon::pianokeys: {
      // pianokeys: quatro teclas brancas cheias; as pretas e as divisões são recortes.
      const SkRect frame = SkRect::MakeLTRB(x - s * 0.56f, y - s * 0.47f, x + s * 0.56f, y + s * 0.47f);
      c.saveLayer(frame.makeOutset(1, 1), nullptr);
      c.drawRRect(SkRRect::MakeRectXY(frame, s * 0.2f, s * 0.2f), fillPaint);
      SkPaint cut;
      cut.setAntiAlias(true);
      cut.setBlendMode(SkBlendMode::kClear);
      const float key = frame.width() / 4;
      for (int i = 1; i < 4; ++i) {
        const float kx = frame.left() + key * static_cast<float>(i);
        c.drawRect(SkRect::MakeLTRB(kx - s * 0.04f, frame.top(), kx + s * 0.04f, frame.bottom()), cut);
        c.drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(kx - key * 0.3f, frame.top() - 1, kx + key * 0.3f, frame.top() + frame.height() * 0.58f),
                                        s * 0.05f, s * 0.05f), cut);
      }
      c.restore();
      break;
    }
    case Icon::musicNoteHouse: {
      // music.note.house: telhado largo com a chaminé, paredes e a nota dentro.
      const float h = s * 1.1f;
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.1f));
      SkPathBuilder roof;
      roof.moveTo(x - h * 0.6f, y + h * 0.04f);
      roof.lineTo(x, y - h * 0.52f);
      roof.lineTo(x + h * 0.6f, y + h * 0.04f);
      c.drawPath(roof.detach(), strokePaint);
      SkPathBuilder walls;
      walls.moveTo(x - h * 0.43f, y - h * 0.1f);
      walls.lineTo(x - h * 0.43f, y + h * 0.42f);
      walls.quadTo(x - h * 0.43f, y + h * 0.5f, x - h * 0.35f, y + h * 0.5f);
      walls.lineTo(x + h * 0.35f, y + h * 0.5f);
      walls.quadTo(x + h * 0.43f, y + h * 0.5f, x + h * 0.43f, y + h * 0.42f);
      walls.lineTo(x + h * 0.43f, y - h * 0.1f);
      c.drawPath(walls.detach(), strokePaint);
      c.drawLine(x + h * 0.33f, y - h * 0.22f, x + h * 0.33f, y - h * 0.42f, strokePaint);
      c.save();
      c.rotate(-20, x - h * 0.15f, y + h * 0.2f);
      c.drawOval(SkRect::MakeXYWH(x - h * 0.24f, y + h * 0.13f, h * 0.18f, h * 0.14f), fillPaint);
      c.restore();
      strokePaint.setStrokeWidth(std::max(0.8f, s * 0.07f));
      c.drawLine(x - h * 0.08f, y + h * 0.19f, x - h * 0.06f, y - h * 0.07f, strokePaint);
      c.drawLine(x - h * 0.06f, y - h * 0.07f, x + h * 0.1f, y - h * 0.01f, strokePaint);
      break;
    }
    case Icon::recordCircle: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.1f));
      c.drawCircle(x, y, s * 0.46f, strokePaint);
      c.drawCircle(x, y, s * 0.22f, fillPaint);
      break;
    }
    case Icon::loopArrows: {
      // arrow.triangle.2.circlepath: dois arcos; as setas nas pontas de fora apontam no sentido do giro.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.1f));
      strokePaint.setStrokeCap(SkPaint::kButt_Cap);
      const float radius = s * 0.44f;
      const SkRect ring = SkRect::MakeXYWH(x - radius, y - radius, radius * 2, radius * 2);
      SkPathBuilder top;
      top.addArc(ring, 196, 140);
      c.drawPath(top.detach(), strokePaint);
      SkPathBuilder bottom;
      bottom.addArc(ring, 16, 140);
      c.drawPath(bottom.detach(), strokePaint);
      // Seta: triângulo com a base no fim do arco (336° e 156°), a ponta descendo (direita) ou subindo (esquerda).
      auto head = [&](float angle) {
        const float a = radians(angle);
        const SkPoint base{x + std::cos(a) * radius, y + std::sin(a) * radius};
        const SkPoint along{-std::sin(a), std::cos(a)};  // sentido horário na tela
        const SkPoint across{std::cos(a), std::sin(a)};
        const float half = s * 0.17f, length = s * 0.24f;
        SkPathBuilder arrow;
        arrow.moveTo({base.x() + across.x() * half, base.y() + across.y() * half});
        arrow.lineTo({base.x() - across.x() * half, base.y() - across.y() * half});
        arrow.lineTo({base.x() + along.x() * length, base.y() + along.y() * length});
        arrow.close();
        c.drawPath(arrow.detach(), fillPaint);
      };
      head(336);
      head(156);
      break;
    }
    case Icon::musicNote: {
      // music.note: cabeça cheia, haste e a bandeira larga inclinada.
      c.save();
      c.rotate(-18, x - s * 0.16f, y + s * 0.33f);
      c.drawOval(SkRect::MakeXYWH(x - s * 0.32f, y + s * 0.19f, s * 0.32f, s * 0.28f), fillPaint);
      c.restore();
      c.drawRect(SkRect::MakeLTRB(x - s * 0.07f, y - s * 0.4f, x + s * 0.01f, y + s * 0.34f), fillPaint);
      SkPathBuilder flag;
      flag.moveTo(x - s * 0.07f, y - s * 0.4f);
      flag.lineTo(x + s * 0.27f, y - s * 0.5f);
      flag.quadTo(x + s * 0.32f, y - s * 0.51f, x + s * 0.32f, y - s * 0.46f);
      flag.lineTo(x + s * 0.32f, y - s * 0.3f);
      flag.quadTo(x + s * 0.32f, y - s * 0.26f, x + s * 0.28f, y - s * 0.25f);
      flag.lineTo(x + s * 0.01f, y - s * 0.18f);
      flag.close();
      c.drawPath(flag.detach(), fillPaint);
      break;
    }
    case Icon::musicNoteList: {
      // music.note.list (medido no Mac): três linhas iguais de ponta redonda, a nota de bandeira larga
      // logo depois; o desenho fica abaixo do centro, como o símbolo no meio do texto.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.09f));
      strokePaint.setStrokeCap(SkPaint::kRound_Cap);
      for (const float line : {-0.235f, -0.053f, 0.13f})
        c.drawLine(x - s * 0.46f, y + s * line, x - s * 0.02f, y + s * line, strokePaint);
      c.save();
      c.rotate(-20, x + s * 0.073f, y + s * 0.424f);
      c.drawOval(SkRect::MakeXYWH(x + s * (0.073f - 0.175f), y + s * (0.424f - 0.145f), s * 0.35f, s * 0.29f), fillPaint);
      c.restore();
      c.drawRect(SkRect::MakeLTRB(x + s * 0.146f, y - s * 0.38f, x + s * 0.246f, y + s * 0.42f), fillPaint);
      SkPathBuilder flag;
      flag.moveTo(x + s * 0.146f, y - s * 0.375f);
      flag.lineTo(x + s * 0.52f, y - s * 0.418f);
      flag.quadTo(x + s * 0.57f, y - s * 0.425f, x + s * 0.57f, y - s * 0.375f);
      flag.lineTo(x + s * 0.57f, y - s * 0.2f);
      flag.quadTo(x + s * 0.57f, y - s * 0.16f, x + s * 0.53f, y - s * 0.155f);
      flag.lineTo(x + s * 0.246f, y - s * 0.07f);
      flag.close();
      c.drawPath(flag.detach(), fillPaint);
      break;
    }
    case Icon::repeatArrows: {
      // repeat: o laço retangular com a seta para a direita em cima e para a esquerda embaixo.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.085f));
      const float w = s * 0.42f, h = s * 0.27f, round = s * 0.16f;
      SkPathBuilder top;
      top.moveTo(x - w, y + s * 0.06f);
      top.lineTo(x - w, y - h + round);
      top.quadTo(x - w, y - h, x - w + round, y - h);
      top.lineTo(x + w - s * 0.04f, y - h);
      c.drawPath(top.detach(), strokePaint);
      SkPathBuilder topHead;
      topHead.moveTo(x + w - s * 0.16f, y - h - s * 0.13f);
      topHead.lineTo(x + w, y - h);
      topHead.lineTo(x + w - s * 0.16f, y - h + s * 0.13f);
      c.drawPath(topHead.detach(), strokePaint);
      SkPathBuilder bottom;
      bottom.moveTo(x + w, y - s * 0.06f);
      bottom.lineTo(x + w, y + h - round);
      bottom.quadTo(x + w, y + h, x + w - round, y + h);
      bottom.lineTo(x - w + s * 0.04f, y + h);
      c.drawPath(bottom.detach(), strokePaint);
      SkPathBuilder bottomHead;
      bottomHead.moveTo(x - w + s * 0.16f, y + h - s * 0.13f);
      bottomHead.lineTo(x - w, y + h);
      bottomHead.lineTo(x - w + s * 0.16f, y + h + s * 0.13f);
      c.drawPath(bottomHead.detach(), strokePaint);
      break;
    }
    case Icon::grip: {
      // line.3.horizontal
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.085f));
      for (const float line : {-0.27f, 0.0f, 0.27f}) c.drawLine(x - s * 0.42f, y + s * line, x + s * 0.42f, y + s * line, strokePaint);
      break;
    }
    case Icon::micFill:
    case Icon::micSlash: {
      // mic.fill / mic.slash.fill: cápsula cheia, o arco do suporte e o pé.
      const bool slash = icon == Icon::micSlash;
      // A folga da barra é recortada só do ícone (numa camada), não do fundo do botão.
      if (slash) {
        const SkRect bounds = SkRect::MakeXYWH(x - s, y - s, s * 2, s * 2);
        c.saveLayer(&bounds, nullptr);
      }
      const float w = s * 0.34f, h = s * 0.56f;
      const SkRect capsuleRect = SkRect::MakeXYWH(x - w / 2, y - s * 0.5f, w, h);
      c.drawRRect(SkRRect::MakeRectXY(capsuleRect, w / 2, w / 2), fillPaint);
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.085f));
      SkPathBuilder arc;
      arc.addArc(SkRect::MakeXYWH(x - s * 0.3f, y - s * 0.32f, s * 0.6f, s * 0.6f), 0, 180);
      c.drawPath(arc.detach(), strokePaint);
      c.drawLine(x, y + s * 0.28f, x, y + s * 0.44f, strokePaint);
      c.drawLine(x - s * 0.16f, y + s * 0.44f, x + s * 0.16f, y + s * 0.44f, strokePaint);
      if (slash) {
        // A barra cortando, com uma folga dos dois lados (como o SF Symbol).
        SkPaint gap(SkColor4f{0, 0, 0, 0});
        gap.setAntiAlias(true);
        gap.setStyle(SkPaint::kStroke_Style);
        gap.setStrokeCap(SkPaint::kRound_Cap);
        gap.setBlendMode(SkBlendMode::kClear);
        gap.setStrokeWidth(s * 0.2f);
        c.drawLine(x - s * 0.36f, y - s * 0.44f, x + s * 0.36f, y + s * 0.44f, gap);
        strokePaint.setStrokeWidth(std::max(1.0f, s * 0.09f));
        c.drawLine(x - s * 0.36f, y - s * 0.44f, x + s * 0.36f, y + s * 0.44f, strokePaint);
        c.restore();
      }
      break;
    }
    case Icon::cameraFilters: {
      // camera.filters: três círculos que se cruzam.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.08f));
      const float radius = s * 0.25f;
      c.drawCircle(x, y - s * 0.16f, radius, strokePaint);
      c.drawCircle(x - s * 0.15f, y + s * 0.1f, radius, strokePaint);
      c.drawCircle(x + s * 0.15f, y + s * 0.1f, radius, strokePaint);
      break;
    }
    case Icon::cameraRotate: {
      // camera.rotate: o corpo da câmera e duas setas girando dentro.
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.08f));
      const SkRect body = SkRect::MakeXYWH(x - s * 0.5f, y - s * 0.3f, s, s * 0.66f);
      SkPathBuilder outline;
      outline.addRRect(SkRRect::MakeRectXY(body, s * 0.1f, s * 0.1f));
      c.drawPath(outline.detach(), strokePaint);
      c.drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(x - s * 0.16f, y - s * 0.4f, s * 0.32f, s * 0.12f), s * 0.04f, s * 0.04f), fillPaint);
      const float radius = s * 0.17f;
      const SkRect ring = SkRect::MakeXYWH(x - radius, y + s * 0.03f - radius, radius * 2, radius * 2);
      strokePaint.setStrokeCap(SkPaint::kButt_Cap);
      SkPathBuilder top;
      top.addArc(ring, 200, 130);
      c.drawPath(top.detach(), strokePaint);
      SkPathBuilder bottom;
      bottom.addArc(ring, 20, 130);
      c.drawPath(bottom.detach(), strokePaint);
      auto head = [&](float angle, float turn) {
        const float radians = angle * 3.14159265f / 180;
        const SkPoint tip{ring.centerX() + radius * std::cos(radians), ring.centerY() + radius * std::sin(radians)};
        const float along = radians + turn * 3.14159265f / 2;
        const float size = s * 0.1f;
        SkPathBuilder arrow;
        arrow.moveTo(tip.x() + size * std::cos(along), tip.y() + size * std::sin(along));
        arrow.lineTo(tip.x() + size * 0.8f * std::cos(along + 2.2f), tip.y() + size * 0.8f * std::sin(along + 2.2f));
        arrow.lineTo(tip.x() + size * 0.8f * std::cos(along - 2.2f), tip.y() + size * 0.8f * std::sin(along - 2.2f));
        arrow.close();
        c.drawPath(arrow.detach(), fillPaint);
      };
      head(330, 1);
      head(150, 1);
      break;
    }
    case Icon::chevronLeft: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.11f));
      SkPathBuilder p;
      p.moveTo(x + s * 0.12f, y - s * 0.36f);
      p.lineTo(x - s * 0.2f, y);
      p.lineTo(x + s * 0.12f, y + s * 0.36f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::chevronRight: {
      strokePaint.setStrokeWidth(std::max(1.0f, s * 0.11f));
      SkPathBuilder p;
      p.moveTo(x - s * 0.12f, y - s * 0.36f);
      p.lineTo(x + s * 0.2f, y);
      p.lineTo(x - s * 0.12f, y + s * 0.36f);
      c.drawPath(p.detach(), strokePaint);
      break;
    }
    case Icon::checkmarkCircle: {
      SkPaint cut(fillPaint);
      cut.setStyle(SkPaint::kStroke_Style);
      cut.setStrokeCap(SkPaint::kRound_Cap);
      cut.setStrokeJoin(SkPaint::kRound_Join);
      cut.setStrokeWidth(std::max(1.0f, s * 0.11f));
      cut.setColor4f({0, 0, 0, 1});
      cut.setBlendMode(SkBlendMode::kDstOut);
      SkPathBuilder p;
      p.moveTo(x - s * 0.2f, y + s * 0.01f);
      p.lineTo(x - s * 0.05f, y + s * 0.17f);
      p.lineTo(x + s * 0.21f, y - s * 0.16f);
      c.saveLayer(SkRect::MakeXYWH(x - s, y - s, s * 2, s * 2), nullptr);
      c.drawCircle(x, y, s * 0.46f, fillPaint);
      c.drawPath(p.detach(), cut);
      c.restore();
      break;
    }
  }
}

// MARK: botões

Color glassBackground(SkCanvas& c, const SkRect& r, const GlassStyle& style, bool pressed) {
  const SkRRect shape = rounded(r, style.radius);
  const Color tint = style.tint;
  // A sombra acesa (tint 35%, raio 6) fica com quem chama: ShadowLayer em volta do botão inteiro.
  if (style.active) {
    if (style.filled) fillVertical(c, shape, {tint, opacity(tint, 0.72f)});
    else fillVertical(c, shape, {opacity(tint, 0.34f), opacity(tint, 0.09f)});
  } else {
    fillVertical(c, shape, {white(0.075f), white(0.02f)});
  }
  stroke(c, shape, style.active ? opacity(tint, 0.8f) : (style.idleTint ? opacity(tint, 0.28f) : white(0.09f)), 1);
  if (pressed) pressedGlow(c, shape, 0.12f);
  return style.active ? (style.filled ? black(0.82f) : white()) : (style.idleTint ? opacity(tint, 0.9f) : white(0.62f));
}

void glassButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const GlassStyle& style,
                 std::function<void()> tap, std::function<void()> hold, bool enabled, std::optional<Icon> icon, float iconSize) {
  const SkRect layer = r.makeOutset(24, 24);
  if (!enabled) c.saveLayerAlphaf(&layer, 0.45f);
  std::optional<ShadowLayer> glow;
  glow.emplace(c, r, style.active ? opacity(style.tint, 0.35f) : clear(), 6);
  const Color text = glassBackground(c, r, style, enabled && ui.pressed(id));
  float contentTop = r.top();
  float contentHeight = r.height();
  if (style.led) {
    const float total = 3 + 3 + lineHeight(style.size);
    const float top = r.centerY() - total / 2;
    const SkRect led = SkRect::MakeXYWH(r.centerX() - 8, top, 16, 3);
    const Color ledColor = style.active ? style.tint : (style.idleTint ? opacity(style.tint, 0.3f) : white(0.12f));
    if (style.active) shadow(c, capsule(led), style.tint, 5);
    fill(c, capsule(led), ledColor);
    contentTop = top + 6;
    contentHeight = lineHeight(style.size);
  }
  const SkRect content = SkRect::MakeLTRB(r.left() + 4, contentTop, r.right() - 4, contentTop + contentHeight);
  if (icon) {
    drawIcon(c, *icon, {content.centerX(), content.centerY()}, iconSize > 0 ? iconSize : style.size, text);
  } else {
    TextStyle ts;
    ts.size = style.size;
    ts.color = text;
    ts.minScale = 0.5f;
    bk::text(c, label, content, ts);
  }
  glow.reset();
  if (!enabled) c.restore();
  if (enabled) ui.tap(id, r, std::move(tap), std::move(hold));
  else ui.block(r);
}

void moduleKey(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const ModuleKeyStyle& style,
               std::function<void()> tap, std::function<void()> hold, const std::string& detail, bool visible) {
  if (!visible) return;  // View do Config: some, mas o lugar continua
  const SkRRect shape = rounded(r, std::max(5.0f, style.radius));
  const Color tint = style.tint;
  if (style.active) shadow(c, shape, opacity(tint, 0.4f), 5);
  c.save();
  c.clipRRect(shape, true);
  fill(c, r, hex(0x0f1218));
  if (style.active) {
    if (style.filled) fillVertical(c, SkRRect::MakeRect(r), {tint, opacity(tint, 0.72f)});
    else fillVertical(c, SkRRect::MakeRect(r), {opacity(tint, 0.42f), opacity(tint, 0.1f)});
  } else {
    fillVertical(c, SkRRect::MakeRect(r), {white(0.08f), white(0.02f)});
  }
  if (style.led) {
    const Color ledColor = style.active ? (style.filled ? white(0.9f) : tint) : (style.offTint ? *style.offTint : white(0.16f));
    const SkRect led = SkRect::MakeLTRB(r.left() + 3, r.top() + 5, r.left() + 5.5f, r.bottom() - 5);
    if (style.active || style.offTint) shadow(c, capsule(led), ledColor, 3);
    fill(c, capsule(led), ledColor);
  }
  c.restore();
  stroke(c, shape, style.active ? opacity(tint, 0.85f) : white(0.1f), 1);
  if (ui.pressed(id)) pressedGlow(c, shape, 0.15f);
  const Color textColor = style.active ? (style.filled ? black(0.85f) : white()) : white(0.72f);
  const SkRect content = SkRect::MakeLTRB(r.left() + (style.led ? 7 : 3), r.top(), r.right() - 3, r.bottom());
  TextStyle ts;
  ts.size = style.size;
  ts.color = textColor;
  ts.minScale = 0.6f;
  if (detail.empty()) {
    bk::text(c, label, content, ts);
  } else {
    // VStack(spacing: -1) { nome; detalhe (fonte 1 pt menor) }
    const float detailSize = std::max(6.0f, style.size - 1);
    const float h1 = lineHeight(style.size), h2 = lineHeight(detailSize);
    const float total = h1 + h2 - 1;
    const float top = content.centerY() - total / 2;
    bk::text(c, label, SkRect::MakeLTRB(content.left(), top, content.right(), top + h1), ts);
    TextStyle ds = ts;
    ds.size = detailSize;
    bk::text(c, detail, SkRect::MakeLTRB(content.left(), top + h1 - 1, content.right(), top + h1 - 1 + h2), ds);
  }
  ui.tap(id, r, std::move(tap), std::move(hold));
}

void deckButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, const DeckStyle& style,
                std::function<void()> tap, std::function<void()> hold, bool enabled) {
  const SkRect layer = r.makeOutset(24, 24);
  if (!enabled) {
    // .saturation(0).opacity(0.5) do BronzeDeckButtonStyle.
    const float gray[20] = {0.2126f, 0.7152f, 0.0722f, 0, 0, 0.2126f, 0.7152f, 0.0722f, 0, 0,
                            0.2126f, 0.7152f, 0.0722f, 0, 0, 0, 0, 0, 0.5f, 0};
    SkPaint dim;
    dim.setColorFilter(SkColorFilters::Matrix(gray));
    c.saveLayer(&layer, &dim);
  }
  const SkRRect shape = rounded(r, style.radius);
  const bool modern = style.palette != Palette::modOrange;
  const auto colors = paletteColors(style.palette);
  c.save();
  c.clipRRect(shape, true);
  fill(c, r, hex(modern ? 0x151924 : 0x202020));
  if (modern) fillVertical(c, SkRRect::MakeRect(r), {colors[0], colors[1]});
  else fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.top()}, {r.right(), r.bottom()}, {{colors[0], 0}, {colors[1], 1}});
  c.restore();
  stroke(c, shape, style.selected ? white() : opacity(colors[2], modern ? 0.45f : 1.0f), style.selected ? 2 : 1);
  SkRRect inner = shape;
  inner.inset(1, 1);
  strokeBorder(c, inner, white(modern ? 0.10f : 0.06f), 1);
  if (enabled && ui.pressed(id)) pressedGlow(c, shape, 0.15f);
  const bool darkText = style.palette == Palette::bronze || style.palette == Palette::yellow || style.palette == Palette::modOrange;
  TextStyle ts;
  ts.size = style.size;
  ts.color = style.textColor ? *style.textColor : (darkText ? black() : white());
  ts.minScale = 0.65f;
  bk::text(c, label, SkRect::MakeLTRB(r.left() + 3, r.top(), r.right() - 3, r.bottom()), ts);
  if (!enabled) c.restore();
  if (enabled) ui.tap(id, r, std::move(tap), std::move(hold));
  else ui.block(r);
}

void configActionButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label,
                        std::function<void()> tap, ConfigAction kind) {
  const bool pressed = ui.pressed(id);
  std::uint32_t top = 0x322720, bottom = 0x100c0a;
  if (kind == ConfigAction::back) { top = 0xaaa6b0; bottom = 0x77737e; }
  if (kind == ConfigAction::on) { top = 0x38d97b; bottom = 0x087438; }
  if (kind == ConfigAction::off) { top = 0xf15a50; bottom = 0x891c18; }
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  fillGradient(c, shape, {r.left(), r.top()}, {r.right(), r.bottom()},
               {{brightness(hex(top), pressed ? 0.1f : 0), 0}, {brightness(hex(bottom), pressed ? 0.1f : 0), 1}});
  if (kind != ConfigAction::reset) stroke(c, shape, white(0.3f), 1);
  TextStyle style;
  style.size = 15;
  style.color = kind == ConfigAction::back ? black() : kind == ConfigAction::reset ? theme::bronzeLight() : white();
  text(c, label, r, style);
  ui.tap(id, r, std::move(tap));
}

// MARK: painéis

void studioPanel(SkCanvas& c, const SkRect& r, float radius) {
  const SkRRect shape = rounded(r, radius);
  fillVertical(c, shape, {hex(0x171b24), hex(0x0b0d12)});
  stroke(c, shape, white(0.06f), 1);
}

void headerPanel(SkCanvas& c, const SkRect& r, float radius) {
  const SkRRect shape = rounded(r, radius);
  // .background(sheen): contorno claro com sombra preta embaixo; por cima, o painel.
  strokeShadow(c, shape, black(0.45f), 1, 6);
  fill(c, shape, theme::playerPanel());
  stroke(c, shape, white(0.07f), 1);
}

// MARK: medidores

void miniMeter(SkCanvas& c, const SkRect& r, double left, double right) {
  const float laneWidth = std::max(0.0f, (r.width() - 1) / 2);
  const std::vector<Stop> stops = {
      {hex(0x00e568), 0}, {hex(0x79f52a), 0.767f}, {hex(0xffe633), 0.767f}, {hex(0xffe633), 0.883f},
      {hex(0xff981a), 0.883f}, {hex(0xff981a), 1}};
  for (int lane = 0; lane < 2; ++lane) {
    const SkRect laneRect = SkRect::MakeXYWH(r.left() + lane * (laneWidth + 1), r.top(), laneWidth, r.height());
    fill(c, laneRect, black());
    const float height = laneRect.height() * static_cast<float>(MeterDisplay::position(lane == 0 ? left : right));
    if (height > 0) {
      c.save();
      c.clipRect(SkRect::MakeLTRB(laneRect.left(), laneRect.bottom() - height, laneRect.right(), laneRect.bottom()));
      fillGradient(c, SkRRect::MakeRect(laneRect), {laneRect.centerX(), laneRect.bottom()}, {laneRect.centerX(), laneRect.top()}, stops);
      c.restore();
    }
    strokeBorder(c, SkRRect::MakeRect(laneRect), black(0.7f), 0.5f);
  }
}

void liteMeter(SkCanvas& c, const SkRect& r, double left, double right, std::optional<std::uint32_t> tint) {
  const bool clipping = left > 1 || right > 1;
  std::vector<Stop> stops = {
      {hex(0x00e568), 0}, {hex(0x79f52a), 0.767f}, {hex(0xffe633), 0.767f}, {hex(0xffe633), 0.883f},
      {hex(0xff981a), 0.883f}, {clipping ? hex(0xff3e32) : hex(0xff981a), 1}};
  Color lane = black();
  if (tint) {
    // As mesmas cores da chama: a base do timbre, mais funda embaixo, e o fundo da pista tingido.
    const auto palette = firePalette(tint);
    stops = {{palette.outer[2].color, 0}, {palette.outer[1].color, 0.883f}, {clipping ? hex(0xff3e32) : palette.outer[1].color, 1}};
    lane = palette.lane;
  }
  const SkRRect outline = rounded(r, r.width() / 2);
  fill(c, outline, lane);
  const float height = r.height() * static_cast<float>(MeterDisplay::position((left + right) / 2));
  if (height > 0) {
    const SkRect level = SkRect::MakeLTRB(r.left(), r.bottom() - height, r.right(), r.bottom());
    c.save();
    c.clipRRect(outline, true);
    c.clipRRect(rounded(level, std::min(r.width(), height) / 2), true);
    fillGradient(c, SkRRect::MakeRect(r), {r.centerX(), r.bottom()}, {r.centerX(), r.top()}, stops);
    c.restore();
  }
  strokeBorder(c, outline, black(0.7f), 0.5f);
}

void fireMeter(SkCanvas& c, Ui& ui, const SkRect& r, double left, double right, std::optional<std::uint32_t> tint, bool mono) {
  const auto palette = firePalette(tint);
  const double monoPeak = (left + right) / 2;
  const double leftFill = MeterDisplay::position(mono ? monoPeak : left);
  const double rightFill = MeterDisplay::position(mono ? monoPeak : right);
  const double time = ui.time();
  if (leftFill >= 0.002 || rightFill >= 0.002) ui.animate(r.makeOutset(4, 40));
  if (mono) {
    drawFireLane(c, r, leftFill, palette, left > 1 || right > 1, time);
    return;
  }
  const float laneWidth = std::max(1.0f, (r.width() - 1) / 2);
  for (int lane = 0; lane < 2; ++lane) {
    const SkRect laneRect = SkRect::MakeXYWH(r.left() + lane * (laneWidth + 1), r.top(), laneWidth, r.height());
    drawFireLane(c, laneRect, lane == 0 ? leftFill : rightFill, palette, lane == 0 ? left > 1 : right > 1, time + lane * 1.7);
  }
}

// MARK: encoder

void encoder(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, Color tint, double step,
             std::function<void(double)> change, std::function<void()> tap, std::function<void()> hold,
             double origin, bool showsText, const std::string& textValue, bool enabled) {
  const float side = std::max(1.0f, std::min(r.width(), r.height()));
  const int segments = side < 70 ? 17 : 31;
  const double shown = std::min(1.0, std::max(0.0, std::isfinite(value) ? value : 0));
  const bool dragging = ui.pressed(id);
  const SkRect layer = r.makeOutset(side * 0.25f, side * 0.25f);
  if (!enabled) c.saveLayerAlphaf(&layer, 0.4f);
  const SkPoint center{r.centerX(), r.centerY()};
  const float outer = side * 0.48f, inner = side * 0.385f;
  const double low = std::min(origin, shown) - 0.0001, high = std::max(origin, shown) + 0.0001;
  auto ring = [&](bool lit, SkPaint& paint) {
    for (int i = 0; i < segments; ++i) {
      const double t = static_cast<double>(i) / (segments - 1);
      const bool on = t >= low && t <= high;
      if (lit && !on) continue;
      const float angle = radians(static_cast<float>(-240 + t * 300));
      paint.setColor4f(on ? tint : white(0.08f));
      c.drawLine(center.x() + std::cos(angle) * inner, center.y() + std::sin(angle) * inner,
                 center.x() + std::cos(angle) * outer, center.y() + std::sin(angle) * outer, paint);
    }
  };
  SkPaint segment;
  segment.setAntiAlias(true);
  segment.setStyle(SkPaint::kStroke_Style);
  segment.setStrokeCap(SkPaint::kRound_Cap);
  segment.setStrokeWidth(std::max(1.5f, side * 0.03f));
  {
    // Camada do brilho: só os LEDs acesos, desfocados.
    c.saveLayerAlphaf(&layer, dragging ? 0.9f : 0.55f);
    SkPaint glow = segment;
    glow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, std::max(0.5f, side * 0.03f)));  // .blur(radius: side * 0.03)
    ring(true, glow);
    c.restore();
  }
  ring(false, segment);
  const float knobRadius = side * (0.5f - 0.17f);
  const SkRect knob = SkRect::MakeXYWH(center.x() - knobRadius, center.y() - knobRadius, knobRadius * 2, knobRadius * 2);
  const SkRRect knobShape = SkRRect::MakeOval(knob);
  shadow(c, knobShape, black(0.7f), side * 0.04f, 0, side * 0.02f);
  fillRadial(c, knobShape, {knob.left() + knob.width() * 0.35f, knob.top() + knob.height() * 0.3f}, side * 0.4f,
             {{hex(0x2c303a), 0}, {hex(0x0b0d12), 1}});
  stroke(c, knobShape, white(0.09f), 1);
  const float dotAngle = radians(static_cast<float>(-150 + shown * 300));
  const SkPoint dot{center.x() + std::sin(dotAngle) * side * 0.27f, center.y() - std::cos(dotAngle) * side * 0.27f};
  const float dotRadius = side * 0.025f;
  shadow(c, SkRRect::MakeOval(SkRect::MakeXYWH(dot.x() - dotRadius, dot.y() - dotRadius, dotRadius * 2, dotRadius * 2)), tint, 3);
  SkPaint dotPaint(tint);
  dotPaint.setAntiAlias(true);
  c.drawCircle(dot, dotRadius, dotPaint);
  if (showsText && side >= 50) {
    TextStyle ts;
    ts.size = std::max(8.0f, side * 0.12f);
    ts.minScale = 0.45f;
    bk::text(c, textValue, centered(r, side * 0.48f, side * 0.3f), ts);
  }
  if (!enabled) { c.restore(); ui.block(r); return; }
  Gesture gesture;
  gesture.minimumDistance = 6;
  const double start = shown;
  gesture.drag = [change, start, side, step](const DragInfo& info) {
    if (info.phase == DragPhase::ended) return;
    const float dx = info.translation.x(), dy = -info.translation.y();
    const double raw = std::min(1.0, std::max(0.0, start + (dy + dx * 0.4) / std::max(160.0, side * 2.2)));
    const double next = std::min(1.0, std::max(0.0, step > 0 ? std::round(raw / step) * step : raw));
    change(next);
  };
  gesture.tap = std::move(tap);
  gesture.hold = std::move(hold);
  gesture.holdStill = true;  // BronzeEncoder: segurar parado 0,6 s abre o MIDI Learn
  gesture.wheel = [change, shown, step](float dy) {
    const double delta = (step > 0 ? step : 0.01) * (dy > 0 ? 1 : -1);
    change(std::min(1.0, std::max(0.0, shown + delta)));
  };
  ui.add(id, r, std::move(gesture));
}

// MARK: fader dos módulos

void moduleFader(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, double maximum,
                 double levelLeft, double levelRight, std::optional<std::uint32_t> tint, std::uint32_t faderColor,
                 std::function<void(double)> change, std::function<void()> hold, bool dragOnly, std::function<void()> tap,
                 bool lite) {
  // VStack(spacing: 4) { "VOLUME"; fader; dB }
  const float titleHeight = lineHeight(8);
  const float valueHeight = lineHeight(8) + 6;
  TextStyle title;
  title.size = 8;
  title.color = theme::secondary();
  bk::text(c, "VOLUME", SkRect::MakeLTRB(r.left(), r.top(), r.right(), r.top() + titleHeight), title);
  const SkRect area = SkRect::MakeLTRB(r.left(), r.top() + titleHeight + 4, r.right(), r.bottom() - valueHeight - 4);
  // BronzePlayerLayout.mobile ? 54 : 38 — no desktop, 38.
  const float width = std::max(1.0f, std::min(38.0f, area.width() - 2));
  const float laneWidth = width * 0.58f;
  const float handleWidth = std::min(20.0f, laneWidth);
  const float meterWidth = std::min(13.75f, width * 0.375f);
  const float meterGap = std::min(width * 0.11f, std::max(0.0f, width - laneWidth - meterWidth));
  const float handleHeight = std::min(40.0f, area.height() * 0.42f);
  const float travel = std::max(1.0f, area.height() - handleHeight);
  const float contentWidth = laneWidth + meterGap + meterWidth;
  const float left = area.centerX() - contentWidth / 2;
  // Trilho com a linha laranja no meio.
  const float trackWidth = std::min(12.0f, width * 0.22f);
  const float laneCenter = left + laneWidth / 2;
  fill(c, SkRect::MakeXYWH(laneCenter - trackWidth / 2, area.top(), trackWidth, area.height()), hex(0x121314));
  fill(c, SkRect::MakeXYWH(laneCenter - 0.5f, area.top(), 1, area.height()), opacity(swiftui::orange(), 0.45f));
  // Alça na cor de Config › Fader.
  const float y = area.top() + static_cast<float>(1 - value / maximum) * travel;
  const SkRect handle = SkRect::MakeXYWH(laneCenter - handleWidth / 2, y, handleWidth, handleHeight);
  const SkRRect handleShape = rounded(handle, 5);
  fillVertical(c, handleShape, {shade(faderColor, 0.3f), hex(faderColor), shade(faderColor, -0.1f)});
  strokeBorder(c, handleShape, shade(faderColor, -0.45f), 0.8f);
  const float markWidth = std::min(12.0f, std::max(0.0f, handleWidth - 4));
  fill(c, capsule(SkRect::MakeXYWH(handle.centerX() - markWidth / 2, handle.centerY() - 1.5f, markWidth, 3)), hex(0xff6a00));
  // Medidor de fogo (L+R numa pista só); no Modo Lite, o básico, na mesma cor.
  const SkRect meter = SkRect::MakeXYWH(left + laneWidth + meterGap, area.top(), meterWidth, area.height());
  if (lite) liteMeter(c, meter, levelLeft, levelRight, tint);
  else fireMeter(c, ui, meter, levelLeft, levelRight, tint, true);
  // Valor em dB.
  std::string display;
  if (value <= 0) display = "\xE2\x88\x92\xE2\x88\x9E dB";
  else {
    const double db = value <= 0 ? -90 : 36 * value - 36;
    char buffer[32];
    const double shownDb = std::abs(db) < 0.05 ? 0 : db;
    std::snprintf(buffer, sizeof buffer, db >= 0.05 ? "+%.1f dB" : "%.1f dB", shownDb);
    display = buffer;
    if (display[0] == '-') display = "-" + display.substr(1);
  }
  const float textW = textWidth(display, 8) + 10;
  const SkRect badge = SkRect::MakeXYWH(r.centerX() - textW / 2, r.bottom() - valueHeight, textW, valueHeight);
  fill(c, rounded(badge, 4), black());
  stroke(c, rounded(badge, 4), opacity(hex(0x8e8e93), 0.4f), 1);
  TextStyle valueStyle;
  valueStyle.size = 8;
  valueStyle.color = hex(0xd7dce5);
  bk::text(c, display, badge, valueStyle);
  Gesture gesture;
  gesture.drag = [change, area, handleHeight, travel, maximum, dragOnly, value, tap](const DragInfo& info) {
    if (info.phase == DragPhase::ended) return;
    if (dragOnly) {
      // Bronze Drummer: um toque não pula o fader; ele só anda arrastando, a partir de onde está.
      if (info.phase == DragPhase::began && tap) tap();
      change(std::min(maximum, std::max(0.0, value - info.translation.y() / travel * maximum)));
      return;
    }
    const double position = std::min(1.0, std::max(0.0, 1.0 - (info.location.y() - area.top() - handleHeight / 2) / travel));
    change(position * maximum);
  };
  if (dragOnly) {
    gesture.minimumDistance = 6;
    gesture.tap = tap;
    gesture.holdStill = true;
  }
  gesture.hold = std::move(hold);
  gesture.wheel = [change, value, maximum](float dy) {
    change(std::min(maximum, std::max(0.0, value + (dy > 0 ? 0.025 : -0.025))));
  };
  ui.add(id, area, std::move(gesture));
}

// MARK: contorno arco-íris

namespace {

void rainbowStroke(SkCanvas& c, const Ui& ui, const SkRect& r, float radius) {
  const double period = 3.0;
  const double t = std::fmod(ui.time(), period) / period;
  const float alpha = static_cast<float>(0.72 + 0.28 * std::cos(t * 2 * kPi));
  // UIColor.red, .yellow, .green, .cyan, .blue, .purple: as cores fixas do UIKit, não as do sistema.
  const SkColor4f colors[7] = {hex(0xff0000), hex(0xffff00), hex(0x00ff00), hex(0x00ffff), hex(0x0000ff), hex(0x800080), hex(0xff0000)};
  SkGradient gradient(SkGradient::Colors(SkSpan<const SkColor4f>(colors, 7), SkTileMode::kClamp),
                      SkGradient::Interpolation{SkGradient::Interpolation::InPremul::kYes});
  SkMatrix rotation = SkMatrix::RotateDeg(static_cast<float>(t * 360.0), {r.centerX(), r.centerY()});
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(3);
  paint.setShader(SkShaders::SweepGradient({r.centerX(), r.centerY()}, gradient, &rotation));
  paint.setAlphaf(alpha);
  c.drawRRect(rounded(r.makeInset(1.5f, 1.5f), std::max(0.0f, radius - 1.5f)), paint);
}

/// Os pixels já desenhados embaixo do contorno, para o quadro da animação não refazer a tela
/// inteira (a biblioteca com 400 timbres custava 20% de CPU). Só quando esta passada está
/// refazendo o botão inteiro e fora de camadas (saveLayer); senão nada.
sk_sp<SkImage> pixelsUnder(SkCanvas& c, const SkRect& r, SkIRect& device) {
  // Só a parte que aparece (a lista corta os botões nas bordas) e que esta passada está refazendo.
  if (!c.isClipRect()) return nullptr;
  device = c.getTotalMatrix().mapRect(r.makeOutset(1, 1)).roundOut();
  const SkISize base = c.getBaseLayerSize();
  if (!device.intersect(SkIRect::MakeSize(base)) || !device.intersect(c.getDeviceClipBounds())) return nullptr;
  SkPixmap top;
  if (!c.peekPixels(&top) || top.width() != base.width() || top.height() != base.height()) return nullptr;
  SkBitmap copy;
  if (!copy.tryAllocPixels(top.info().makeWH(device.width(), device.height()))) return nullptr;
  if (!top.readPixels(copy.pixmap(), device.left(), device.top())) return nullptr;
  copy.setImmutable();
  return copy.asImage();
}

}  // namespace

void rainbowBorder(SkCanvas& c, Ui& ui, const SkRect& r, float radius) {
  SkIRect device;
  sk_sp<SkImage> under = pixelsUnder(c, r, device);
  rainbowStroke(c, ui, r, radius);
  if (!under) {
    // Sem os pixels de baixo: o próximo quadro refaz o botão inteiro e já guarda os pixels.
    ui.animate(r, 1, 1);
    return;
  }
  // Só o contorno muda: as quatro faixas se redesenham sozinhas (pixels de baixo + contorno).
  auto redraw = [under, device, r, radius](SkCanvas& canvas, const Ui& state) {
    canvas.save();
    const SkMatrix matrix = canvas.getTotalMatrix();
    canvas.resetMatrix();
    canvas.clipIRect(device);
    canvas.drawImage(under, static_cast<float>(device.left()), static_cast<float>(device.top()));
    canvas.setMatrix(matrix);
    rainbowStroke(canvas, state, r, radius);
    canvas.restore();
  };
  const float band = std::max(4.0f, radius);
  ui.animate(SkRect::MakeLTRB(r.left(), r.top(), r.right(), r.top() + band), 1, 1, redraw);
  ui.animate(SkRect::MakeLTRB(r.left(), r.bottom() - band, r.right(), r.bottom()), 1, 1, redraw);
  ui.animate(SkRect::MakeLTRB(r.left(), r.top() + band, r.left() + 4, r.bottom() - band), 1, 1, redraw);
  ui.animate(SkRect::MakeLTRB(r.right() - 4, r.top() + band, r.right(), r.bottom() - band), 1, 1, redraw);
}

}  // namespace bk
