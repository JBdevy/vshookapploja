#include "ui/DrummerScreen.h"

#include "ui/EditorKit.h"

#include "include/core/SkPathBuilder.h"
#include "include/core/SkPixmap.h"
#include "include/effects/SkGradient.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace bk {

using namespace bk::drummer;
using editor::configTab;

namespace {

constexpr int kMaster = Kit::masterIndex;
constexpr int kPedal = Kit::hihatPedalIndex;
constexpr std::uint32_t kYellow = 0xffd400;

double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() / 1000.0; }

juce::String utf8(const std::string& text) { return juce::String::fromUTF8(text.c_str(), static_cast<int>(text.size())); }

std::string upper(const std::string& text) { return utf8(text).toUpperCase().toStdString(); }

juce::var deepCopy(const juce::var& value) { return value.isVoid() ? juce::var() : juce::JSON::parse(juce::JSON::toString(value, true)); }

TextStyle style(float size, Color color = white(), Align align = Align::center, float minScale = 1, int lines = 1) {
  TextStyle out;
  out.size = size;
  out.color = color;
  out.align = align;
  out.minScale = minScale;
  out.lines = lines;
  return out;
}

sk_sp<SkShader> linearShader(SkPoint from, SkPoint to, std::initializer_list<Color> colors) {
  std::vector<SkColor4f> list(colors);
  SkPoint points[2] = {from, to};
  SkGradient gradient(SkGradient::Colors(SkSpan<const SkColor4f>(list), SkTileMode::kClamp),
                      SkGradient::Interpolation{SkGradient::Interpolation::InPremul::kYes});
  return SkShaders::LinearGradient(points, gradient);
}

/// Degradê dos menus do Drummer (tipo da peça, tela, +): e8ad70 → c8874a.
void bronzeGradient(SkCanvas& c, const SkRRect& shape) { fillVertical(c, shape, {hex(0xe8ad70), hex(0xc8874a)}); }

/// Camada com opacidade (o .opacity do SwiftUI num grupo).
class Fade {
public:
  Fade(SkCanvas& c, float alpha) : canvas_(c), open_(alpha < 0.999f) {
    if (open_) canvas_.saveLayerAlphaf(nullptr, alpha);
  }
  ~Fade() {
    if (open_) canvas_.restore();
  }
  Fade(const Fade&) = delete;
  Fade& operator=(const Fade&) = delete;

private:
  SkCanvas& canvas_;
  bool open_;
};

const char* effectTitle(int effect) {
  static const char* titles[] = {"Envelope", "EQ", "Compressor", "Reverb", "Delay"};
  return titles[effect];
}

Palette effectPalette(int effect) {
  static const Palette palettes[] = {Palette::bronze, Palette::cyan, Palette::yellow, Palette::green, Palette::purple};
  return palettes[effect];
}

PresetKind effectKind(int effect) {
  static const PresetKind kinds[] = {PresetKind::envelope, PresetKind::equalizer, PresetKind::compressor, PresetKind::reverb, PresetKind::delay};
  return kinds[effect];
}

// BronzeDrummerEnvelope: faixas dos tempos (ms) e a escala logarítmica do gráfico.
constexpr double kAttack[2] = {0, 1000}, kDecay[2] = {1, 5000}, kSustainTime[2] = {0, 5000}, kRelease[2] = {1, 10000};
double envelopeFraction(double value, const double range[2]) { return std::log(1 + value - range[0]) / std::log(1 + range[1] - range[0]); }
double envelopeValue(double fraction, const double range[2]) {
  const double f = std::clamp(fraction, 0.0, 1.0);
  return range[0] + std::exp(f * std::log(1 + range[1] - range[0])) - 1;
}

/// BronzeVelocityInputs.moving: o ponto anda entre os vizinhos, sem cruzar.
std::vector<int> movingInput(std::vector<int> inputs, int point, int value) {
  if (inputs.size() != 5) inputs = {0, 32, 64, 96, 127};
  const int low = point == 0 ? 0 : inputs[static_cast<std::size_t>(point - 1)];
  const int high = point == 4 ? 127 : inputs[static_cast<std::size_t>(point + 1)];
  inputs[static_cast<std::size_t>(point)] = std::min(high, std::max(low, value));
  return inputs;
}

double easeOut(double t) {
  t = std::clamp(t, 0.0, 1.0);
  return 1 - (1 - t) * (1 - t);
}

double easeInOut(double t) {
  t = std::clamp(t, 0.0, 1.0);
  return t < 0.5 ? 2 * t * t : 1 - std::pow(-2 * t + 2, 2) / 2;
}

/// Onde cada canal fica na foto do kit (1942 × 809): centro e raios da elipse. Na ordem do desenho:
/// os de trás primeiro, bumbo e surdos embaixo, pratos por cima.
struct KitSpot {
  Category category;
  float x, y, rx, ry;
};
constexpr KitSpot kKitSpots[] = {
    {Category::kick, 967, 495, 158, 155},  {Category::surdo1, 1256, 459, 128, 141}, {Category::surdo2, 1511, 473, 128, 139},
    {Category::tom1, 785, 265, 88, 79},    {Category::tom2, 961, 259, 77, 71},      {Category::tom3, 1134, 260, 87, 80},
    {Category::fx2, 335, 405, 103, 53},    {Category::snare1, 719, 405, 123, 75},   {Category::hihat, 482, 257, 124, 28},
    {Category::extra1, 609, 90, 163, 37},  {Category::extra2, 945, 68, 115, 22},    {Category::fx3, 1434, 115, 186, 58},
};

/// Logo do Bronze Drummer: bumbo com baquetas cruzadas.
void drumLogo(SkCanvas& c, const SkRect& box) {
  const float side = std::min(box.width(), box.height());
  const SkPoint center{box.centerX(), box.centerY()};
  const SkRect drum = SkRect::MakeXYWH(center.x() - side * 0.36f, center.y() - side * 0.36f, side * 0.72f, side * 0.72f);
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setShader(linearShader({drum.left(), drum.top()}, {drum.right(), drum.bottom()}, {hex(0xf4c98a), hex(0xcd7f32), hex(0x6f3518)}));
  c.drawOval(drum, paint);
  fill(c, SkRRect::MakeOval(drum.makeInset(side * 0.08f, side * 0.08f)), hex(0x17120d));
  stroke(c, SkRRect::MakeOval(drum.makeInset(side * 0.15f, side * 0.15f)), opacity(hex(0xcd7f32), 0.6f), 1);
  for (const float direction : {-1.0f, 1.0f}) {
    const SkPoint from{center.x() - direction * side * 0.5f, center.y() + side * 0.42f};
    const SkPoint tip{center.x() + direction * side * 0.42f, center.y() - side * 0.5f};
    line(c, from, tip, hex(0xf6e3c6), side * 0.07f, true);
    fill(c, SkRRect::MakeOval(SkRect::MakeXYWH(tip.x() - side * 0.06f, tip.y() - side * 0.06f, side * 0.12f, side * 0.12f)), hex(0xf6e3c6));
  }
}

/// Texto com degradê vertical (o "BRONZE" do logo).
void gradientText(SkCanvas& c, const std::string& value, const SkRect& box, TextStyle textStyle, std::initializer_list<Color> colors) {
  c.saveLayer(&box, nullptr);
  textStyle.color = white();
  text(c, value, box, textStyle);
  SkPaint paint;
  paint.setBlendMode(SkBlendMode::kSrcIn);
  paint.setShader(linearShader({box.left(), box.top()}, {box.left(), box.bottom()}, colors));
  c.drawRect(box, paint);
  c.restore();
}

/// Foto da peça (BronzeDrumPieceArt); o Master mostra o ícone dos faders.
void pieceArt(SkCanvas& c, const AppModel& model, const Channel& channel, int index, const SkRect& box) {
  if (!channel.family()) {
    drawIcon(c, Icon::sliders, {box.centerX(), box.centerY()}, 70, theme::bronzeLight());
    return;
  }
  if (const auto name = channel.pieceImage(index))
    if (auto picture = drummerImage(model, *name)) image(c, picture, box, true);
}

/// Botão cinza do deck com um ícone no lugar do texto (‹ › e a lixeira).
void iconDeckButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, Icon icon, float size, Palette palette,
                    std::function<void()> tap, bool enabled = true) {
  DeckStyle deck;
  deck.palette = palette;
  deckButton(c, ui, id, r, "", deck, std::move(tap), {}, enabled);
  Fade fade(c, enabled ? 1 : 0.5f);
  drawIcon(c, icon, {r.centerX(), r.centerY()}, size, white());
}

}  // namespace

// MARK: imagens

sk_sp<SkImage> drummerImage(const AppModel& model, const std::string& name) {
  static std::map<std::string, sk_sp<SkImage>> cache;
  if (auto it = cache.find(name); it != cache.end()) return it->second;
  sk_sp<SkImage> picture;
  const auto file = model.drummerImageFile(name);
  if (file.existsAsFile()) {
    auto loaded = juce::ImageFileFormat::loadFrom(file);
    if (loaded.isValid()) {
      loaded = loaded.convertedToFormat(juce::Image::ARGB);
      const juce::Image::BitmapData data(loaded, juce::Image::BitmapData::readOnly);
      const auto info = SkImageInfo::Make(loaded.getWidth(), loaded.getHeight(), kJuceColorType, kPremul_SkAlphaType);
      picture = SkImages::RasterFromPixmapCopy(SkPixmap(info, data.data, static_cast<std::size_t>(data.lineStride)));
    }
  }
  cache[name] = picture;
  return picture;
}

// MARK: tela

DrummerScreen::DrummerScreen(AppModel& model, juce::Component& parent, Host host)
    : model_(model),
      host_(std::move(host)),
      effects_(model, {host_.openAlert, [](const std::string&) {}, host_.openKnob, [] {}, host_.openMenu, [](PromptRequest) {},
                       [](int) { return std::string(); }, [] { return 2; }}),
      nameField_(parent, host_.redraw) {
  nameField_.onChange = [this] { if (host_.redraw) host_.redraw(); };
  nameField_.onEscape = [this] { closeSave(); if (host_.redraw) host_.redraw(); };
  nameField_.onReturn = [this] {
    if (!saveKind_) return;
    const auto name = utf8(nameField_.text()).trim().toStdString();
    if (!presets::isReservedName(name, *saveKind_)) confirmSave(*saveKind_, name);
    if (host_.redraw) host_.redraw();
  };
}

void DrummerScreen::open(int module) {
  module_ = module;
  tab_ = Tab::mixer;
  selected_ = 0;
  effect_ = Effect::envelope;
  showPieceMenu_ = false;
  presetListKind_.reset();
  closeSave();
  presetHeld_.reset();
  velocityMapping_.reset();
  stopCapture();
  envelopeDrag_.reset();
  padDown_ = false;
  padReleased_ = -1;
  litAt_.clear();
  litSerial_ = model_.lastDrummerHit().serial;
  pieceScroll_ = presetScroll_ = 0;
  // Tela aberta: os medidores do mixer seguem este módulo e as peças são conferidas de novo.
  model_.setDrummerScreen(module);
}

bool DrummerScreen::escape() {
  if (velocityMapping_) { velocityMapping_.reset(); return true; }
  if (saveKind_) { closeSave(); return true; }
  if (presetListKind_) { presetHeld_.reset(); presetListKind_.reset(); return true; }
  if (showPieceMenu_) { showPieceMenu_ = false; return true; }
  return false;
}

drummer::Kit DrummerScreen::kit() const {
  const auto* value = model_.drummerKit(module_);
  return value ? *value : Kit();
}

drummer::Channel DrummerScreen::channel(int index) const {
  // Só o canal: copiar o kit inteiro para cada faixa do mixer pesava em todo quadro.
  const auto* value = model_.drummerKit(module_);
  return value ? value->at(index) : Kit().at(index);
}

void DrummerScreen::editChannel(int index, const std::function<void(Channel&)>& change) {
  model_.editDrummerChannel(module_, index, change);
}

int DrummerScreen::pieceIndex() const { return selected_ == kPedal ? Kit::hihatIndex : selected_; }

