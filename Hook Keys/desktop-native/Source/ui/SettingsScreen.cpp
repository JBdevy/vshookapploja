#include "platform/PickedFiles.h"
#include "ui/SettingsScreen.h"

#include "model/CameraController.h"

#include <juce_audio_utils/juce_audio_utils.h>

#include <algorithm>
#include <cstdio>

namespace bk {

namespace {

constexpr float kControlHeight = 48;  // compact ? 30 : 48 (no Mac nunca é compacto)
constexpr float kCardHeight = 76;
#if JUCE_ANDROID
constexpr float kGap = 6;  // no celular a tela é ampliada e o espaço fica para os botões
#else
constexpr float kGap = 18;
#endif
const char* const kBusNames[] = {"Playlist", "Pads", "Effects", "Metr\xC3\xB4nomo", "M\xC3\xB3" "dulos"};
const char* const kCompatibility[] = {"Desligado", "Modo 1 \xC2\xB7 CC 91", "Modo PC Sy", "Modo Learn Note"};

/// BronzeTheme.configurationField
Color field() { return hex(0x2B3142, 0.76f); }

// BronzeAppearance: cores prontas e padrões (os padrões são os que o usuário escolheu em 2026-12-24).
constexpr std::uint32_t kDefaultBackground = 0x000000, kDefaultModules = 0x0A0C11, kDefaultFader = 0x61187C;
constexpr std::array<std::uint32_t, 10> kBackgroundChoices{0x1B2233, 0x2C0977, 0x0A0C11, 0x000000, 0x1E3328,
                                                           0x3A3F4A, 0x5A606B, 0x8E939C, 0xB4B8BF, 0xD9DCE1};
constexpr std::array<std::uint32_t, 10> kModuleChoices{0x131722, 0x000000, 0x0A0C11, 0x1B2233, 0x2C0977,
                                                       0x1E3328, 0x2B3142, 0x3A3F4A, 0x5A606B, 0x8E939C};
constexpr std::array<std::uint32_t, 10> kFaderChoices{0xC6C6C6, 0xFFFFFF, 0x8E939C, 0x3A3A3B, 0x111111,
                                                      0xFFBA45, 0xFF6A00, 0x23B26D, 0x3B6FE0, 0xF0544C};
const char* const kModuleViewKey = "bronze.appearance.moduleView";

struct Route { int start; int count; };

std::vector<Route> routes(int channels) {
  const int count = std::clamp(channels, 1, 32);
  std::vector<Route> list;
  for (int start = 0; start < count - 1; start += 2) list.push_back({start, 2});
  for (int start = 0; start < count; ++start) list.push_back({start, 1});
  return list;
}

std::string routeTitle(const Route& route) {
  return route.count == 2 ? std::to_string(route.start + 1) + " + " + std::to_string(route.start + 2)
                          : std::to_string(route.start + 1) + " \xC2\xB7 Mono";
}

}  // namespace

// MARK: preferências deste computador

namespace devicePrefs {

std::string audioOutput(juce::PropertiesFile& settings) { return settings.getValue("audio.output").toStdString(); }

int bufferFrames(juce::PropertiesFile& settings) {
  const int value = settings.getIntValue("audio.buffer", 256);
  return value == 64 || value == 128 || value == 256 || value == 512 ? value : 256;
}

int sampleRate(juce::PropertiesFile& settings) { return settings.getIntValue("audio.sampleRate", 48000) == 44100 ? 44100 : 48000; }

void setAudio(juce::PropertiesFile& settings, const std::string& output, int buffer, int rate) {
  settings.setValue("audio.output", juce::String(output));
  settings.setValue("audio.buffer", buffer);
  settings.setValue("audio.sampleRate", rate);
  settings.saveIfNeeded();
}

std::string audioInput(juce::PropertiesFile& settings) { return settings.getValue("audio.inputDevice").toStdString(); }

int audioInputChannel(juce::PropertiesFile& settings) { return std::clamp(settings.getIntValue("audio.inputChannel", -1), -1, 31); }

void setAudioInput(juce::PropertiesFile& settings, const std::string& input, int channel) {
  settings.setValue("audio.inputDevice", juce::String(input));
  settings.setValue("audio.inputChannel", channel);
  settings.saveIfNeeded();
}

std::array<std::string, 3> midiDevices(juce::PropertiesFile& settings, const juce::Array<juce::MidiDeviceInfo>& available) {
  std::array<std::string, 3> devices;
  if (settings.containsKey("midi.devices")) {
    juce::StringArray saved;
    saved.addTokens(settings.getValue("midi.devices"), "\n", "");
    for (int i = 0; i < 3 && i < saved.size(); ++i) devices[static_cast<std::size_t>(i)] = saved[i].toStdString();
  } else {
    for (int i = 0; i < 3 && i < available.size(); ++i) devices[static_cast<std::size_t>(i)] = available[i].identifier.toStdString();
  }
  return devices;
}

void setMidiDevices(juce::PropertiesFile& settings, const std::array<std::string, 3>& devices) {
  settings.setValue("midi.devices", juce::String(devices[0]) + "\n" + juce::String(devices[1]) + "\n" + juce::String(devices[2]));
  settings.saveIfNeeded();
}

}  // namespace devicePrefs

namespace appearancePrefs {

void load(juce::PropertiesFile& settings, AppModel& model) {
  auto color = [&settings](const char* key, std::uint32_t fallback) {
    return settings.containsKey(key) ? static_cast<std::uint32_t>(settings.getIntValue(key)) & 0xFFFFFF : fallback;
  };
  model.setAppearanceBackground(color("bronze.appearance.background", kDefaultBackground));
  model.setAppearanceModules(color("bronze.appearance.modules", kDefaultModules));
  model.setAppearanceFader(color("bronze.appearance.fader", kDefaultFader));
  // Mesmo formato do Mac e do backup: {"keyRange": true, "octave": true, "hold": true, "modulation": true}
  AppModel::ModuleView view;
  const auto json = juce::JSON::parse(settings.getValue(kModuleViewKey));
  if (auto* object = json.getDynamicObject()) {
    auto flag = [object](const char* key, bool fallback) {
      return object->hasProperty(key) ? static_cast<bool>(object->getProperty(key)) : fallback;
    };
    view.keyRange = flag("keyRange", true);
    view.octave = flag("octave", true);
    view.hold = flag("hold", true);
    view.modulation = flag("modulation", true);
  }
  model.setModuleView(view);
}

void save(juce::PropertiesFile& settings, const AppModel& model) {
  settings.setValue("bronze.appearance.background", static_cast<int>(model.appearanceBackground()));
  settings.setValue("bronze.appearance.modules", static_cast<int>(model.appearanceModules()));
  settings.setValue("bronze.appearance.fader", static_cast<int>(model.appearanceFader()));
  const auto view = model.moduleView();
  auto* object = new juce::DynamicObject();
  object->setProperty("keyRange", view.keyRange);
  object->setProperty("octave", view.octave);
  object->setProperty("hold", view.hold);
  object->setProperty("modulation", view.modulation);
  settings.setValue(kModuleViewKey, juce::JSON::toString(juce::var(object), true));
  settings.saveIfNeeded();
}

juce::var backupState(juce::PropertiesFile& settings) {
  auto* object = new juce::DynamicObject();
  object->setProperty("libraryLayout", settings.getValue("library.layout", "split"));
  object->setProperty("cameraQuality", settings.getValue("bronze.cam.quality", "1080p"));
  object->setProperty("cameraFilter", settings.getValue("bronze.cam.filter", "Normal"));
  object->setProperty("cameraMic", settings.getBoolValue("bronze.cam.mic", false));
  object->setProperty("cameraMicInput", settings.getValue("bronze.cam.micInput", "device"));
  const auto layout = juce::JSON::parse(settings.getValue("bronze.cam.layout", "{}"));
  object->setProperty("cameraLayout", layout.isObject() ? layout : juce::var(new juce::DynamicObject()));
  return juce::var(object);
}

void restoreBackupState(juce::PropertiesFile& settings, AppModel& model, const juce::var& state) {
  // O modelo já leu o moduleView do backup; aqui ele fica salvo neste computador.
  save(settings, model);
  const auto layout = state.getProperty("libraryLayout", juce::var()).toString();
  if (layout == "split" || layout == "bands") settings.setValue("library.layout", layout);
  const juce::StringArray qualities{"720p", "1080p", "4K"};
  const juce::StringArray filters{"Normal", "P&B", "Noir", juce::String::fromUTF8("S\xC3\xA9pia"), juce::String::fromUTF8("V\xC3\xADvido"), "Quente",
                                  "Frio", "Fade", "Neon"};
  const auto quality = state.getProperty("cameraQuality", juce::var()).toString();
  if (qualities.contains(quality)) settings.setValue("bronze.cam.quality", quality);
  const auto filter = state.getProperty("cameraFilter", juce::var()).toString();
  if (filters.contains(filter)) settings.setValue("bronze.cam.filter", filter);
  if (state.getProperty("cameraMic", juce::var()).isBool()) settings.setValue("bronze.cam.mic", static_cast<bool>(state.getProperty("cameraMic", false)));
  const auto input = state.getProperty("cameraMicInput", juce::var()).toString();
  if (input == "device" || input == "external") settings.setValue("bronze.cam.micInput", input);
  if (state.getProperty("cameraLayout", juce::var()).isObject())
    settings.setValue("bronze.cam.layout", juce::JSON::toString(CameraLayout::sanitized(state.getProperty("cameraLayout", juce::var())), true));
  settings.saveIfNeeded();
}

}  // namespace appearancePrefs

SettingsScreen::SettingsScreen(AppModel& model, EngineHost& engine, juce::PropertiesFile& settings, Host host)
    : model_(model), engine_(engine), settings_(settings), host_(std::move(host)) {}

void SettingsScreen::open() {
  page_ = 0;
  modal_ = Modal::none;
  audioError_.clear();
  refreshMidi();
}

void SettingsScreen::back() {
  if (modal_ != Modal::none) modal_ = Modal::none;
  else if (page_ != 0) page_ = 0;
  else if (host_.close) host_.close();
}

void SettingsScreen::refreshAudio() {
  drivers_ = engine_.audioDrivers();
  outputs_ = engine_.audioOutputs();
  inputs_ = engine_.audioInputs();
}

void SettingsScreen::refreshMidi() {
  engine_.refreshMidiInputs();
  midiInputs_ = engine_.availableMidiInputs();
  midiSelection_ = devicePrefs::midiDevices(settings_, midiInputs_);
}

// MARK: medidas

float SettingsScreen::fieldHeight(bool caption) const {
  // VStack(spacing: 4) { título 15; menu 48; legenda 10 } com .padding(.vertical, 4)
  return 4 + lineHeight(15) + 4 + kControlHeight + (caption ? 4 + lineHeight(10) : 0) + 4;
}

float SettingsScreen::contentHeight(float width) const {
  if (page_ == 0)
    return kCardHeight * 4 + kControlHeight + 8 * 4 +
           (model_.backupMessage.empty() ? 0.0f : std::min(38.0f, textHeight(model_.backupMessage, 12, width)) + 4);
  if (page_ == 1) return fieldHeight(false) * 2 + 24;
  // Com a linha do driver (Windows) as saídas vão em três colunas, para caber na mesma altura.
  float height = drivers_.size() > 1 ? fieldHeight(true) * 3 + fieldHeight(false) * 2 + 16 * 4
                                     : fieldHeight(true) * 2 + fieldHeight(false) * 3 + 16 * 4;
  if (!audioError_.empty()) height += 18 + lineHeight(11);
  return height;
}

float SettingsScreen::neededHeight() const {
  if (modal_ != Modal::none) return 550;
  const bool privacy = page_ == 0;
  return 24 + lineHeight(30) + contentHeight(page_ == 0 ? 1000 : 760) + 50 + kGap * (privacy ? 5 : 4) + (privacy ? lineHeight(14) : 0);
}

// MARK: tela

void SettingsScreen::render(SkCanvas& c, Ui& ui, SkSize size) {
  if (modal_ == Modal::rec && !model_.recordingAvailable()) modal_ = Modal::none;
  if (modal_ == Modal::rec) {
    // O Config Rec abre por cima do Settings, que continua escurecido atrás.
    modal_ = Modal::none;
    render(c, ui, size);
    modal_ = Modal::rec;
    recConfig(c, ui, size);
    return;
  }
  if (modal_ != Modal::none) {
    modal(c, ui, size);
    return;
  }
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  // VStack(spacing: 18) { título; Spacer; conteúdo; Spacer; [Privacidade]; Voltar } .padding(12)
  const SkRect area = inset(full, 12);
  const float titleHeight = lineHeight(30);
  const bool privacy = page_ == 0;
  const float privacyHeight = privacy ? lineHeight(14) : 0;
  const float gaps = kGap * (privacy ? 5 : 4);
  const float width = std::min(page_ == 0 ? 1000.0f : 760.0f, area.width());
  const float content = contentHeight(width);
  const float spare = std::max(0.0f, area.height() - titleHeight - content - privacyHeight - 50 - gaps);

  TextStyle title;
  title.size = 30;
  title.color = theme::bronzeLight();
  text(c, page_ == 0 ? "Settings" : page_ == 1 ? "Dispositivos MIDI" : "Dispositivo de \xC3\xA1udio",
       SkRect::MakeXYWH(area.left(), area.top(), area.width(), titleHeight), title);

  const float top = area.top() + titleHeight + kGap + spare / 2 + kGap;
  const SkRect body = SkRect::MakeXYWH(area.centerX() - width / 2, top, width, content);
  if (page_ == 0) mainPage(c, ui, body);
  else if (page_ == 1) midiPage(c, ui, body);
  else audioPage(c, ui, body);

  if (privacy) {
    const SkRect link = SkRect::MakeXYWH(area.left(), body.bottom() + kGap + spare / 2 + kGap, area.width(), privacyHeight);
    TextStyle style;
    style.size = 14;
    style.color = hex(0x79ba57);
    if (ui.pressed("settings.privacy")) style.color = opacity(style.color, 0.6f);
    text(c, "Privacidade", link, style);
    const float linkWidth = textWidth("Privacidade", 14);
    ui.tap("settings.privacy", SkRect::MakeXYWH(link.centerX() - linkWidth / 2, link.top(), linkWidth, link.height()),
           [] { juce::URL("https://www.privacidade.vshook.app/hook-keys/").launchInDefaultBrowser(); });
  }

  // Voltar: BronzeConfigActionStyle(kind: .back)
  const SkRect backRect = SkRect::MakeLTRB(area.left(), area.bottom() - 50, area.right(), area.bottom());
  const bool pressed = ui.pressed("settings.back");
  const SkRRect shape = rounded(backRect, theme::buttonCornerRadius);
  fillGradient(c, shape, {backRect.left(), backRect.top()}, {backRect.right(), backRect.bottom()},
               {{brightness(hex(0xaaa6b0), pressed ? 0.1f : 0), 0}, {brightness(hex(0x77737e), pressed ? 0.1f : 0), 1}});
  stroke(c, shape, white(0.3f), 1);
  TextStyle label;
  label.size = 15;
  label.color = black();
  text(c, "Voltar", backRect, label);
  ui.tap("settings.back", backRect, [this] { back(); });
}

void SettingsScreen::mainPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  float y = r.top();
  auto row = [&](int count, float height) {
    std::vector<SkRect> cells;
    const float cell = (r.width() - 8.0f * static_cast<float>(count - 1)) / static_cast<float>(count);
    for (int i = 0; i < count; ++i) cells.push_back(SkRect::MakeXYWH(r.left() + static_cast<float>(i) * (cell + 8), y, cell, height));
    y += height + 8;
    return cells;
  };
  // A gravação (Config Rec) aparece só com a biblioteca desbloqueada, como no Mac.
  const bool rec = model_.recordingAvailable();
  auto first = row(rec ? 3 : 2, kCardHeight);
  if (rec)
    navigationCard(c, ui, "settings.rec", first[2], "Config Rec", "O que entra na grava\xC3\xA7\xC3\xA3o do bot\xC3\xA3o REC", [this] { modal_ = Modal::rec; });
  navigationCard(c, ui, "settings.midi", first[0], "Dispositivos MIDI", "Teclados e controladores MIDI conectados", [this] {
    refreshMidi();
    page_ = 1;
  });
  navigationCard(c, ui, "settings.audio", first[1], "Dispositivo de \xC3\xA1udio", "Placa de \xC3\xA1udio, buffer e canais de sa\xC3\xAD" "da", [this] {
    audioError_.clear();
    refreshAudio();
    page_ = 2;
  });

