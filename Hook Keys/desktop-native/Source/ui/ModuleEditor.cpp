#include "ui/ModuleEditor.h"
#include "ui/EditorKit.h"
#include "ui/LibraryScreen.h"

#include "include/core/SkBlurTypes.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPathBuilder.h"

#include "model/ModuleEngine.h"
#include "hook_keys/ModuleEffects.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace bk {

namespace {

using namespace editor;

// Barra de abas: no celular os botões são do tamanho do dedo e a barra rola de lado.
#if JUCE_ANDROID
constexpr float kTabHeight = 60, kTabWidth = 136, kTabText = 17;
#else
constexpr float kTabHeight = 34, kTabWidth = 96, kTabText = 10;
#endif
constexpr float kGap = 6;

std::string milliseconds(double value) { return value >= 1000 ? format("%.1f s", value / 1000) : format("%.0f ms", value); }

int processorKind(ModuleEditor::Page page) {
  switch (page) {
    case ModuleEditor::Page::compressor: return 0;
    case ModuleEditor::Page::chorus: return 1;
    case ModuleEditor::Page::vibes: return 2;
    case ModuleEditor::Page::wah: return 3;
    case ModuleEditor::Page::phaser: return 4;
    case ModuleEditor::Page::amp: return 5;
    default: return -1;
  }
}

double origin(const std::optional<ParamDef>& definition) {
  if (!definition || !(definition->minimum < 0 && definition->maximum > 0)) return 0;
  return clamp01(definition->normalized(0));
}

const ParamDef kTuning{"Tuner", -12, 12, 0, ParamDef::Unit::semitones};
const ParamDef kLowCut{"Low Cut", 20, 1000, 20, ParamDef::Unit::frequency};
const ParamDef kCutoff{"Cutoff", 20, 20000, 20000, ParamDef::Unit::frequency};
const ParamDef kGain{"Gain", -36, 12, 0, ParamDef::Unit::decibels};

std::string tuningText(double semitones) { return std::abs(semitones) < 0.5 ? "0 st" : format("%+.0f st", semitones); }
std::string lowCutText(double hz) { return hz <= 20.5 ? "Off" : kLowCut.text(hz); }

/// BronzeDeckSurface do visual novo.
void deckSurface(SkCanvas& c, const SkRect& r, float radius = 3) {
  const SkRRect shape = rounded(r, radius + 5);
  fill(c, shape, theme::playerPanel());
  strokeBorder(c, shape, theme::panelBorder(), 1);
}

using ActionKind = ConfigAction;

void actionButton(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& label, ActionKind kind,
                  std::function<void()> tap) {
  configActionButton(c, ui, id, r, label, std::move(tap), kind);
}

/// Texto de um botão do deck em várias linhas (Re / Pedaling / ON).
void stackedLabel(SkCanvas& c, const SkRect& r, const std::vector<std::pair<std::string, float>>& lines, Color color) {
  float total = 0;
  for (const auto& entry : lines) total += lineHeight(entry.second);
  total += static_cast<float>(lines.size() - 1);
  float y = r.centerY() - total / 2;
  for (const auto& entry : lines) {
    TextStyle style;
    style.size = entry.second;
    style.color = color;
    text(c, entry.first, SkRect::MakeXYWH(r.left(), y, r.width(), lineHeight(entry.second)), style);
    y += lineHeight(entry.second) + 1;
  }
}

// MARK: EQ (BronzeEQBand)

struct EqBand {
  int type = 2;  // os códigos do EqBandType do motor: 0 Low Cut, 1 Low Shelf, 2 Band, 3 High Shelf, 4 High Cut
  double frequency = 1000, gain = 0, quality = 0.7071;
  int cutStages = 1;
  bool isCut() const { return type == 0 || type == 4; }
};

std::array<EqBand, 5> eqBands(const juce::var& equalizer) {
  std::array<EqBand, 5> bands{EqBand{1, 80}, EqBand{2, 250}, EqBand{2, 1000}, EqBand{2, 4000}, EqBand{3, 12000}};
  if (auto* items = equalizer.getProperty("bands", juce::var()).getArray()) {
    for (int i = 0; i < 5 && i < items->size(); ++i) {
      const auto& item = items->getReference(i);
      auto& band = bands[static_cast<std::size_t>(i)];
      band.type = std::clamp(static_cast<int>(number(item, "type", band.type)), 0, 4);
      band.frequency = number(item, "frequency", band.frequency);
      band.gain = number(item, "gain", band.gain);
      band.quality = number(item, "quality", band.quality);
      band.cutStages = std::clamp(static_cast<int>(number(item, "cutStages", band.cutStages)), 1, 8);
    }
  }
  return bands;
}

juce::var eqBandVar(const EqBand& band) {
  auto* object = new juce::DynamicObject();
  object->setProperty("type", band.type);
  object->setProperty("frequency", band.frequency);
  object->setProperty("gain", band.gain);
  object->setProperty("quality", band.quality);
  object->setProperty("cutStages", band.cutStages);
  return juce::var(object);
}

double eqFrequencyNormalized(const EqBand& band) { return std::log(band.frequency / 20) / std::log(1000.0); }
double eqGainNormalized(const EqBand& band) { return (band.gain + 24) / 48; }
double eqQualityNormalized(const EqBand& band) { return std::log(band.quality / 0.1) / std::log(120.0); }
void setEqFrequency(EqBand& band, double value) { if (std::isfinite(value)) band.frequency = 20 * std::pow(1000.0, std::clamp(value, 0.0, 1.0)); }
void setEqGain(EqBand& band, double value) { if (std::isfinite(value)) band.gain = -24 + std::clamp(value, 0.0, 1.0) * 48; }
void setEqQuality(EqBand& band, double value) { if (std::isfinite(value)) band.quality = 0.1 * std::pow(120.0, std::clamp(value, 0.0, 1.0)); }
std::string eqFrequencyText(const EqBand& band) {
  return band.frequency >= 1000 ? format("%.1f kHz", band.frequency / 1000) : format("%.0f Hz", band.frequency);
}
std::string eqCutText(int stages) { return stages == 8 ? "Brickwall" : std::to_string(stages * 12) + " dB/oct"; }

/// BronzeEQBand.responseDb: a mesma conta do gráfico do Mac (segue o DSP).
double eqResponseDb(const EqBand& band, double frequency, double sampleRate = 48000) {
  constexpr double pi = juce::MathConstants<double>::pi;
  if (band.isCut()) {
    const int stages = std::clamp(band.cutStages, 1, 8);
    const double center = std::min(sampleRate * 0.45, band.frequency);
    const double x = std::tan(pi * frequency / sampleRate) / std::tan(pi * center / sampleRate);
    const double ratio = band.type == 0 ? 1 / x : x;
    if (stages == 8 && ratio > 1) return -240;
    const double base = stages == 8 ? 0 : -10 * std::log10(1 + std::pow(ratio, 4.0 * stages));
    const double neutral = 1 / (2 * std::cos(pi / (4.0 * stages)));
    const double q = std::min(12.0, std::max(0.1, neutral * band.quality / 0.7071));
    const double real = 1 - x * x;
    return base + 20 * std::log10(std::hypot(real, x / neutral) / std::hypot(real, x / q));
  }
  const double w = 2 * pi * frequency / sampleRate;
  const double center = 2 * pi * std::min(sampleRate * 0.49, band.frequency) / sampleRate;
  const double a = std::pow(10.0, band.gain / 40), cs = std::cos(center), alpha = std::sin(center) / (2 * band.quality);
  double b0 = 1 + alpha * a, b1 = -2 * cs, b2 = 1 - alpha * a;
  double a0 = 1 + alpha / a, a1 = -2 * cs, a2 = 1 - alpha / a;
  if (band.type == 1 || band.type == 3) {
    const double slope = std::min(1.0, std::max(0.1, band.quality));
    const double t = std::sqrt(a) * std::sin(center) * std::sqrt((a + 1 / a) * (1 / slope - 1) + 2) / std::max(1.0, band.quality);
    if (band.type == 1) {
      b0 = a * ((a + 1) - (a - 1) * cs + t); b1 = 2 * a * ((a - 1) - (a + 1) * cs); b2 = a * ((a + 1) - (a - 1) * cs - t);
      a0 = (a + 1) + (a - 1) * cs + t; a1 = -2 * ((a - 1) + (a + 1) * cs); a2 = (a + 1) + (a - 1) * cs - t;
    } else {
      b0 = a * ((a + 1) + (a - 1) * cs + t); b1 = -2 * a * ((a - 1) + (a + 1) * cs); b2 = a * ((a + 1) + (a - 1) * cs - t);
      a0 = (a + 1) - (a - 1) * cs + t; a1 = 2 * ((a - 1) - (a + 1) * cs); a2 = (a + 1) - (a - 1) * cs - t;
    }
  }
  const double numerator = std::hypot(b0 + b1 * std::cos(w) + b2 * std::cos(2 * w), -b1 * std::sin(w) - b2 * std::sin(2 * w));
  const double denominator = std::hypot(a0 + a1 * std::cos(w) + a2 * std::cos(2 * w), -a1 * std::sin(w) - a2 * std::sin(2 * w));
  return 20 * std::log10(std::max(1e-8, numerator / std::max(1e-8, denominator)));
}

/// As cores das cinco faixas: .green, .cyan, .pink, .red, .purple.
Color eqBandColor(int index) {
  switch (index) {
    case 0: return swiftui::green();
    case 1: return swiftui::cyan();
    case 2: return swiftui::pink();
    case 3: return swiftui::red();
    default: return swiftui::purple();
  }
}

/// BronzeEQSpectrum: entrada (branca) e saída (verde, com o preenchimento) em curvas monotônicas.
void eqSpectrum(SkCanvas& c, const SkRect& r, const std::vector<float>& frame) {
  const std::size_t bins = frame.size() / 2;
  if (bins <= 1 || r.width() <= 0 || r.height() <= 0) return;
  const Color output = hex(0x69ed91);
  for (std::size_t trace : {std::size_t{1}, std::size_t{0}}) {
    const std::size_t offset = trace * bins;
    bool audible = false;
    for (std::size_t i = 0; i < bins && !audible; ++i) audible = frame[offset + i] > 0.1f / 102;
    if (!audible) continue;
    const float step = r.width() / static_cast<float>(bins - 1);
    auto y = [&](std::size_t i) { return r.top() + r.height() * (1 - frame[offset + i]); };
    auto tangent = [&](std::size_t i) {
      if (i == 0) return y(1) - y(0);
      if (i == bins - 1) return y(i) - y(i - 1);
      const float left = y(i) - y(i - 1), right = y(i + 1) - y(i);
      return left * right > 0 ? 2 * left * right / (left + right) : 0.0f;
    };
    SkPathBuilder line;
    float previousY = y(0), previousTangent = tangent(0);
    line.moveTo(r.left(), previousY);
    for (std::size_t i = 1; i < bins; ++i) {
      const float x = r.left() + static_cast<float>(i) * step, currentY = y(i), currentTangent = tangent(i);
      line.cubicTo(x - 2 * step / 3, previousY + previousTangent / 3, x - step / 3, currentY - currentTangent / 3, x, currentY);
      previousY = currentY;
      previousTangent = currentTangent;
    }
    const SkPath path = line.snapshot();
    if (trace == 1) {
      line.lineTo(r.right(), r.bottom());
      line.lineTo(r.left(), r.bottom());
      line.close();
      fill(c, line.detach(), opacity(output, 0.12f));
    }
    stroke(c, path, trace == 1 ? opacity(output, 0.75f) : white(0.38f), 1, true);
  }
}

// MARK: Arpeggiator e Pulse

const char* const kDivisions[] = {"1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/32 T"};

/// BronzePulse() do Mac.
juce::var defaultPulse() {
  auto* object = new juce::DynamicObject();
  object->setProperty("enabled", false);
  object->setProperty("sync", true);
  object->setProperty("division", 2);
  object->setProperty("rateMs", 125.0);
  object->setProperty("steps", 65535);
  object->setProperty("length", 16);
  object->setProperty("gate", 0.5);
  object->setProperty("depth", 1.0);
  object->setProperty("attack", 3.0);
  object->setProperty("release", 3.0);
  object->setProperty("swing", 0.0);
  return juce::var(object);
}

/// BronzeArpeggiator() do Mac.
juce::var defaultArpeggiator() {
  auto* object = new juce::DynamicObject();
  object->setProperty("enabled", false);
  object->setProperty("sync", true);
  object->setProperty("mode", 0);
  object->setProperty("division", 2);
  object->setProperty("rateMs", 125.0);
  object->setProperty("octaves", 1);
  object->setProperty("gate", 0.72);
  object->setProperty("swing", 0.0);
  object->setProperty("autoFaderEnabled", false);
  object->setProperty("autoFaderHalf", false);
  object->setProperty("autoFaderDepthDb", 5.0);
  return juce::var(object);
}


/// Fader do Auto Fader (BronzeSkiaControl .fader no app do Mac): trilho cinza de ponta redonda e a
/// parte de baixo acesa até o valor.
void thinFader(SkCanvas& c, const SkRect& r, double value, Color accent) {
  const float centerX = r.centerX();
  const float top = r.top() + r.height() * 0.08f, bottom = r.top() + r.height() * 0.92f;
  const float width = std::max(4.0f, r.width() * 0.12f);
  line(c, {centerX, top}, {centerX, bottom}, white(0.24f), width, true);
  const float y = bottom - static_cast<float>(clamp01(value)) * (bottom - top);
  line(c, {centerX, y}, {centerX, bottom}, accent, width, true);
}

/// editEQBand do Mac: muda uma faixa e manda o EQ inteiro ao motor.
using PartEdit = std::function<void(const std::function<void(juce::DynamicObject&)>&)>;

void editEqBand(const PartEdit& apply, int index, const std::function<void(EqBand&)>& edit) {
  if (index < 0 || index >= 5) return;
  apply([index, &edit](juce::DynamicObject& equalizer) {
    auto bands = eqBands(juce::var(&equalizer));
    edit(bands[static_cast<std::size_t>(index)]);
    juce::Array<juce::var> items;
    for (const auto& band : bands) items.add(eqBandVar(band));
    equalizer.setProperty("bands", juce::var(items));
  });
}

}  // namespace

ModuleEditor::ModuleEditor(AppModel& model, Host host) : model_(model), host_(std::move(host)) {}

// MARK: canal do Bronze Drummer

namespace {
juce::var deepCopy(const juce::var& value) { return value.isVoid() ? juce::var() : juce::JSON::parse(juce::JSON::toString(value, true)); }
}  // namespace

void ModuleEditor::setDrummerChannel(int module, int channel, int page) {
  // Outro canal ou outra página: como o .id do Mac, a página começa de novo (banda 1 do EQ etc.).
  if (module_ != module || drummerChannel_ != channel || drummerPage_ != page) {
    selectedBand_ = 0;
    heldBand_.reset();
    sliderGrab_.reset();
    faderGrab_.reset();
    delayTap_.reset();
  }
  module_ = module;
  drummerChannel_ = channel;
  drummerPage_ = page;
}

juce::var ModuleEditor::part(AppModel::Part which) const {
  if (!drummerChannel_) return model_.modulePart(module_, which);
  const auto* kit = model_.drummerKit(module_);
  if (kit == nullptr) return {};
  const auto channel = kit->at(*drummerChannel_);
  switch (which) {
    case AppModel::Part::equalizer: return deepCopy(channel.equalizer);
    case AppModel::Part::reverb: return deepCopy(channel.reverb);
    case AppModel::Part::delay: return deepCopy(channel.delay);
    case AppModel::Part::soundEffects: {
      auto* object = new juce::DynamicObject();
      object->setProperty("compressor", deepCopy(channel.compressor));
      return juce::var(object);
    }
    default: return {};
  }
}

