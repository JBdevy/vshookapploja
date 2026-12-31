#include "ui/Gfx.h"

#include "include/core/SkBlurTypes.h"
#include "include/core/SkData.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkSpan.h"
#include "include/effects/SkDashPathEffect.h"
#include "include/effects/SkGradient.h"
#include "include/effects/SkImageFilters.h"

#if defined(__APPLE__)
#include "include/ports/SkFontMgr_mac_ct.h"
#include "include/ports/SkTypeface_mac.h"
#include <CoreText/CoreText.h>
#elif defined(_WIN32)
#include "include/ports/SkTypeface_win.h"
#elif defined(__ANDROID__)
#include "include/ports/SkFontMgr_android_ndk.h"
#include "include/ports/SkFontScanner_FreeType.h"
#endif

#include <algorithm>
#include <cmath>
#include <map>

namespace bk {

sk_sp<SkColorSpace> workingColorSpace() {
  static const sk_sp<SkColorSpace> space = SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB, SkNamedGamut::kDisplayP3);
  return space;
}

SkImageInfo workingInfo(int width, int height) {
  return SkImageInfo::Make(width, height, kBGRA_8888_SkColorType, kPremul_SkAlphaType, workingColorSpace());
}

namespace {

sk_sp<SkFontMgr> gFontManager;
sk_sp<SkTypeface> gTypeface;
std::map<SkUnichar, sk_sp<SkTypeface>> gFallbacks;

SkFontMgr& fontManager() {
  if (!gFontManager) {
#if defined(__APPLE__)
    gFontManager = SkFontMgr_New_CoreText(nullptr);
#elif defined(_WIN32)
    gFontManager = SkFontMgr_New_DirectWrite();
#elif defined(__ANDROID__)
    gFontManager = SkFontMgr_New_AndroidNDK(false, SkFontScanner_Make_FreeType());
#endif
  }
  return *gFontManager;
}

SkFont makeFont(const sk_sp<SkTypeface>& typeface, float size) {
  SkFont font(typeface, size);
  font.setEdging(SkFont::Edging::kAntiAlias);
  font.setSubpixel(true);
  font.setHinting(SkFontHinting::kNone);
  return font;
}

/// O raio do .shadow/.blur do SwiftUI é o próprio sigma do desfoque (medido no Catalyst).
float sigma(float radius) { return std::max(0.01f, radius); }

std::vector<SkUnichar> decode(const std::string& text) {
  std::vector<SkUnichar> out;
  out.reserve(text.size());
  const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
  std::size_t index = 0;
  while (index < text.size()) {
    const unsigned char lead = bytes[index];
    SkUnichar value = 0;
    int extra = 0;
    if (lead < 0x80) { value = lead; }
    else if ((lead >> 5) == 0x6) { value = lead & 0x1f; extra = 1; }
    else if ((lead >> 4) == 0xe) { value = lead & 0x0f; extra = 2; }
    else if ((lead >> 3) == 0x1e) { value = lead & 0x07; extra = 3; }
    else { ++index; continue; }
    if (index + extra >= text.size()) break;
    for (int i = 1; i <= extra; ++i) value = (value << 6) | (bytes[index + i] & 0x3f);
    index += 1 + extra;
    out.push_back(value);
  }
  return out;
}

std::string encode(const std::vector<SkUnichar>& codepoints) {
  std::string out;
  for (SkUnichar c : codepoints) {
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) { out += static_cast<char>(0xc0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3f)); }
    else if (c < 0x10000) {
      out += static_cast<char>(0xe0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (c & 0x3f));
    } else {
      out += static_cast<char>(0xf0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3f)); out += static_cast<char>(0x80 | (c & 0x3f));
    }
  }
  return out;
}

sk_sp<SkTypeface> typefaceFor(SkUnichar c) {
  if (gTypeface && makeFont(gTypeface, 12).unicharToGlyph(c) != 0) return gTypeface;
  auto found = gFallbacks.find(c);
  if (found != gFallbacks.end()) return found->second;
  sk_sp<SkTypeface> fallback;
#if defined(__APPLE__)
  // A mesma fonte de reserva que o CoreText do app do Mac escolhe para a fonte atual (ex.: as frações ⅓ ⅔ ⅗).
  if (CTFontRef base = gTypeface ? SkTypeface_GetCTFontRef(gTypeface.get()) : nullptr) {
    const std::uint32_t scalar = static_cast<std::uint32_t>(c);
    if (CFStringRef string = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(&scalar), sizeof scalar, kCFStringEncodingUTF32LE, false)) {
      if (CTFontRef font = CTFontCreateForString(base, string, CFRangeMake(0, CFStringGetLength(string)))) {
        fallback = SkMakeTypefaceFromCTFont(font);
        CFRelease(font);
      }
      CFRelease(string);
    }
    if (fallback && makeFont(fallback, 12).unicharToGlyph(c) == 0) fallback.reset();
  }