  auto second = row(2, kCardHeight);
  {
    const SkRect card = second[0];
    fill(c, rounded(card, theme::buttonCornerRadius), field());
    // VStack(alignment: .leading, spacing: 4) { Text 15; menu de 36 }
    const float blockHeight = lineHeight(15) + 4 + 36;
    const SkRect inner = SkRect::MakeXYWH(card.left() + 10, card.centerY() - blockHeight / 2, card.width() - 20, blockHeight);
    TextStyle name;
    name.size = 15;
    name.align = Align::leading;
    text(c, "Modo de compatibilidade", SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(15)), name);
    const int mode = model_.compatibilityMode();
    stableMenu(c, ui, "settings.compatibility", SkRect::MakeXYWH(inner.left(), inner.bottom() - 36, inner.width(), 36), kCompatibility[mode],
               {kCompatibility[0], kCompatibility[1], kCompatibility[2], kCompatibility[3]}, mode,
               [this](int index) { model_.setCompatibilityMode(index); });
  }
  toggleCard(c, ui, "settings.seamless", second[1], "Troca de preset sem corte", "Maior consumo de RAM.", model_.seamlessPresets(),
             [this] { model_.setSeamlessPresets(!model_.seamlessPresets()); });

  auto third = row(2, kCardHeight);
  toggleCard(c, ui, "settings.lite", third[0], "Modo Lite", "Desativa o Organ e libera a mem\xC3\xB3ria das amostras.", model_.liteMode(),
             [this] { model_.setLiteMode(!model_.liteMode()); });
  const bool unlocked = model_.libraryUnlocked();
  navigationCard(c, ui, "settings.library", third[1], unlocked ? "Biblioteca desbloqueada" : "Desbloquear biblioteca",
                 "Acesse uma compra existente com e-mail e CPF.", [this] { if (host_.unlock) host_.unlock(); }, !unlocked);

  auto fourth = row(4, kCardHeight);
  navigationCard(c, ui, "settings.background", fourth[0], "Background", "Cor do fundo da interface", [this] { modal_ = Modal::background; });
  navigationCard(c, ui, "settings.modules", fourth[1], "Background M\xC3\xB3" "dulos", "Cor do fundo dos m\xC3\xB3" "dulos",
                 [this] { modal_ = Modal::modules; });
  navigationCard(c, ui, "settings.fader", fourth[2], "Fader", "Cor da al\xC3\xA7" "a dos faders de volume", [this] { modal_ = Modal::fader; });
  navigationCard(c, ui, "settings.view", fourth[3], "View", "Bot\xC3\xB5" "es que aparecem nos m\xC3\xB3" "dulos", [this] { modal_ = Modal::view; });

  auto backup = row(2, kControlHeight);
  DeckStyle grey;
  grey.palette = Palette::grey;
  // BronzeBackupControls: os dois botões e, embaixo, a mensagem (até 38 de altura).
  const bool backupEnabled = !model_.backupBusy() && !chooser_ && model_.persistenceAvailable() && !model_.downloadStatus();
  deckButton(c, ui, "settings.export", backup[0], "Exportar backup", grey, [this] {
    model_.backupMessage.clear();
    model_.exportBackup(appearancePrefs::backupState(settings_));
  }, {}, backupEnabled);
  deckButton(c, ui, "settings.import", backup[1], "Importar backup", grey, [this] {
    model_.backupMessage.clear();
    chooser_ = std::make_unique<juce::FileChooser>("Importar backup", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.zip;*.ZIP");
    chooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& chooser) {
      openPicked(chooser, [this](juce::Array<juce::File> files) {
        const auto file = files.getFirst();
        juce::MessageManager::callAsync([this, file] {
        chooser_.reset();
        if (file != juce::File()) {
          if (const auto explanation = model_.inspectBackup(file))
            host_.openAlert({"Importar backup?", *explanation,
                             {{"Cancelar", AlertButton::Role::cancel, {}},
                              {"Importar", AlertButton::Role::normal, [this, file] { model_.importBackup(file); }}}});
        }
        if (host_.redraw) host_.redraw();
        });
      });
    });
  }, {}, backupEnabled);
  if (!model_.backupMessage.empty()) {
    TextStyle message;
    message.size = 12;
    message.lines = 20;
    message.leadingLines = true;
    const float wrap = pushOutWidth(model_.backupMessage, 12, r.width(), 20);
    const float full = textHeight(model_.backupMessage, 12, wrap, 20);
    const float height = std::min(38.0f, full);
    c.save();
    c.clipRect(SkRect::MakeXYWH(r.left(), y - 4, r.width(), 38));
    text(c, model_.backupMessage, SkRect::MakeXYWH(r.centerX() - wrap / 2, y - 4, wrap, full), message);
    c.restore();
    y += height - 4;
  }
}