void DrummerScreen::select(int index) {
  if (selected_ == index) return;
  // O Edit Map é outro a cada peça: a captura da anterior para.
  stopCapture();
  selected_ = index;
  // O Master tem só EQ, Compressor e Reverb.
  if (index == kMaster && (effect_ == Effect::envelope || effect_ == Effect::delay)) effect_ = Effect::equalizer;
}

void DrummerScreen::setTab(Tab tab) {
  tab_ = tab;
  if (tab == Tab::editMap) return;
  stopCapture();
  // O HiHat Pedal só existe no Edit Map: fora dele a seleção volta para o Hihat.
  if (selected_ > kMaster) select(Kit::hihatIndex);
}

void DrummerScreen::stopCapture() {
  if (capturing_) model_.stopDrummerCapture();
  capturing_ = false;
}

void DrummerScreen::step(int direction) {
  const int index = pieceIndex();
  const int count = static_cast<int>(channel(index).catalogPieces().size());
  if (count == 0) return;
  editChannel(index, [direction, count](Channel& value) {
    value.piece = (value.piece + direction + count) % count;
    value.refreshPieceKey();
  });
}

bool DrummerScreen::effectEnabled() const {
  const auto value = channel(selected_);
  switch (effect_) {
    case Effect::envelope: return value.envelope.enabled;
    case Effect::equalizer: return editor::flag(value.equalizer, "enabled", false);
    case Effect::compressor: return editor::flag(value.compressor, "enabled", false);
    case Effect::reverb: return editor::flag(value.reverb, "enabled", false);
    case Effect::delay: return editor::flag(value.delay, "enabled", false);
  }
  return false;
}

void DrummerScreen::setEffectEnabled(bool enabled) {
  const auto effect = effect_;
  editChannel(selected_, [effect, enabled](Channel& value) {
    // Os objetos dos efeitos são divididos com o kit salvo e os presets: muda sempre uma cópia.
    auto toggled = [enabled](const juce::var& part) {
      auto copy = deepCopy(part);
      if (auto* object = copy.getDynamicObject()) object->setProperty("enabled", enabled);
      return copy;
    };
    switch (effect) {
      case Effect::envelope: value.envelope.enabled = enabled; break;
      case Effect::equalizer: value.equalizer = toggled(value.equalizer); break;
      case Effect::compressor: value.compressor = toggled(value.compressor); break;
      case Effect::reverb: value.reverb = toggled(value.reverb); break;
      case Effect::delay: value.delay = toggled(value.delay); break;
    }
  });
}

void DrummerScreen::openPresets(PresetKind kind) {
  presetHeld_.reset();
  presetScroll_ = 0;
  presetListKind_ = kind;
}

void DrummerScreen::openSave(PresetKind kind) {
  saveKind_ = kind;
  nameField_.show(presets::defaultName(kind), "Nome do preset");
}

void DrummerScreen::closeSave() {
  saveKind_.reset();
  nameField_.hide();
}

void DrummerScreen::confirmSave(PresetKind kind, const std::string& name) {
  if (name.empty()) return;
  closeSave();
  if (!model_.drummerPresetExists(name, kind)) {
    storePreset(kind, name);
    return;
  }
  AlertOverlay alert;
  alert.title = "J\xC3\xA1 existe um preset com esse nome";
  alert.message = "\xE2\x80\x9C" + name + "\xE2\x80\x9D j\xC3\xA1 est\xC3\xA1 salvo. Quer salvar por cima ou criar outro com o pr\xC3\xB3ximo n\xC3\xBAmero?";
  alert.buttons.push_back({"Salvar por cima", AlertButton::Role::normal, [this, kind, name] { storePreset(kind, name); }});
  alert.buttons.push_back({"Criar outro", AlertButton::Role::normal,
                           [this, kind, name] { storePreset(kind, model_.nextDrummerPresetName(name, kind)); }});
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  if (host_.openAlert) host_.openAlert(alert);
}

void DrummerScreen::storePreset(PresetKind kind, const std::string& name) {
  Preset preset;
  preset.kind = kind;
  preset.name = name;
  if (kind == PresetKind::kit) {
    // O kit inteiro: vira o preset atual do módulo e fica salvo (verde).
    auto value = kit();
    value.presetName = name;
    // Preset novo sorteia a foto da bateria; salvar por cima mantém a foto que ele já tinha.
    std::optional<std::string> previous;
    for (const auto& item : model_.drummerPresets(PresetKind::kit))
      if (sameName(item.name, name)) {
        if (item.kit) previous = item.kit->image;
        break;
      }
    value.image = previous ? previous : std::optional<std::string>(Kit::randomPhoto(value.image));
    preset.kit = value;
    model_.storeDrummerPreset(preset);
    model_.editDrummerKit(module_, [&](Kit& current) { current = value; });
    model_.saveDrummer(module_);
    return;
  }
  if (kind == PresetKind::map) {
    preset.map = kit().mappings();
    model_.storeDrummerPreset(preset);
    model_.editDrummerKit(module_, [&](Kit& current) { current.mapPresetName = name; });
    return;
  }
  const auto value = channel(selected_);
  switch (kind) {
    case PresetKind::envelope: preset.envelope = value.envelope; break;
    case PresetKind::equalizer: preset.equalizer = deepCopy(value.equalizer); break;
    case PresetKind::compressor: preset.compressor = deepCopy(value.compressor); break;
    case PresetKind::reverb: preset.reverb = deepCopy(value.reverb); break;
    case PresetKind::delay: preset.delay = deepCopy(value.delay); break;
    default: return;
  }
  model_.storeDrummerPreset(preset);
  editChannel(selected_, [kind, name](Channel& current) {
    auto names = current.presetNames.value_or(std::map<std::string, std::string>{});
    names[presetKindKey(kind)] = name;
    current.presetNames = names;
  });
}

void DrummerScreen::applyPreset(const Preset& preset) {
  if (preset.kind == PresetKind::kit) {
    if (!preset.kit) return;
    auto value = preset.kit->migrated();
    if (static_cast<int>(value.channels.size()) != Kit::channelCount) return;
    value.presetName = preset.name;
    // O mapa (Edit Map) é do controlador de quem toca: trocar de kit não apaga.
    const auto current = kit();
    value.setMappings(current.mappings());
    value.mapPresetName = current.mapPresetName;
    model_.editDrummerKit(module_, [&](Kit& kitValue) { kitValue = value; });
    model_.saveDrummer(module_);
    return;
  }
  if (preset.kind == PresetKind::map) {
    if (!preset.map) return;
    model_.editDrummerKit(module_, [&](Kit& kitValue) {
      kitValue.setMappings(*preset.map);
      kitValue.mapPresetName = preset.name;
    });
    return;
  }
  // Efeito do canal: aplicar mantém o ON/OFF que o canal já tinha.
  switch (preset.kind) {
    case PresetKind::envelope: if (!preset.envelope) return; break;
    case PresetKind::equalizer: if (preset.equalizer.isVoid()) return; break;
    case PresetKind::compressor: if (preset.compressor.isVoid()) return; break;
    case PresetKind::reverb: if (preset.reverb.isVoid()) return; break;
    case PresetKind::delay: if (preset.delay.isVoid()) return; break;
    default: return;
  }
  editChannel(selected_, [&preset](Channel& value) {
    auto keepingOn = [](const juce::var& part, const juce::var& current) {
      auto copy = deepCopy(part);
      if (auto* object = copy.getDynamicObject()) object->setProperty("enabled", editor::flag(current, "enabled", false));
      return copy;
    };
    switch (preset.kind) {
      case PresetKind::envelope: {
        auto envelope = *preset.envelope;
        envelope.enabled = value.envelope.enabled;
        value.envelope = envelope;
        break;
      }
      case PresetKind::equalizer: value.equalizer = equalizerFrom(keepingOn(preset.equalizer, value.equalizer)); break;
      case PresetKind::compressor: value.compressor = compressorFrom(keepingOn(preset.compressor, value.compressor)); break;
      case PresetKind::reverb: value.reverb = reverbFrom(keepingOn(preset.reverb, value.reverb)); break;
      case PresetKind::delay: value.delay = delayFrom(keepingOn(preset.delay, value.delay)); break;
      default: break;
    }
    auto names = value.presetNames.value_or(std::map<std::string, std::string>{});
    names[presetKindKey(preset.kind)] = preset.name;
    value.presetNames = names;
  });
}

void DrummerScreen::openPan(int index) {
  if (index == kPedal || !host_.openKnob) return;
  select(index);
  auto focus = std::make_shared<KnobFocus>();
  focus->label = "Pan " + channel(index).name;
  focus->tint = theme::bronzeLight();
  focus->step = 0.01;
  focus->read = [this, index] { return (channel(index).pan.value_or(0) + 1) / 2; };
  focus->write = [this, index](double value) {
    const double next = std::clamp(value, 0.0, 1.0) * 2 - 1;
    editChannel(index, [next](Channel& current) { current.pan = std::abs(next) < 0.01 ? 0.0 : next; });
  };
  focus->format = [](double value) { return panText(std::clamp(value, 0.0, 1.0) * 2 - 1); };
  host_.openKnob(focus);
}

void DrummerScreen::openTuner() {
  if (!host_.openKnob) return;
  const int index = selected_;
  auto focus = std::make_shared<KnobFocus>();
  focus->label = "Tuner";
  focus->tint = hex(0xf0ad66);
  focus->step = 1.0 / 240;
  // -12 a +12 semitons no knob (0 a 1), em passos de 0,1 semitom; perto do zero encaixa no zero.
  focus->read = [this, index] { return (channel(index).envelope.pitch.value_or(0) + 12) / 24; };
  focus->write = [this, index](double value) {
    const double next = -12 + std::clamp(value, 0.0, 1.0) * 24;
    const double rounded = std::round(next * 10) / 10;
    editChannel(index, [rounded](Channel& current) { current.envelope.pitch = std::abs(rounded) < 0.05 ? 0.0 : rounded; });
  };
  focus->format = [](double value) { return Envelope::pitchText(-12 + std::clamp(value, 0.0, 1.0) * 24); };
  tuner_ = focus;
  host_.openKnob(focus);
}

// MARK: desenho

void DrummerScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  if (model_.drummerKit(module_) == nullptr) {
    // Um SF2 entrou no módulo (backup, preset): o Drummer dele fechou.
    juce::MessageManager::callAsync([close = host_.close] { if (close) close(); });
    return;
  }
  // As batidas novas acendem as peças da foto do kit.
  const auto& hit = model_.lastDrummerHit();
  if (hit.serial != litSerial_) {
    litSerial_ = hit.serial;
    if (hit.module == module_ && hit.serial > 0) litAt_[hit.channel] = hit.time;
  }
  const SkRect area = inset(full, 10);
  const float mixerHeight = area.height() * 0.30f;
  header(c, ui, SkRect::MakeXYWH(area.left(), area.top(), area.width(), 42));
  const SkRect content = SkRect::MakeLTRB(area.left(), area.top() + 42 + 8, area.right(), area.bottom() - mixerHeight - 8);
  bool spectrum = false;
  if (tab_ == Tab::kit) {
    kitView(c, ui, content);
  } else if (tab_ == Tab::amp) {
    ampEditor(c, ui, content);
  } else {
    const float panelWidth = std::min(360.0f, std::max(220.0f, area.width() * 0.28f));
    piecePanel(c, ui, SkRect::MakeLTRB(content.left(), content.top(), content.left() + panelWidth, content.bottom()));
    const SkRect right = SkRect::MakeLTRB(content.left() + panelWidth + 8, content.top(), content.right(), content.bottom());
    if (tab_ == Tab::editMap) {
      presetStrip(c, ui, SkRect::MakeXYWH(right.left(), right.top(), right.width(), 32), PresetKind::map);
      editMap(c, ui, SkRect::MakeLTRB(right.left(), right.top() + 32 + 6, right.right(), right.bottom()));
    } else {
      effectsPanel(c, ui, right);
      spectrum = effect_ == Effect::equalizer;
    }
  }
  // O espectro do EQ só é lido com a página aberta.
  model_.setSpectrumModule(spectrum ? std::optional<int>(module_) : std::nullopt, spectrum ? selected_ : -1);
  mixer(c, ui, SkRect::MakeLTRB(area.left(), area.bottom() - mixerHeight, area.right(), area.bottom()));
  if (showPieceMenu_) pieceMenu(c, ui, size);
  if (presetListKind_) presetMenu(c, ui, size);
  if (saveKind_) saveDialog(c, ui, size);
  if (velocityMapping_) velocityMenu(c, ui, size);
}