#endif
  if (!fallback) fallback = fontManager().matchFamilyStyleCharacter(nullptr, SkFontStyle::Bold(), nullptr, 0, c);
  if (!fallback) fallback = gTypeface;
  gFallbacks[c] = fallback;
  return fallback;
}

struct Glyph {
  sk_sp<SkTypeface> typeface;
  SkGlyphID id;
  float advance;
};

struct Shaped {
  std::vector<Glyph> glyphs;
  float width = 0;
};

Shaped shape(const std::vector<SkUnichar>& codepoints, float size, float tracking) {
  Shaped result;
  result.glyphs.reserve(codepoints.size());
  for (SkUnichar c : codepoints) {
    auto typeface = typefaceFor(c);
    SkFont font = makeFont(typeface, size);
    SkGlyphID id = font.unicharToGlyph(c);
    float advance = 0;
    font.getWidths(SkSpan<const SkGlyphID>(&id, 1), SkSpan<SkScalar>(&advance, 1));
    result.glyphs.push_back({typeface, id, advance + tracking});
    result.width += advance + tracking;
  }
  // O .tracking do SwiftUI também põe o espaço depois da última letra: o texto centrado sai meio tracking para a
  // esquerda (medido nos títulos dos cartões do editor).
  return result;
}

void drawShaped(SkCanvas& c, const Shaped& shaped, float x, float baseline, float size, const SkPaint& paint) {
  std::size_t index = 0;
  float pen = x;
  while (index < shaped.glyphs.size()) {
    const auto typeface = shaped.glyphs[index].typeface;
    std::vector<SkGlyphID> ids;
    std::vector<SkPoint> positions;
    while (index < shaped.glyphs.size() && shaped.glyphs[index].typeface == typeface) {
      ids.push_back(shaped.glyphs[index].id);
      positions.push_back({pen, baseline});
      pen += shaped.glyphs[index].advance;
      ++index;
    }
    c.drawGlyphs(SkSpan<const SkGlyphID>(ids), SkSpan<const SkPoint>(positions), {0, 0}, makeFont(typeface, size), paint);
  }
}

SkFontMetrics metrics(float size) {
  SkFontMetrics m{};
  makeFont(gTypeface, size).getMetrics(&m);
  return m;
}

sk_sp<SkShader> linear(SkPoint from, SkPoint to, const std::vector<Stop>& stops) {
  std::vector<SkColor4f> colors;
  std::vector<float> positions;
  for (const auto& stop : stops) { colors.push_back(stop.color); positions.push_back(stop.location); }
  SkPoint points[2] = {from, to};
  SkGradient gradient(SkGradient::Colors(SkSpan<const SkColor4f>(colors), SkSpan<const float>(positions), SkTileMode::kClamp),
                      SkGradient::Interpolation{SkGradient::Interpolation::InPremul::kYes});
  return SkShaders::LinearGradient(points, gradient);
}

std::vector<Stop> even(std::initializer_list<Color> colors) {
  std::vector<Stop> stops;
  const auto count = colors.size();
  std::size_t index = 0;
  for (const auto& color : colors) {
    stops.push_back({color, count < 2 ? 0.0f : static_cast<float>(index) / static_cast<float>(count - 1)});
    ++index;
  }
  return stops;
}

SkPaint fillPaint(Color color) {
  SkPaint paint(color);
  paint.setAntiAlias(true);
  return paint;
}

} // namespace