// MARK: Background, Background Módulos, Fader e View

std::uint32_t SettingsScreen::modalColor() const {
  if (modal_ == Modal::background) return model_.appearanceBackground();
  if (modal_ == Modal::modules) return model_.appearanceModules();
  return model_.appearanceFader();
}

void SettingsScreen::setModalColor(std::uint32_t color) {
  if (modal_ == Modal::background) model_.setAppearanceBackground(color);
  else if (modal_ == Modal::modules) model_.setAppearanceModules(color);
  else if (modal_ == Modal::fader) model_.setAppearanceFader(color);
  appearancePrefs::save(settings_, model_);
}

void SettingsScreen::modal(SkCanvas& c, Ui& ui, SkSize size) {
  // BronzeNativeModal: VStack(spacing: 6) { título | Voltar 90x36; ScrollView { conteúdo } } .padding(12)
  const SkRect full = SkRect::MakeWH(size.width(), size.height());
  fill(c, full, theme::surface());
  ui.block(full);
  const SkRect area = inset(full, 12);
  const float headerHeight = std::max(36.0f, lineHeight(20));
  const char* title = modal_ == Modal::background ? "Background"
                      : modal_ == Modal::modules  ? "Background M\xC3\xB3" "dulos"
                      : modal_ == Modal::fader    ? "Fader"
                                                  : "View";
  TextStyle style;
  style.size = 20;
  style.color = theme::bronzeLight();
  style.align = Align::leading;
  text(c, title, SkRect::MakeLTRB(area.left(), area.top(), area.right() - 100, area.top() + headerHeight), style);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "settings.modal.back", SkRect::MakeXYWH(area.right() - 90, area.top() + (headerHeight - 36) / 2, 90, 36), "Voltar", grey,
             [this] { modal_ = Modal::none; });
  const SkRect content = SkRect::MakeLTRB(area.left(), area.top() + headerHeight + 6, area.right(), area.bottom());
  if (modal_ == Modal::view) moduleView(c, ui, content);
  else colorChoices(c, ui, content);
}