// MARK: cabeçalho

void DrummerScreen::header(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto value = kit();
  const bool changed = model_.drummerHasChanges(module_);
  const std::string name = value.presetName;
  // Preset de fábrica (Bronze) não pode ser salvo por cima: o Save fica apagado e só vale o Save As.
  const bool factory = presets::isReservedName(name, PresetKind::kit);
  // Logo: bumbo 38 × 38 e o nome em duas linhas.
  float x = r.left();
  drumLogo(c, SkRect::MakeXYWH(x, r.centerY() - 19, 38, 38));
  x += 38 + 8;
  const float bronzeWidth = textWidth("BRONZE", 20, 1.5f), drummerWidth = textWidth("DRUMMER", 10, 5.2f);
  const float nameWidth = std::max(bronzeWidth, drummerWidth);
  const float nameTop = r.centerY() - (lineHeight(20) + lineHeight(10)) / 2;
  TextStyle bronze = style(20, white(), Align::leading);
  bronze.tracking = 1.5f;
  gradientText(c, "BRONZE", SkRect::MakeXYWH(x, nameTop, nameWidth + 4, lineHeight(20)), bronze, {hex(0xf8d49c), hex(0xcd7f32), hex(0x8a4a1c)});
  TextStyle drummerStyle = style(10, white(0.85f), Align::leading);
  drummerStyle.tracking = 5.2f;
  text(c, "DRUMMER", SkRect::MakeXYWH(x, nameTop + lineHeight(20), nameWidth + 4, lineHeight(10)), drummerStyle);
  x += nameWidth + 12 + 12;
  const float top = r.centerY() - 18;
  // Nome do preset geral: amarelo com * enquanto há mudança sem salvar, verde quando salvo.
  const SkRect preset = SkRect::MakeXYWH(x, top, 340, 36);
  fill(c, rounded(preset, 7), hex(0x060d11));
  stroke(c, rounded(preset, 7), white(0.12f), 1);
  drawIcon(c, Icon::chevronDown, {preset.right() - 12 - 5, preset.centerY()}, 11, white());
  text(c, changed ? name + "*" : name, SkRect::MakeLTRB(preset.left() + 12, preset.top(), preset.right() - 12 - 10 - 4, preset.bottom()),
       style(16, hex(changed ? 0xffd23f : 0x47e08a), Align::leading, 0.6f));
  ui.tap("drummer.preset", preset, [this, name] {
    bool bronzeKit = false;
    for (const auto& item : presets::factoryKits()) if (item.name == name) bronzeKit = true;
    kitCategory_ = bronzeKit ? "Bronze" : "User";
    openPresets(PresetKind::kit);
  });
  // Save: grava por cima do preset selecionado, sem perguntar o nome.
  {
    Fade fade(c, factory ? 0.4f : 1);
    DeckStyle save;
    save.palette = changed && !factory ? Palette::green : Palette::grey;
    save.selected = changed && !factory;
    save.size = 13;
    deckButton(c, ui, "drummer.save", SkRect::MakeXYWH(preset.right() + 8, top, 84, 36), "Save", save,
               [this, name] { storePreset(PresetKind::kit, name); }, {}, !factory && !name.empty());
  }
  // Save As: um preset novo, com nome.
  DeckStyle saveAs;
  saveAs.palette = Palette::grey;
  saveAs.size = 13;
  deckButton(c, ui, "drummer.saveAs", SkRect::MakeXYWH(preset.right() + 8 + 84 + 8, top, 96, 36), "Save As", saveAs,
             [this] { openSave(PresetKind::kit); });
  // Voltar e, antes dele, o botão que troca de tela (Kit, Mixer, Edit Map e Amp).
  const SkRect back = SkRect::MakeLTRB(r.right() - 110, r.top(), r.right(), r.bottom());
  configActionButton(c, ui, "drummer.back", back, "Voltar", [this] {
    stopCapture();
    closeSave();
    showPieceMenu_ = false;
    presetListKind_.reset();
    velocityMapping_.reset();
    model_.setDrummerScreen(std::nullopt);
    model_.setSpectrumModule(std::nullopt);
    if (host_.close) host_.close();
  });
  static const char* tabs[] = {"Kit", "Mixer", "Edit Map", "Amp"};
  const SkRect menu = SkRect::MakeXYWH(back.left() - 12 - 150, top, 150, 36);
  {
    Fade pressed(c, ui.pressed("drummer.screen") ? 0.8f : 1);
    bronzeGradient(c, rounded(menu, theme::buttonCornerRadius));
    const std::string title = tabs[static_cast<int>(tab_)];
    const float titleWidth = textWidth(title, 15);
    const float left = menu.centerX() - (titleWidth + 8 + 11) / 2;
    text(c, title, SkRect::MakeXYWH(left, menu.top(), titleWidth + 2, menu.height()), style(15, black(), Align::leading));
    drawIcon(c, Icon::chevronDown, {left + titleWidth + 8 + 5.5f, menu.centerY()}, 12, black());
  }
  ui.tap("drummer.screen", menu, [this, menu] {
    MenuOverlay overlay;
    overlay.anchor = menu;
    overlay.swiftUI = true;
    overlay.items = {tabs[0], tabs[1], tabs[2], tabs[3]};
    overlay.selected = static_cast<int>(tab_);
    overlay.choose = [this](int index) { setTab(static_cast<Tab>(index)); };
    if (host_.openMenu) host_.openMenu(overlay);
  });
}

// MARK: peça (esquerda)

void DrummerScreen::piecePanel(SkCanvas& c, Ui& ui, const SkRect& r) {
  fill(c, rounded(r, 10), black(0.25f));
  const SkRect in = inset(r, 8);
  const int index = pieceIndex();
  const auto current = channel(index);
  const auto& pieces = current.catalogPieces();
  const bool pedal = selected_ == kPedal;
  // Extra 1-3 e FX 1-2 escolhem qualquer tipo; Tom 1-3 escolhem a medida do tom e Surdo 1-2 a do surdo; os outros ficam travados.
  const std::vector<PieceType> types = pedal || !current.category ? std::vector<PieceType>{} : pieceTypes(*current.category);
  const bool free = types.size() > 1;
  const auto type = current.pieceType();
  const SkRect typeRect = SkRect::MakeXYWH(in.left(), in.top(), in.width(), 38);
  {
    Fade fade(c, free ? 1 : 0.55f);
    bronzeGradient(c, rounded(typeRect, theme::buttonCornerRadius));
    const std::string title = pedal ? "Pedal \xC2\xB7 Hihat" : type ? type->title() : "Master";
    const float titleWidth = std::min(textWidth(title, 15), typeRect.width() - 40);
    const float left = typeRect.centerX() - (titleWidth + 8 + 12) / 2;
    text(c, title, SkRect::MakeXYWH(left, typeRect.top(), titleWidth + 1, typeRect.height()), style(15, black(), Align::leading, 0.7f));
    drawIcon(c, free ? Icon::chevronDown : Icon::lock, {left + titleWidth + 8 + 6, typeRect.centerY()}, 12, black());
  }
  if (free)
    ui.tap("drummer.pieceType", typeRect, [this, typeRect, types, type, index] {
      MenuOverlay menu;
      menu.anchor = typeRect;
      menu.swiftUI = true;
      for (std::size_t i = 0; i < types.size(); ++i) {
        menu.items.push_back(types[i].title());
        if (type && *type == types[i]) menu.selected = static_cast<int>(i);
      }
      menu.choose = [this, types, index](int choice) {
        if (choice < 0 || choice >= static_cast<int>(types.size())) return;
        const auto chosen = types[static_cast<std::size_t>(choice)];
        editChannel(index, [chosen](Channel& value) {
          // Trocou o tipo (ou a pasta do prato: Ride, Crash, China-Splash): volta na primeira peça.
          if (value.family() != chosen.family || (chosen.family == Family::cymbal && value.drumSize() != chosen.size)) {
            value.extraFamily = chosen.family;
            value.piece = 0;
          }
          value.size = chosen.size;
          value.refreshPieceKey();
        });
      };
      if (host_.openMenu) host_.openMenu(menu);
    });
  const SkRect row = SkRect::MakeXYWH(in.left(), in.bottom() - 44, in.width(), 44);
  drumPad(c, ui, SkRect::MakeLTRB(in.left(), typeRect.bottom() + 8, in.right(), row.top() - 8));
  // ‹ peça (abre a lista) ›
  const bool any = !pieces.empty();
  iconDeckButton(c, ui, "drummer.previous", SkRect::MakeXYWH(row.left(), row.top(), 52, 44), Icon::chevronLeft, 16, Palette::grey,
                 [this] { step(-1); }, any);
  iconDeckButton(c, ui, "drummer.next", SkRect::MakeXYWH(row.right() - 52, row.top(), 52, 44), Icon::chevronRight, 16, Palette::grey,
                 [this] { step(1); }, any);
  const SkRect name = SkRect::MakeLTRB(row.left() + 52 + 6, row.top(), row.right() - 52 - 6, row.bottom());
  fill(c, rounded(name, 7), hex(0x060d11));
  stroke(c, rounded(name, 7), white(0.12f), 1);
  const bool known = current.piece >= 0 && current.piece < static_cast<int>(pieces.size());
  const float block = lineHeight(13) + 1 + lineHeight(9);
  const float y = name.centerY() - block / 2;
  text(c, known ? current.pieceTitle(current.piece) : current.name, SkRect::MakeXYWH(name.left() + 4, y, name.width() - 8, lineHeight(13)),
       style(13, white(), Align::center, 0.6f));
  text(c, pieces.empty() ? "Sa\xC3\xAD" "da geral" : std::to_string(current.piece + 1) + " de " + std::to_string(pieces.size()),
       SkRect::MakeXYWH(name.left() + 4, y + lineHeight(13) + 1, name.width() - 8, lineHeight(9)), style(9, theme::secondary()));
  if (any) ui.tap("drummer.pieceName", name, [this] { pieceScroll_ = 0; showPieceMenu_ = true; });
}

void DrummerScreen::drumPad(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = pieceIndex();
  const auto current = channel(index);
  // Acesa enquanto o botão está apertado; solta, apaga em 0,16 s.
  double hit = padDown_ ? 1.0 : 0.0;
  if (!padDown_ && padReleased_ >= 0) {
    const double t = (ui.time() - padReleased_) / 0.16;
    if (t < 1) {
      hit = 1 - easeOut(t);
      ui.animate(r, 1, 8);
    } else {
      padReleased_ = -1;
    }
  }
  fill(c, rounded(r, 8), black());
  const SkRect art = inset(r, 6);
  c.save();
  const float scale = 1 - 0.05f * static_cast<float>(hit);
  c.translate(art.centerX(), art.centerY());
  c.scale(scale, scale);
  c.translate(-art.centerX(), -art.centerY());
  const int count = static_cast<int>(current.catalogPieces().size());
  pieceArt(c, model_, current, std::min(current.piece, std::max(0, count - 1)), art);
  c.restore();
  // Régua da sensibilidade na direita: mais clara em cima (toque forte).
  const SkRect bar = SkRect::MakeLTRB(r.right() - 5 - 4, r.top() + 10, r.right() - 5, r.bottom() - 10);
  fillVertical(c, capsule(bar), {opacity(theme::bronzeLight(), 0.85f), opacity(theme::bronzeLight(), 0.08f)});
  if (hit > 0) {
    Fade fade(c, static_cast<float>(hit));
    const std::string label = "Vel " + std::to_string(padVelocity_);
    const float width = textWidth(label, 11) + 12;
    const SkRect badge = SkRect::MakeXYWH(r.left() + 8, r.top() + 8, width, lineHeight(11) + 6);
    fill(c, capsule(badge), black(0.7f));
    text(c, label, badge, style(11, theme::bronzeLight()));
    stroke(c, rounded(r, 8), theme::bronzeLight(), 2);
  } else {
    stroke(c, rounded(r, 8), white(0.08f), 1);
  }
  // A altura do toque é o velocity: embaixo fraco, em cima forte (127).
  ui.drag("drummer.pad", r, [this, r](const DragInfo& info) {
    if (info.phase == DragPhase::began) {
      const double fraction = 1 - std::clamp((info.start.y() - r.top()) / std::max(1.0f, r.height()), 0.0f, 1.0f);
      padVelocity_ = std::clamp(static_cast<int>(std::lround(1 + fraction * 126)), 1, 127);
      padDown_ = true;
      padReleased_ = -1;
      model_.playDrummerPiece(module_, selected_ == kPedal ? pieceIndex() : selected_, padVelocity_);
    } else if (info.phase == DragPhase::ended) {
      padDown_ = false;
      padReleased_ = nowSeconds();
    }
  });
}