void ModuleEditor::editPart(AppModel::Part which, const std::function<void(juce::DynamicObject&)>& change) {
  if (!drummerChannel_) {
    model_.editModulePart(module_, which, change);
    return;
  }
  auto value = part(which);
  auto* object = value.getDynamicObject();
  if (object == nullptr) return;
  change(*object);
  const int index = *drummerChannel_;
  // O kit salvo e os presets dividem os objetos com o kit: a parte nova é sempre outra cópia.
  model_.editDrummerKit(module_, [&](drummer::Kit& kit) {
    auto& channel = kit.at(index);
    switch (which) {
      case AppModel::Part::equalizer: channel.equalizer = drummer::equalizerFrom(value); break;
      case AppModel::Part::reverb: channel.reverb = drummer::reverbFrom(value); break;
      case AppModel::Part::delay: channel.delay = drummer::delayFrom(value); break;
      case AppModel::Part::soundEffects: channel.compressor = drummer::compressorFrom(value.getProperty("compressor", juce::var())); break;
      default: break;
    }
  });
}

std::function<void(const std::function<void(juce::DynamicObject&)>&)> ModuleEditor::partEditor(AppModel::Part which) {
  return [this, which](const std::function<void(juce::DynamicObject&)>& change) { editPart(which, change); };
}

void ModuleEditor::renderEffectPage(SkCanvas& c, Ui& ui, const SkRect& r, Page page) {
  switch (page) {
    case Page::equalizer: equalizerPage(c, ui, r); break;
    case Page::compressor: processorPage(c, ui, r, 0); break;
    case Page::reverb: reverbPage(c, ui, r); break;
    case Page::delay: delayPage(c, ui, r); break;
    default: break;
  }
}

void ModuleEditor::open(int module) {
  module_ = module;
  drummerChannel_.reset();
  page_ = model_.isVocoder(module) ? Page::vocoder : Page::envelope;
  showingConfig_ = false;
  intensityMode_.reset();
  toneTab_ = 0;
  performanceSection_ = 1;
  delayTap_.reset();
  selectedBand_ = 0;
  heldBand_.reset();
  sliderGrab_.reset();
}

// MARK: tela

void ModuleEditor::render(SkCanvas& c, Ui& ui, SkSize size) {
  // O módulo ficou sem o Vocoder com a página dele aberta.
  if ((page_ == Page::vocoder || page_ == Page::vocoderLibrary) && !model_.isVocoder(module_)) page_ = Page::envelope;
  // Os medidores do Vocoder só são lidos com a página dele aberta.
  model_.setVocoderScreen(page_ == Page::vocoder && !showingConfig_ && !intensityMode_ ? std::optional<int>(module_) : std::nullopt);
  if (showingConfig_) {
    // fullScreenCover do Config: a tela do editor sai de baixo.
    model_.setSpectrumModule(std::nullopt);
    configDialog(c, ui, size);
    return;
  }
  if (intensityMode_) {
    // fullScreenCover da intensidade (segurar LFO, Tremolo ou Pan).
    model_.setSpectrumModule(std::nullopt);
    intensityDialog(c, ui, size);
    return;
  }
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  const SkRect area = inset(full, 10);
  // VStack(spacing: 10) { nome 17; abas + 6; página; [fileira de baixo 82]; ações 54 }
  float y = area.top();
  TextStyle name;
  name.size = 17;
  std::string title = model_.moduleSoundName(module_);
  if (module_ == 6) title = "Bronze B3";
  else if (module_ == 7) title = "Bronze Synth";
  else if (title.empty() || title == "+") title = "M\xC3\xB3" "dulo " + std::to_string(module_ + 1);
  text(c, title, SkRect::MakeXYWH(area.left(), y, area.width(), 24), name);
  y += 24 + 10;
  tabBar(c, ui, SkRect::MakeXYWH(area.left(), y, area.width(), kTabHeight + 6));
  y += kTabHeight + 6 + 10;
  const bool cards = module_ != 6 && page_ != Page::equalizer && page_ != Page::performance;
  // O espectro do EQ só é lido com a página aberta.
  model_.setSpectrumModule(page_ == Page::equalizer ? std::optional<int>(module_) : std::nullopt);
  const float bottom = area.bottom() - 54 - 10 - (cards ? 82 + 10 : 0);
  const SkRect page = SkRect::MakeLTRB(area.left(), y, area.right(), bottom);
  switch (page_) {
    case Page::envelope: envelopePage(c, ui, page); break;
    case Page::reverb: reverbPage(c, ui, page); break;
    case Page::delay: delayPage(c, ui, page); break;
    case Page::equalizer: equalizerPage(c, ui, page); break;
    case Page::arpeggiator: arpeggiatorPage(c, ui, page); break;
    case Page::pulse: pulsePage(c, ui, page); break;
    case Page::tone: tonePage(c, ui, page); break;
    case Page::vocoder: vocoderPage(c, ui, page); break;
    case Page::vocoderLibrary: if (host_.vocoderLibrary) host_.vocoderLibrary->renderVocoder(c, ui, page); break;
    case Page::performance:
      if (performanceSection_ == 1 || performanceSection_ == 4) velocityEditor(c, ui, page, performanceSection_ == 4);
      else if (performanceSection_ == 3) glidePage(c, ui, page);
      else modulationPage(c, ui, page);
      break;
    case Page::compressor:
    case Page::chorus:
    case Page::wah:
    case Page::phaser:
    case Page::amp:
    case Page::vibes: processorPage(c, ui, page, processorKind(page_)); break;
    default: break;
  }
  if (cards) performanceCards(c, ui, SkRect::MakeXYWH(area.left(), bottom + 10, area.width(), 82));
  actions(c, ui, SkRect::MakeLTRB(area.left(), area.bottom() - 54, area.right(), area.bottom()));
  if (previewOpen()) host_.vocoderLibrary->renderPreview(c, ui, size);
}

void ModuleEditor::tabBar(SkCanvas& c, Ui& ui, const SkRect& r) {
  struct Tab { std::string label; Palette palette; std::optional<Page> page; };
  std::vector<Tab> tabs;
  if (module_ != 6) tabs.push_back({"Config", Palette::green, std::nullopt});
  if (model_.isVocoder(module_)) {
    tabs.push_back({Vocoder::displayName, Palette::red, Page::vocoder});
    tabs.push_back({"Biblioteca", Palette::green, Page::vocoderLibrary});
  }
  // Synth: a primeira página é "Geral" (Cutoff, Velocity e Gain) no lugar do Envelope.
  tabs.push_back({module_ == 7 ? "Geral" : "Envelope", Palette::bronze, Page::envelope});
  tabs.push_back({"EQ", Palette::cyan, Page::equalizer});
  if (module_ != 6) tabs.push_back({"Compressor", Palette::yellow, Page::compressor});
  tabs.push_back({"Chorus", Palette::purple, Page::chorus});
  tabs.push_back({"Wah", Palette::pink, Page::wah});
  tabs.push_back({"Phaser", Palette::blue, Page::phaser});
  tabs.push_back({"Amp", Palette::red, Page::amp});
  if (module_ != 6) tabs.push_back({"Vibes", Palette::bronze, Page::vibes});
  tabs.push_back({"Reverb", Palette::green, Page::reverb});
  tabs.push_back({"Delay", Palette::purple, Page::delay});
  if (module_ != 6) tabs.push_back({"Arpeggiator", Palette::pink, Page::arpeggiator});
  tabs.push_back({"Pulse", Palette::red, Page::pulse});
  // HStack(spacing: 2) com largura mínima que estica até ocupar a barra.
  // Quando não cabem, a barra rola na horizontal (BronzeScrollingTabBar).
  const float count = static_cast<float>(tabs.size());
  const float width = std::max(kTabWidth, (r.width() - 2 * (count - 1)) / count);
  const float height = r.height() - 6;
  const float overflow = std::max(0.0f, count * width + 2 * (count - 1) - r.width());
  tabScroll_ = std::clamp(tabScroll_, 0.0f, overflow);
  if (overflow > 0) {
    Gesture scroll;
    scroll.wheel = [this, overflow](float dy) { tabScroll_ = std::clamp(tabScroll_ - dy, 0.0f, overflow); };
    scroll.minimumDistance = 6;
    scroll.drag = [this, overflow, start = tabScroll_](const DragInfo& info) {
      tabScroll_ = std::clamp(start - info.translation.x(), 0.0f, overflow);
    };
    ui.add("editor.tabs", r, std::move(scroll));
  }
  c.save();
  c.clipRect(SkRect::MakeLTRB(r.left() - 2, r.top() - 2, r.right() + 2, r.bottom()));
  for (std::size_t i = 0; i < tabs.size(); ++i) {
    const auto& tab = tabs[i];
    const SkRect cell = SkRect::MakeXYWH(r.left() - tabScroll_ + static_cast<float>(i) * (width + 2), r.top(), width, height);
    if (cell.right() < r.left() || cell.left() > r.right()) continue;
    const std::string id = "editor.tab." + tab.label;
    const bool selected = tab.page && *tab.page == page_;
    configTab(c, ui, id, cell, tab.label, tab.palette, selected, kTabText);
    ui.tap(id, SkRect::MakeLTRB(std::max(cell.left(), r.left()), cell.top(), std::min(cell.right(), r.right()), cell.bottom()), [this, tab] {
      if (!tab.page) { showingConfig_ = true; return; }
      if (*tab.page == Page::vocoderLibrary) showVocoderLibrary();
      page_ = *tab.page;
      delayTap_.reset();
      heldBand_.reset();
      sliderGrab_.reset();
      faderGrab_.reset();
    });
  }
  c.restore();
}

void ModuleEditor::actions(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto enabled = pageEnabled();
  const int count = enabled ? 3 : 2;
  const float width = (r.width() - 12 * static_cast<float>(count - 1)) / static_cast<float>(count);
  float x = r.left();
  actionButton(c, ui, "editor.back", SkRect::MakeXYWH(x, r.top(), width, r.height()), "Voltar", ActionKind::back,
               [this] {
                 // Das telas avançadas, Voltar leva à página inicial do módulo.
                 if (page_ == Page::performance || page_ == Page::tone) { page_ = model_.isVocoder(module_) ? Page::vocoder : Page::envelope; sliderGrab_.reset(); }
                 else if (host_.close) host_.close();
               });
  x += width + 12;
  if (enabled) {
    const bool on = *enabled;
    actionButton(c, ui, "editor.onoff", SkRect::MakeXYWH(x, r.top(), width, r.height()), on ? "ON" : "OFF", on ? ActionKind::on : ActionKind::off,
                 [this, on] { setPageEnabled(!on); });
    x += width + 12;
  }
  actionButton(c, ui, "editor.reset", SkRect::MakeXYWH(x, r.top(), width, r.height()), "Reset", ActionKind::reset, [this] {
    AlertOverlay alert;
    alert.title = "Restaurar os par\xC3\xA2metros desta p\xC3\xA1gina?";
    alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
    alert.buttons.push_back({"Restaurar", AlertButton::Role::destructive, [this] { resetPage(); }});
    if (host_.openAlert) host_.openAlert(alert);
  });
}

std::optional<bool> ModuleEditor::pageEnabled() const {
  switch (page_) {
    case Page::reverb: return flag(part(AppModel::Part::reverb), "enabled", false);
    case Page::delay: return flag(part(AppModel::Part::delay), "enabled", false);
    case Page::equalizer: return flag(part(AppModel::Part::equalizer), "enabled", false);
    case Page::pulse: return flag(model_.modulePart(module_, AppModel::Part::pulse), "enabled", false);
    case Page::arpeggiator: return flag(model_.modulePart(module_, AppModel::Part::arpeggiator), "enabled", false);
    default: break;
  }
  const int kind = processorKind(page_);
  if (kind < 0) return std::nullopt;
  const auto effects = part(AppModel::Part::soundEffects);
  return flag(effects.getProperty(kProcessorKeys[kind], juce::var()), "enabled", false);
}

void ModuleEditor::setPageEnabled(bool enabled) {
  auto simple = [&](AppModel::Part part) {
    model_.editModulePart(module_, part, [enabled](juce::DynamicObject& object) { object.setProperty("enabled", enabled); });
  };
  switch (page_) {
    case Page::reverb: simple(AppModel::Part::reverb); return;
    case Page::delay: simple(AppModel::Part::delay); return;
    case Page::equalizer: simple(AppModel::Part::equalizer); return;
    case Page::pulse: simple(AppModel::Part::pulse); return;
    case Page::arpeggiator: simple(AppModel::Part::arpeggiator); return;
    default: break;
  }
  const int kind = processorKind(page_);
  if (kind < 0) return;
  editPart(AppModel::Part::soundEffects, [kind, enabled](juce::DynamicObject& effects) {
    auto processor = effects.getProperty(kProcessorKeys[kind]);
    if (auto* object = processor.getDynamicObject()) object->setProperty("enabled", enabled);
  });
}

void ModuleEditor::resetPage() {
  if (page_ == Page::tone || page_ == Page::performance) { resetAdvancedPage(); return; }
  if (page_ == Page::vocoder || page_ == Page::vocoderLibrary) {
    model_.editVocoder(module_, [](Vocoder& vocoder) {
      const bool library = vocoder.carrier == Vocoder::libraryCarrier;
      vocoder = Vocoder();
      if (library) vocoder.carrier = Vocoder::libraryCarrier;
    });
    return;
  }
  const auto defaults = model_.moduleDefaults(module_);
  auto part = [&](const char* key) { return defaults.getProperty(key, juce::var()); };
  switch (page_) {
    case Page::reverb: model_.replaceModulePart(module_, AppModel::Part::reverb, part("reverb")); return;
    case Page::delay: model_.replaceModulePart(module_, AppModel::Part::delay, part("delay")); return;
    case Page::envelope:
      if (module_ == 7) { resetGeneralPage(); return; }
      model_.resetEnvelopePage(module_);
      return;
    case Page::equalizer: model_.replaceModulePart(module_, AppModel::Part::equalizer, part("equalizer")); return;
    case Page::pulse: {
      const auto value = part("pulse");
      model_.replaceModulePart(module_, AppModel::Part::pulse, value.isObject() ? value : defaultPulse());
      return;
    }
    case Page::arpeggiator: {
      const auto value = part("arpeggiator");
      model_.replaceModulePart(module_, AppModel::Part::arpeggiator, value.isObject() ? value : defaultArpeggiator());
      return;
    }
    default: break;
  }
  const int kind = processorKind(page_);
  if (kind < 0) return;
  // O efeito volta ao valor do timbre (ou aos iniciais de cada parâmetro).
  auto initial = part("soundEffects").getProperty(kProcessorKeys[kind], juce::var());
  editPart(AppModel::Part::soundEffects, [kind, initial](juce::DynamicObject& effects) {
    if (initial.isObject()) {
      effects.setProperty(kProcessorKeys[kind], juce::JSON::parse(juce::JSON::toString(initial, true)));
      return;
    }
    auto* fresh = new juce::DynamicObject();
    fresh->setProperty("enabled", false);
    std::vector<double> values;
    for (const auto& parameter : processorParameters(kind)) values.push_back(parameter.initial);
    fresh->setProperty("values", arrayOf(values));
    fresh->setProperty("vinylEnabled", true);
    effects.setProperty(kProcessorKeys[kind], juce::var(fresh));
  });
}

// MARK: Envelope