void SettingsScreen::recConfig(SkCanvas& c, Ui& ui, SkSize size) {
  // VStack(spacing: 6) { 5 toggles de 56; nota 11 secundária .padding(.top, 4) } .disabled(gravando); Fechar cinza.
  const auto frame = editDialog(c, ui, size, "Config Rec", 520, true);
  const bool recording = model_.recording();
  float y = frame.content.top();
  for (const auto& source : AppModel::recordSourceList()) {
    const SkRect card = SkRect::MakeXYWH(frame.content.left(), y, frame.content.width(), 56);
    const int bit = source.bit;
    const bool on = (model_.recordSources() & bit) != 0;
    toggleCard(c, ui, "settings.rec." + std::to_string(bit), card, source.name, source.detail, on,
               [this, bit, on] { model_.setRecordSource(bit, !on); });
    if (recording) ui.block(card);
    y += 56 + 6;
  }
  TextStyle note;
  note.size = 11;
  note.color = theme::secondary();
  note.lines = 4;
  note.leadingLines = true;
  const std::string message = recording ? "Pare a grava\xC3\xA7\xC3\xA3o para mudar."
                                        : "Gera um WAV est\xC3\xA9reo (L/R) na playlist My Record. Deixe pelo menos uma fonte ligada.";
  // lineBreakStrategy .standard: a última linha não fica com uma palavra só.
  const float wrap = pushOutWidth(message, 11, frame.content.width(), 4);
  const float height = textHeight(message, 11, wrap, 4);
  text(c, message, SkRect::MakeXYWH(frame.content.centerX() - wrap / 2, y + 4, wrap, height), note);
  DeckStyle grey;
  grey.palette = Palette::grey;
  deckButton(c, ui, "settings.rec.close", frame.actions, "Fechar", grey, [this] { modal_ = Modal::none; });
}