// MARK: efeitos (direita)

void DrummerScreen::effectsPanel(SkCanvas& c, Ui& ui, const SkRect& r) {
  fill(c, rounded(r, 10), black(0.25f));
  const SkRect in = inset(r, 8);
  const auto current = channel(selected_);
  // O Master tem só EQ, Compressor e Reverb; os canais têm todos os efeitos.
  const std::vector<int> list = selected_ == kMaster ? std::vector<int>{1, 2, 3} : std::vector<int>{0, 1, 2, 3, 4};
  text(c, upper(current.name), SkRect::MakeXYWH(in.left(), in.top(), 74, 36), style(12, theme::bronzeLight(), Align::center, 0.6f));
  const float count = static_cast<float>(list.size());
  const float tabWidth = (in.width() - 74 - 76 - 2 * (count + 1)) / count;
  float x = in.left() + 74 + 2;
  for (const int value : list) {
    const SkRect cell = SkRect::MakeXYWH(x, in.top(), tabWidth, 36);
    const std::string id = std::string("drummer.effect.") + effectTitle(value);
    configTab(c, ui, id, cell, effectTitle(value), effectPalette(value), static_cast<int>(effect_) == value);
    ui.tap(id, cell, [this, value] { effect_ = static_cast<Effect>(value); });
    x += tabWidth + 2;
  }
  const bool enabled = effectEnabled();
  configActionButton(c, ui, "drummer.effect.onoff", SkRect::MakeXYWH(in.right() - 76, in.top(), 76, 36), enabled ? "ON" : "OFF",
                     [this, enabled] { setEffectEnabled(!enabled); }, enabled ? ConfigAction::on : ConfigAction::off);
  presetStrip(c, ui, SkRect::MakeXYWH(in.left(), in.top() + 36 + 6, in.width(), 32), effectKind(static_cast<int>(effect_)));
  const SkRect page = SkRect::MakeLTRB(in.left(), in.top() + 36 + 6 + 32 + 6, in.right(), in.bottom());
  if (effect_ == Effect::envelope) {
    envelopeEditor(c, ui, page);
    return;
  }
  effects_.setDrummerChannel(module_, selected_, static_cast<int>(effect_));
  switch (effect_) {
    case Effect::equalizer: effects_.renderEffectPage(c, ui, page, ModuleEditor::Page::equalizer); break;
    case Effect::compressor: effects_.renderEffectPage(c, ui, page, ModuleEditor::Page::compressor); break;
    case Effect::reverb: effects_.renderEffectPage(c, ui, page, ModuleEditor::Page::reverb); break;
    case Effect::delay: effects_.renderEffectPage(c, ui, page, ModuleEditor::Page::delay); break;
    default: break;
  }
}

void DrummerScreen::presetStrip(SkCanvas& c, Ui& ui, const SkRect& r, PresetKind kind) {
  std::optional<std::string> name;
  if (kind == PresetKind::map) {
    name = kit().mapPresetName;
  } else {
    const auto current = channel(selected_);
    if (current.presetNames)
      if (auto it = current.presetNames->find(presetKindKey(kind)); it != current.presetNames->end()) name = it->second;
  }
  const std::string placeholder = kind == PresetKind::map ? "Presets do Edit Map" : std::string("Presets de ") + presetKindTitle(kind);
  const SkRect selector = SkRect::MakeLTRB(r.left(), r.top(), r.right() - 90 - 6, r.bottom());
  fill(c, rounded(selector, 7), hex(0x060d11));
  stroke(c, rounded(selector, 7), white(0.14f), 1);
  drawIcon(c, Icon::folder, {selector.left() + 10 + 8, selector.centerY()}, 13, white());
  drawIcon(c, Icon::chevronDown, {selector.right() - 10 - 5, selector.centerY()}, 11, white());
  text(c, name.value_or(placeholder), SkRect::MakeLTRB(selector.left() + 10 + 16 + 8, selector.top(), selector.right() - 10 - 10 - 4, selector.bottom()),
       style(13, name ? theme::bronzeLight() : theme::secondary(), Align::leading, 0.7f));
  const std::string id = kind == PresetKind::map ? "drummer.mapPresets" : "drummer.presets";
  ui.tap(id, selector, [this, kind, name] {
    if (kind == PresetKind::map) {
      // Abre na categoria do mapa em uso: o GM fica em Bronze.
      bool bronzeMap = false;
      for (const auto& item : presets::bronzeMaps()) if (name && item.name == *name) bronzeMap = true;
      mapCategory_ = bronzeMap ? "Bronze" : "User";
    }
    openPresets(kind);
  });
  DeckStyle save;
  save.palette = Palette::green;
  save.size = 12;
  deckButton(c, ui, id + ".save", SkRect::MakeLTRB(r.right() - 90, r.top(), r.right(), r.bottom()), "Save", save, [this, kind] { openSave(kind); });
}

// MARK: envelope

void DrummerScreen::envelopeEditor(SkCanvas& c, Ui& ui, const SkRect& r) {
  const Color accent = hex(0xf0ad66);
  const auto envelope = channel(selected_).envelope;
  fill(c, rounded(r, 10), hex(0x1a1612));
  const SkRect in = inset(r, 8);
  const SkRect row = SkRect::MakeXYWH(in.left(), in.bottom() - 44, in.width(), 44);
  const SkRect graph = SkRect::MakeLTRB(in.left(), in.top(), in.right(), row.top() - 6);
  // Cada trecho ocupa até 1/4 da largura; a altura é o volume em dB (0 dB em cima).
  const float segment = (graph.width() - 28) / 4, height = graph.height() - 28;
  const float left = graph.left() + 14, top = graph.top() + 14;
  const float x1 = left + segment * static_cast<float>(envelopeFraction(envelope.attackMs, kAttack));
  const float x2 = x1 + segment * static_cast<float>(envelopeFraction(envelope.decayMs, kDecay));
  const float x3 = x2 + segment * static_cast<float>(envelopeFraction(envelope.sustainTimeMs, kSustainTime));
  const float x4 = x3 + segment * static_cast<float>(envelopeFraction(envelope.releaseMs, kRelease));
  const float sustainY = top + height * static_cast<float>(-envelope.sustainDb / 60);
  const std::array<SkPoint, 5> p{SkPoint{left, top + height}, SkPoint{x1, top}, SkPoint{x2, sustainY}, SkPoint{x3, sustainY}, SkPoint{x4, top + height}};
  {
    Fade fade(c, envelope.enabled ? 1 : 0.4f);
    fill(c, rounded(graph, 8), hex(0x0d0b09));
    SkPathBuilder grid;
    for (int i = 0; i <= 4; ++i) {
      const float x = left + segment * static_cast<float>(i);
      grid.moveTo(x, top);
      grid.lineTo(x, top + height);
    }
    for (int db = 0; db <= 60; db += 12) {
      const float y = top + height * static_cast<float>(db) / 60;
      grid.moveTo(left, y);
      grid.lineTo(left + segment * 4, y);
    }
    stroke(c, grid.detach(), white(0.07f), 1);
    SkPathBuilder area;
    area.moveTo(p[0]);
    for (std::size_t i = 1; i < p.size(); ++i) area.lineTo(p[i]);
    area.lineTo(p[4].x(), top + height);
    area.close();
    fillGradient(c, area.detach(), {0, top}, {0, top + height}, {{opacity(accent, 0.35f), 0}, {opacity(accent, 0.04f), 1}});
    SkPathBuilder curve;
    curve.moveTo(p[0]);
    for (std::size_t i = 1; i < p.size(); ++i) curve.lineTo(p[i]);
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setStyle(SkPaint::kStroke_Style);
    paint.setStrokeWidth(2.5f);
    paint.setStrokeJoin(SkPaint::kRound_Join);
    paint.setColor4f(accent);
    c.drawPath(curve.detach(), paint);
    for (int i = 1; i < 5; ++i) {
      const bool dragging = envelopeDrag_ && *envelopeDrag_ == i;
      const float side = dragging ? 18 : 14;
      const SkRect dot = SkRect::MakeXYWH(p[static_cast<std::size_t>(i)].x() - side / 2, p[static_cast<std::size_t>(i)].y() - side / 2, side, side);
      fill(c, SkRRect::MakeOval(dot), dragging ? white() : accent);
      stroke(c, SkRRect::MakeOval(dot), black(0.6f), 1);
    }
  }
  // Arrastar pega o ponto mais perto do dedo.
  const int index = selected_;
  ui.drag("drummer.envelope", graph, [this, p, segment, height, index](const DragInfo& info) {
    if (info.phase == DragPhase::ended) {
      envelopeDrag_.reset();
      return;
    }
    if (info.phase == DragPhase::began) {
      int nearest = 1;
      float best = 1e9f;
      for (int i = 1; i < 5; ++i) {
        const float distance = (p[static_cast<std::size_t>(i)] - info.start).length();
        if (distance < best) { best = distance; nearest = i; }
      }
      envelopeDrag_ = nearest;
      const auto current = channel(index).envelope;
      switch (nearest) {
        case 1: envelopeStart_ = {envelopeFraction(current.attackMs, kAttack), 0}; break;
        case 2: envelopeStart_ = {envelopeFraction(current.decayMs, kDecay), current.sustainDb}; break;
        case 3: envelopeStart_ = {envelopeFraction(current.sustainTimeMs, kSustainTime), current.sustainDb}; break;
        default: envelopeStart_ = {envelopeFraction(current.releaseMs, kRelease), 0}; break;
      }
    }
    if (!envelopeDrag_) return;
    const int point = *envelopeDrag_;
    const double x = envelopeStart_.first + info.translation.x() / std::max(1.0f, segment);
    const double sustain = std::clamp(envelopeStart_.second - info.translation.y() / std::max(1.0f, height) * 60, -60.0, 0.0);
    editChannel(index, [point, x, sustain](Channel& value) {
      auto& next = value.envelope;
      switch (point) {
        case 1: next.attackMs = envelopeValue(x, kAttack); break;
        case 2: next.decayMs = envelopeValue(x, kDecay); next.sustainDb = sustain; break;
        case 3: next.sustainTimeMs = envelopeValue(x, kSustainTime); next.sustainDb = sustain; break;
        default: next.releaseMs = envelopeValue(x, kRelease); break;
      }
    });
  });
  // Os 5 valores e o Tuner (afinação, -12 a +12 semitons), que abre o knob flutuante.
  static const char* names[] = {"Attack", "Decay", "Sus.Lev", "Sus.Time", "Release"};
  const float cellWidth = (row.width() - 5 * 4) / 6;
  const float cellHeight = 5 + lineHeight(12) + 2 + lineHeight(9) + 5;
  auto cell = [&](int position, const std::string& value, const std::string& label, Color border) {
    const SkRect box = SkRect::MakeXYWH(row.left() + static_cast<float>(position) * (cellWidth + 4), row.centerY() - cellHeight / 2, cellWidth, cellHeight);
    fill(c, rounded(box, 6), hex(0x060d11));
    stroke(c, rounded(box, 6), border, 1);
    text(c, value, SkRect::MakeXYWH(box.left() + 2, box.top() + 5, box.width() - 4, lineHeight(12)), style(12, theme::bronzeLight(), Align::center, 0.6f));
    text(c, label, SkRect::MakeXYWH(box.left() + 2, box.top() + 5 + lineHeight(12) + 2, box.width() - 4, lineHeight(9)), style(9, theme::secondary()));
    return box;
  };
  for (int i = 0; i < 5; ++i) {
    bool highlight = false;
    if (envelopeDrag_) {
      switch (*envelopeDrag_) {
        case 1: highlight = i == 0; break;
        case 2: highlight = i == 1 || i == 2; break;
        case 3: highlight = i == 3 || i == 2; break;
        case 4: highlight = i == 4; break;
        default: break;
      }
    }
    Fade fade(c, envelope.enabled ? 1 : 0.4f);
    cell(i, envelope.text(i), names[i], highlight ? accent : white(0.1f));
  }
  const bool focused = !tuner_.expired();
  const SkRect tuner = cell(5, Envelope::pitchText(envelope.pitch.value_or(0)), "Tuner", focused ? accent : opacity(accent, 0.45f));
  ui.tap("drummer.tuner", tuner, [this] { openTuner(); });
}