namespace {

struct GamutMatrices {
  double toP3[3][3];    // sRGB linear → P3 linear
  double fromP3[3][3];  // P3 linear → sRGB linear
  GamutMatrices() {
    auto invert = [](const double m[3][3], double out[3][3]) {
      const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                         m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
      out[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det;
      out[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det;
      out[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det;
      out[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det;
      out[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det;
      out[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det;
      out[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det;
      out[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det;
      out[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det;
    };
    double srgb[3][3], p3[3][3], srgbInv[3][3], p3Inv[3][3];
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) {
        srgb[r][c] = SkNamedGamut::kSRGB.vals[r][c];
        p3[r][c] = SkNamedGamut::kDisplayP3.vals[r][c];
      }
    invert(srgb, srgbInv);
    invert(p3, p3Inv);
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) {
        toP3[r][c] = fromP3[r][c] = 0;
        for (int k = 0; k < 3; ++k) {
          toP3[r][c] += p3Inv[r][k] * srgb[k][c];
          fromP3[r][c] += srgbInv[r][k] * p3[k][c];
        }
      }
  }
};

const GamutMatrices& gamut() {
  static const GamutMatrices matrices;
  return matrices;
}

// Curva do sRGB, simétrica para valores fora de 0...1.
double decodeSRGB(double v) {
  const double a = std::abs(v);
  const double l = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
  return v < 0 ? -l : l;
}

double encodeSRGB(double v) {
  const double a = std::abs(v);
  const double e = a <= 0.0031308 ? a * 12.92 : 1.055 * std::pow(a, 1.0 / 2.4) - 0.055;
  return v < 0 ? -e : e;
}

Color convert(Color color, const double m[3][3]) {
  const double l[3] = {decodeSRGB(color.fR), decodeSRGB(color.fG), decodeSRGB(color.fB)};
  float out[3];
  for (int r = 0; r < 3; ++r) out[r] = static_cast<float>(encodeSRGB(m[r][0] * l[0] + m[r][1] * l[1] + m[r][2] * l[2]));
  return {out[0], out[1], out[2], color.fA};
}

}  // namespace

Color toWorking(Color color) { return convert(color, gamut().toP3); }
Color fromWorking(Color color) { return convert(color, gamut().fromP3); }

Color brightness(Color color, float amount) {
  Color w = toWorking(color);
  w.fR = std::clamp(w.fR + amount, 0.0f, 1.0f);
  w.fG = std::clamp(w.fG + amount, 0.0f, 1.0f);
  w.fB = std::clamp(w.fB + amount, 0.0f, 1.0f);
  return fromWorking(w);
}

Color saturation(Color color, float amount) {
  Color w = toWorking(color);
  const float luma = w.fR * 0.2126f + w.fG * 0.7152f + w.fB * 0.0722f;
  auto channel = [&](float v) { return std::clamp(luma + (v - luma) * amount, 0.0f, 1.0f); };
  return fromWorking({channel(w.fR), channel(w.fG), channel(w.fB), color.fA});
}

Color grayscale(Color color) {
  const Color w = toWorking(color);
  const float luma = std::clamp(w.fR * 0.2126f + w.fG * 0.7152f + w.fB * 0.0722f, 0.0f, 1.0f);
  return {luma, luma, luma, color.fA};
}

Color shade(std::uint32_t value, float amount) {
  const float target = amount > 0 ? 1.0f : 0.0f;
  const float t = std::abs(amount);
  Color base = hex(value);
  auto mix = [&](float channel) { return channel + (target - channel) * t; };
  return {mix(base.fR), mix(base.fG), mix(base.fB), 1};
}

Color systemAccent() {
#if defined(__APPLE__)
  // Cor de destaque escolhida nos Ajustes do Mac (aparência escura): -1 grafite, 0 vermelho,
  // 1 laranja, 2 amarelo, 3 verde, 5 roxo, 6 rosa; sem a chave = azul (ou multicor).
  Boolean exists = false;
  const CFIndex accent = CFPreferencesGetAppIntegerValue(CFSTR("AppleAccentColor"), kCFPreferencesAnyApplication, &exists);
  if (exists) {
    switch (accent) {
      case -1: return hex(0x8c8c8c);
      case 0: return hex(0xff5257);
      case 1: return hex(0xf7821b);
      case 2: return hex(0xffc600);
      case 3: return hex(0x62ba46);
      case 5: return hex(0xa550a7);
      case 6: return hex(0xf74f9e);
      default: break;
    }
  }
#endif
  return hex(0x0a84ff);
}

SkRRect rounded(const SkRect& r, float radius) {
  const float limit = std::min(r.width(), r.height()) * 0.5f;
  const float value = std::max(0.0f, std::min(radius, limit));
  return SkRRect::MakeRectXY(r, value, value);
}

SkRRect capsule(const SkRect& r) {
  const float radius = std::min(r.width(), r.height()) * 0.5f;
  return SkRRect::MakeRectXY(r, radius, radius);
}

SkRect centered(const SkRect& in, float w, float h) {
  return SkRect::MakeXYWH(in.centerX() - w * 0.5f, in.centerY() - h * 0.5f, w, h);
}

void fill(SkCanvas& c, const SkRRect& shape, Color color) { c.drawRRect(shape, fillPaint(color)); }
void fill(SkCanvas& c, const SkRect& shape, Color color) { c.drawRect(shape, fillPaint(color)); }
void fill(SkCanvas& c, const SkPath& shape, Color color) { c.drawPath(shape, fillPaint(color)); }

void fillVertical(SkCanvas& c, const SkRRect& shape, std::initializer_list<Color> colors) {
  fillVertical(c, shape, even(colors));
}

void fillVertical(SkCanvas& c, const SkRRect& shape, const std::vector<Stop>& stops) {
  const auto& r = shape.rect();
  fillGradient(c, shape, {r.centerX(), r.top()}, {r.centerX(), r.bottom()}, stops);
}

void fillGradient(SkCanvas& c, const SkRRect& shape, SkPoint from, SkPoint to, const std::vector<Stop>& stops) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setDither(true);  // como o Catalyst (16 bits): sem faixas no degradê
  paint.setShader(linear(from, to, stops));
  c.drawRRect(shape, paint);
}

void fillGradient(SkCanvas& c, const SkPath& shape, SkPoint from, SkPoint to, const std::vector<Stop>& stops) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setDither(true);  // como o Catalyst (16 bits): sem faixas no degradê
  paint.setShader(linear(from, to, stops));
  c.drawPath(shape, paint);
}

void fillRadial(SkCanvas& c, const SkRRect& shape, SkPoint center, float radius, const std::vector<Stop>& stops) {
  std::vector<SkColor4f> colors;
  std::vector<float> positions;
  for (const auto& stop : stops) { colors.push_back(stop.color); positions.push_back(stop.location); }
  SkGradient gradient(SkGradient::Colors(SkSpan<const SkColor4f>(colors), SkSpan<const float>(positions), SkTileMode::kClamp),
                      SkGradient::Interpolation{SkGradient::Interpolation::InPremul::kYes});
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setDither(true);
  paint.setShader(SkShaders::RadialGradient(center, std::max(0.01f, radius), gradient));
  c.drawRRect(shape, paint);
}

void stroke(SkCanvas& c, const SkRRect& shape, Color color, float width) {
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  c.drawRRect(shape, paint);
}

void stroke(SkCanvas& c, const SkPath& path, Color color, float width, bool round) {
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  if (round) { paint.setStrokeCap(SkPaint::kRound_Cap); paint.setStrokeJoin(SkPaint::kRound_Join); }
  c.drawPath(path, paint);
}

void strokeBorder(SkCanvas& c, const SkRRect& shape, Color color, float width) {
  SkRRect inner = shape;
  inner.inset(width * 0.5f, width * 0.5f);
  stroke(c, inner, color, width);
}

void dashedStroke(SkCanvas& c, const SkRRect& shape, Color color, float width, float on, float off) {
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  const float intervals[2] = {on, off};
  paint.setPathEffect(SkDashPathEffect::Make(SkSpan<const SkScalar>(intervals, 2), 0));
  c.drawRRect(shape, paint);
}

void shadow(SkCanvas& c, const SkRRect& shape, Color color, float radius, float dx, float dy) {
  if (color.fA <= 0.001f) return;
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma(radius)));
  SkRRect moved = shape;
  moved.offset(dx, dy);
  c.drawRRect(moved, paint);
}

void shadow(SkCanvas& c, const SkPath& shape, Color color, float radius, float dx, float dy) {
  if (color.fA <= 0.001f) return;
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma(radius)));
  c.save();
  c.translate(dx, dy);
  c.drawPath(shape, paint);
  c.restore();
}

ShadowLayer::ShadowLayer(SkCanvas& c, const SkRect& bounds, Color color, float radius, float dx, float dy) : canvas_(c) {
  if (color.fA <= 0.001f) return;
  SkPaint paint;
  paint.setImageFilter(SkImageFilters::DropShadow(dx, dy, sigma(radius), sigma(radius), color, nullptr, nullptr));
  const float margin = sigma(radius) * 3 + std::max(std::abs(dx), std::abs(dy));
  const SkRect area = bounds.makeOutset(margin, margin);
  c.saveLayer(&area, &paint);
  open_ = true;
}

ShadowLayer::~ShadowLayer() {
  if (open_) canvas_.restore();
}

void shadowVertical(SkCanvas& c, const SkRRect& shape, const std::vector<Stop>& stops, float radius) {
  // .shadow de uma forma com degradê: a sombra segue a opacidade de cada ponto do degradê.
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setDither(true);
  const auto& r = shape.rect();
  paint.setShader(linear({r.centerX(), r.top()}, {r.centerX(), r.bottom()}, stops));
  paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma(radius)));
  c.drawRRect(shape, paint);
}