void SettingsScreen::colorChoices(SkCanvas& c, Ui& ui, const SkRect& r) {
  // BronzeColorChoiceDialog: VStack(spacing: 14) { detalhe 13; grade 5 colunas; Outra cor | Padrão } .frame(maxWidth: 640)
  const float width = std::min(640.0f, r.width());
  const float left = r.centerX() - width / 2;
  float y = r.top();
  const char* detail = modal_ == Modal::background ? "Cor do fundo da interface, atr\xC3\xA1s dos m\xC3\xB3" "dulos."
                       : modal_ == Modal::modules  ? "Cor do fundo dos cart\xC3\xB5" "es dos m\xC3\xB3" "dulos."
                                                   : "Cor da al\xC3\xA7" "a dos faders de volume dos m\xC3\xB3" "dulos.";
  TextStyle small;
  small.size = 13;
  small.color = theme::secondary();
  small.align = Align::leading;
  text(c, detail, SkRect::MakeXYWH(left, y, width, lineHeight(13)), small);
  y += lineHeight(13) + 14;

  const auto& choices = modal_ == Modal::background ? kBackgroundChoices : modal_ == Modal::modules ? kModuleChoices : kFaderChoices;
  const std::uint32_t current = modalColor();
  const float cell = (width - 10 * 4) / 5;
  for (std::size_t i = 0; i < choices.size(); ++i) {
    const auto column = static_cast<float>(i % 5), line = static_cast<float>(i / 5);
    const SkRect swatch = SkRect::MakeXYWH(left + column * (cell + 10), y + line * (54 + 10), cell, 54);
    const SkRRect shape = rounded(swatch, 9);
    fill(c, shape, hex(choices[i]));
    const bool selected = current == choices[i];
    strokeBorder(c, shape, selected ? white() : white(0.22f), selected ? 3 : 1);
    const std::uint32_t choice = choices[i];
    ui.tap("settings.color." + std::to_string(i), swatch, [this, choice] { setModalColor(choice); });
  }
  y += 54 * 2 + 10 + 14;

  // HStack(spacing: 10) { ColorPicker("Outra cor") (o poço da cor fica no fim); Padrão 110x40 }
  const SkRect row = SkRect::MakeXYWH(left, y, width, 40);
  const SkRect reset = SkRect::MakeXYWH(row.right() - 110, row.top(), 110, 40);
  DeckStyle grey;
  grey.palette = Palette::grey;
  const std::uint32_t fallback = modal_ == Modal::background ? kDefaultBackground : modal_ == Modal::modules ? kDefaultModules : kDefaultFader;
  deckButton(c, ui, "settings.color.default", reset, "Padr\xC3\xA3o", grey, [this, fallback] { setModalColor(fallback); });
  TextStyle label;
  label.size = 14;
  label.color = theme::bronzeLight();
  label.align = Align::leading;
  text(c, "Outra cor", SkRect::MakeLTRB(row.left(), row.top(), reset.left() - 70, row.bottom()), label);
  // O poço do ColorPicker no Catalyst (medido): cápsula 48,7 x 25,3 com aro #222429 de ~3,1 e a cor
  // por dentro, contornada por 1 pt da própria cor somada a #242424 (mais clara).
  const SkRect well = SkRect::MakeXYWH(reset.left() - 9 - 48.7f, row.centerY() - 25.3f / 2 + 1, 48.7f, 25.3f);
  fill(c, capsule(well), hex(0x222429));
  const SkRRect swatch = capsule(inset(well, 3.1f));
  fill(c, swatch, hex(current));
  auto lift = [current](int shift) { return std::min<std::uint32_t>(0xFF, ((current >> shift) & 0xFF) + 0x24) << shift; };
  strokeBorder(c, swatch, hex(lift(16) | lift(8) | lift(0)), 1.0f);
  ui.tap("settings.color.custom", well, [this, well, current] {
    if (host_.pickColor) host_.pickColor(well, current, [this](std::uint32_t color) { setModalColor(color); });
  });
}