// MARK: Amp

void DrummerScreen::ampEditor(SkCanvas& c, Ui& ui, const SkRect& r) {
  const Color accent = hex(0xff5f45);
  const int depth = kit().velocityDepth();
  fill(c, rounded(r, 10), hex(0x2a1512));
  const SkRect in = inset(r, 8);
  const SkRect panel = SkRect::MakeLTRB(in.right() - 220, in.top(), in.right(), in.bottom());
  const SkRect graph = SkRect::MakeLTRB(in.left(), in.top(), panel.left() - 12, in.bottom());
  fill(c, rounded(graph, 8), hex(0x0d0b09));
  const float inset16 = 16, w = graph.width() - 32, h = graph.height() - 32;
  const float left = graph.left() + inset16, top = graph.top() + inset16;
  SkPathBuilder grid;
  for (int i = 0; i <= 4; ++i) {
    const float x = left + w * static_cast<float>(i) / 4, y = top + h * static_cast<float>(i) / 4;
    grid.moveTo(x, top);
    grid.lineTo(x, top + h);
    grid.moveTo(left, y);
    grid.lineTo(left + w, y);
  }
  stroke(c, grid.detach(), white(0.07f), 1);
  SkPathBuilder curve, area;
  for (int i = 0; i <= 64; ++i) {
    const double velocity = 127.0 * i / 64;
    const SkPoint point{left + w * static_cast<float>(i) / 64, top + h * static_cast<float>(1 - ampGain(velocity, depth))};
    if (i == 0) { curve.moveTo(point); area.moveTo(point); }
    else { curve.lineTo(point); area.lineTo(point); }
  }
  area.lineTo(left + w, top + h);
  area.lineTo(left, top + h);
  area.close();
  fill(c, area.detach(), opacity(accent, 0.14f));
  stroke(c, curve.detach(), accent, 2.5f, true);
  {
    FaceScope system(Face::system);
    text(c, "Velocity", SkRect::MakeXYWH(left + w - 100, graph.bottom() - 5 - lineHeight(9) / 2, 100, lineHeight(9)), style(9, white(0.6f), Align::trailing));
    text(c, "Volume", SkRect::MakeXYWH(left + 2, graph.top() + 8 - lineHeight(9) / 2, 100, lineHeight(9)), style(9, white(0.6f), Align::leading));
  }
  // Amplificador: o quanto o volume segue o velocity.
  fill(c, rounded(panel, 8), hex(0x060d11));
  const std::string note = depth == 0 ? "Volume igual em qualquer toque" : "Volume segue o velocity";
  const float inner = panel.width() - 24;
  const float noteHeight = textHeight(note, 10, inner);
  const float total = lineHeight(13) + 8 + 24 + 8 + lineHeight(26) + 8 + noteHeight;
  float y = panel.centerY() - total / 2;
  text(c, "Amplificador", SkRect::MakeXYWH(panel.left() + 12, y, inner, lineHeight(13)), style(13, theme::primary()));
  y += lineHeight(13) + 8;
  effects_.slider(c, ui, "drummer.amp", SkRect::MakeXYWH(panel.left() + 12, y, inner, 24), depth / 100.0, accent, [this](double value) {
    const int next = static_cast<int>(std::lround(std::clamp(value, 0.0, 1.0) * 100));
    model_.editDrummerKit(module_, [next](Kit& current) { current.ampDepth = next; });
  });
  y += 24 + 8;
  text(c, std::to_string(depth) + "%", SkRect::MakeXYWH(panel.left() + 12, y, inner, lineHeight(26)), style(26, theme::bronzeLight()));
  y += lineHeight(26) + 8;
  text(c, note, SkRect::MakeXYWH(panel.left() + 12, y, inner, noteHeight), style(10, theme::secondary(), Align::center, 1, 3));
}

// MARK: Kit (foto da bateria)

void DrummerScreen::kitView(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto value = kit();
  fill(c, rounded(r, 10), black());
  auto photo = drummerImage(model_, value.photo());
  if (!photo) photo = drummerImage(model_, "kit");
  // A foto preenche a área toda: em cada tela só as laterais (ou o topo) do estúdio são cortados.
  const float imageWidth = photo ? static_cast<float>(photo->width()) : 1942, imageHeight = photo ? static_cast<float>(photo->height()) : 809;
  const float scale = std::max(r.width() / imageWidth, r.height() / imageHeight);
  const float width = imageWidth * scale, height = imageHeight * scale;
  const SkPoint origin{r.left() + (r.width() - width) / 2, r.top() + (r.height() - height) / 2};
  c.save();
  c.clipRRect(rounded(r, 10), true);
  if (photo) c.drawImageRect(photo, SkRect::MakeXYWH(origin.x(), origin.y(), width, height), SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear));
  struct Placed { int channel; SkRect rect; };
  std::vector<Placed> placed;
  const double now = ui.time();
  for (const auto& spot : kKitSpots) {
    int index = -1;
    for (std::size_t i = 0; i < value.channels.size(); ++i)
      if (value.channels[i].category == spot.category) { index = static_cast<int>(i); break; }
    if (index < 0) continue;
    const SkRect rect = SkRect::MakeXYWH(origin.x() + (spot.x - spot.rx) / 1942 * width, origin.y() + (spot.y - spot.ry) / 809 * height,
                                         spot.rx * 2 / 1942 * width, spot.ry * 2 / 809 * height);
    placed.push_back({index, rect});
    const SkRRect oval = SkRRect::MakeOval(rect);
    if (!value.channels[static_cast<std::size_t>(index)].enabled) fill(c, oval, black(0.62f));
    // Acesa por 0,18 s depois da batida e apagando em 0,3 s.
    if (auto it = litAt_.find(index); it != litAt_.end()) {
      const double elapsed = now - it->second;
      double alpha = elapsed < 0.18 ? 1 : 1 - easeOut((elapsed - 0.18) / 0.3);
      if (elapsed >= 0.48 || elapsed < 0) alpha = 0;
      if (alpha <= 0) {
        litAt_.erase(it);
      } else {
        const auto a = static_cast<float>(alpha);
        SkPaint screen;
        screen.setAntiAlias(true);
        screen.setBlendMode(SkBlendMode::kScreen);
        screen.setColor4f(hex(kYellow, 0.42f * a));
        c.drawOval(rect, screen);
        strokeShadow(c, oval, hex(kYellow, a), 3, 12);
        stroke(c, oval, hex(kYellow, a), 3);
        ui.animate(rect.makeOutset(20, 20));
      }
    }
  }
  c.restore();
  // Tocar na peça só toca e acende (não seleciona o canal), no velocity 100.
  ui.drag("drummer.kit", r, [this, placed](const DragInfo& info) {
    if (info.phase != DragPhase::began) return;
    for (auto it = placed.rbegin(); it != placed.rend(); ++it) {
      const float dx = (info.start.x() - it->rect.centerX()) / (it->rect.width() / 2);
      const float dy = (info.start.y() - it->rect.centerY()) / (it->rect.height() / 2);
      if (dx * dx + dy * dy <= 1) {
        model_.playDrummerPiece(module_, it->channel, 100);
        return;
      }
    }
  });
  // Batidas que chegam pelo MIDI acendem sem refazer o resto.
  ui.markLive(r, [this] { return model_.lastDrummerHit().serial != litSerial_; });
}

// MARK: Edit Map