void ModuleEditor::envelopeDisplay(SkCanvas& c, const SkRect& r) {
  const SkRRect shape = rounded(r, 16);
  fillVertical(c, shape, {hex(0x10131a), hex(0x05070a)});
  c.save();
  c.clipRRect(shape, true);
  const auto envelope = model_.modulePart(module_, AppModel::Part::envelope);
  const double attack = number(envelope, "attackMs", 0), hold = number(envelope, "holdMs", 15000), decay = number(envelope, "decayMs", 25000);
  const double release = number(envelope, "releaseMs", 300), sustain = number(envelope, "sustainDb", 0);
  const float labels = r.height() < 110 ? 14 : 20;
  const float padding = 14;
  const float width = std::max(1.0f, r.width() - padding * 2);
  const float top = r.top() + padding + 10, bottom = std::max(top + 1, r.bottom() - padding - labels);
  const float height = bottom - top;
  auto v = [](double normalized) { return std::sqrt(clamp01(normalized)); };
  const double segments[5] = {0.05 + 0.9 * v(attack / 15000), 0.9 * v(hold / 15000), 0.05 + 0.9 * v(decay / 25000), 0.6,
                              0.05 + 0.9 * v(release / 25000)};
  double total = 0;
  for (double s : segments) total += s;
  const float scale = width / static_cast<float>(total);
  const float sustainY = top + static_cast<float>(1 - clamp01((sustain + 60) / 60)) * height;
  const float x0 = r.left() + padding;
  const float x1 = x0 + static_cast<float>(segments[0]) * scale, x2 = x1 + static_cast<float>(segments[1]) * scale;
  const float x3 = x2 + static_cast<float>(segments[2]) * scale, x4 = x3 + static_cast<float>(segments[3]) * scale;
  const float x5 = x4 + static_cast<float>(segments[4]) * scale;
  // Grade
  for (int i = 1; i < 12; ++i) {
    const float x = r.left() + padding + width * static_cast<float>(i) / 12;
    line(c, {x, top}, {x, bottom}, white(0.045f), 1, false);
  }
  for (int i = 0; i <= 4; ++i) {
    const float y = top + height * static_cast<float>(i) / 4;
    line(c, {r.left() + padding, y}, {r.left() + padding + width, y}, white(0.045f), 1, false);
  }
  SkPathBuilder curve;
  curve.moveTo(x0, bottom);
  curve.lineTo(x1, top);
  curve.lineTo(x2, top);
  curve.quadTo(x2 + (x3 - x2) * 0.15f, sustainY, x3, sustainY);
  curve.lineTo(x4, sustainY);
  curve.quadTo(x4 + (x5 - x4) * 0.15f, bottom, x5, bottom);
  const SkPath path = curve.snapshot();
  curve.lineTo(x0, bottom);
  curve.close();
  const Color light = theme::bronzeLight();
  fillGradient(c, curve.detach(), {r.centerX(), top}, {r.centerX(), bottom}, {{opacity(light, 0.38f), 0}, {opacity(light, 0.02f), 1}});
  SkPaint glow;
  glow.setAntiAlias(true);
  glow.setStyle(SkPaint::kStroke_Style);
  glow.setStrokeWidth(6);
  glow.setStrokeCap(SkPaint::kRound_Cap);
  glow.setStrokeJoin(SkPaint::kRound_Join);
  glow.setColor4f(opacity(light, 0.5f));
  glow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 5));  // .blur(radius: 5)
  c.drawPath(path, glow);
  SkPaint main;
  main.setAntiAlias(true);
  main.setStyle(SkPaint::kStroke_Style);
  main.setStrokeWidth(2.2f);
  main.setStrokeCap(SkPaint::kRound_Cap);
  main.setStrokeJoin(SkPaint::kRound_Join);
  main.setColor4f(light);
  c.drawPath(path, main);
  const Color colors[5] = {swiftui::pink(), swiftui::green(), swiftui::purple(), swiftui::cyan(), swiftui::orange()};
  const SkPoint points[5] = {{x1, top}, {x2, top}, {x3, sustainY}, {x4, sustainY}, {x5, bottom}};
  for (int i = 0; i < 5; ++i) {
    const SkRect dot = SkRect::MakeXYWH(points[i].x() - 4.5f, points[i].y() - 4.5f, 9, 9);
    shadow(c, SkRRect::MakeOval(dot), colors[i], 4);
    fill(c, SkRRect::MakeOval(dot), colors[i]);
    stroke(c, SkRRect::MakeOval(dot), black(0.6f), 1.5f);
  }
  const char* letters[5] = {"A", "H", "D", "S", "R"};
  const std::string values[5] = {milliseconds(attack), milliseconds(hold), milliseconds(decay),
                                 sustain <= -60 ? "\xE2\x88\x92\xE2\x88\x9E dB" : format("%.1f dB", sustain), milliseconds(release)};
  const float centers[5] = {(x0 + x1) / 2, (x1 + x2) / 2, (x2 + x3) / 2, (x3 + x4) / 2, (x4 + x5) / 2};
  const float size = labels < 20 ? 8 : 10;
  for (int i = 0; i < 5; ++i) {
    const float w1 = textWidth(letters[i], size), w2 = textWidth(values[i], size);
    const float left = centers[i] - (w1 + 3 + w2) / 2;
    const SkRect row = SkRect::MakeXYWH(left, bottom + labels / 2 + 4 - lineHeight(size) / 2, w1 + 3 + w2 + 2, lineHeight(size));
    // HStack(spacing: 3) do Mac: 3 pt entre a letra e o valor, não um espaço da fonte (que é mais largo).
    TextStyle letter;
    letter.size = size;
    letter.color = colors[i];
    letter.align = Align::leading;
    text(c, letters[i], SkRect::MakeXYWH(left, row.top(), w1 + 1, row.height()), letter);
    TextStyle value = letter;
    value.color = white(0.7f);
    text(c, values[i], SkRect::MakeXYWH(left + w1 + 3, row.top(), w2 + 2, row.height()), value);
  }
  TextStyle caption;
  caption.size = 9;
  caption.tracking = 1.5f;
  caption.color = white(0.4f);
  caption.align = Align::leading;
  text(c, "ENVELOPE  \xC2\xB7  AHDSR", SkRect::MakeXYWH(r.left() + padding, r.top() + 8, r.width() / 2, lineHeight(9)), caption);
  c.restore();
  stroke(c, shape, white(0.08f), 1);
}

void ModuleEditor::envelopePage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  // Synth (página Geral): só a fileira de Cutoff, Velocity e Gain, com a altura toda.
  const float display = std::max(70.0f, r.height() * 0.3f);
  if (index != 7) envelopeDisplay(c, SkRect::MakeXYWH(r.left(), r.top(), r.width(), display));
  const float rows = (r.height() - display - 2 * kGap) / 2;
  const SkRect first = SkRect::MakeXYWH(r.left(), r.top() + display + kGap, r.width(), rows);
  const SkRect second = index == 7 ? r : SkRect::MakeXYWH(r.left(), first.bottom() + kGap, r.width(), rows);
  const auto envelope = model_.modulePart(index, AppModel::Part::envelope);
  struct Env { const char* name; const char* key; double maximum; Color tint; };
  const bool piano = layout::isSampleModule(index);
  std::vector<Env> top{{"Attack", "attackMs", 15000, swiftui::pink()}, {"Hold", "holdMs", 15000, swiftui::green()},
                       {"Decay", "decayMs", 25000, swiftui::purple()}};
  if (piano) top.push_back({"Sustain", "sustainDb", 0, swiftui::cyan()});
  top.push_back({"Release", "releaseMs", 25000, swiftui::orange()});
  auto envelopeCard = [&](const Env& env, const SkRect& cell) {
    const bool sustain = std::string(env.key) == "sustainDb";
    const double raw = number(envelope, env.key, sustain ? 0 : std::string(env.key) == "releaseMs" ? 300 : std::string(env.key) == "attackMs" ? 0 : env.maximum);
    Card card;
    card.id = std::string("editor.env.") + env.key;
    {
      // EnvelopeParameter do Mac: Attack, Release, Hold, Decay, Sustain.
      static const std::string order[] = {"attackMs", "releaseMs", "holdMs", "decayMs", "sustainDb"};
      const auto found = std::find(std::begin(order), std::end(order), std::string(env.key));
      card.learn = "env:" + std::to_string(index) + ":" + std::to_string(found - std::begin(order));
    }
    card.title = env.name;
    card.tint = env.tint;
    card.value = sustain ? clamp01((raw + 60) / 60) : clamp01(raw / env.maximum);
    card.text = sustain ? (raw <= -60 ? "\xE2\x88\x92\xE2\x88\x9E dB" : format("%.1f dB", raw)) : milliseconds(raw);
    card.definition = sustain ? ParamDef(env.name, -60, 0, 0, ParamDef::Unit::decibels) : ParamDef(env.name, 0, env.maximum, 0, ParamDef::Unit::milliseconds);
    const std::string key = env.key;
    const double maximum = env.maximum;
    card.change = [this, index, key, sustain, maximum](double n) {
      model_.editModulePart(index, AppModel::Part::envelope, [&](juce::DynamicObject& e) {
        e.setProperty(juce::Identifier(key), sustain ? -60 + clamp01(n) * 60 : clamp01(n) * maximum);
      });
    };
    // Bronze B3: envelope fixo no padrão, só para ver.
    if (index == 6) {
      card.enabled = false;
      card.locked = true;
      card.learn.clear();
    }
    parameterCard(c, ui, cell, card);
  };
  if (index != 7) {
    const float count = static_cast<float>(top.size());
    const float width = (first.width() - kGap * (count - 1)) / count;
    for (std::size_t i = 0; i < top.size(); ++i)
      envelopeCard(top[i], SkRect::MakeXYWH(first.left() + static_cast<float>(i) * (width + kGap), first.top(), width, first.height()));
  }
  // Tuner | Low Cut + Cutoff | Limite Velocity | Gain (cinco colunas nos módulos de timbre).
  // Synth: Cutoff | Velocity | Gain. B3: Sustain | Modulação (largura de dois), sem o Gain.
  const float columns = index == 6 || index == 7 ? 3 : piano ? 5 : 4;
  const float width = std::max(1.0f, (second.width() - (columns - 1) * kGap) / columns);
  float x = second.left();
  const auto performance = model_.performanceValue(index);
  const auto tone = model_.modulePart(index, AppModel::Part::tone);
  if (piano) {
    const double tuning = std::round(number(performance, "tuning", 0));  // sempre semitons inteiros
    Card card;
    card.id = "editor.tuner";
    card.title = "Tuner";
    card.text = tuningText(tuning);
    card.value = clamp01((tuning + 12) / 24);
    card.tint = swiftui::yellow();
    card.definition = kTuning;
    card.step = 1.0 / 24;
    card.origin = 0.5;
    card.change = [this, index](double n) {
      model_.editPerformance(index, [n](juce::DynamicObject& p) {
        const double value = std::round(std::clamp(clamp01(n) * 24 - 12, -12.0, 12.0));
        if (value == 0) p.removeProperty("tuning"); else p.setProperty("tuning", value);
      });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(x, second.top(), width, second.height()), card);
    x += width + kGap;
    const double lowCut = number(performance, "lowCutHz", 20);
    Card low;
    low.id = "editor.lowcut";
    low.title = "Low Cut";
    low.text = lowCutText(lowCut);
    low.value = clamp01(kLowCut.normalized(lowCut));
    low.tint = swiftui::cyan();
    low.definition = kLowCut;
    low.change = [this, index](double n) {
      model_.editPerformance(index, [n](juce::DynamicObject& p) {
        const double hz = std::clamp(kLowCut.value(n), 20.0, 1000.0);
        if (hz <= 20.5) p.removeProperty("lowCutHz"); else p.setProperty("lowCutHz", std::round(hz));
      });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(x, second.top(), width, second.height()), low);
    x += width + kGap;
  } else if (index != 7) {
    // B3: o Sustain desce para esta fileira.
    envelopeCard({"Sustain", "sustainDb", 0, swiftui::cyan()}, SkRect::MakeXYWH(x, second.top(), width, second.height()));
    x += width + kGap;
  }
  if (index == 6) {
    // Modulação sem o menu Intensity no knob (o cartão daqui não abre a tela do Mod).
    modulationCard(c, ui, SkRect::MakeXYWH(x, second.top(), width * 2 + kGap, second.height()), false);
    return;
  }
  auto setCutoff = [this, index](double n) {
    model_.editModulePart(index, AppModel::Part::tone, [n](juce::DynamicObject& t) {
      auto values = numbers(juce::var(&t), "values");
      if (values.size() < 2) values = {20000, 0, 5, 200, 1, 200, 4};
      values[0] = kCutoff.value(n);
      t.setProperty("values", arrayOf(values));
    });
  };
  if (!piano) {
    // Synth: o Cutoff num cartão próprio, sem o botão Envelope.
    const auto values = numbers(tone, "values");
    const double cutoff = values.empty() ? 20000.0 : values[0];
    Card card;
    card.id = "editor.cutoff";
    card.learn = "tone:" + std::to_string(index) + ":0";
    card.title = "Cutoff";
    card.text = kCutoff.text(cutoff);
    card.value = clamp01(kCutoff.normalized(cutoff));
    card.tint = swiftui::cyan();
    card.definition = kCutoff;
    card.change = setCutoff;
    parameterCard(c, ui, SkRect::MakeXYWH(x, second.top(), width, second.height()), card);
    x += width + kGap;
  } else {
    // Cutoff com o botão Envelope ao lado (sideLayout): knob à esquerda, botão com 40% do cartão.
    const SkRect cell = SkRect::MakeXYWH(x, second.top(), width, second.height());
    encoderTile(c, cell);
    const double cutoff = [&] {
      const auto values = numbers(tone, "values");
      return values.empty() ? 20000.0 : values[0];
    }();
    const float buttonWidth = std::max(70.0f, cell.width() * 0.4f);
    const float buttonHeight = std::min(40.0f, std::max(28.0f, cell.height() * 0.26f));
    const SkRect knobArea = SkRect::MakeLTRB(cell.left(), cell.top(), cell.right() - 8 - buttonWidth - 8, cell.bottom());
    Card card;
    card.id = "editor.cutoff";
    card.learn = "tone:" + std::to_string(index) + ":0";
    card.title = "Cutoff";
    card.text = kCutoff.text(cutoff);
    card.value = clamp01(kCutoff.normalized(cutoff));
    card.tint = swiftui::cyan();
    card.definition = kCutoff;
    card.plain = true;
    card.change = setCutoff;
    parameterCard(c, ui, knobArea, card);
    DeckStyle cyan;
    cyan.palette = Palette::cyan;
    cyan.size = 14;
    deckButton(c, ui, "editor.cutoff.envelope", SkRect::MakeXYWH(cell.right() - 8 - buttonWidth, cell.centerY() - buttonHeight / 2, buttonWidth, buttonHeight),
               "Envelope", cyan, [this] { page_ = Page::tone; toneTab_ = 0; sliderGrab_.reset(); });
    x += width + kGap;
  }
  velocityRange(c, ui, SkRect::MakeXYWH(x, second.top(), width, second.height()));
  x += width + kGap;
  if (index != 6) {
    const auto values = numbers(tone, "values");
    const double gain = values.size() > 1 ? values[1] : 0;
    Card card;
    card.id = "editor.gain";
    card.learn = "tone:" + std::to_string(index) + ":1";
    card.title = "Gain";
    card.text = kGain.text(gain);
    card.value = clamp01(kGain.normalized(gain));
    card.tint = swiftui::orange();
    card.definition = kGain;
    card.origin = origin(kGain);
    card.change = [this, index](double n) {
      model_.editModulePart(index, AppModel::Part::tone, [n](juce::DynamicObject& t) {
        auto values = numbers(juce::var(&t), "values");
        if (values.size() < 2) values = {20000, 0, 5, 200, 1, 200, 4};
        values[1] = kGain.value(n);
        t.setProperty("values", arrayOf(values));
      });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(x, second.top(), width, second.height()), card);
  }
}