void SettingsScreen::moduleView(SkCanvas& c, Ui& ui, const SkRect& r) {
  // BronzeModuleViewDialog: VStack(spacing: 12) { detalhe 13; 4 linhas com Toggle }
  float y = r.top();
  TextStyle small;
  small.size = 13;
  small.color = theme::secondary();
  small.align = Align::leading;
  text(c, "Bot\xC3\xB5" "es que aparecem nos m\xC3\xB3" "dulos.", SkRect::MakeXYWH(r.left(), y, r.width(), lineHeight(13)), small);
  y += lineHeight(13) + 12;
  struct Option { const char* title; const char* detail; bool AppModel::ModuleView::*flag; };
  const Option options[] = {{"Key Range", "A-1 e C7 de todos os m\xC3\xB3" "dulos", &AppModel::ModuleView::keyRange},
                            {"Octave", "OCT + e OCT -", &AppModel::ModuleView::octave},
                            {"HLD", "Pedal de sustain", &AppModel::ModuleView::hold},
                            {"MOD", "Modulation (CC 1)", &AppModel::ModuleView::modulation}};
  const auto view = model_.moduleView();
  for (const auto& option : options) {
    // .padding(.horizontal, 14).frame(height: 58).background(RoundedRectangle(9).fill(white 0.06))
    const SkRect row = SkRect::MakeXYWH(r.left(), y, r.width(), 58);
    fill(c, rounded(row, 9), white(0.06f));
    const float blockHeight = lineHeight(15) + 3 + lineHeight(12);
    const float top = row.centerY() - blockHeight / 2;
    TextStyle name;
    name.size = 15;
    name.color = theme::bronzeLight();
    name.align = Align::leading;
    text(c, option.title, SkRect::MakeXYWH(row.left() + 14, top, row.width() - 120, lineHeight(15)), name);
    TextStyle detail;
    detail.size = 12;
    detail.color = theme::secondary();
    detail.align = Align::leading;
    text(c, option.detail, SkRect::MakeXYWH(row.left() + 14, top + lineHeight(15) + 3, row.width() - 120, lineHeight(12)), detail);
    // Toggle do Catalyst (medido): trilho 63,6 x 27,3 verde 23B26D (ligado) ou cinza; botão em cápsula 37 x 24,7.
    const bool on = view.*option.flag;
    const SkRect track = SkRect::MakeXYWH(row.right() - 11.7f - 63.6f, row.centerY() - 27.3f / 2, 63.6f, 27.3f);
    fill(c, capsule(track), on ? hex(0x23B26D) : white(0.245f));
    const SkRect knob = SkRect::MakeXYWH(on ? track.right() - 2 - 37 : track.left() + 2.3f, track.centerY() - 24.7f / 2, 37, 24.7f);
    shadow(c, capsule(knob), black(0.12f), 1, 0, 0.5f);
    fill(c, capsule(knob), white());
    auto flag = option.flag;
    ui.tap(std::string("settings.view.") + option.title, track, [this, flag] {
      auto changed = model_.moduleView();
      changed.*flag = !(changed.*flag);
      model_.setModuleView(changed);
      appearancePrefs::save(settings_, model_);
    });
    y += 58 + 12;
  }
}

void SettingsScreen::midiPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float column = (r.width() - 12) / 2;
  const float height = fieldHeight(false);
  for (int index = 0; index < 4; ++index) {
    const SkRect cell = SkRect::MakeXYWH(r.left() + static_cast<float>(index % 2) * (column + 12), r.top() + static_cast<float>(index / 2) * (height + 24),
                                         column, height);
    if (index == 3) {
      DeckStyle grey;
      grey.palette = Palette::grey;
      deckButton(c, ui, "settings.bluetooth", SkRect::MakeXYWH(cell.left(), cell.centerY() - kControlHeight / 2, cell.width(), kControlHeight),
                 "Buscar MIDI Bluetooth", grey, [this] {
                   if (juce::BluetoothMidiDevicePairingDialogue::isAvailable()) {
                     juce::BluetoothMidiDevicePairingDialogue::open(juce::ModalCallbackFunction::create([this](int) { refreshMidi(); }));
                   } else {
                     host_.openAlert({"MIDI Bluetooth",
                                      "Pareie o teclado nas configura\xC3\xA7\xC3\xB5" "es de Bluetooth do sistema; depois ele aparece na lista.",
                                      {{"OK", AlertButton::Role::normal, {}}}});
                   }
                 });
      continue;
    }
    const SkRect content = fieldFrame(c, cell, "Dispositivo MIDI " + std::to_string(index + 1));
    const auto& selected = midiSelection_[static_cast<std::size_t>(index)];
    std::vector<std::string> choices{"Nenhum"};
    int current = 0;
    for (int device = 0; device < midiInputs_.size(); ++device) {
      choices.push_back(midiInputs_[device].name.toStdString());
      if (!selected.empty() && midiInputs_[device].identifier.toStdString() == selected) current = device + 1;
    }
    const std::string title = selected.empty() ? "Nenhum" : current > 0 ? choices[static_cast<std::size_t>(current)] : "Dispositivo indispon\xC3\xADvel";
    stableMenu(c, ui, "settings.midi." + std::to_string(index), SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight), title,
               choices, current, [this, index](int choice) {
                 selectMidi(index, choice == 0 ? std::string() : midiInputs_[choice - 1].identifier.toStdString());
               });
  }
}