void strokeShadow(SkCanvas& c, const SkRRect& shape, Color color, float width, float radius) {
  if (color.fA <= 0.001f) return;
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma(radius)));
  c.drawRRect(shape, paint);
}

void line(SkCanvas& c, SkPoint a, SkPoint b, Color color, float width, bool round) {
  SkPaint paint(color);
  paint.setAntiAlias(true);
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(width);
  if (round) paint.setStrokeCap(SkPaint::kRound_Cap);
  c.drawLine(a, b, paint);
}

void image(SkCanvas& c, const sk_sp<SkImage>& picture, const SkRect& box, bool fit) {
  if (!picture) return;
  const float sx = box.width() / static_cast<float>(picture->width());
  const float sy = box.height() / static_cast<float>(picture->height());
  const float scale = fit ? std::min(sx, sy) : std::max(sx, sy);
  const float w = picture->width() * scale, h = picture->height() * scale;
  const SkRect target = SkRect::MakeXYWH(box.centerX() - w * 0.5f, box.centerY() - h * 0.5f, w, h);
  c.save();
  if (!fit) c.clipRect(box, true);
  c.drawImageRect(picture, target, SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
  c.restore();
}

std::string gFontFile;

const std::string& fontFile() { return gFontFile; }

void loadFonts(const std::string& fontFile) {
  gFontFile = fontFile;
  gTypeface = fontManager().makeFromFile(fontFile.c_str());
  if (!gTypeface) gTypeface = fontManager().legacyMakeTypeface(nullptr, SkFontStyle::Bold());
  gFallbacks.clear();
}

namespace {
sk_sp<SkTypeface> systemFace(bool bold) {
  static sk_sp<SkTypeface> regular, emphasized;
  auto& slot = bold ? emphasized : regular;
  if (slot) return slot;
#if defined(__APPLE__)
  if (CTFontRef base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, 13, nullptr)) {
    CTFontRef font = base;
    if (bold) {
      // Semibold (peso 0,3), o do título dos alertas do macOS.
      const float weight = 0.3f;
      CFNumberRef number = CFNumberCreate(nullptr, kCFNumberFloatType, &weight);
      const void* traitKeys[] = {kCTFontWeightTrait};
      const void* traitValues[] = {number};
      CFDictionaryRef traits = CFDictionaryCreate(nullptr, traitKeys, traitValues, 1, &kCFTypeDictionaryKeyCallBacks,
                                                  &kCFTypeDictionaryValueCallBacks);
      const void* keys[] = {kCTFontTraitsAttribute};
      const void* values[] = {traits};
      CFDictionaryRef attributes = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks,
                                                      &kCFTypeDictionaryValueCallBacks);
      CTFontDescriptorRef descriptor = CTFontCopyFontDescriptor(base);
      CTFontDescriptorRef semibold = CTFontDescriptorCreateCopyWithAttributes(descriptor, attributes);
      font = CTFontCreateWithFontDescriptor(semibold, 13, nullptr);
      CFRelease(semibold);
      CFRelease(descriptor);
      CFRelease(attributes);
      CFRelease(traits);
      CFRelease(number);
      CFRelease(base);
    }
    if (font != nullptr) {
      slot = SkMakeTypefaceFromCTFont(font);
      CFRelease(font);
    }
  }
#elif defined(_WIN32)
  slot = fontManager().legacyMakeTypeface("Segoe UI", bold ? SkFontStyle(600, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant)
                                                           : SkFontStyle::Normal());
#endif
  if (!slot) slot = fontManager().legacyMakeTypeface(nullptr, bold ? SkFontStyle::Bold() : SkFontStyle::Normal());
  if (!slot) slot = gTypeface;
  return slot;
}
/// .system(design: .monospaced): o SF Mono do sistema no peso pedido (o arquivo é variável).
sk_sp<SkTypeface> monoFace(int weight) {
  static std::map<int, sk_sp<SkTypeface>> faces;
  auto& slot = faces[weight];
  if (slot) return slot;
  const SkFontStyle style(weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant);
#if defined(__APPLE__)
  if (auto file = fontManager().makeFromFile("/System/Library/Fonts/SFNSMono.ttf")) {
    const SkFontArguments::VariationPosition::Coordinate coordinate{SkSetFourByteTag('w', 'g', 'h', 't'), static_cast<float>(weight)};
    SkFontArguments arguments;
    arguments.setVariationDesignPosition({&coordinate, 1});
    slot = file->makeClone(arguments);
    if (!slot) slot = file;
  }
  if (!slot) slot = fontManager().legacyMakeTypeface("Menlo", style);
#elif defined(_WIN32)
  slot = fontManager().legacyMakeTypeface("Consolas", style);
#endif
  if (!slot) slot = fontManager().legacyMakeTypeface(nullptr, style);
  if (!slot) slot = gTypeface;
  return slot;
}
}  // namespace