void ModuleEditor::velocityRange(SkCanvas& c, Ui& ui, const SkRect& r) {
  // BronzeVelocityRangeCard: trilho vertical com o topo (acima não toca) e o piso (abaixo não toca).
  encoderTile(c, r);
  const auto performance = model_.performanceValue(module_);
  const int high = std::clamp(static_cast<int>(number(performance, "velocityIgnoreAbove", 127)), 0, 127);
  const int low = std::min(high, std::max(0, static_cast<int>(number(performance, "velocityIgnoreBelow", 0))));
  const bool small = r.height() < 120;
  const float label = small ? 9 : 12;
  const SkRect inner = inset(r, 5);
  TextStyle title;
  title.size = label;
  title.color = white(0.8f);
  title.minScale = 0.6f;
  text(c, "Limite Velocity", SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(label)), title);
  const SkRect body = SkRect::MakeLTRB(inner.left(), inner.top() + lineHeight(label) + 4, inner.right(), inner.bottom());
  const float thumb = small ? 14 : 18;
  const float trackWidth = thumb * 1.7f + 6;
  const float side = (body.width() - trackWidth - 16) / 2;
  const SkRect track = SkRect::MakeXYWH(body.left() + side + 8, body.top(), trackWidth, body.height());
  const float travel = std::max(1.0f, track.height() - thumb);
  auto y = [&](int value) { return track.top() + thumb / 2 + travel * (1 - static_cast<float>(value) / 127); };
  const Color tint = hex(0x9d8cff);
  const float x = track.centerX();
  fill(c, capsule(SkRect::MakeXYWH(x - 4, track.centerY() - travel / 2, 8, travel)), black(0.55f));
  const float fillTop = y(high), fillBottom = y(low);
  fill(c, capsule(SkRect::MakeXYWH(x - 4, (fillTop + fillBottom) / 2 - std::max(2.0f, fillBottom - fillTop) / 2, 8, std::max(2.0f, fillBottom - fillTop))), tint);
  auto thumbAt = [&](float cy, bool top) {
    const SkRect t = SkRect::MakeXYWH(x - thumb * 0.85f, cy - thumb * 0.35f, thumb * 1.7f, thumb * 0.7f);
    shadow(c, rounded(t, 3), black(0.5f), 2, 0, 1);
    fillVertical(c, rounded(t, 3), {hex(0xe8e4f2), hex(0x9a96a6)});
    stroke(c, rounded(t, 3), top ? tint : white(0.5f), 1);
  };
  thumbAt(y(high), true);
  thumbAt(y(low), false);
  TextStyle digits;
  digits.size = label - 1;
  digits.color = theme::bronzeLight();
  digits.align = Align::leading;
  const float textLeft = track.right() + 8;
  text(c, std::to_string(high), SkRect::MakeXYWH(textLeft, body.top(), side, lineHeight(label - 1)), digits);
  text(c, std::to_string(low), SkRect::MakeXYWH(textLeft, body.bottom() - lineHeight(label - 1), side, lineHeight(label - 1)), digits);
  const int index = module_;
  Gesture velocityGesture;
  // Segurar parado abre o MIDI Learn (o CC move o topo), como o LongPressGesture do Mac.
  velocityGesture.hold = learnHold("performance:" + std::to_string(index) + ":velocity");
  velocityGesture.holdStill = true;
  velocityGesture.drag = [this, index, low, high, thumb, travel, top = track.top()](const DragInfo& info) {
    auto yOf = [&](int value) { return top + thumb / 2 + travel * (1 - static_cast<float>(value) / 127); };
    const int value = std::clamp(static_cast<int>(std::lround(127 * (1 - (info.location.y() - top - thumb / 2) / travel))), 0, 127);
    if (info.phase == DragPhase::began || !velocityDragTop_) {
      const float toTop = std::abs(info.start.y() - yOf(high)), toBottom = std::abs(info.start.y() - yOf(low));
      velocityDragTop_ = toTop == toBottom ? info.start.y() <= yOf(high) : toTop < toBottom;
    }
    const auto current = model_.performanceValue(index);
    const int nowHigh = std::clamp(static_cast<int>(number(current, "velocityIgnoreAbove", 127)), 0, 127);
    const int nowLow = std::min(nowHigh, std::max(0, static_cast<int>(number(current, "velocityIgnoreBelow", 0))));
    int nextLow = nowLow, nextHigh = nowHigh;
    if (*velocityDragTop_) nextHigh = std::max(value, nowLow); else nextLow = std::min(value, nowHigh);
    if (info.phase == DragPhase::ended) velocityDragTop_.reset();
    if (nextLow == nowLow && nextHigh == nowHigh) return;
    model_.editPerformance(index, [nextLow, nextHigh](juce::DynamicObject& p) {
      p.setProperty("velocityIgnoreAbove", nextHigh);
      if (nextLow == 0) p.removeProperty("velocityIgnoreBelow"); else p.setProperty("velocityIgnoreBelow", nextLow);
    });
  };
  ui.add("editor.velocityRange", track, std::move(velocityGesture));
}

// MARK: Reverb

void ModuleEditor::reverbPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto reverb = part(AppModel::Part::reverb);
  static const char* names[] = {"Room 1", "Room 2", "Hall 1", "Hall 2", "Shimmer"};
  const int impulse = std::clamp(static_cast<int>(number(reverb, "impulse", 0)), 0, 4);
  const float buttons = r.height() < 250 ? 30 : 44;
  const float width = (r.width() - 6 * 4) / 5;
  for (int i = 0; i < 5; ++i) {
    DeckStyle style;
    style.palette = impulse == i ? Palette::green : Palette::grey;
    style.selected = impulse == i;
    deckButton(c, ui, "editor.reverb." + std::to_string(i), SkRect::MakeXYWH(r.left() + static_cast<float>(i) * (width + 6), r.top(), width, buttons), names[i], style,
               [this, index, i] {
                 editPart(AppModel::Part::reverb, [i](juce::DynamicObject& v) {
                   // select: o Mix do ambiente atual passa para o novo.
                   auto mixes = numbers(juce::var(&v), "mixes");
                   const int current = static_cast<int>(number(juce::var(&v), "impulse", 0));
                   if (mixes.size() == 5 && current >= 0 && current < 5) mixes[static_cast<std::size_t>(i)] = mixes[static_cast<std::size_t>(current)];
                   if (mixes.size() == 5) v.setProperty("mixes", arrayOf(mixes));
                   v.setProperty("impulse", i);
                 });
               });
  }
  const SkRect surface = SkRect::MakeLTRB(r.left(), r.top() + buttons + 6, r.right(), r.bottom());
  const SkRect inner = effectSurface(c, surface, swiftui::blue(), 0x1b3769);
  TextStyle caption;
  caption.size = 10;
  caption.color = hex(0x63e6e2);
  caption.align = Align::trailing;
  text(c, "Convolution", SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(10)), caption);
  const SkRect cardsArea = SkRect::MakeLTRB(inner.left(), inner.top() + lineHeight(10) + 4, inner.right(), inner.bottom());
  const auto mixes = numbers(reverb, "mixes"), decays = numbers(reverb, "decays");
  const double mix = impulse < static_cast<int>(mixes.size()) ? mixes[static_cast<std::size_t>(impulse)] : 0.2;
  const double decay = impulse < static_cast<int>(decays.size()) ? decays[static_cast<std::size_t>(impulse)] : 1.0;
  const double mod = number(reverb, "modulation", 0);
  const double lowCut = number(reverb, "lowCutHz", 20);
  std::vector<Card> cards;
  {
    Card card;
    card.id = "editor.reverb.mix";
    card.learn = "reverb:" + std::to_string(module_) + ":0";
    card.title = "Mix";
    card.text = format("%.0f%%", mix * 100);
    card.value = clamp01(mix);
    card.tint = swiftui::green();
    card.change = [this, index](double n) {
      editPart(AppModel::Part::reverb, [n](juce::DynamicObject& v) {
        auto values = numbers(juce::var(&v), "mixes");
        const int current = static_cast<int>(number(juce::var(&v), "impulse", 0));
        if (current < 0 || current >= static_cast<int>(values.size())) return;
        values[static_cast<std::size_t>(current)] = clamp01(n);
        v.setProperty("mixes", arrayOf(values));
      });
    };
    cards.push_back(card);
  }
  {
    const double seconds = hook_keys::ModuleEffects::reverbImpulseSeconds(static_cast<std::uint8_t>(impulse));
    Card card;
    card.id = "editor.reverb.time";
    card.learn = "reverb:" + std::to_string(module_) + ":1";
    card.title = "Time";
    card.text = seconds > 0 ? format("%.0f ms", decay * seconds * 1000) : format("%.0f%%", decay * 100);
    card.value = clamp01((decay - 0.1) / 0.9);
    card.tint = swiftui::green();
    card.step = 1.0 / 90;
    card.change = [this, index](double n) {
      editPart(AppModel::Part::reverb, [n](juce::DynamicObject& v) {
        auto values = numbers(juce::var(&v), "decays");
        const int current = static_cast<int>(number(juce::var(&v), "impulse", 0));
        if (current < 0 || current >= static_cast<int>(values.size())) return;
        values[static_cast<std::size_t>(current)] = std::clamp(0.1 + clamp01(n) * 0.9, 0.1, 1.0);
        v.setProperty("decays", arrayOf(values));
      });
    };
    cards.push_back(card);
  }
  if (impulse == 4) {
    Card card;
    card.id = "editor.reverb.mod";
    card.learn = "reverb:" + std::to_string(module_) + ":3";
    card.title = "Mod";
    card.text = mod <= 0 ? "Off" : format("%.0f%%", mod * 100);
    card.value = clamp01(mod);
    card.tint = swiftui::green();
    card.change = [this, index](double n) {
      editPart(AppModel::Part::reverb, [n](juce::DynamicObject& v) {
        if (n <= 0) v.removeProperty("modulation"); else v.setProperty("modulation", std::min(1.0, n));
      });
    };
    cards.push_back(card);
  }
  {
    Card card;
    card.id = "editor.reverb.lowcut";
    card.learn = "reverb:" + std::to_string(module_) + ":2";
    card.title = "Low Cut";
    card.text = lowCutText(lowCut);
    card.value = clamp01(kLowCut.normalized(lowCut));
    card.tint = swiftui::green();
    card.definition = kLowCut;
    card.change = [this, index](double n) {
      editPart(AppModel::Part::reverb, [n](juce::DynamicObject& v) {
        const double hz = std::clamp(kLowCut.value(n), 20.0, 1000.0);
        if (hz <= 20.5) v.removeProperty("lowCutHz"); else v.setProperty("lowCutHz", hz);
      });
    };
    cards.push_back(card);
  }
  const float count = static_cast<float>(cards.size());
  const float cardWidth = (cardsArea.width() - 2 * (count - 1)) / count;
  for (std::size_t i = 0; i < cards.size(); ++i)
    parameterCard(c, ui, SkRect::MakeXYWH(cardsArea.left() + static_cast<float>(i) * (cardWidth + 2), cardsArea.top(), cardWidth, cardsArea.height()), cards[i]);
}

// MARK: Delay

void ModuleEditor::delayPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto delay = part(AppModel::Part::delay);
  static const char* divisions[] = {"1/1", "1/2", "1/4", "1/8", "1/16", "1/8 D", "1/8 T"};
  const int division = std::clamp(static_cast<int>(number(delay, "division", 2)), 0, 6);
  const bool sync = flag(delay, "sync", false);
  const double ms = number(delay, "milliseconds", 500), feedback = number(delay, "feedback", 0.35), mix = number(delay, "mix", 0.25);
  const float buttons = r.height() < 250 ? 30 : 46;
  const float width = (r.width() - 5 * 7) / 8;
  for (int i = 0; i < 7; ++i) {
    DeckStyle style;
    style.palette = division == i ? Palette::green : Palette::grey;
    style.selected = division == i;
    deckButton(c, ui, "editor.delay.div." + std::to_string(i), SkRect::MakeXYWH(r.left() + static_cast<float>(i) * (width + 5), r.top(), width, buttons),
               divisions[i], style, [this, index, i] {
                 editPart(AppModel::Part::delay, [i](juce::DynamicObject& d) { d.setProperty("division", i); });
               });
  }
  {
    DeckStyle style;
    style.palette = sync ? Palette::green : Palette::grey;
    style.selected = sync;
    deckButton(c, ui, "editor.delay.sync", SkRect::MakeXYWH(r.left() + 7 * (width + 5), r.top(), width, buttons), "Sync", style, [this, index, sync] {
      delayTap_.reset();
      editPart(AppModel::Part::delay, [sync](juce::DynamicObject& d) { d.setProperty("sync", !sync); });
    });
  }
  const SkRect surface = SkRect::MakeLTRB(r.left(), r.top() + buttons + 6, r.right(), r.bottom());
  const SkRect inner = effectSurface(c, surface, theme::bronzeLight(), 0x642f08);
  const float left = std::max(80.0f, r.width() * 0.29f - 20);
  const float valueHeight = r.height() < 250 ? 26 : 44;
  const SkRect tapRect = SkRect::MakeXYWH(inner.left(), inner.top(), left, inner.height() - valueHeight - 6);
  if (sync) c.saveLayerAlphaf(&tapRect, 0.5f);
  actionButton(c, ui, "editor.delay.tap", tapRect, "Tap", ActionKind::reset, [this, index, sync] {
    if (sync) return;
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const auto previous = delayTap_;
    delayTap_ = now;
    if (!previous) return;
    const double interval = (now - *previous) * 1000;
    if (interval < 1 || interval > 2000) return;
    editPart(AppModel::Part::delay, [interval](juce::DynamicObject& d) { d.setProperty("milliseconds", std::round(interval)); });
  });
  if (sync) c.restore();
  const SkRect valueBox = SkRect::MakeXYWH(inner.left(), tapRect.bottom() + 6, left, valueHeight);
  fill(c, rounded(valueBox, 7), hex(0x060d11));
  TextStyle value;
  value.size = r.height() < 250 ? 16 : 23;
  value.color = theme::bronzeLight();
  text(c, sync ? format("%.0f BPM", model_.tempo()) : format("%.0f ms", ms), valueBox, value);
  const SkRect cardsArea = SkRect::MakeLTRB(inner.left() + left + 12, inner.top(), inner.right(), inner.bottom());
  const float cardWidth = (cardsArea.width() - 4) / 3;
  auto delayText = [&](int parameter) {
    if (parameter == 0) return sync ? format("%.0f BPM", model_.tempo()) : milliseconds(ms);
    return format("%.0f%%", (parameter == 1 ? feedback : mix) * 100);
  };
  struct D { int parameter; const char* title; Color tint; };
  const D items[3] = {{1, "Feedback", swiftui::pink()}, {2, "Mix", swiftui::yellow()}, {0, "Delay", swiftui::purple()}};
  for (int i = 0; i < 3; ++i) {
    const int parameter = items[i].parameter;
    Card card;
    card.id = std::string("editor.delay.") + items[i].title;
    card.learn = "delay:" + std::to_string(module_) + ":" + std::to_string(parameter);
    card.title = items[i].title;
    card.text = delayText(parameter);
    card.value = parameter == 0 ? clamp01(std::log(std::max(1.0, ms)) / std::log(2000.0)) : parameter == 1 ? clamp01(feedback / 0.95) : clamp01(mix);
    card.tint = items[i].tint;
    card.definition = parameter == 0 ? ParamDef("Delay", 1, 2000, 500, ParamDef::Unit::milliseconds)
                                     : ParamDef(items[i].title, 0, parameter == 1 ? 0.95 : 1, 0, ParamDef::Unit::percent);
    card.enabled = !(parameter == 0 && sync);
    card.change = [this, index, parameter](double n) {
      editPart(AppModel::Part::delay, [parameter, n](juce::DynamicObject& d) {
        const double v = clamp01(n);
        if (parameter == 0) { if (!flag(juce::var(&d), "sync", false)) d.setProperty("milliseconds", std::pow(2000.0, v)); }
        else if (parameter == 1) d.setProperty("feedback", v * 0.95);
        else d.setProperty("mix", v);
      });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(cardsArea.left() + static_cast<float>(i) * (cardWidth + 2), cardsArea.top(), cardWidth, cardsArea.height()), card);
  }
}

// MARK: Compressor, Chorus, Wah, Phaser, Amp e Vibes