void SettingsScreen::audioPage(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float column = (r.width() - 12) / 2;
  const int buffer = devicePrefs::bufferFrames(settings_);
  const int rate = devicePrefs::sampleRate(settings_);
  const std::string currentName = engine_.currentAudioOutputName();
  const std::string currentType = engine_.devices().getCurrentAudioDeviceType().toStdString();
  auto caption = [&](const SkRect& content, const std::string& value) {
    TextStyle style;
    style.size = 10;
    style.align = Align::leading;
    style.color = theme::secondary();
    style.minScale = 0.7f;
    text(c, value, SkRect::MakeXYWH(content.left(), content.top() + kControlHeight + 4, content.width(), lineHeight(10)), style);
  };

  // Linha 1: a entrada (voz do Vocoder) e a saída; linha 2: o canal da entrada e o buffer.
  // No Windows: driver e saída; entrada e canal; buffer e Sample Rate.
  const float first = fieldHeight(true);
  const bool withDriver = drivers_.size() > 1;
  const auto cellAt = [&](int row, int side) {
    return SkRect::MakeXYWH(r.left() + static_cast<float>(side) * (column + 12), r.top() + static_cast<float>(row) * (first + 16), column, first);
  };
  if (withDriver) {
    const SkRect content = fieldFrame(c, cellAt(0, 0), "Driver de \xC3\xA1udio");
    std::vector<std::string> names;
    int selected = -1;
    for (std::size_t i = 0; i < drivers_.size(); ++i) {
      names.push_back(drivers_[i].name);
      if (drivers_[i].id == currentType) selected = static_cast<int>(i);
    }
    const bool panel = engine_.hasDriverPanel();
    const float panelWidth = panel ? 104.0f : 0.0f;
    stableMenu(c, ui, "settings.driver", SkRect::MakeXYWH(content.left(), content.top(), content.width() - (panel ? panelWidth + 8 : 0), kControlHeight),
               selected >= 0 ? names[static_cast<std::size_t>(selected)] : "Indispon\xC3\xADvel", names, selected, [this, buffer, rate, selected](int index) {
                 if (index < 0 || index >= static_cast<int>(drivers_.size()) || index == selected) return;
                 changeAudio(drivers_[static_cast<std::size_t>(index)].id + "\t", buffer, rate);
               });
    if (panel) {
      DeckStyle grey;
      grey.palette = Palette::grey;
      deckButton(c, ui, "settings.driverPanel", SkRect::MakeXYWH(content.right() - panelWidth, content.top(), panelWidth, kControlHeight), "Painel", grey,
                 [this] { engine_.openDriverPanel(); refreshAudio(); });
    }
    caption(content, currentType == "ASIO" ? "O Painel abre os ajustes da placa" : "ASIO: o menor atraso, com o driver da placa instalado");
  }
  const std::string input = devicePrefs::audioInput(settings_);
  const int channel = devicePrefs::audioInputChannel(settings_);
  int chosen = -1;
  std::vector<std::string> inputNames;
  for (std::size_t i = 0; i < inputs_.size(); ++i) {
    inputNames.push_back(inputs_[i].name);
    if (inputs_[i].id == input) chosen = static_cast<int>(i);
  }
  {
    const SkRect content = fieldFrame(c, withDriver ? cellAt(1, 0) : cellAt(0, 0), "Dispositivo de entrada");
    stableMenu(c, ui, "settings.input", SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight),
               chosen >= 0 ? inputNames[static_cast<std::size_t>(chosen)] : "Dispositivo indispon\xC3\xADvel", inputNames, chosen, [this, input](int index) {
                 if (index < 0 || index >= static_cast<int>(inputs_.size())) return;
                 const auto id = inputs_[static_cast<std::size_t>(index)].id;
                 if (id != input) changeInput(id, -1);
               });
    caption(content, "Voz do Vocoder");
  }
  {
    const SkRect content = fieldFrame(c, cellAt(0, 1), "Dispositivo de sa\xC3\xAD" "da");
    std::vector<std::string> names;
    int selected = -1;
    for (std::size_t i = 0; i < outputs_.size(); ++i) {
      names.push_back(outputs_[i].name);
      if (outputs_[i].id == currentType + "\t" + currentName) selected = static_cast<int>(i);
    }
    stableMenu(c, ui, "settings.output", SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight),
               currentName.empty() ? "Sa\xC3\xAD" "da do sistema" : currentName, names, selected, [this, buffer, rate](int index) {
                 if (index >= 0 && index < static_cast<int>(outputs_.size())) changeAudio(outputs_[static_cast<std::size_t>(index)].id, buffer, rate);
               });
    caption(content, "Em uso: " + (currentName.empty() ? std::string("sa\xC3\xAD" "da padr\xC3\xA3o do sistema") : currentName));
  }
  {
    const SkRect content = fieldFrame(c, withDriver ? cellAt(1, 1) : cellAt(1, 0), "Canal de entrada");
    std::vector<std::string> channels{"Todos"};
    const int count = chosen >= 0 ? inputs_[static_cast<std::size_t>(chosen)].channels : 1;
    for (int i = 0; i < count; ++i) channels.push_back("Entrada " + std::to_string(i + 1));
    stableMenu(c, ui, "settings.inputChannel", SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight),
               channel < 0 ? "Todos" : "Entrada " + std::to_string(channel + 1), channels, channel + 1,
               [this, input](int index) { changeInput(input, index - 1); });
  }
  {
    const SkRect content = fieldFrame(c, withDriver ? cellAt(2, 0) : cellAt(1, 1), "Buffer Size");
    static const int sizes[] = {64, 128, 256, 512};
    int selected = -1;
    for (int i = 0; i < 4; ++i) if (sizes[i] == buffer) selected = i;
    stableMenu(c, ui, "settings.buffer", SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight), std::to_string(buffer),
               {"64", "128", "256", "512"}, selected, [this, rate](int index) { changeAudio(devicePrefs::audioOutput(settings_), sizes[index], rate); });
    const int frames = engine_.bufferFrames();
    const double effectiveRate = engine_.sampleRate();
    char detail[96];
    if (frames > 0 && effectiveRate > 0) std::snprintf(detail, sizeof detail, "Em uso: %d amostras \xC2\xB7 %.2f ms", frames, frames / effectiveRate * 1000);
    else std::snprintf(detail, sizeof detail, "Buffer efetivo indispon\xC3\xADvel");
    caption(content, detail);
  }
  const float y = r.top() + static_cast<float>(withDriver ? 3 : 2) * (first + 16);

  // Saídas de cada parte e a taxa de amostragem: ForEach([4, 0, 1, 2, 3]) e Sample Rate.
  const float height = fieldHeight(false);
  const auto options = routes(engine_.outputChannels());
  const int order[] = {4, 0, 1, 2, 3, -1};
  for (int i = 0; i < 6; ++i) {
    const int columns = withDriver ? 3 : 2;
    const float cellWidth = (r.width() - 12 * static_cast<float>(columns - 1)) / static_cast<float>(columns);
    const SkRect cell = SkRect::MakeXYWH(r.left() + static_cast<float>(i % columns) * (cellWidth + 12), y + static_cast<float>(i / columns) * (height + 16),
                                         cellWidth, height);
    const int bus = order[i];
    if (bus < 0) {
      const SkRect content = fieldFrame(c, withDriver ? cellAt(2, 1) : cell, "Sample Rate");
      stableMenu(c, ui, "settings.rate", SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight),
                 rate == 44100 ? "44.100 Hz" : "48.000 Hz", {"44.100 Hz", "48.000 Hz"}, rate == 44100 ? 0 : 1,
                 [this, buffer](int index) { changeAudio(devicePrefs::audioOutput(settings_), buffer, index == 0 ? 44100 : 48000); });
      if (withDriver) {
        char inUse[48];
        std::snprintf(inUse, sizeof inUse, "Em uso: %.0f Hz", engine_.sampleRate());
        caption(content, inUse);
      }
      continue;
    }
    const SkRect content = fieldFrame(c, cell, std::string("Sa\xC3\xAD" "das - ") + kBusNames[bus]);
    std::vector<std::string> titles;
    int selected = -1;
    for (std::size_t option = 0; option < options.size(); ++option) {
      titles.push_back(routeTitle(options[option]));
      if (options[option].start == model_.routeStart(bus) && options[option].count == model_.routeCount(bus)) selected = static_cast<int>(option);
    }
    stableMenu(c, ui, "settings.route." + std::to_string(bus), SkRect::MakeXYWH(content.left(), content.top(), content.width(), kControlHeight),
               selected >= 0 ? titles[static_cast<std::size_t>(selected)] : "Indispon\xC3\xADvel", titles, selected, [this, bus, options](int index) {
                 model_.setMixerRoute(bus, options[static_cast<std::size_t>(index)].start, options[static_cast<std::size_t>(index)].count);
               });
  }
  if (!audioError_.empty()) {
    TextStyle style;
    style.size = 11;
    style.color = hex(0xff9500);
    text(c, audioError_, SkRect::MakeXYWH(r.left() - 200, r.bottom() - lineHeight(11), r.width() + 400, lineHeight(11)), style);
  }
}