FaceScope::FaceScope(Face face) : previous_(gTypeface) {
  if (face == Face::monoSemibold || face == Face::monoBold) gTypeface = monoFace(face == Face::monoBold ? 700 : 600);
  else if (face != Face::app) gTypeface = systemFace(face == Face::systemBold);
}

FaceScope::~FaceScope() { gTypeface = previous_; }

float lineHeight(float size) {
  const auto m = metrics(size);
  return m.fDescent - m.fAscent;
}

float textWidth(const std::string& utf8, float size, float tracking) {
  return shape(decode(utf8), size, tracking).width;
}

namespace {

/// Quebra em até `lines` linhas por palavra (Text com lineLimit(2) do Mac).
std::vector<std::vector<SkUnichar>> wrap(const std::vector<SkUnichar>& text, float size, float tracking, float width, int lines) {
  std::vector<std::vector<SkUnichar>> out;
  std::vector<SkUnichar> current;
  std::vector<SkUnichar> word;
  auto flushWord = [&]() {
    if (word.empty()) return;
    std::vector<SkUnichar> attempt = current;
    if (!attempt.empty()) attempt.push_back(' ');
    attempt.insert(attempt.end(), word.begin(), word.end());
    if (current.empty() || shape(attempt, size, tracking).width <= width || static_cast<int>(out.size()) == lines - 1) {
      current = attempt;
    } else {
      out.push_back(current);
      current = word;
    }
    word.clear();
  };
  for (SkUnichar c : text) {
    if (c == '\n') {
      // Quebra de linha do texto (parágrafos): fecha a linha atual, mesmo vazia.
      flushWord();
      out.push_back(current);
      current.clear();
    } else if (c == ' ') {
      flushWord();
    } else {
      word.push_back(c);
    }
  }
  flushWord();
  if (!current.empty()) out.push_back(current);
  return out;
}

std::vector<SkUnichar> truncated(const std::vector<SkUnichar>& text, float size, float tracking, float width) {
  if (shape(text, size, tracking).width <= width) return text;
  std::vector<SkUnichar> base = text;
  while (!base.empty()) {
    base.pop_back();
    std::vector<SkUnichar> attempt = base;
    while (!attempt.empty() && attempt.back() == ' ') attempt.pop_back();
    attempt.push_back(0x2026);
    if (shape(attempt, size, tracking).width <= width) return attempt;
  }
  return {0x2026};
}

} // namespace