void ModuleEditor::processorPage(SkCanvas& c, Ui& ui, const SkRect& r, int kind) {
  const int index = module_;
  const auto effects = part(AppModel::Part::soundEffects);
  const auto settings = effects.getProperty(kProcessorKeys[kind], juce::var());
  const auto parameters = processorParameters(kind);
  auto values = numbers(settings, "values");
  if (values.size() != parameters.size()) {
    values.clear();
    for (const auto& parameter : parameters) values.push_back(parameter.initial);
  }
  Color tint = theme::bronzeLight();
  std::uint32_t fillColor = 0x403629;
  switch (kind) {
    case 1: tint = swiftui::purple(); fillColor = 0x291d41; break;
    case 3: tint = swiftui::pink(); fillColor = 0x3a1a2c; break;
    case 4: tint = swiftui::blue(); fillColor = 0x16233f; break;
    case 5: tint = swiftui::red(); fillColor = 0x3b1a14; break;
    default: break;
  }
  const SkRect inner = effectSurface(c, r, tint, fillColor);
  SkRect cardsArea = inner;
  if (kind == 0) {
    // Medidores de entrada e saída e o painel do Ratio (HStack spacing 10).
    auto meter = [&](const std::string& title, const SkRect& m) {
      TextStyle small;
      small.size = 9;
      text(c, title, SkRect::MakeXYWH(m.left(), m.top(), m.width(), lineHeight(9)), small);
      const SkRect bar = SkRect::MakeXYWH(m.centerX() - 6, m.top() + lineHeight(9) + 4, 12, m.height() - lineHeight(9) - lineHeight(8) - 8);
      miniMeter(c, bar, 0, 0);
      small.size = 8;
      text(c, "\xE2\x88\x92\xE2\x88\x9E dB", SkRect::MakeXYWH(m.left(), m.bottom() - lineHeight(8), m.width(), lineHeight(8)), small);
    };
    meter("Input", SkRect::MakeXYWH(inner.left(), inner.top(), 42, inner.height()));
    const SkRect ratio = SkRect::MakeXYWH(inner.left() + 52, inner.top(), 180, inner.height());
    fillGradient(c, rounded(ratio, 24), {ratio.left(), ratio.top()}, {ratio.right(), ratio.bottom()}, {{hex(0x4a4650), 0}, {hex(0x17151a), 1}});
    TextStyle head;
    head.size = 14;
    text(c, "Ratio", SkRect::MakeXYWH(ratio.left(), ratio.top() + 10, ratio.width(), lineHeight(14)), head);
    TextStyle big;
    big.size = 26;
    big.minScale = 0.5f;
    const std::string ratioText = format("%.1f:1", values.size() > 1 ? values[1] : 4.0);
    const float boxWidth = std::min(ratio.width() - 20, textWidth(ratioText, 26) + 20);
    // VStack(spacing: 8).padding(10) { "Ratio"; Spacer; caixa; Spacer; cápsula 3 }: a caixa fica no meio do espaço livre.
    const float freeTop = ratio.top() + 10 + lineHeight(14) + 8, freeBottom = ratio.bottom() - 10 - 3 - 8;
    const SkRect box = SkRect::MakeXYWH(ratio.centerX() - boxWidth / 2, (freeTop + freeBottom) / 2 - (lineHeight(26) + 20) / 2, boxWidth, lineHeight(26) + 20);
    fill(c, rounded(box, 18), hex(0x142431));
    text(c, ratioText, box, big);
    fill(c, capsule(SkRect::MakeXYWH(ratio.centerX() - 32.5f, ratio.bottom() - 10 - 3, 65, 3)), swiftui::orange());
    meter("Output", SkRect::MakeXYWH(ratio.right() + 10, inner.top(), 42, inner.height()));
    cardsArea = SkRect::MakeLTRB(ratio.right() + 10 + 42 + 10, inner.top(), inner.right(), inner.bottom());
  }
  const Color compressorColors[6] = {swiftui::pink(), swiftui::orange(), swiftui::cyan(), swiftui::purple(), swiftui::green(), swiftui::yellow()};
  const Color colors[5] = {swiftui::pink(), swiftui::yellow(), swiftui::purple(), swiftui::cyan(), swiftui::green()};
  auto control = [&](int parameterIndex, const SkRect& cell) {
    const auto& parameter = parameters[static_cast<std::size_t>(parameterIndex)];
    SkRect cardRect = cell;
    if (kind == 2 && parameterIndex == 2) cardRect = SkRect::MakeLTRB(cell.left(), cell.top(), cell.right(), cell.bottom() - 26 - 3);
    Card card;
    card.id = std::string("editor.fx.") + kProcessorKeys[kind] + "." + std::to_string(parameterIndex);
    card.learn = "fx:" + std::to_string(module_) + ":" + kProcessorNames[kind] + ":" + std::to_string(parameterIndex);
    card.title = kind == 2 && parameterIndex == 2 ? "Noise" : parameter.name;
    const double v = values[static_cast<std::size_t>(parameterIndex)];
    card.text = parameter.text(v);
    card.value = clamp01(parameter.normalized(v));
    card.tint = kind == 0 ? compressorColors[parameterIndex] : colors[parameterIndex % 5];
    card.definition = parameter;
    card.origin = origin(card.definition);
    card.change = [this, index, kind, parameterIndex, parameter](double n) {
      editPart(AppModel::Part::soundEffects, [&](juce::DynamicObject& fx) {
        auto processor = fx.getProperty(kProcessorKeys[kind]);
        if (!processor.isObject()) {
          auto* fresh = new juce::DynamicObject();
          fresh->setProperty("enabled", false);
          fresh->setProperty("vinylEnabled", true);
          processor = juce::var(fresh);
          fx.setProperty(kProcessorKeys[kind], processor);
        }
        auto list = numbers(processor, "values");
        const auto all = processorParameters(kind);
        if (list.size() != all.size()) { list.clear(); for (const auto& p : all) list.push_back(p.initial); }
        list[static_cast<std::size_t>(parameterIndex)] = parameter.value(n);
        processor.getDynamicObject()->setProperty("values", arrayOf(list));
      });
    };
    parameterCard(c, ui, cardRect, card);
    if (kind == 2 && parameterIndex == 2) {
      const bool vinyl = flag(settings, "vinylEnabled", true);
      DeckStyle style;
      style.palette = vinyl ? Palette::green : Palette::red;
      deckButton(c, ui, "editor.fx.vinyl", SkRect::MakeXYWH(cell.left(), cell.bottom() - 26, cell.width(), 26), vinyl ? "ON" : "OFF", style, [this, index, vinyl] {
        editPart(AppModel::Part::soundEffects, [vinyl](juce::DynamicObject& fx) {
          if (auto* processor = fx.getProperty("vibes").getDynamicObject()) processor->setProperty("vinylEnabled", !vinyl);
        });
      });
    }
  };
  std::vector<std::vector<int>> rows;
  if (kind == 0) rows = {{0, 1, 4}, {2, 3, 5}};
  else {
    std::vector<int> all;
    for (std::size_t i = 0; i < parameters.size(); ++i) all.push_back(static_cast<int>(i));
    rows = {all};
  }
  const float rowHeight = (cardsArea.height() - 2 * static_cast<float>(rows.size() - 1)) / static_cast<float>(rows.size());
  for (std::size_t row = 0; row < rows.size(); ++row) {
    const float count = static_cast<float>(rows[row].size());
    const float width = (cardsArea.width() - 2 * (count - 1)) / count;
    for (std::size_t i = 0; i < rows[row].size(); ++i)
      control(rows[row][i], SkRect::MakeXYWH(cardsArea.left() + static_cast<float>(i) * (width + 2),
                                             cardsArea.top() + static_cast<float>(row) * (rowHeight + 2), width, rowHeight));
  }
}

// MARK: fileira de baixo (BronzeModulePerformanceCards)

void ModuleEditor::performanceCards(SkCanvas& c, Ui& ui, const SkRect& r) {
  const int index = module_;
  const auto p = model_.performanceValue(index);
  float x = r.left();
  const bool sample = layout::isSampleModule(index);
  // Botões do deck com 2 ou 3 linhas (Re Pedaling, Pedal Noise, Release Noise, Felt).
  auto noiseButton = [&](const std::string& id, std::vector<std::string> words, const char* key, const char* dbKey, double defaultDb,
                         bool available, const std::string& label, bool standard = true) {
    const bool on = available && flag(p, key, standard);
    const SkRect cell = SkRect::MakeXYWH(x, r.top(), 76, r.height());
    DeckStyle style;
    style.palette = on ? Palette::green : Palette::red;
    const std::string keyName = key;
    std::function<void()> hold;
    if (dbKey != nullptr) {
      const std::string db = dbKey;
      hold = [this, index, db, defaultDb, label] {
        if (!host_.openKnob) return;
        auto focus = std::make_shared<KnobFocus>();
        focus->label = label;
        focus->tint = swiftui::green();
        focus->step = 1.0 / 52;
        focus->read = [this, index, db, defaultDb] {
          return clamp01((number(model_.performanceValue(index), db.c_str(), defaultDb) + 40) / 52);
        };
        focus->format = [this, index, db, defaultDb](double) {
          return format("%+.0f dB", number(model_.performanceValue(index), db.c_str(), defaultDb));
        };
        focus->write = [this, index, db, defaultDb](double n) {
          const double value = std::round(-40 + clamp01(n) * 52);
          model_.editPerformance(index, [&](juce::DynamicObject& object) {
            if (value == defaultDb) object.removeProperty(juce::Identifier(db)); else object.setProperty(juce::Identifier(db), value);
          });
        };
        host_.openKnob(focus);
      };
    }
    if (!available) c.saveLayerAlphaf(&cell, 0.4f);
    deckButton(c, ui, id, cell, "", style, [this, index, keyName, available, standard] {
      if (!available) return;
      model_.editPerformance(index, [&](juce::DynamicObject& object) {
        // Só o que é diferente do padrão fica salvo.
        const bool next = !flag(juce::var(&object), keyName.c_str(), standard);
        if (next == standard) object.removeProperty(juce::Identifier(keyName)); else object.setProperty(juce::Identifier(keyName), next);
      });
    }, available ? hold : std::function<void()>{}, available);
    std::vector<std::pair<std::string, float>> lines;
    for (const auto& word : words) lines.push_back({word, 12});
    lines.push_back({on ? "ON" : "OFF", 14});
    stackedLabel(c, cell, lines, white());
    if (!available) c.restore();
    x += 76 + 4;
  };
  if (sample) {
    noiseButton("editor.rePedaling", {"Re", "Pedaling"}, "rePedaling", nullptr, 0, true, "Re Pedaling", false);
    noiseButton("editor.pedalNoise", {"Pedal", "Noise"}, "pedalNoise", "pedalNoiseDb", -26, model_.pedalNoiseAvailable(index), "Pedal Noise");
    noiseButton("editor.releaseNoise", {"Release", "Noise"}, "releaseNoise", "releaseNoiseDb", -33, model_.releaseNoiseAvailable(index), "Release Noise");
    noiseButton("editor.felt", {"Felt"}, "felt", "feltDb", -14, model_.feltAvailable(index), "Felt");
  }
  const int flexible = sample ? 3 : 2;
  const float width = (r.right() - x - 4 * static_cast<float>(flexible - 1)) / static_cast<float>(flexible);
  {
    // Velocity: degradê roxo, o nome, o modo e a curva.
    const SkRect cell = SkRect::MakeXYWH(x, r.top(), width, r.height());
    deckSurface(c, cell);
    const SkRRect shape = rounded(cell, 8);
    c.save();
    c.clipRRect(shape, true);
    fillGradient(c, SkRRect::MakeRect(cell), {cell.left(), cell.top()}, {cell.right(), cell.bottom()}, {{hex(0x7763ff), 0}, {hex(0x31227c), 1}});
    if (ui.pressed("editor.velocity")) fill(c, cell, white(0.08f));
    static const char* modes[] = {"Soft", "Middle", "Hard", "Fixed", "User", "Global"};
    const int mode = std::clamp(static_cast<int>(number(p, "velocityMode", 4)), 0, 5);
    const SkRect inner = inset(cell, 12);
    TextStyle name;
    name.size = 15;
    name.color = black();
    name.align = Align::leading;
    const float nameWidth = textWidth("Velocity", 15);
    text(c, "Velocity", SkRect::MakeXYWH(inner.left(), inner.top(), nameWidth + 2, inner.height()), name);
    TextStyle small;
    small.size = 9;
    small.align = Align::leading;
    const float modeWidth = textWidth(modes[mode], 9);
    text(c, modes[mode], SkRect::MakeXYWH(inner.left() + nameWidth + 3, inner.top(), modeWidth + 2, inner.height()), small);
    const SkRect graph = SkRect::MakeLTRB(inner.left() + nameWidth + 3 + modeWidth + 3, inner.centerY() - 16, inner.right(), inner.centerY() + 16);
    auto curve = numbers(p, "velocityCurve");
    auto inputs = numbers(p, "velocityInputs");
    if (curve.size() != 5) curve = {0, 32, 64, 96, 127};
    if (inputs.size() != 5) inputs = {0, 32, 64, 96, 127};
    SkPathBuilder path;
    for (int i = 0; i < 5; ++i) {
      const SkPoint point{graph.left() + static_cast<float>(inputs[static_cast<std::size_t>(i)] / 127) * graph.width(),
                          graph.top() + static_cast<float>(1 - curve[static_cast<std::size_t>(i)] / 127) * graph.height()};
      if (i == 0) path.moveTo(point); else path.lineTo(point);
    }
    stroke(c, path.detach(), white(), 2);
    c.restore();
    ui.tap("editor.velocity", cell, [this] { openPerformance(1); });
    x += width + 4;
  }
  if (sample) {
    // Sync / Auto (Portamento) / Settings / Amp e o knob do Glide. No Mac este cartão não tem
    // altura fixa: a coluna do Glide (nome já no mínimo de 0,7 + knob 44 + ms) passa da faixa de 82,
    // então o cartão cresce centrado nela, para cima e para baixo, e os botões crescem junto.
    const float glideColumn = lineHeight(11) * 0.7f + 2 + 44 + 2 + lineHeight(12);
    const float cardHeight = std::max(r.height(), glideColumn + 16);
    const SkRect cell = SkRect::MakeXYWH(x, r.centerY() - cardHeight / 2, width, cardHeight);
    deckSurface(c, cell);
    const SkRect inner = inset(cell, 8);
    const float dialColumn = 88;
    const SkRect grid = SkRect::MakeLTRB(inner.left(), inner.top(), inner.right() - dialColumn - 3, inner.bottom());
    const float half = (grid.height() - 2) / 2, cellWidth = (grid.width() - 2) / 2;
    const bool glideSync = flag(p, "glideSync", false), portamento = flag(p, "portamento", false);
    DeckStyle style;
    style.palette = glideSync ? Palette::green : Palette::red;
    deckButton(c, ui, "editor.glideSync", SkRect::MakeXYWH(grid.left(), grid.top(), cellWidth, half), "Sync", style, [this, index, glideSync] {
      model_.editPerformance(index, [glideSync](juce::DynamicObject& object) { object.setProperty("glideSync", !glideSync); });
    });
    style.palette = portamento ? Palette::green : Palette::grey;
    deckButton(c, ui, "editor.portamento", SkRect::MakeXYWH(grid.left() + cellWidth + 2, grid.top(), cellWidth, half), portamento ? "Portamento" : "Auto", style,
               [this, index, portamento] {
                 model_.editPerformance(index, [portamento](juce::DynamicObject& object) {
                   object.setProperty("portamento", !portamento);
                   object.setProperty("mode", !portamento ? 1 : 0);
                 });
               });
    style.palette = Palette::grey;
    deckButton(c, ui, "editor.perfSettings", SkRect::MakeXYWH(grid.left(), grid.top() + half + 2, cellWidth, half), "Settings", style,
               [this] { openPerformance(3); });
    style.palette = Palette::yellow;
    deckButton(c, ui, "editor.amp", SkRect::MakeXYWH(grid.left() + cellWidth + 2, grid.top() + half + 2, cellWidth, half), "Amp", style,
               [this] { openPerformance(4); });
    const SkRect column = SkRect::MakeXYWH(inner.right() - dialColumn, inner.top(), dialColumn, inner.height());
    const double glide = moduleEngine::glideTime(p, model_.tempo());
    const std::string glideName = portamento ? "Portamento" : "Glide";
    // VStack(spacing: 2) { nome 11 (encolhe até 0,7); knob 44; ms 12 }: sem altura, o nome encolhe.
    const float fixed = 2 + 44 + 2 + lineHeight(12);
    const float labelHeight = std::clamp(column.height() - fixed, lineHeight(11) * 0.7f, lineHeight(11));
    TextStyle head;
    head.size = 11 * labelHeight / lineHeight(11);
    const float total = labelHeight + fixed;
    float y = column.centerY() - total / 2;
    text(c, glideName, SkRect::MakeXYWH(column.left(), y, column.width(), labelHeight), head);
    y += labelHeight + 2;
    const SkRect dial = SkRect::MakeXYWH(column.centerX() - 22, y, 44, 44);
    if (glideSync) c.saveLayerAlphaf(&dial, 0.5f);
    dialFace(c, dial, glide / 5000, swiftui::cyan());
    if (glideSync) c.restore();
    if (!glideSync) {
      ui.tap("editor.glide", dial, [this, index, glideName] {
        if (!host_.openKnob) return;
        auto focus = std::make_shared<KnobFocus>();
        focus->label = glideName;
        focus->tint = swiftui::cyan();
        focus->step = 1.0 / 5000;
        focus->read = [this, index] { return clamp01(moduleEngine::glideTime(model_.performanceValue(index), model_.tempo()) / 5000); };
        focus->format = [this, index](double) { return format("%.0f ms", moduleEngine::glideTime(model_.performanceValue(index), model_.tempo())); };
        focus->write = [this, index](double n) {
          model_.editPerformance(index, [n](juce::DynamicObject& object) { object.setProperty("glideMs", clamp01(n) * 5000); });
        };
        host_.openKnob(focus);
      }, learnHold("performance:" + std::to_string(index) + ":glide"));
    }
    y += 44 + 2;
    TextStyle ms;
    ms.size = 12;
    ms.color = swiftui::cyan();
    text(c, format("%.0f ms", glide), SkRect::MakeXYWH(column.left(), y, column.width(), lineHeight(12)), ms);
    x += width + 4;
  }
  modulationCard(c, ui, SkRect::MakeXYWH(x, r.top(), r.right() - x, r.height()));
}