// MARK: peças

SkRect SettingsScreen::fieldFrame(SkCanvas& c, const SkRect& r, const std::string& title) {
  fill(c, rounded(r, theme::buttonCornerRadius), field());
  const SkRect inner = pad(r, 4, 6, 4, 6);
  TextStyle style;
  style.size = 15;
  style.align = Align::leading;
  style.color = theme::bronzeLight();
  text(c, title, SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), lineHeight(15)), style);
  return SkRect::MakeLTRB(inner.left(), inner.top() + lineHeight(15) + 4, inner.right(), inner.bottom());
}

void SettingsScreen::navigationCard(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title,
                                    const std::string& detail, std::function<void()> action, bool enabled) {
  fill(c, rounded(r, theme::buttonCornerRadius), field());
  if (ui.pressed(id)) fill(c, rounded(r, theme::buttonCornerRadius), white(0.06f));
  // VStack(alignment: .leading, spacing: 5) { título 16; detalhe 10 (até 2 linhas) }
  const float detailWidth = r.width() - 20;
  const int detailLines = textWidth(detail, 10) > detailWidth ? 2 : 1;
  const float blockHeight = lineHeight(16) + 5 + lineHeight(10) * static_cast<float>(detailLines);
  const float top = r.centerY() - blockHeight / 2;
  TextStyle name;
  name.size = 16;
  name.align = Align::leading;
  name.color = enabled ? white() : theme::secondary();
  text(c, title, SkRect::MakeXYWH(r.left() + 10, top, detailWidth, lineHeight(16)), name);
  TextStyle small;
  small.size = 10;
  small.align = Align::leading;
  small.lines = 2;
  small.color = enabled ? white(0.88f) : theme::secondary();
  text(c, detail, SkRect::MakeXYWH(r.left() + 10, top + lineHeight(16) + 5, detailWidth, lineHeight(10) * static_cast<float>(detailLines)), small);
  if (enabled) ui.tap(id, r, std::move(action));
}

void SettingsScreen::toggleCard(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& name,
                                const std::string& detail, bool value, std::function<void()> toggle) {
  fill(c, rounded(r, theme::buttonCornerRadius), field());
  // HStack(spacing: 12) { VStack(alignment: .leading, spacing: 5) { nome 14; detalhe 10 }; cápsula 46 x 28 }
  const SkRect inner = SkRect::MakeLTRB(r.left() + 10, r.top(), r.right() - 10, r.bottom());
  const SkRect capsuleRect = SkRect::MakeXYWH(inner.right() - 46, inner.centerY() - 14, 46, 28);
  const float textWidthAvailable = capsuleRect.left() - 12 - inner.left();
  const int detailLines = textWidth(detail, 10) > textWidthAvailable ? 2 : 1;
  const float blockHeight = lineHeight(14) + 5 + lineHeight(10) * static_cast<float>(detailLines);
  const float top = inner.centerY() - blockHeight / 2;
  TextStyle title;
  title.size = 14;
  title.align = Align::leading;
  text(c, name, SkRect::MakeXYWH(inner.left(), top, textWidthAvailable, lineHeight(14)), title);
  TextStyle small;
  small.size = 10;
  small.align = Align::leading;
  small.lines = 2;
  small.color = white(0.88f);
  text(c, detail, SkRect::MakeXYWH(inner.left(), top + lineHeight(14) + 5, textWidthAvailable, lineHeight(10) * static_cast<float>(detailLines)),
       small);
  fill(c, capsule(capsuleRect), value ? theme::bronze() : hex(0x8e8e93, 0.4f));
  const SkPoint knob{capsuleRect.centerX() + (value ? 9.0f : -9.0f), capsuleRect.centerY()};
  fill(c, rounded(SkRect::MakeXYWH(knob.x() - 11, knob.y() - 11, 22, 22), 11), white());
  ui.tap(id, r, std::move(toggle));
}

void SettingsScreen::stableMenu(SkCanvas& c, Ui& ui, const std::string& id, const SkRect& r, const std::string& title,
                                std::vector<std::string> choices, int selected, std::function<void(int)> select, bool enabled) {
  bk::stableMenu(c, ui, id, r, title, std::move(choices), selected, std::move(select), host_.openMenu, enabled);
}

// MARK: ações

void SettingsScreen::changeAudio(const std::string& output, int buffer, int rate) {
  const auto result = engine_.configureAudio(output, buffer, rate);
  if (result == EngineHost::AudioChange::failed) {
    audioError_ = engine_.lastError();
  } else {
    audioError_.clear();
    devicePrefs::setAudio(settings_, engine_.currentAudioOutput(), buffer, rate);
    if (result == EngineHost::AudioChange::rebuilt) model_.engineRebuilt();
  }
  refreshAudio();
}

void SettingsScreen::changeInput(const std::string& input, int channel) {
  devicePrefs::setAudioInput(settings_, input, channel);
  engine_.setVoiceDevice(input, channel);
}

void SettingsScreen::selectMidi(int slot, const std::string& identifier) {
  midiSelection_[static_cast<std::size_t>(slot)] = identifier;
  devicePrefs::setMidiDevices(settings_, midiSelection_);
  engine_.setMidiDevices(midiSelection_);
}

}  // namespace bk