void DrummerScreen::editMap(SkCanvas& c, Ui& ui, const SkRect& r) {
  fill(c, rounded(r, 10), black(0.25f));
  const SkRect in = inset(r, 12);
  const auto value = kit();
  const auto current = value.at(selected_);
  const auto maps = current.mappings.value_or(std::vector<Mapping>{});
  const bool pedal = selected_ == kPedal;
  // Preset GM: só mostra os mapeamentos; sem +, sem lixeira e sem curva de velocity.
  const bool locked = value.mapPresetName && *value.mapPresetName == presets::gmMapName;
  const int index = selected_;
  float y = in.top();
  text(c, "Edit Map \xC2\xB7 " + current.name, SkRect::MakeXYWH(in.left(), y, in.width() - 80, lineHeight(15)), style(15, theme::bronzeLight(), Align::leading));
  text(c, std::to_string(maps.size()) + " de " + std::to_string(Mapping::limit), SkRect::MakeXYWH(in.right() - 80, y, 80, lineHeight(15)),
       style(12, theme::secondary(), Align::trailing));
  y += lineHeight(15) + 10;
  if (!maps.empty()) {
    const float slotWidth = (in.width() - 2 * 8) / 3;
    for (std::size_t i = 0; i < maps.size() && i < 3; ++i) {
      const auto& map = maps[i];
      const SkRect slot = SkRect::MakeXYWH(in.left() + static_cast<float>(i) * (slotWidth + 8), y, slotWidth, 60);
      fill(c, rounded(slot, 8), hex(0x121115));
      stroke(c, rounded(slot, 8), opacity(theme::bronze(), 0.55f), 1);
      const SkRect inner = inset(slot, 8);
      const SkRect texts = SkRect::MakeLTRB(inner.left(), inner.top(), locked ? inner.right() : inner.right() - 42 - 6, inner.bottom());
      std::string detail = map.channelText() + " \xC2\xB7 " + Velocity::modes[static_cast<std::size_t>(std::clamp(map.velocity.mode, 0, 4))];
      if (map.velocity.ceiling < 127) detail += " \xC2\xB7 Lim " + std::to_string(map.velocity.ceiling);
      if (pedal && map.velocity.inverted.value_or(false)) detail += " \xC2\xB7 Invertido";
      const float block = lineHeight(13) + 3 + lineHeight(10);
      const float top = texts.centerY() - block / 2;
      text(c, map.title(), SkRect::MakeXYWH(texts.left(), top, texts.width(), lineHeight(13)), style(13, white(), Align::leading, 0.6f));
      text(c, detail, SkRect::MakeXYWH(texts.left(), top + lineHeight(13) + 3, texts.width(), lineHeight(10)), style(10, theme::secondary(), Align::leading, 0.6f));
      // Até no GM travado: segurar (ou clique direito) abre a sensibilidade desse mapeamento.
      Gesture hold;
      hold.hold = [this, id = map.id] { velocityMapping_ = id; };
      hold.holdStill = true;
      hold.rightClick = true;
      ui.add("drummer.slot." + std::to_string(i), texts, std::move(hold));
      if (!locked) {
        iconDeckButton(c, ui, "drummer.slot.trash." + std::to_string(i), SkRect::MakeLTRB(inner.right() - 42, inner.top(), inner.right(), inner.bottom()),
                       Icon::trash, 15, Palette::red, [this, map, name = current.name, index] {
                         AlertOverlay alert;
                         alert.title = "Remover mapeamento?";
                         alert.message = map.title() + " \xC2\xB7 " + map.channelText() + " deixa de tocar " + name + ".";
                         alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
                         alert.buttons.push_back({"Remover", AlertButton::Role::destructive, [this, id = map.id, index] {
                                                    editChannel(index, [&id](Channel& channelValue) {
                                                      auto list = channelValue.mappings.value_or(std::vector<Mapping>{});
                                                      list.erase(std::remove_if(list.begin(), list.end(), [&](const Mapping& item) { return item.id == id; }), list.end());
                                                      channelValue.mappings = list;
                                                    });
                                                  }});
                         if (host_.openAlert) host_.openAlert(alert);
                       });
      }
    }
    y += 60 + 10;
  }
  std::string footer;
  if (locked)
    footer = "Preset GM: as notas s\xC3\xA3o fixas. Segure no mapeamento (clique direito no Mac) para ajustar a sensibilidade. Para montar o seu mapa, escolha o Empty.";
  else if (pedal)
    footer = "Pressionado: o hihat sai fechado; solto, aberto. Pedal de express\xC3\xA3o (CC) tem tamb\xC3\xA9m o semi-open. Segure no slot para a curva.";
  else if (!maps.empty())
    footer = "Toque e segure no mapeamento para ajustar a curva de velocity.";
  float bottom = in.bottom();
  if (!footer.empty()) {
    const float footerHeight = textHeight(footer, 10, in.width());
    TextStyle footerStyle = style(10, theme::secondary(), Align::center, 1, 6);
    footerStyle.leadingLines = !locked && !pedal;
    text(c, footer, SkRect::MakeXYWH(in.left(), in.bottom() - footerHeight, in.width(), footerHeight), footerStyle);
    bottom = in.bottom() - footerHeight - 10;
  }
  const float middle = (y + bottom) / 2;
  if (locked) {
    const std::string label = maps.empty() ? "GM \xC2\xB7 sem mapeamento nesta pe\xC3\xA7" "a" : "GM \xC2\xB7 travado";
    const float labelWidth = textWidth(label, 13);
    const float left = in.centerX() - (labelWidth + 12 + 6) / 2;
    drawIcon(c, Icon::lock, {left + 6, middle}, 13, theme::secondary());
    text(c, label, SkRect::MakeXYWH(left + 12 + 6, middle - lineHeight(13) / 2, labelWidth + 2, lineHeight(13)), style(13, theme::secondary(), Align::leading));
    return;
  }
  if (capturing_) {
    const auto& last = model_.drummerCaptured();
    bool repeated = false;
    if (last) for (const auto& map : maps) if (map.sameSource(*last)) repeated = true;
    const std::string title = last ? last->title() + " \xC2\xB7 " + last->channelText() : "Aguardando nota ou CC\xE2\x80\xA6";
    const std::string hint = repeated ? "Essa nota j\xC3\xA1 est\xC3\xA1 mapeada nesta pe\xC3\xA7" "a."
                             : !last  ? "Toque a pe\xC3\xA7" "a no controlador (qualquer canal MIDI)."
                                      : "Toque de novo para trocar; vale sempre a \xC3\xBAltima.";
    const float contentWidth = std::min(in.width() - 36, std::max({340.0f, textWidth(title, 22), textWidth(hint, 11)}));
    const float boxHeight = 18 + lineHeight(22) + 12 + lineHeight(11) + 12 + 44 + 18;
    const SkRect box = SkRect::MakeXYWH(in.centerX() - (contentWidth + 36) / 2, middle - boxHeight / 2, contentWidth + 36, boxHeight);
    fill(c, rounded(box, 12), black(0.45f));
    stroke(c, rounded(box, 12), hex(kYellow, last ? 0.8f : 0.35f), 1.5f);
    float top = box.top() + 18;
    // Esperando: o nome pisca em amarelo. Depois mostra a última nota/CC tocada.
    const bool on = static_cast<long long>(ui.time() * 2) % 2 == 0;
    const SkRect titleRect = SkRect::MakeXYWH(box.left() + 18, top, contentWidth, lineHeight(22));
    {
      Fade blink(c, !last && !on ? 0.2f : 1);
      text(c, title, titleRect, style(22, hex(kYellow), Align::center, 0.6f));
    }
    if (!last) ui.animate(titleRect, 6);
    top += lineHeight(22) + 12;
    text(c, hint, SkRect::MakeXYWH(box.left() + 18, top, contentWidth, lineHeight(11)), style(11, repeated ? swiftui::red() : theme::secondary()));
    top += lineHeight(11) + 12;
    const SkRect buttons = SkRect::MakeXYWH(box.centerX() - 170, top, 340, 44);
    DeckStyle cancel;
    cancel.palette = Palette::red;
    cancel.size = 15;
    if (last && !repeated) {
      const float half = (buttons.width() - 10) / 2;
      DeckStyle apply;
      apply.palette = Palette::green;
      apply.selected = true;
      apply.size = 15;
      deckButton(c, ui, "drummer.capture.apply", SkRect::MakeXYWH(buttons.left(), buttons.top(), half, 44), "Aplicar", apply, [this, index, candidate = *last] {
        editChannel(index, [&candidate](Channel& channelValue) {
          auto list = channelValue.mappings.value_or(std::vector<Mapping>{});
          if (static_cast<int>(list.size()) >= Mapping::limit) return;
          for (const auto& item : list) if (item.sameSource(candidate)) return;
          auto map = candidate;
          map.id = newID();
          list.push_back(map);
          channelValue.mappings = list;
        });
        stopCapture();
      });
      deckButton(c, ui, "drummer.capture.cancel", SkRect::MakeXYWH(buttons.right() - half, buttons.top(), half, 44), "Cancelar", cancel,
                 [this] { stopCapture(); });
    } else {
      deckButton(c, ui, "drummer.capture.cancel", buttons, "Cancelar", cancel, [this] { stopCapture(); });
    }
    return;
  }
  if (static_cast<int>(maps.size()) < Mapping::limit) {
    const SkRect plus = SkRect::MakeXYWH(in.centerX() - 48, middle - 48, 96, 96);
    const SkRRect circle = SkRRect::MakeOval(plus);
    shadow(c, circle, black(0.5f), 8, 0, 3);
    {
      Fade pressed(c, ui.pressed("drummer.capture") ? 0.8f : 1);
      bronzeGradient(c, circle);
      stroke(c, circle, white(0.25f), 1);
      drawIcon(c, Icon::plus, {plus.centerX(), plus.centerY()}, 42, black());
    }
    ui.tap("drummer.capture", plus, [this] {
      model_.startDrummerCapture();
      capturing_ = true;
    });
    return;
  }
  text(c, "Esta pe\xC3\xA7" "a j\xC3\xA1 tem " + std::to_string(Mapping::limit) + " mapeamentos.",
       SkRect::MakeXYWH(in.left(), middle - lineHeight(12) / 2, in.width(), lineHeight(12)), style(12, theme::secondary()));
}

// MARK: mixer (embaixo)

void DrummerScreen::mixer(SkCanvas& c, Ui& ui, const SkRect& r) {
  fill(c, rounded(r, 10), black(0.3f));
  const SkRect in = inset(r, 6);
  constexpr float spacing = 4;
  if (tab_ == Tab::editMap) {
    // Edit Map: os 13 canais + HiHat Pedal; o Master não aparece.
    const auto indices = Kit::mappableIndices();
    const float count = static_cast<float>(indices.size());
    const float unit = std::max(28.0f, (in.width() - spacing * (count - 1)) / count);
    for (std::size_t i = 0; i < indices.size(); ++i)
      strip(c, ui, SkRect::MakeXYWH(in.left() + static_cast<float>(i) * (unit + spacing), in.top(), unit, in.height()), indices[i]);
  } else {
    // 13 canais + Master 1,6× mais largo, à direita.
    const float count = static_cast<float>(Kit::channelCount);
    const float unit = std::max(28.0f, (in.width() - 12 - spacing * count) / (count + 1.6f));
    for (int i = 0; i < Kit::channelCount; ++i)
      strip(c, ui, SkRect::MakeXYWH(in.left() + static_cast<float>(i) * (unit + spacing), in.top(), unit, in.height()), i);
    strip(c, ui, SkRect::MakeXYWH(in.right() - unit * 1.6f, in.top(), unit * 1.6f, in.height()), kMaster);
  }
  ui.markLive(r);
}

void DrummerScreen::strip(SkCanvas& c, Ui& ui, const SkRect& r, int index) {
  const auto value = channel(index);
  // Na aba Kit os canais não ficam selecionados.
  const bool active = tab_ != Tab::kit && selected_ == index;
  const bool master = index == kMaster;
  const bool pedal = index == kPedal;
  const std::string id = "drummer.strip." + std::to_string(index);
  // Tocar em qualquer parte do canal acende o canal para editar.
  Gesture gesture;
  gesture.drag = [this, index](const DragInfo& info) {
    if (info.phase == DragPhase::began && tab_ != Tab::kit) select(index);
  };
  ui.add(id, r, std::move(gesture));
  fill(c, rounded(r, 8), active ? opacity(theme::bronze(), 0.38f) : hex(master ? 0x1b1712 : 0x121115));
  stroke(c, rounded(r, 8), active ? theme::bronzeLight() : white(0.08f), active ? 2 : 1);
  const SkRect in = inset(r, 4);
  const SkRect label = SkRect::MakeXYWH(in.left(), in.top(), in.width(), 20);
  fill(c, rounded(label, 4), active ? theme::bronzeLight() : white(0.1f));
  text(c, upper(value.name), inset(label, 1, 0), style(master ? 11 : 9, active ? black() : white(), Align::center, 0.5f));
  if (!pedal) {
    // Segurar só no nome do canal abre o Pan (no fader não, para não abrir sem querer). O pedal não tem som, nem Pan.
    Gesture name;
    name.drag = [this, index](const DragInfo& info) {
      if (info.phase == DragPhase::began && tab_ != Tab::kit) select(index);
    };
    name.hold = [this, index] { openPan(index); };
    name.holdStill = true;
    ui.add(id + ".name", SkRect::MakeLTRB(r.left(), r.top(), r.right(), label.bottom() + 2), std::move(name));
  }
  const SkRect on = SkRect::MakeXYWH(in.left(), in.bottom() - 26, in.width(), 26);
  const SkRect middle = SkRect::MakeLTRB(in.left(), label.bottom() + 4, in.right(), on.top() - 4);
  if (pedal) {
    Fade fade(c, value.enabled ? 1 : 0.45f);
    pedalLamp(c, middle, value.mappings && !value.mappings->empty());
  } else {
    const auto& levels = model_.drummerLevels();
    const auto level = index >= 0 && index < static_cast<int>(levels.size()) ? levels[static_cast<std::size_t>(index)] : std::array<double, 2>{0, 0};
    Fade fade(c, value.enabled ? 1 : 0.45f);
    moduleFader(c, ui, id + ".fader", middle, value.volume, ModuleGain::maximumValue, level[0], level[1], std::nullopt, model_.appearanceFader(),
                [this, index](double next) { editChannel(index, [next](Channel& current) { current.volume = next; }); },
                {}, true, [this, index] { if (tab_ != Tab::kit) select(index); }, model_.liteMode());
  }
  DeckStyle onStyle;
  onStyle.palette = value.enabled ? Palette::green : Palette::grey;
  onStyle.selected = value.enabled;
  onStyle.size = 10;
  deckButton(c, ui, id + ".on", on, "On", onStyle, [this, index] {
    if (tab_ != Tab::kit) select(index);
    editChannel(index, [](Channel& current) { current.enabled = !current.enabled; });
  });
}

void DrummerScreen::pedalLamp(SkCanvas& c, const SkRect& r, bool mapped) {
  // O pedal não tem volume: só diz se o próximo toque do hihat é aberto ou fechado.
  const auto stage = mapped ? model_.drummerPedalStage(module_) : DrummerRealtime::Stage::closed;
  const Color yellow = hex(kYellow);
  const bool closed = stage == DrummerRealtime::Stage::closed, semi = stage == DrummerRealtime::Stage::semiOpen;
  fill(c, rounded(r, 6), closed ? yellow : semi ? opacity(yellow, 0.25f) : black(0.4f));
  stroke(c, rounded(r, 6), opacity(yellow, 0.6f), 1);
  const Color color = closed ? black() : yellow;
  const float block = 16 + 6 + lineHeight(8);
  const float top = r.centerY() - block / 2;
  const SkPoint center{r.centerX(), top + 8};
  if (semi) {
    drawIcon(c, Icon::minus, center, 16, color);
  } else {
    SkPathBuilder triangle;
    if (closed) {
      triangle.moveTo(center.x() - 7, center.y() - 5.5f);
      triangle.lineTo(center.x() + 7, center.y() - 5.5f);
      triangle.lineTo(center.x(), center.y() + 6);
      triangle.close();
      fill(c, triangle.detach(), color);
    } else {
      triangle.moveTo(center.x() - 6.5f, center.y() + 5);
      triangle.lineTo(center.x() + 6.5f, center.y() + 5);
      triangle.lineTo(center.x(), center.y() - 5.5f);
      triangle.close();
      SkPaint paint;
      paint.setAntiAlias(true);
      paint.setStyle(SkPaint::kStroke_Style);
      paint.setStrokeWidth(2);
      paint.setStrokeJoin(SkPaint::kRound_Join);
      paint.setColor4f(color);
      c.drawPath(triangle.detach(), paint);
    }
  }
  text(c, closed ? "FECHADO" : semi ? "SEMI" : "ABERTO", SkRect::MakeXYWH(r.left() + 2, top + 16 + 6, r.width() - 4, lineHeight(8)),
       style(8, color, Align::center, 0.5f));
}