void ModuleEditor::modulationCard(SkCanvas& c, Ui& ui, const SkRect& r, bool advanced) {
  // BronzeModuleModulationCard: "Mod", User/LFO/Tremolo/Pan e o knob do Rate. O B3 troca User/LFO
  // por Wheel Rotary/Toggle Rotary; o Synth só tem User e LFO, sem o knob.
  const int index = module_;
  const auto p = model_.performanceValue(index);
  const int mode = static_cast<int>(number(p, "modulationMode", 1));
  const double rate = number(p, "modulationRate", 6.85);
  fill(c, rounded(r, 4), hex(0x0b0e18));
  stroke(c, rounded(r, 4), opacity(swiftui::purple(), 0.8f), 1);
  const SkRect inner = inset(r, 6);
  const bool small = r.height() < 100;
  const float dialSide = small ? 32 : 44;
  TextStyle mod;
  mod.size = small ? 9 : 12;
  const float modWidth = textWidth("Mod", mod.size);
  text(c, "Mod", SkRect::MakeXYWH(inner.left(), inner.top(), modWidth + 2, inner.height()), mod);
  const bool synth = index == 7, organ = index == 6;
  const float dialColumn = synth ? 0 : std::max(dialSide, textWidth(format("%.2f Hz", rate), 8));
  const SkRect buttons = SkRect::MakeLTRB(inner.left() + modWidth + 4, inner.top(), inner.right() - (synth ? 0 : dialColumn + 4), inner.bottom());
  const float half = synth ? buttons.height() : (buttons.height() - 3) / 2, cellWidth = (buttons.width() - 3) / 2;
  auto modeButton = [&](const std::string& title, int value, const SkRect& cell) {
    DeckStyle style;
    style.palette = mode == value ? Palette::green : Palette::grey;
    style.selected = mode == value;
    std::function<void()> hold;
    // Toque longo (clique direito) em LFO, Tremolo ou Pan abre a intensidade.
    if (value >= 1 && value <= 3) hold = [this, value] { intensityMode_ = value; };
    deckButton(c, ui, "editor.mod." + title, cell, title, style, [this, index, value] {
      model_.editPerformance(index, [value](juce::DynamicObject& object) { object.setProperty("modulationMode", value); });
    }, hold);
  };
  if (organ) {
    modeButton("Wheel Rotary", 4, SkRect::MakeXYWH(buttons.left(), buttons.top(), cellWidth, half));
    DeckStyle style;
    style.palette = model_.organRotaryFast() ? Palette::green : Palette::grey;
    style.size = small ? 9 : 12;
    deckButton(c, ui, "editor.mod.toggleRotary", SkRect::MakeXYWH(buttons.left() + cellWidth + 3, buttons.top(), cellWidth, half), "Toggle Rotary",
               style, [this] { model_.toggleOrganRotarySpeed(); }, learnHold("rotary"));
  } else {
    modeButton("User", 0, SkRect::MakeXYWH(buttons.left(), buttons.top(), cellWidth, half));
    modeButton("LFO", 1, SkRect::MakeXYWH(buttons.left() + cellWidth + 3, buttons.top(), cellWidth, half));
  }
  if (synth) return;
  modeButton("Tremolo", 2, SkRect::MakeXYWH(buttons.left(), buttons.top() + half + 3, cellWidth, half));
  modeButton("Pan", 3, SkRect::MakeXYWH(buttons.left() + cellWidth + 3, buttons.top() + half + 3, cellWidth, half));
  const SkRect column = SkRect::MakeXYWH(inner.right() - dialColumn, inner.top(), dialColumn, inner.height());
  const float total = dialSide + 1 + lineHeight(8);
  const SkRect dial = SkRect::MakeXYWH(column.centerX() - dialSide / 2, column.centerY() - total / 2, dialSide, dialSide);
  const bool disabled = mode == 0 || mode == 4;
  if (disabled) c.saveLayerAlphaf(&dial, 0.5f);
  dialFace(c, dial, (rate - 0.1) / 19.9, swiftui::orange());
  if (disabled) c.restore();
  // .contextMenu { "Intensity" } no knob e no texto do Rate (clique direito): abre a tela do Mod.
  auto intensityMenu = [this, &ui] {
    if (!host_.openMenu) return;
    MenuOverlay menu;
    menu.anchor = SkRect::MakeXYWH(ui.pointer.x(), ui.pointer.y(), 0, 0);
    menu.atPointer = true;
    menu.items = {"Intensity"};
    menu.choose = [this](int) { openPerformance(2); };
    host_.openMenu(std::move(menu));
  };
  if (advanced) ui.tap("editor.modRate.label", SkRect::MakeXYWH(column.left() - 4, dial.bottom() + 1, column.width() + 8, lineHeight(8)), {}, intensityMenu);
  if (!disabled) {
    ui.tap("editor.modRate", dial, [this, index] {
      if (!host_.openKnob) return;
      auto focus = std::make_shared<KnobFocus>();
      focus->label = "Rate do Mod";
      focus->tint = swiftui::orange();
      focus->step = 0.01 / 19.9;
      focus->read = [this, index] { return clamp01((number(model_.performanceValue(index), "modulationRate", 6.85) - 0.1) / 19.9); };
      focus->format = [this, index](double) { return format("%.2f Hz", number(model_.performanceValue(index), "modulationRate", 6.85)); };
      focus->write = [this, index](double n) {
        model_.editPerformance(index, [n](juce::DynamicObject& object) { object.setProperty("modulationRate", 0.1 + clamp01(n) * 19.9); });
      };
      host_.openKnob(focus);
    }, learnHold("performance:" + std::to_string(index) + ":modRate"));
  }
  TextStyle hz;
  hz.size = 8;
  hz.color = swiftui::purple();
  text(c, format("%.2f Hz", rate), SkRect::MakeXYWH(column.left() - 4, dial.bottom() + 1, column.width() + 8, lineHeight(8)), hz);
}

// MARK: EQ

void ModuleEditor::equalizerPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  // VStack(spacing: 6) { bandPad; HStack(spacing: 2) { 5 leituras }.frame(height: h < 270 ? 68 : 94) }
  const bool small = r.height() < 270;
  const SkRect inner = effectSurface(c, r, swiftui::cyan(), 0x12343d);
  const float readouts = small ? 68 : 94;
  equalizerPad(c, ui, SkRect::MakeLTRB(inner.left(), inner.top(), inner.right(), inner.bottom() - readouts - 6));
  const float width = (inner.width() - 2 * 4) / 5;
  for (int i = 0; i < 5; ++i)
    equalizerReadout(c, ui, SkRect::MakeXYWH(inner.left() + static_cast<float>(i) * (width + 2), inner.bottom() - readouts, width, readouts), i, small);
}

void ModuleEditor::equalizerPad(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float width = std::max(1.0f, r.width() - 28), height = std::max(1.0f, r.height() - 28);
  const float left = r.left() + 14, top = r.top() + 14;
  fill(c, rounded(r, 6), hex(0x19171d));
  eqSpectrum(c, SkRect::MakeXYWH(left, top, width, height), model_.spectrum());
  ui.markLive(r);
  FaceScope system(Face::system);
  // Grade: frequências de 20 Hz a 20 kHz e linhas a cada 6 dB.
  SkPathBuilder grid;
  TextStyle label;
  label.size = 8;
  label.color = white(0.65f);
  for (double frequency : {20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0}) {
    const float x = left + width * static_cast<float>(std::log(frequency / 20) / std::log(1000.0));
    grid.moveTo(x, top);
    grid.lineTo(x, top + height);
    const std::string name = frequency >= 1000 ? std::to_string(static_cast<int>(frequency / 1000)) + "k" : std::to_string(static_cast<int>(frequency));
    text(c, name, SkRect::MakeXYWH(x - 20, r.bottom() - 6 - lineHeight(8) / 2, 40, lineHeight(8)), label);
  }
  for (int db = -24; db <= 24; db += 6) {
    const float y = top + height * static_cast<float>(24 - db) / 48;
    grid.moveTo(left, y);
    grid.lineTo(left + width, y);
  }
  stroke(c, grid.detach(), white(0.09f), 1);
  // Resposta de cada faixa (cor clara até o meio) e a soma em amarelo.
  const auto bands = eqBands(part(AppModel::Part::equalizer));
  std::array<SkPathBuilder, 5> individual;
  SkPathBuilder response;
  const int steps = std::min(350, std::max(120, static_cast<int>(width / 2)));
  auto yOf = [&](double db) { return top + height * static_cast<float>(24 - std::min(24.0, std::max(-24.0, db))) / 48; };
  for (int step = 0; step <= steps; ++step) {
    const double fraction = static_cast<double>(step) / steps;
    const double frequency = 20 * std::pow(1000.0, fraction);
    const float x = left + width * static_cast<float>(fraction);
    double total = 0;
    for (std::size_t i = 0; i < bands.size(); ++i) {
      const double gain = eqResponseDb(bands[i], frequency);
      total += gain;
      if (step == 0) individual[i].moveTo(x, yOf(gain));
      else individual[i].lineTo(x, yOf(gain));
    }
    if (step == 0) response.moveTo(x, yOf(total));
    else response.lineTo(x, yOf(total));
  }
  for (std::size_t i = 0; i < individual.size(); ++i) {
    const Color color = eqBandColor(static_cast<int>(i));
    const SkPath line = individual[i].snapshot();
    individual[i].lineTo(left + width, top + height / 2);
    individual[i].lineTo(left, top + height / 2);
    individual[i].close();
    fill(c, individual[i].detach(), opacity(color, 0.11f));
    stroke(c, line, opacity(color, 0.65f), 1);
  }
  stroke(c, response.detach(), hex(0xffc52a), 2);
  TextStyle db;
  db.size = 8;
  db.color = white(0.7f);
  db.align = Align::leading;
  for (int value : {-24, -12, 0, 12, 24}) {
    const float y = top + height * static_cast<float>(24 - value) / 48;
    text(c, value > 0 ? "+" + std::to_string(value) : std::to_string(value), SkRect::MakeXYWH(r.left() + 3, y - lineHeight(8) / 2, 40, lineHeight(8)), db);
  }
  // Alças: frequência na horizontal, ganho na vertical (os cortes ficam no meio).
  std::array<SkPoint, 5> centers;
  for (std::size_t i = 0; i < bands.size(); ++i) {
    centers[i] = {left + width * static_cast<float>(eqFrequencyNormalized(bands[i])),
                  top + height * static_cast<float>(bands[i].isCut() ? 0.5 : 1 - eqGainNormalized(bands[i]))};
    const SkRect dot = SkRect::MakeXYWH(centers[i].x() - 7, centers[i].y() - 7, 14, 14);
    const bool selected = static_cast<int>(i) == selectedBand_;
    fill(c, SkRRect::MakeOval(dot), eqBandColor(static_cast<int>(i)));
    stroke(c, SkRRect::MakeOval(dot), white(selected ? 1 : 0.65f), selected ? 2 : 1);
  }
  // BronzeEQGraphInput: pega a alça mais perto (até 22), arrasta mantendo o ponto da pega e,
  // enquanto segura, a rodinha muda o Q.
  Gesture gesture;
  gesture.drag = [this, centers, width, height, left, top](const DragInfo& info) {
    if (info.phase == DragPhase::began) {
      heldBand_.reset();
      float best = 22 * 22;
      for (std::size_t i = 0; i < centers.size(); ++i) {
        const float dx = info.location.x() - centers[i].x(), dy = info.location.y() - centers[i].y();
        if (dx * dx + dy * dy <= best) { best = dx * dx + dy * dy; heldBand_ = static_cast<int>(i); }
      }
      if (!heldBand_) return;
      const SkPoint center = centers[static_cast<std::size_t>(*heldBand_)];
      grabOffset_ = {center.x() - info.location.x(), center.y() - info.location.y()};
      selectedBand_ = *heldBand_;
      return;
    }
    if (!heldBand_) return;
    if (info.phase == DragPhase::ended) { heldBand_.reset(); return; }
    const float x = info.location.x() + grabOffset_.x(), y = info.location.y() + grabOffset_.y();
    editEqBand(partEditor(AppModel::Part::equalizer), *heldBand_, [&](EqBand& band) {
      setEqFrequency(band, (x - left) / width);
      if (!band.isCut()) setEqGain(band, 1 - (y - top) / height);
    });
  };
  gesture.wheel = [this](float dy) {
    if (!heldBand_) return;
    editEqBand(partEditor(AppModel::Part::equalizer), *heldBand_, [dy](EqBand& band) { setEqQuality(band, eqQualityNormalized(band) - dy / 240); });
  };
  ui.add("editor.eq.pad", r, std::move(gesture));
}