std::vector<std::string> wrappedLines(const std::string& utf8, float size, float width, int lines) {
  std::vector<std::string> out;
  if (utf8.empty() || !gTypeface) return out;
  for (const auto& row : wrap(decode(utf8), size, 0, std::max(1.0f, width), lines)) out.push_back(encode(row));
  return out;
}

float pushOutWidth(const std::string& utf8, float size, float width, int lines) {
  const auto rows = wrappedLines(utf8, size, width, lines);
  if (rows.size() < 2) return width;
  auto trim = [](std::string text) {
    while (!text.empty() && text.back() == ' ') text.pop_back();
    return text;
  };
  if (trim(rows.back()).find(' ') != std::string::npos) return width;
  // Joga a última palavra da linha anterior para baixo, se o número de linhas não mudar.
  const std::string previous = trim(rows[rows.size() - 2]);
  const auto cut = previous.rfind(' ');
  if (cut == std::string::npos) return width;
  const float narrower = shape(decode(previous.substr(0, cut)), size, 0).width + 0.5f;
  return wrappedLines(utf8, size, narrower, lines).size() == rows.size() ? narrower : width;
}

float textHeight(const std::string& utf8, float size, float width, int lines) {
  if (utf8.empty() || !gTypeface) return 0;
  const auto rows = wrap(decode(utf8), size, 0, std::max(1.0f, width), lines);
  return lineHeight(size) * static_cast<float>(rows.size());
}