// MARK: janelas flutuantes

SkRect DrummerScreen::floatingCard(SkCanvas& c, Ui& ui, SkSize size, float maxWidth, float height, std::function<void()> dismiss) {
  ui.dropFastRedraws();
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, black(0.6f));
  ui.block(full, std::move(dismiss));
  const float width = std::min(maxWidth, size.width() - 60);
  const float h = std::min(height, size.height() - 60);
  const SkRect card = SkRect::MakeXYWH((size.width() - width) / 2, (size.height() - h) / 2, width, h);
  fill(c, rounded(card, 12), theme::surface());
  stroke(c, rounded(card, 12), opacity(theme::bronze(), 0.6f), 1);
  ui.block(card);
  return card;
}

void DrummerScreen::pieceMenu(SkCanvas& c, Ui& ui, SkSize size) {
  const int index = pieceIndex();
  const auto current = channel(index);
  const auto& pieces = current.catalogPieces();
  const int count = static_cast<int>(pieces.size());
  const int rows = (count + 5) / 6;
  const float tileHeight = 6 + 78 + 4 + 28 + 6;
  const float gridHeight = static_cast<float>(rows) * tileHeight + static_cast<float>(std::max(0, rows - 1)) * 8;
  const SkRect card = floatingCard(c, ui, size, 900, 14 + 34 + 10 + gridHeight + 14, [this] { showPieceMenu_ = false; });
  const SkRect in = inset(card, 14);
  const auto type = current.pieceType();
  text(c, (type ? type->title() : current.name) + " \xC2\xB7 " + current.name, SkRect::MakeXYWH(in.left(), in.top(), in.width() - 110, 34),
       style(16, theme::bronzeLight(), Align::leading));
  configActionButton(c, ui, "drummer.pieces.close", SkRect::MakeXYWH(in.right() - 100, in.top(), 100, 34), "Fechar", [this] { showPieceMenu_ = false; });
  const SkRect grid = SkRect::MakeLTRB(in.left(), in.top() + 34 + 10, in.right(), in.bottom());
  const float overflow = std::max(0.0f, gridHeight - grid.height());
  pieceScroll_ = std::clamp(pieceScroll_, 0.0f, overflow);
  if (overflow > 0) {
    Gesture scroll;
    scroll.wheel = [this, overflow](float dy) { pieceScroll_ = std::clamp(pieceScroll_ - dy, 0.0f, overflow); };
    ui.add("drummer.pieces.scroll", grid, std::move(scroll));
  }
  const float tileWidth = (grid.width() - 5 * 8) / 6;
  c.save();
  c.clipRect(grid.makeOutset(2, 2));
  for (int i = 0; i < count; ++i) {
    const SkRect tile = SkRect::MakeXYWH(grid.left() + static_cast<float>(i % 6) * (tileWidth + 8),
                                         grid.top() - pieceScroll_ + static_cast<float>(i / 6) * (tileHeight + 8), tileWidth, tileHeight);
    if (tile.bottom() < grid.top() || tile.top() > grid.bottom()) continue;
    const bool chosen = i == current.piece;
    fill(c, rounded(tile, 8), black());
    stroke(c, rounded(tile, 8), chosen ? theme::bronzeLight() : white(0.1f), chosen ? 2.5f : 1);
    pieceArt(c, model_, current, i, SkRect::MakeXYWH(tile.left() + 6, tile.top() + 6, tile.width() - 12, 78));
    text(c, current.pieceTitle(i), SkRect::MakeXYWH(tile.left() + 6, tile.top() + 6 + 78 + 4, tile.width() - 12, 28),
         style(10, chosen ? theme::bronzeLight() : white(), Align::center, 0.7f, 2));
    SkRect hit = tile;
    if (!hit.intersect(grid)) continue;
    ui.tap("drummer.piece." + std::to_string(i), hit, [this, index, i] {
      editChannel(index, [i](Channel& value) {
        value.piece = i;
        value.refreshPieceKey();
      });
      showPieceMenu_ = false;
    });
  }
  c.restore();
}

void DrummerScreen::presetMenu(SkCanvas& c, Ui& ui, SkSize size) {
  const auto kind = *presetListKind_;
  const bool categorized = kind == PresetKind::kit || kind == PresetKind::map;
  const std::string category = kind == PresetKind::map ? mapCategory_ : kitCategory_;
  const bool factory = categorized && category == "Bronze";
  // Edit Map: o GM vem primeiro na categoria Bronze; o Empty, na User (os dois fixos).
  std::vector<Preset> list;
  if (factory) {
    list = kind == PresetKind::map ? presets::bronzeMaps() : presets::factoryKits();
  } else {
    list = presets::builtIns(kind);
    const auto saved = model_.drummerPresets(kind);
    list.insert(list.end(), saved.begin(), saved.end());
  }
  const auto value = kit();
  std::optional<std::string> currentName;
  if (kind == PresetKind::kit) currentName = value.presetName;
  else if (kind == PresetKind::map) currentName = value.mapPresetName;
  else {
    const auto current = value.at(selected_);
    if (current.presetNames)
      if (auto it = current.presetNames->find(presetKindKey(kind)); it != current.presetNames->end()) currentName = it->second;
  }
  const std::string title = kind == PresetKind::kit ? "Presets do Bronze Drummer"
                            : kind == PresetKind::map ? "Presets do Edit Map"
                                                      : std::string("Presets de ") + presetKindTitle(kind) + " \xC2\xB7 " + value.at(selected_).name;
  const std::string empty = factory                   ? "Ainda n\xC3\xA3o h\xC3\xA1 presets Bronze."
                            : kind == PresetKind::kit ? "Nenhum kit salvo. Use o Save do topo para guardar o kit inteiro."
                            : kind == PresetKind::map ? "Nenhum mapa salvo. Use o Save para guardar o Edit Map inteiro."
                                                      : "Nenhum preset salvo. Use o Save para guardar os ajustes deste canal.";
  const float maxWidth = std::min(760.0f, size.width() - 60) - 28;
  const int rows = (static_cast<int>(list.size()) + 3) / 4;
  const float gridHeight = static_cast<float>(rows) * 46 + static_cast<float>(std::max(0, rows - 1)) * 8;
  const float emptyHeight = 18 + textHeight(empty, 12, maxWidth) + 18;
  const float height = 14 + 34 + 10 + (categorized ? 34 + 10 : 0) + (list.empty() ? emptyHeight : std::min(260.0f, gridHeight)) + 14;
  auto close = [this] { presetHeld_.reset(); presetListKind_.reset(); };
  const SkRect card = floatingCard(c, ui, size, 760, height, close);
  const SkRect in = inset(card, 14);
  text(c, title, SkRect::MakeXYWH(in.left(), in.top(), in.width() - 110, 34), style(16, theme::bronzeLight(), Align::leading, 0.7f));
  configActionButton(c, ui, "drummer.presetList.close", SkRect::MakeXYWH(in.right() - 100, in.top(), 100, 34), "Fechar", close);
  float y = in.top() + 34 + 10;
  if (categorized) {
    static const char* categories[] = {"User", "Bronze"};
    for (int i = 0; i < 2; ++i) {
      const SkRect cell = SkRect::MakeXYWH(in.left() + static_cast<float>(i) * (140 + 6), y, 140, 34);
      const std::string id = std::string("drummer.presetList.category.") + categories[i];
      configTab(c, ui, id, cell, categories[i], i == 0 ? Palette::blue : Palette::bronze, category == categories[i]);
      ui.tap(id, cell, [this, kind, name = std::string(categories[i])] {
        presetHeld_.reset();
        presetScroll_ = 0;
        if (kind == PresetKind::map) mapCategory_ = name;
        else kitCategory_ = name;
      });
    }
    y += 34 + 10;
  }
  if (list.empty()) {
    text(c, empty, SkRect::MakeXYWH(in.left(), y + 18, in.width(), emptyHeight - 36), style(12, theme::secondary(), Align::center, 1, 4));
    return;
  }
  const SkRect grid = SkRect::MakeLTRB(in.left(), y, in.right(), in.bottom());
  const float overflow = std::max(0.0f, gridHeight - grid.height());
  presetScroll_ = std::clamp(presetScroll_, 0.0f, overflow);
  if (overflow > 0) {
    Gesture scroll;
    scroll.wheel = [this, overflow](float dy) { presetScroll_ = std::clamp(presetScroll_ - dy, 0.0f, overflow); };
    ui.add("drummer.presetList.scroll", grid, std::move(scroll));
  }
  const float tileWidth = (grid.width() - 3 * 8) / 4;
  c.save();
  c.clipRect(grid.makeOutset(2, 2));
  for (std::size_t i = 0; i < list.size(); ++i) {
    const auto& preset = list[i];
    const SkRect tile = SkRect::MakeXYWH(grid.left() + static_cast<float>(i % 4) * (tileWidth + 8),
                                         grid.top() - presetScroll_ + static_cast<float>(i / 4) * (46 + 8), tileWidth, 46);
    if (tile.bottom() < grid.top() || tile.top() > grid.bottom()) continue;
    const bool chosen = currentName && preset.name == *currentName;
    fill(c, rounded(tile, 8), chosen ? opacity(theme::bronze(), 0.3f) : hex(0x1c1915));
    stroke(c, rounded(tile, 8), chosen ? theme::bronzeLight() : opacity(theme::bronze(), 0.5f), chosen ? 2 : 1);
    text(c, preset.name, inset(tile, 4, 2), style(12, chosen ? theme::bronzeLight() : white(), Align::center, 1, 2));
    SkRect hit = tile;
    if (!hit.intersect(grid)) continue;
    const std::string id = "drummer.presetList." + std::to_string(i);
    const bool deletable = !factory && !presets::isBuiltIn(preset);
    Gesture gesture;
    gesture.tap = [this, preset] {
      if (presetHeld_) { presetHeld_.reset(); return; }
      applyPreset(preset);
      presetListKind_.reset();
    };
    if (deletable) {
      gesture.hold = [this, presetId = preset.id] { presetHeld_ = presetId; };
      gesture.holdStill = true;
      gesture.rightClick = true;
    }
    ui.add(id, hit, std::move(gesture));
    // Segurou: o Deletar aparece ali mesmo, em cima do preset; confirma numa janela.
    if (presetHeld_ && *presetHeld_ == preset.id) {
      fill(c, rounded(tile, 8), opacity(swiftui::red(), 0.9f));
      const float labelWidth = textWidth("Deletar", 12);
      const float left = tile.centerX() - (labelWidth + 14 + 6) / 2;
      drawIcon(c, Icon::trash, {left + 7, tile.centerY()}, 12, white());
      text(c, "Deletar", SkRect::MakeXYWH(left + 14 + 6, tile.top(), labelWidth + 2, tile.height()), style(12, white(), Align::leading));
      ui.tap(id + ".delete", hit, [this, preset] {
        presetHeld_.reset();
        const bool kitPreset = preset.kind == PresetKind::kit;
        AlertOverlay alert;
        alert.title = kitPreset ? "Deletar kit?" : "Deletar preset?";
        alert.message = kitPreset ? "O kit " + preset.name + " sai da lista. Os m\xC3\xB3" "dulos que j\xC3\xA1 est\xC3\xA3o com ele continuam como est\xC3\xA3o."
                                  : "O preset " + preset.name + " sai da lista. Os canais que j\xC3\xA1 usam esses ajustes continuam como est\xC3\xA3o.";
        alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
        alert.buttons.push_back({"Deletar", AlertButton::Role::destructive, [this, presetId = preset.id] { model_.deleteDrummerPreset(presetId); }});
        if (host_.openAlert) host_.openAlert(alert);
      });
    }
  }
  c.restore();
}