void ModuleEditor::equalizerReadout(SkCanvas& c, Ui& ui, const SkRect& r, int index, bool small) {
  const auto band = eqBands(part(AppModel::Part::equalizer))[static_cast<std::size_t>(index)];
  const SkRRect shape = rounded(r, 5);
  fill(c, shape, hex(0x2B3142, 0.76f));  // BronzeTheme.configurationField
  if (selectedBand_ == index) stroke(c, shape, white(0.85f), 1);
  // Tocar na caixa não muda a faixa escolhida (só a alça e os botões de tipo), como no Mac.
  const SkRect inner = inset(r, 5);
  // Cabeçalho: número + frequência/ganho.
  const float numberSize = small ? 13 : 18, detailSize = small ? 8 : 10;
  const float header = std::max(lineHeight(numberSize), lineHeight(detailSize) * 2 + 1);
  TextStyle number;
  number.size = numberSize;
  number.color = theme::bronzeLight();
  number.align = Align::leading;
  const std::string digit = std::to_string(index + 1);
  const float digitWidth = textWidth(digit, numberSize);
  text(c, digit, SkRect::MakeXYWH(inner.left(), inner.top(), digitWidth + 1, header), number);
  TextStyle detail;
  detail.size = detailSize;
  detail.align = Align::leading;
  detail.minScale = 0.6f;
  const float detailLeft = inner.left() + digitWidth + 5;
  const float detailTop = inner.top() + (header - lineHeight(detailSize) * 2 - 1) / 2;
  const float detailWidth = std::max(1.0f, inner.right() - detailLeft);
  text(c, eqFrequencyText(band), SkRect::MakeXYWH(detailLeft, detailTop, detailWidth, lineHeight(detailSize)), detail);
  text(c, band.isCut() ? "\xE2\x80\x94" : format("%.1f dB", band.gain),
       SkRect::MakeXYWH(detailLeft, detailTop + lineHeight(detailSize) + 1, detailWidth, lineHeight(detailSize)), detail);
  // Linhas de baixo: Q (ou a inclinação do corte) e, nas faixas 1 e 5, os tipos.
  const bool types = index == 0 || index == 4;
  const float typeHeight = small ? 20 : 26, rowHeight = small ? 18 : 22;
  const float rowBottom = types ? inner.bottom() - typeHeight - 2 : inner.bottom();
  const SkRect row = SkRect::MakeLTRB(inner.left(), rowBottom - rowHeight, inner.right(), rowBottom);
  if (band.isCut()) {
    const std::string id = "editor.eq.cut." + std::to_string(index);
    TextStyle menu;
    menu.size = small ? 9 : 11;
    menu.color = ui.pressed(id) ? opacity(systemAccent(), 0.5f) : systemAccent();
    text(c, eqCutText(band.cutStages), row, menu);
    const float labelWidth = std::min(row.width(), textWidth(eqCutText(band.cutStages), menu.size) + 12);
    const SkRect hit = SkRect::MakeXYWH(row.centerX() - labelWidth / 2, row.top(), labelWidth, row.height());
    ui.tap(id, hit, [this, index, hit, stages = band.cutStages] {
      if (!host_.openMenu) return;
      MenuOverlay overlay;
      overlay.anchor = hit;
      for (int n = 1; n <= 8; ++n) overlay.items.push_back(eqCutText(n));
      overlay.selected = stages - 1;
      overlay.choose = [this, index](int choice) {
        editEqBand(partEditor(AppModel::Part::equalizer), index, [choice](EqBand& edited) { edited.cutStages = std::clamp(choice + 1, 1, 8); });
      };
      host_.openMenu(std::move(overlay));
    });
  } else {
    TextStyle q;
    q.size = 8;
    q.align = Align::leading;
    const float qWidth = textWidth("Q", 8);
    text(c, "Q", SkRect::MakeXYWH(row.left(), row.top(), qWidth + 1, row.height()), q);
    TextStyle value;
    value.size = 9;
    text(c, format("%.2f", band.quality), SkRect::MakeXYWH(row.right() - 26, row.top(), 26, row.height()), value);
    slider(c, ui, "editor.eq.q." + std::to_string(index), SkRect::MakeLTRB(row.left() + qWidth + 2, row.top(), row.right() - 26 - 2, row.bottom()),
           clamp01(eqQualityNormalized(band)), eqBandColor(index), [this, index](double n) {
             editEqBand(partEditor(AppModel::Part::equalizer), index, [n](EqBand& band) { setEqQuality(band, n); });
           });
  }
  if (types) {
    const SkRect buttons = SkRect::MakeLTRB(inner.left(), inner.bottom() - typeHeight, inner.right(), inner.bottom());
    const int kinds[3] = {2, index == 0 ? 0 : 4, index == 0 ? 1 : 3};
    const float width = (buttons.width() - 4) / 3;
    for (int k = 0; k < 3; ++k) {
      const int type = kinds[k];
      const std::string name = type == 2 ? "Band" : (type == 0 || type == 4) ? (index == 0 ? "Low Cut" : "High Cut") : "Shelf";
      DeckStyle style;
      style.selected = band.type == type;
      style.palette = style.selected ? Palette::green : Palette::grey;
      style.size = small ? 7 : 9;
      deckButton(c, ui, "editor.eq.type." + std::to_string(index) + "." + std::to_string(type),
                 SkRect::MakeXYWH(buttons.left() + static_cast<float>(k) * (width + 2), buttons.top(), width, buttons.height()), name, style,
                 [this, index, type] {
                   selectedBand_ = index;
                   editEqBand(partEditor(AppModel::Part::equalizer), index, [type](EqBand& edited) { edited.type = type; });
                 });
    }
  }
}

/// Slider do SwiftUI no Mac (macOS 26): trilho de 6 com a parte cheia na cor da faixa e a alça
/// branca em cápsula de 38 x 24.
void ModuleEditor::slider(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, double value, Color tint,
                          std::function<void(double)> change) {
  static constexpr float thumbWidth = 38, thumbHeight = 24, trackHeight = 6;
  const SkRect track = SkRect::MakeXYWH(r.left(), r.centerY() - trackHeight / 2, r.width(), trackHeight);
  const float travel = std::max(1.0f, r.width() - thumbWidth);
  const float center = r.left() + thumbWidth / 2 + travel * static_cast<float>(value);
  fill(c, capsule(track), white(0.1f));
  fill(c, capsule(SkRect::MakeLTRB(track.left(), track.top(), center, track.bottom())), tint);
  const SkRect thumb = SkRect::MakeXYWH(center - thumbWidth / 2, r.centerY() - thumbHeight / 2, thumbWidth, thumbHeight);
  shadow(c, capsule(thumb), black(0.18f), 3, 0, 1);
  fill(c, capsule(thumb), white());
  // Arrastar a alça mexe a partir dela; tocar no trilho leva a alça até o ponto.
  Gesture gesture;
  gesture.drag = [this, value, center, travel, left = r.left(), change](const DragInfo& info) {
    auto position = [&](float x) { return static_cast<double>((x - left - thumbWidth / 2) / travel); };
    if (info.phase == DragPhase::began) {
      double start = value;
      if (std::abs(info.location.x() - center) > thumbWidth / 2) {
        start = clamp01(position(info.location.x()));
        if (change) change(start);
      }
      sliderGrab_ = start - position(info.location.x());
      return;
    }
    if (!sliderGrab_) return;
    const double next = clamp01(*sliderGrab_ + position(info.location.x()));
    if (change) change(next);
    if (info.phase == DragPhase::ended) sliderGrab_.reset();
  };
  ui.add(id, SkRect::MakeLTRB(r.left(), r.centerY() - thumbHeight / 2, r.right(), r.centerY() + thumbHeight / 2),
         std::move(gesture));
}

// MARK: Arpeggiator

void ModuleEditor::arpeggiatorPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto arp = model_.modulePart(module_, AppModel::Part::arpeggiator);
  const int mode = static_cast<int>(number(arp, "mode", 0));
  const int division = static_cast<int>(number(arp, "division", 2));
  const bool sync = flag(arp, "sync", true);
  const double rateMs = number(arp, "rateMs", 125), gate = number(arp, "gate", 0.72), swing = number(arp, "swing", 0);
  const int octaves = static_cast<int>(number(arp, "octaves", 1));
  const bool autoFader = flag(arp, "autoFaderEnabled", false), half = flag(arp, "autoFaderHalf", false);
  const double depth = number(arp, "autoFaderDepthDb", 5);
  auto edit = [this](std::function<void(juce::DynamicObject&)> change) {
    model_.editModulePart(module_, AppModel::Part::arpeggiator, change);
  };
  const SkRect inner = effectSurface(c, r, swiftui::pink(), 0x38212f);
  // VStack(spacing: 4): modos; divisões (ou Rate livre + Sync); fileira de capsulas; o resto.
  float y = inner.top();
  const float modesHeight = std::max(40.0f, r.height() * 0.12f);
  static const char* modes[] = {"Up", "Down", "Up/Down", "Ordem", "Random"};
  {
    const float width = (inner.width() - 3 * 4) / 5;
    for (int i = 0; i < 5; ++i) {
      DeckStyle style;
      style.selected = mode == i;
      style.palette = style.selected ? Palette::green : Palette::dark;
      style.size = 16;
      deckButton(c, ui, "editor.arp.mode." + std::to_string(i), SkRect::MakeXYWH(inner.left() + static_cast<float>(i) * (width + 3), y, width, modesHeight),
                 modes[i], style, [edit, i] { edit([i](juce::DynamicObject& o) { o.setProperty("mode", i); }); });
    }
  }
  y += modesHeight + 4;
  const float gridHeight = std::max(84.0f, r.height() * 0.26f);
  if (sync) {
    const float rowHeight = (gridHeight - 3) / 2, width = (inner.width() - 3 * 3) / 4;
    for (int row = 0; row < 2; ++row) {
      for (int column = 0; column < 4; ++column) {
        const int d = row * 4 + column;
        DeckStyle style;
        style.selected = division == d;
        style.palette = style.selected ? Palette::green : Palette::dark;
        style.size = 16;
        const SkRect cell = SkRect::MakeXYWH(inner.left() + static_cast<float>(column) * (width + 3), y + static_cast<float>(row) * (rowHeight + 3), width, rowHeight);
        deckButton(c, ui, "editor.arp.div." + std::to_string(d), cell, kDivisions[d], style,
                   [edit, d] { edit([d](juce::DynamicObject& o) { o.setProperty("division", d); }); },
                   [this, edit, &ui] {
                     // .contextMenu { "Rate livre" } (clique direito no Mac): abre no ponteiro.
                     if (!host_.openMenu) return;
                     MenuOverlay menu;
                     menu.anchor = SkRect::MakeXYWH(ui.pointer.x(), ui.pointer.y(), 0, 0);
                     menu.atPointer = true;
                     menu.items = {"Rate livre"};
                     menu.choose = [edit](int) { edit([](juce::DynamicObject& o) { o.setProperty("sync", false); }); };
                     host_.openMenu(std::move(menu));
                   });
      }
    }
  } else {
    // HStack { Rate; Sync (80) } com o espaço padrão de 8.
    const SkRect row = SkRect::MakeXYWH(inner.left(), y, inner.width(), gridHeight);
    Card card;
    card.id = "editor.arp.rate";
    card.learn = "arp:" + std::to_string(module_) + ":rate";
    card.title = "Rate";
    card.text = format("%.0f ms", rateMs);
    card.value = clamp01((rateMs - 20) / 1980);
    card.tint = swiftui::pink();
    card.step = 1.0 / 1980;
    card.change = [edit](double n) { edit([n](juce::DynamicObject& o) { o.setProperty("rateMs", 20 + clamp01(n) * 1980); }); };
    parameterCard(c, ui, SkRect::MakeLTRB(row.left(), row.top(), row.right() - 80 - 8, row.bottom()), card);
    DeckStyle grey;
    grey.palette = Palette::grey;
    deckButton(c, ui, "editor.arp.sync", SkRect::MakeLTRB(row.right() - 80, row.top(), row.right(), row.bottom()), "Sync", grey,
               [edit] { edit([](juce::DynamicObject& o) { o.setProperty("sync", true); }); });
  }
  y += gridHeight + 4;
  // HStack(spacing: 3) { 16 cápsulas roxas }.frame(height: 3).padding(.vertical, 3)
  {
    const float width = (inner.width() - 3 * 15) / 16;
    for (int i = 0; i < 16; ++i)
      fill(c, capsule(SkRect::MakeXYWH(inner.left() + static_cast<float>(i) * (width + 3), y + 3, width, 3)), opacity(swiftui::purple(), 0.3f));
  }
  y += 9 + 4;
  const SkRect bottom = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom());
  const float octaveWidth = bottom.width() * 0.30f, faderWidth = bottom.width() * 0.34f;
  const float cardWidth = (bottom.width() - octaveWidth - faderWidth - 2 * 3) / 2;
  // Oitavas
  {
    const SkRect box = SkRect::MakeXYWH(bottom.left(), bottom.top(), octaveWidth, bottom.height());
    fill(c, rounded(box, 4), hex(0x170f1e));
    stroke(c, rounded(box, 4), opacity(swiftui::purple(), 0.6f), 1);
    const SkRect content = inset(box, 5);
    TextStyle title;
    title.size = 16;
    text(c, "Oitavas", SkRect::MakeXYWH(content.left(), content.top(), content.width(), lineHeight(16)), title);
    const float top = content.top() + lineHeight(16) + 3;
    const float width = (content.width() - 4 * 3) / 4;
    for (int octave = 1; octave <= 4; ++octave) {
      DeckStyle style;
      style.selected = octaves == octave;
      style.palette = style.selected ? Palette::green : Palette::dark;
      style.size = 18;
      deckButton(c, ui, "editor.arp.oct." + std::to_string(octave),
                 SkRect::MakeLTRB(content.left() + static_cast<float>(octave - 1) * (width + 4), top, content.left() + static_cast<float>(octave - 1) * (width + 4) + width, content.bottom()),
                 std::to_string(octave), style, [edit, octave] { edit([octave](juce::DynamicObject& o) { o.setProperty("octaves", octave); }); });
    }
  }
  // Gate e Swing
  {
    Card gateCard;
    gateCard.id = "editor.arp.gate";
    gateCard.learn = "arp:" + std::to_string(module_) + ":gate";
    gateCard.title = "Gate";
    gateCard.text = format("%.0f%%", gate * 100);
    gateCard.value = clamp01((gate - 0.1) / 0.9);
    gateCard.tint = swiftui::green();
    gateCard.step = 0.01 / 0.9;
    gateCard.change = [edit](double n) { edit([n](juce::DynamicObject& o) { o.setProperty("gate", 0.1 + clamp01(n) * 0.9); }); };
    parameterCard(c, ui, SkRect::MakeXYWH(bottom.left() + octaveWidth + 2, bottom.top(), cardWidth, bottom.height()), gateCard);
    Card swingCard;
    swingCard.id = "editor.arp.swing";
    swingCard.learn = "arp:" + std::to_string(module_) + ":swing";
    swingCard.title = "Swing";
    swingCard.text = format("%.0f%%", swing * 100);
    swingCard.value = clamp01(swing / 0.75);
    swingCard.tint = swiftui::cyan();
    swingCard.step = 0.01 / 0.75;
    swingCard.change = [edit](double n) { edit([n](juce::DynamicObject& o) { o.setProperty("swing", clamp01(n) * 0.75); }); };
    parameterCard(c, ui, SkRect::MakeXYWH(bottom.left() + octaveWidth + 2 + cardWidth + 2, bottom.top(), cardWidth, bottom.height()), swingCard);
  }
  // Auto Fader: botão, 1/1 e 1/2, e o fader do Depth com o valor embaixo.
  {
    const SkRect box = SkRect::MakeLTRB(bottom.right() - faderWidth, bottom.top(), bottom.right(), bottom.bottom());
    fill(c, rounded(box, 4), black(0.4f));
    const SkRect content = inset(box, 5);
    const bool small = r.height() < 240;
    const float faderColumn = small ? 28 : 42;
    const SkRect buttons = SkRect::MakeLTRB(content.left(), content.top(), content.right() - faderColumn - 6, content.bottom());
    const float buttonHeight = (buttons.height() - 4) / 2;
    DeckStyle toggle;
    toggle.palette = autoFader ? Palette::green : Palette::grey;
    toggle.size = 16;
    deckButton(c, ui, "editor.arp.autofader", SkRect::MakeXYWH(buttons.left(), buttons.top(), buttons.width(), buttonHeight), "Auto Fader", toggle,
               [edit, autoFader] { edit([autoFader](juce::DynamicObject& o) { o.setProperty("autoFaderEnabled", !autoFader); }); });
    const float width = (buttons.width() - 3) / 2;
    DeckStyle full;
    full.palette = half ? Palette::blue : Palette::green;
    full.size = 16;
    deckButton(c, ui, "editor.arp.full", SkRect::MakeXYWH(buttons.left(), buttons.top() + buttonHeight + 4, width, buttonHeight), "1/1", full,
               [edit] { edit([](juce::DynamicObject& o) { o.setProperty("autoFaderHalf", false); }); });
    DeckStyle halfStyle;
    halfStyle.palette = half ? Palette::green : Palette::blue;
    halfStyle.size = 16;
    deckButton(c, ui, "editor.arp.half", SkRect::MakeXYWH(buttons.left() + width + 3, buttons.top() + buttonHeight + 4, width, buttonHeight), "1/2", halfStyle,
               [edit] { edit([](juce::DynamicObject& o) { o.setProperty("autoFaderHalf", true); }); });
    // VStack(spacing: 2) { fader; "−5.0 dB" (8, ciano) }
    const SkRect column = SkRect::MakeLTRB(content.right() - faderColumn, content.top(), content.right(), content.bottom());
    const SkRect fader = SkRect::MakeLTRB(column.left(), column.top(), column.right(), column.bottom() - lineHeight(8) - 2);
    thinFader(c, fader, depth / 40, swiftui::cyan());
    TextStyle value;
    value.size = 8;
    value.color = swiftui::cyan();
    value.minScale = 0.6f;
    text(c, format("\xE2\x88\x92%.1f dB", depth), SkRect::MakeXYWH(column.left() - 6, column.bottom() - lineHeight(8), column.width() + 12, lineHeight(8)), value);
    Gesture gesture;
    gesture.drag = [this, edit, depth, height = fader.height()](const DragInfo& info) {
      if (info.phase == DragPhase::began) { faderGrab_ = depth / 40; return; }
      if (!faderGrab_) return;
      const double n = clamp01(*faderGrab_ - info.translation.y() / std::max(44.0f, height));
      edit([n](juce::DynamicObject& o) { o.setProperty("autoFaderDepthDb", std::round(n * 80) / 2); });
      if (info.phase == DragPhase::ended) faderGrab_.reset();
    };
    ui.add("editor.arp.depth", fader, std::move(gesture));
  }
}