void text(SkCanvas& c, const std::string& utf8, const SkRect& box, const TextStyle& style) {
  if (utf8.empty() || !gTypeface) return;
  const auto codepoints = decode(utf8);
  float size = style.size;
  std::vector<std::vector<SkUnichar>> rows;
  const float available = std::max(1.0f, box.width());
  if (style.lines <= 1) {
    const float natural = shape(codepoints, size, style.tracking).width;
    if (natural > available) {
      // A largura não cresce exatamente na proporção do tamanho: reduz mais um pouco até caber.
      const float smallest = style.size * style.minScale;
      size = std::max(smallest, size * available / natural);
      while (size > smallest && shape(codepoints, size, style.tracking).width > available) size = std::max(smallest, size * 0.98f);
    }
    rows.push_back(truncated(codepoints, size, style.tracking, available));
  } else {
    rows = wrap(codepoints, size, style.tracking, available, style.lines);
    float widest = 0;
    for (const auto& row : rows) widest = std::max(widest, shape(row, size, style.tracking).width);
    if (widest > available) {
      size = std::max(style.size * style.minScale, size * available / widest);
      rows = wrap(codepoints, size, style.tracking, available, style.lines);
    }
    for (auto& row : rows) row = truncated(row, size, style.tracking, available);
  }
  const auto m = metrics(size);
  const float rowHeight = m.fDescent - m.fAscent;
  const float total = rowHeight * static_cast<float>(rows.size()) + style.lineSpacing * static_cast<float>(rows.size() - 1);
  float top = box.centerY() - total * 0.5f;
  SkPaint paint(style.color);
  paint.setAntiAlias(true);
  float block = 0;
  if (style.leadingLines && rows.size() > 1)
    for (const auto& row : rows) block = std::max(block, shape(row, size, style.tracking).width);
  for (const auto& row : rows) {
    const auto shaped = shape(row, size, style.tracking);
    const float width = block > 0 ? block : shaped.width;
    float x = box.left();
    if (style.align == Align::center) x = box.centerX() - width * 0.5f;
    else if (style.align == Align::trailing) x = box.right() - width;
    const float baseline = top - m.fAscent;
    if (style.shadowColor.fA > 0.001f && style.shadowRadius > 0) {
      SkPaint glow(style.shadowColor);
      glow.setAntiAlias(true);
      glow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, sigma(style.shadowRadius)));
      drawShaped(c, shaped, x, baseline, size, glow);
    }
    drawShaped(c, shaped, x, baseline, size, paint);
    top += rowHeight + style.lineSpacing;
  }
}

void textRuns(SkCanvas& c, const std::vector<std::pair<std::string, Color>>& runs, const SkRect& box, float size, Align align) {
  if (!gTypeface) return;
  std::vector<Shaped> shapedRuns;
  float total = 0;
  for (const auto& run : runs) {
    shapedRuns.push_back(shape(decode(run.first), size, 0));
    total += shapedRuns.back().width;
  }
  float scaled = size;
  if (total > box.width() && total > 0) {
    scaled = size * box.width() / total;
    total = 0;
    shapedRuns.clear();
    for (const auto& run : runs) {
      shapedRuns.push_back(shape(decode(run.first), scaled, 0));
      total += shapedRuns.back().width;
    }
  }
  const auto m = metrics(scaled);
  const float baseline = box.centerY() - (m.fDescent - m.fAscent) * 0.5f - m.fAscent;
  float x = box.left();
  if (align == Align::center) x = box.centerX() - total * 0.5f;
  else if (align == Align::trailing) x = box.right() - total;
  for (std::size_t index = 0; index < runs.size(); ++index) {
    SkPaint paint(runs[index].second);
    paint.setAntiAlias(true);
    drawShaped(c, shapedRuns[index], x, baseline, scaled, paint);
    x += shapedRuns[index].width;
  }
}

} // namespace bk