void DrummerScreen::saveDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const auto kind = *saveKind_;
  const std::string name = utf8(nameField_.text()).trim().toStdString();
  const bool reserved = presets::isReservedName(name, kind);
  const float height = 16 + lineHeight(16) + 12 + TextField::height() + (reserved ? 12 + lineHeight(11) : 0) + 12 + 44 + 16;
  const SkRect card = floatingCard(c, ui, size, 460, height, [this] { closeSave(); });
  const SkRect in = inset(card, 16);
  float y = in.top();
  const std::string title = kind == PresetKind::kit   ? "Salvar preset do kit"
                            : kind == PresetKind::map ? "Salvar preset do Edit Map"
                                                      : std::string("Salvar preset de ") + presetKindTitle(kind);
  text(c, title, SkRect::MakeXYWH(in.left(), y, in.width(), lineHeight(16)), style(16, theme::bronzeLight(), Align::leading));
  y += lineHeight(16) + 12;
  nameField_.draw(c, SkRect::MakeXYWH(in.left(), y, in.width(), TextField::height()));
  y += TextField::height() + 12;
  if (reserved) {
    text(c, kind == PresetKind::map ? "GM e Empty s\xC3\xA3o presets fixos: escolha outro nome." : "Default \xC3\xA9 um preset de f\xC3\xA1" "brica: escolha outro nome.",
         SkRect::MakeXYWH(in.left(), y, in.width(), lineHeight(11)), style(11, swiftui::orange(), Align::leading));
    y += lineHeight(11) + 12;
  }
  const float half = (in.width() - 8) / 2;
  configActionButton(c, ui, "drummer.save.cancel", SkRect::MakeXYWH(in.left(), y, half, 44), "Cancelar", [this] { closeSave(); });
  const bool enabled = !name.empty() && !reserved;
  Fade fade(c, enabled ? 1 : 0.5f);
  configActionButton(c, ui, "drummer.save.confirm", SkRect::MakeXYWH(in.right() - half, y, half, 44), "Salvar", [this, kind, name, enabled] {
    if (enabled) confirmSave(kind, name);
  }, ConfigAction::on);
}

void DrummerScreen::velocityMenu(SkCanvas& c, Ui& ui, SkSize size) {
  const int index = selected_;
  const auto current = channel(index);
  const auto maps = current.mappings.value_or(std::vector<Mapping>{});
  const auto found = std::find_if(maps.begin(), maps.end(), [&](const Mapping& item) { return item.id == *velocityMapping_; });
  if (found == maps.end()) {
    velocityMapping_.reset();
    return;
  }
  const auto velocity = found->velocity;
  const std::string id = found->id;
  const bool invertible = index == kPedal;
  auto close = [this] { velocityMapping_.reset(); };
  const SkRect card = floatingCard(c, ui, size, 820, 14 + 34 + 10 + 320 + 14, close);
  const SkRect in = inset(card, 14);
  text(c, "Velocity \xC2\xB7 " + current.name + " \xC2\xB7 " + found->title(), SkRect::MakeXYWH(in.left(), in.top(), in.width() - 110, 34),
       style(16, theme::bronzeLight(), Align::leading, 0.7f));
  configActionButton(c, ui, "drummer.velocity.close", SkRect::MakeXYWH(in.right() - 100, in.top(), 100, 34), "Fechar", close);
  const SkRect editorRect = SkRect::MakeXYWH(in.left(), in.top() + 34 + 10, in.width(), 320);
  auto edit = [this, index, id](const std::function<void(Velocity&)>& change) {
    editChannel(index, [&](Channel& value) {
      if (!value.mappings) return;
      for (auto& map : *value.mappings)
        if (map.id == id) change(map.velocity);
    });
  };
  // Soft, Middle, Hard, Fixed, User e, só no HiHat Pedal, o Inverter.
  const float slots = invertible ? 6 : 5;
  const float slot = (editorRect.width() - 5 * (slots - 1)) / slots;
  for (int i = 0; i < 5; ++i) {
    DeckStyle mode;
    mode.palette = Palette::purple;
    mode.selected = velocity.mode == i;
    deckButton(c, ui, "drummer.velocity.mode." + std::to_string(i), SkRect::MakeXYWH(editorRect.left() + static_cast<float>(i) * (slot + 5), editorRect.top(), slot, 32),
               Velocity::modes[static_cast<std::size_t>(i)], mode, [edit, i] { edit([i](Velocity& v) { v.mode = i; }); });
  }
  if (invertible) {
    const bool inverted = velocity.inverted.value_or(false);
    DeckStyle invert;
    invert.palette = inverted ? Palette::green : Palette::grey;
    invert.selected = inverted;
    deckButton(c, ui, "drummer.velocity.invert", SkRect::MakeXYWH(editorRect.left() + 5 * (slot + 5) + 8, editorRect.top(), slot - 8, 32), "Inverter", invert,
               [edit, inverted] { edit([inverted](Velocity& v) { v.inverted = inverted ? std::nullopt : std::optional<bool>(true); }); });
  }
  const bool fixed = velocity.mode == 3;
  const float graphTop = editorRect.top() + 32 + 8;
  const float graphBottom = editorRect.bottom() - (fixed ? 30 + 8 : 0);
  const SkRect graph = SkRect::MakeLTRB(editorRect.left(), graphTop, editorRect.right() - 12 - 160, graphBottom);
  effects_.velocityGraph(c, ui, "drummer.velocity.graph", graph, velocity.points(), velocity.inputs(), swiftui::purple(), velocity.ceiling,
                         [edit](int point, int input, int value) {
                           edit([point, input, value](Velocity& v) {
                             // Fixed: arrastar move a linha inteira. Nos outros, o ponto muda e a curva vira User.
                             if (v.mode == 3) { v.fixed = std::max(1, value); return; }
                             if (v.mode != 4) {
                               v.userCurve = v.points();
                               v.userInputs = v.inputs();
                               v.mode = 4;
                             }
                             if (point >= 0 && point < static_cast<int>(v.userCurve.size())) v.userCurve[static_cast<std::size_t>(point)] = value;
                             v.userInputs = movingInput(v.userInputs, point, input);
                           });
                         });
  // Limitador: o teto do velocity (a linha laranja tracejada no gráfico).
  const SkRect column = SkRect::MakeLTRB(editorRect.right() - 160, graphTop, editorRect.right(), graphBottom);
  const float block = lineHeight(12) + 6 + 24 + 6 + lineHeight(16);
  float y = column.centerY() - block / 2;
  text(c, "Limitador", SkRect::MakeXYWH(column.left(), y, column.width(), lineHeight(12)), style(12, theme::primary()));
  y += lineHeight(12) + 6;
  effects_.slider(c, ui, "drummer.velocity.ceiling", SkRect::MakeXYWH(column.left(), y, column.width(), 24), (velocity.ceiling - 1) / 126.0, swiftui::orange(),
                  [edit](double value) {
                    const int next = 1 + static_cast<int>(std::lround(std::clamp(value, 0.0, 1.0) * 126));
                    edit([next](Velocity& v) { v.ceiling = next; });
                  });
  y += 24 + 6;
  text(c, std::to_string(velocity.ceiling), SkRect::MakeXYWH(column.left(), y, column.width(), lineHeight(16)), style(16, theme::primary()));
  if (fixed) {
    const SkRect row = SkRect::MakeXYWH(editorRect.left(), editorRect.bottom() - 30, editorRect.width(), 30);
    text(c, "Fixed: " + std::to_string(velocity.fixed), SkRect::MakeXYWH(row.left(), row.top(), 90, row.height()), style(12, theme::primary(), Align::leading));
    effects_.slider(c, ui, "drummer.velocity.fixed", SkRect::MakeLTRB(row.left() + 90 + 8, row.top() + 3, row.right(), row.bottom() - 3), (velocity.fixed - 1) / 126.0,
                    systemAccent(), [edit](double value) {
                      const int next = 1 + static_cast<int>(std::lround(std::clamp(value, 0.0, 1.0) * 126));
                      edit([next](Velocity& v) { v.fixed = next; });
                    });
  }
}

// MARK: download do pacote adicional

void DrummerPackView::open() {
  start_ = nowSeconds();
  const auto photos = Kit::photos();
  first_ = photos.empty() ? 0 : juce::Random::getSystemRandom().nextInt(static_cast<int>(photos.size()));
}

void DrummerPackView::render(SkCanvas& c, Ui& ui, SkSize size, const std::function<void()>& close) {
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  // Fotos da aba Kit passando ao fundo, trocando a cada 2 s com fade, sob uma sombra escura.
  const auto photos = Kit::photos();
  if (!photos.empty()) {
    const double elapsed = std::max(0.0, ui.time() - start_);
    const int step = static_cast<int>(elapsed / 2);
    const double phase = elapsed - step * 2.0;
    const int count = static_cast<int>(photos.size());
    const int current = (first_ + step) % count;
    if (step > 0 && phase < 0.9) {
      const float t = static_cast<float>(easeInOut(phase / 0.9));
      {
        Fade fade(c, 1 - t);
        image(c, drummerImage(model_, photos[static_cast<std::size_t>((current - 1 + count) % count)]), full, false);
      }
      Fade fade(c, t);
      image(c, drummerImage(model_, photos[static_cast<std::size_t>(current)]), full, false);
    } else {
      image(c, drummerImage(model_, photos[static_cast<std::size_t>(current)]), full, false);
    }
  }
  fill(c, full, black(0.62f));
  ui.animate(full, 2, 0);
  const SkRect area = inset(full, 30);
  const std::string& message = model_.drummerPackMessage();
  if (!message.empty()) {
    const float messageHeight = textHeight(message, 13, area.width());
    const float block = lineHeight(20) + 16 + messageHeight + 16 + 42;
    float y = area.centerY() - block / 2;
    text(c, "Bronze Drummer", SkRect::MakeXYWH(area.left(), y, area.width(), lineHeight(20)), style(20, theme::bronzeLight()));
    y += lineHeight(20) + 16;
    text(c, message, SkRect::MakeXYWH(area.left(), y, area.width(), messageHeight), style(13, swiftui::orange(), Align::center, 1, 6));
    y += messageHeight + 16;
    configActionButton(c, ui, "drummer.pack.close", SkRect::MakeXYWH(area.centerX() - 80, y, 160, 42), "Fechar", [close] { if (close) close(); });
    return;
  }
  const double total = static_cast<double>(std::max<std::int64_t>(1, model_.drummerPackTotalBytes()));
  const double done = static_cast<double>(model_.drummerPackDone());
  auto megabytes = [](double bytes) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.0f MB", bytes / 1048576.0);
    return std::string(buffer);
  };
  const float barHeight = 6;
  const float block = lineHeight(20) + 16 + lineHeight(14) + 16 + barHeight + 16 + lineHeight(12) + 16 + 42;
  float y = area.centerY() - block / 2;
  text(c, "Bronze Drummer", SkRect::MakeXYWH(area.left(), y, area.width(), lineHeight(20)), style(20, theme::bronzeLight()));
  y += lineHeight(20) + 16;
  text(c, "Baixando o pacote adicional\xE2\x80\xA6", SkRect::MakeXYWH(area.left(), y, area.width(), lineHeight(14)), style(14, white()));
  y += lineHeight(14) + 16;
  const float barWidth = std::min(420.0f, area.width());
  const SkRect bar = SkRect::MakeXYWH(area.centerX() - barWidth / 2, y, barWidth, barHeight);
  fill(c, capsule(bar), white(0.16f));
  const float progress = static_cast<float>(std::clamp(done / total, 0.0, 1.0));
  if (progress > 0) fill(c, capsule(SkRect::MakeXYWH(bar.left(), bar.top(), std::max(barHeight, barWidth * progress), barHeight)), theme::bronzeLight());
  y += barHeight + 16;
  text(c, megabytes(done) + " de " + megabytes(total), SkRect::MakeXYWH(area.left(), y, area.width(), lineHeight(12)), style(12, theme::secondary()));
  y += lineHeight(12) + 16;
  configActionButton(c, ui, "drummer.pack.cancel", SkRect::MakeXYWH(area.centerX() - 80, y, 160, 42), "Cancelar", [this, close] {
    model_.cancelDrummerPack();
    if (close) close();
  });
}

}  // namespace bk