// MARK: Pulse

void ModuleEditor::pulsePage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const auto pulse = model_.modulePart(module_, AppModel::Part::pulse);
  const int division = static_cast<int>(number(pulse, "division", 2));
  const bool sync = flag(pulse, "sync", true);
  const double rateMs = number(pulse, "rateMs", 125);
  const int length = static_cast<int>(number(pulse, "length", 16));
  const int steps = static_cast<int>(number(pulse, "steps", 65535));
  auto edit = [this](std::function<void(juce::DynamicObject&)> change) {
    model_.editModulePart(module_, AppModel::Part::pulse, change);
  };
  const SkRect inner = effectSurface(c, r, theme::bronzeLight(), 0x36261c);
  float y = inner.top();
  // HStack(spacing: 6) { divisões | 4, 8, 16, Sync, Rate }
  const float topHeight = std::max(86.0f, r.height() * 0.26f);
  const float halfWidth = (inner.width() - 6) / 2;
  {
    const float rowHeight = (topHeight - 3) / 2, cellWidth = (halfWidth - 3 * 3) / 4;
    for (int row = 0; row < 2; ++row) {
      for (int column = 0; column < 4; ++column) {
        const int d = row * 4 + column;
        DeckStyle style;
        style.selected = division == d;
        style.palette = style.selected ? Palette::green : Palette::dark;
        style.size = 15;
        deckButton(c, ui, "editor.pulse.div." + std::to_string(d),
                   SkRect::MakeXYWH(inner.left() + static_cast<float>(column) * (cellWidth + 3), y + static_cast<float>(row) * (rowHeight + 3), cellWidth, rowHeight),
                   kDivisions[d], style, [edit, d] {
                     edit([d](juce::DynamicObject& o) { o.setProperty("division", d); o.setProperty("sync", true); });
                   });
      }
    }
    const float left = inner.left() + halfWidth + 6;
    const float width = (halfWidth - 5 * 4) / 5;
    const int lengths[3] = {4, 8, 16};
    for (int i = 0; i < 3; ++i) {
      DeckStyle style;
      style.selected = length == lengths[i];
      style.palette = style.selected ? Palette::green : Palette::dark;
      style.size = 18;
      deckButton(c, ui, "editor.pulse.len." + std::to_string(lengths[i]), SkRect::MakeXYWH(left + static_cast<float>(i) * (width + 5), y, width, topHeight),
                 std::to_string(lengths[i]), style, [edit, value = lengths[i]] { edit([value](juce::DynamicObject& o) { o.setProperty("length", value); }); });
    }
    DeckStyle syncStyle;
    syncStyle.selected = sync;
    syncStyle.palette = sync ? Palette::green : Palette::dark;
    syncStyle.size = 18;
    deckButton(c, ui, "editor.pulse.sync", SkRect::MakeXYWH(left + 3 * (width + 5), y, width, topHeight), "Sync", syncStyle,
               [edit, sync] { edit([sync](juce::DynamicObject& o) { o.setProperty("sync", !sync); }); });
    Card card;
    card.id = "editor.pulse.rate";
    card.learn = "pulse:" + std::to_string(module_) + ":rate";
    card.title = "Rate";
    card.text = sync ? format("%.0f BPM", model_.tempo()) : format("%.0f ms", rateMs);
    card.value = clamp01((rateMs - 20) / 1980);
    card.tint = swiftui::green();
    card.step = 1.0 / 1980;
    card.enabled = !sync;
    card.change = [edit](double n) { edit([n](juce::DynamicObject& o) { o.setProperty("rateMs", 20 + clamp01(n) * 1980); }); };
    parameterCard(c, ui, SkRect::MakeXYWH(left + 4 * (width + 5), y, width, topHeight), card);
  }
  y += topHeight + 4;
  // Passos 01–16 em duas fileiras (os de fora do comprimento ficam desligados).
  const float stepsHeight = std::max(78.0f, r.height() * 0.24f);
  {
    const float rowHeight = (stepsHeight - 3) / 2, width = (inner.width() - 3 * 7) / 8;
    for (int row = 0; row < 2; ++row) {
      for (int column = 0; column < 8; ++column) {
        const int index = row * 8 + column;
        const bool on = (steps & (1 << index)) != 0;
        DeckStyle style;
        style.selected = on;
        style.palette = on ? Palette::green : Palette::dark;
        style.size = 15;
        char label[4];
        std::snprintf(label, sizeof label, "%02d", index + 1);
        deckButton(c, ui, "editor.pulse.step." + std::to_string(index),
                   SkRect::MakeXYWH(inner.left() + static_cast<float>(column) * (width + 3), y + static_cast<float>(row) * (rowHeight + 3), width, rowHeight),
                   label, style, [edit, index] {
                     edit([index](juce::DynamicObject& o) {
                       const int current = static_cast<int>(o.getProperty("steps"));
                       o.setProperty("steps", current ^ (1 << index));
                     });
                   }, {}, index < length);
      }
    }
  }
  y += stepsHeight + 4;
  // HStack(spacing: 2) { Gate, Depth, Attack, Release, Swing }
  const SkRect cards = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom());
  const Color tints[5] = {swiftui::orange(), swiftui::green(), swiftui::cyan(), swiftui::pink(), swiftui::purple()};
  const float width = (cards.width() - 2 * 4) / 5;
  for (int i = 0; i < 5; ++i) {
    const auto& parameter = kPulseParameters[i];
    const double value = number(pulse, parameter.key, parameter.definition.initial);
    Card card;
    card.id = std::string("editor.pulse.") + parameter.key;
    card.learn = "pulse:" + std::to_string(module_) + ":" + parameter.definition.name;
    card.title = parameter.definition.name;
    card.text = parameter.definition.text(value);
    card.value = clamp01(parameter.definition.normalized(value));
    card.tint = tints[i];
    card.definition = parameter.definition;
    card.change = [edit, key = parameter.key, definition = parameter.definition](double n) {
      edit([key, definition, n](juce::DynamicObject& o) { o.setProperty(key, definition.value(n)); });
    };
    parameterCard(c, ui, SkRect::MakeXYWH(cards.left() + static_cast<float>(i) * (width + 2), cards.top(), width, cards.height()), card);
  }
}

// MARK: Config (BronzeModuleConfigDialog)

void ModuleEditor::configDialog(SkCanvas& c, Ui& ui, SkSize size) {
  const auto frame = editDialog(c, ui, size, "Config", 440);
  const auto performance = model_.performanceValue(module_);
  const int input = static_cast<int>(number(performance, "input", -1));
  const int outputStart = static_cast<int>(number(performance, "outputStart", 0));
  const int outputCount = static_cast<int>(number(performance, "outputCount", 2));
  const bool usesDefault = performance.hasProperty("outputUsesDefault") ? flag(performance, "outputUsesDefault", true)
                                                                        : (outputStart == 0 && outputCount == 2);
  const int polyphony = static_cast<int>(number(performance, "polyphony", module_ == 6 ? 256 : module_ == 7 ? 128 : 70));
  const int mode = static_cast<int>(number(performance, "mode", 0));
  auto edit = [this](std::function<void(juce::DynamicObject&)> change) { model_.editPerformance(module_, change); };
  // VStack(alignment: .leading, spacing: 12)
  const SkRect& content = frame.content;
  float y = content.top();
  auto field = [&](const std::string& label) {
    // VStack(alignment: .leading, spacing: 4) { legenda 12 secundária; menu (44) }.padding(6)
    const float height = 6 + lineHeight(12) + 4 + 44 + 6;
    const SkRect box = SkRect::MakeXYWH(content.left(), y, content.width(), height);
    fill(c, rounded(box, theme::buttonCornerRadius), hex(0x2B3142, 0.76f));
    TextStyle caption;
    caption.size = 12;
    caption.align = Align::leading;
    caption.color = Color{235 / 255.0f, 235 / 255.0f, 245 / 255.0f, 0.6f};
    text(c, label, SkRect::MakeXYWH(box.left() + 6, box.top() + 6, box.width() - 12, lineHeight(12)), caption);
    y += height + 12;
    return SkRect::MakeXYWH(box.left() + 6, box.top() + 6 + lineHeight(12) + 4, box.width() - 12, 44);
  };
  auto slotName = [this](int slot) { return host_.midiSlotName ? host_.midiSlotName(slot) : std::string("Nenhum"); };
  {
    const SkRect menu = field("Dispositivo MIDI");
    std::vector<std::string> choices{"Todos os dispositivos ativos"};
    for (int slot = 0; slot < 3; ++slot) choices.push_back("MIDI " + std::to_string(slot + 1) + " \xC2\xB7 " + slotName(slot));
    const std::string title = input < 0 ? choices[0] : "MIDI " + std::to_string(input + 1) + " \xC2\xB7 " + slotName(input);
    stableMenu(c, ui, "editor.config.input", menu, title, choices, input + 1,
               [edit](int selected) { edit([selected](juce::DynamicObject& o) { o.setProperty("input", selected - 1); }); }, host_.openMenu);
  }
  {
    const SkRect menu = field("Sa\xC3\xAD" "da do m\xC3\xB3" "dulo");
    // BronzeAudioRouteOption.available: pares e depois cada canal mono.
    const int channels = std::clamp(host_.outputChannels ? host_.outputChannels() : 2, 1, 32);
    std::vector<std::pair<int, int>> routes;
    for (int start = 0; start < channels - 1; start += 2) routes.push_back({start, 2});
    for (int start = 0; start < channels; ++start) routes.push_back({start, 1});
    std::vector<std::string> choices{"Padr\xC3\xA3o"};
    int selected = usesDefault ? 0 : -1;
    for (std::size_t i = 0; i < routes.size(); ++i) {
      const auto [start, count] = routes[i];
      choices.push_back(count == 2 ? std::to_string(start + 1) + " + " + std::to_string(start + 2) : std::to_string(start + 1) + " \xC2\xB7 Mono");
      if (!usesDefault && start == outputStart && count == outputCount) selected = static_cast<int>(i) + 1;
    }
    const std::string title = usesDefault ? choices[0] : selected > 0 ? choices[static_cast<std::size_t>(selected)] : "Sa\xC3\xAD" "da indispon\xC3\xADvel";
    stableMenu(c, ui, "editor.config.output", menu, title, choices, selected, [this, edit, routes](int choice) {
      const int start = choice == 0 ? model_.routeStart(4) : routes[static_cast<std::size_t>(choice - 1)].first;
      const int count = choice == 0 ? model_.routeCount(4) : routes[static_cast<std::size_t>(choice - 1)].second;
      edit([choice, start, count](juce::DynamicObject& o) {
        o.setProperty("outputUsesDefault", choice == 0);
        o.setProperty("outputStart", start);
        o.setProperty("outputCount", count);
      });
    }, host_.openMenu);
  }
  // HStack(spacing: 10) { Polifonia; Modo (fora do Synth) }.frame(height: 60)
  {
    const bool modeButton = module_ != 7;
    const float width = modeButton ? (content.width() - 10) / 2 : content.width();
    const SkRect left = SkRect::MakeXYWH(content.left(), y, width, 60);
    DeckStyle bronze;
    bronze.palette = Palette::bronze;
    const int maximum = module_ == 6 ? 256 : 128;
    const int standard = module_ == 6 ? 256 : module_ == 7 ? 128 : 70;
    deckButton(c, ui, "editor.config.polyphony", left, "", bronze, [this, polyphony, maximum, standard, edit] {
      if (!host_.openPrompt) return;
      PromptRequest request;
      request.title = "Polifonia";
      request.label = "Quantidade m\xC3\xA1xima de vozes";
      request.placeholder = "1 a " + std::to_string(maximum);
      request.text = std::to_string(polyphony);
      request.note = "Escolha entre 1 e " + std::to_string(maximum) + " vozes simult\xC3\xA2neas para este m\xC3\xB3" "dulo. O padr\xC3\xA3o \xC3\xA9 " +
                     std::to_string(standard) + ".";
      request.valid = [maximum](const std::string& text) {
        if (text.empty() || text.size() > 4 || !std::all_of(text.begin(), text.end(), [](char ch) { return ch >= '0' && ch <= '9'; })) return false;
        const int count = std::atoi(text.c_str());
        return count >= 1 && count <= maximum;
      };
      request.accept = [edit](const std::string& text) {
        const int count = std::atoi(text.c_str());
        edit([count](juce::DynamicObject& o) { o.setProperty("polyphony", count); });
      };
      host_.openPrompt(std::move(request));
    });
    auto twoLines = [&](const SkRect& r, const std::string& top, const std::string& bottom, float spacing, Color color) {
      const float total = lineHeight(12) + spacing + lineHeight(20);
      const float start = r.centerY() - total / 2;
      TextStyle small;
      small.size = 12;
      small.color = color;
      text(c, top, SkRect::MakeXYWH(r.left() + 3, start, r.width() - 6, lineHeight(12)), small);
      TextStyle big;
      big.size = 20;
      big.color = color;
      text(c, bottom, SkRect::MakeXYWH(r.left() + 3, start + lineHeight(12) + spacing, r.width() - 6, lineHeight(20)), big);
    };
    twoLines(left, "Polifonia", std::to_string(polyphony), 2, black());
    if (modeButton) {
      const SkRect right = SkRect::MakeXYWH(content.left() + width + 10, y, width, 60);
      DeckStyle style;
      style.palette = mode == 0 ? Palette::blue : Palette::purple;
      deckButton(c, ui, "editor.config.mode", right, "", style, [edit, mode] {
        edit([mode](juce::DynamicObject& o) {
          const int next = mode == 0 ? 1 : 0;
          o.setProperty("mode", next);
          o.setProperty("portamento", next == 1);
        });
      });
      twoLines(right, "Modo", mode == 0 ? "Poly" : "Mono", 0, white());
    }
  }
  actionButton(c, ui, "editor.config.back", frame.actions, "Voltar", ActionKind::back, [this] { showingConfig_ = false; });
}

}  // namespace bk
