#include "platform/PickedFiles.h"
#include "ui/PlayerView.h"

#include "platform/WindowStyle.h"

#include "include/core/SkBlurTypes.h"
#include "include/core/SkColorFilter.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPathBuilder.h"
#include "include/effects/SkColorMatrix.h"
#include "include/effects/SkGradient.h"
#include "include/core/SkSurface.h"

#include <juce_gui_extra/juce_gui_extra.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace bk {

namespace {

const char* const kMinus = "\xE2\x88\x92";      // −
const char* const kEllipsis = "\xE2\x80\xA6";   // …
const char* const kBusNames[5] = {"Playlist", "Pads", "Efects", "Click", "M\xC3\xB3" "dulos"};
constexpr std::array<std::uint32_t, 5> kBusColors{0xff3b5c, 0x35d36f, 0xa855f7, 0x24b8ff, 0xff8a1f};
constexpr std::array<std::uint32_t, 6> kBankTints{0x27b9ff, 0xbd63ff, 0x35d273, 0xe8ad70, 0xff5f9e, 0x19c9d8};
constexpr std::array<std::uint32_t, 16> kPresetHex{0xff453a, 0xff850a, 0xffd60a, 0xb9ed21, 0x30e66b, 0x18e0c1, 0x24d4ff, 0x4b8dff,
                                                    0x7478ff, 0xa866ff, 0xd14dff, 0xff45ce, 0xff4f8f, 0xff6347, 0xffb51b, 0x55e268};
constexpr std::array<int, 16> kPresetOrder{2, 7, 4, 12, 0, 9, 5, 14, 3, 11, 6, 15, 1, 10, 8, 13};
const char* const kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
constexpr int kFullFirst = 21, kFullLast = 108;   // BronzePerformanceKeyboardView.fullRange
constexpr float kControlHeight = 48;              // BronzeHeaderPanel.controlHeight

std::string noteName(int note) { return std::string(kNoteNames[((note % 12) + 12) % 12]) + std::to_string(note / 12 - 2); }

std::string signedAmount(int value) {
  if (value > 0) return "+" + std::to_string(value);
  if (value < 0) return std::string(kMinus) + std::to_string(-value);
  return "0";
}

std::string busValue(double level) {
  if (level <= 0) return std::string(kMinus) + "\xE2\x88\x9E dB";
  char buffer[32];
  std::snprintf(buffer, sizeof buffer, "%.1f dB", -90 + level * 90);
  return buffer;
}

float transportButtonWidth(float width) { return std::min(88.0f, std::max(48.0f, width * 0.054f)); }

/// BronzeHeaderPanel no Mac: o painel ocupa a área menos 6 de cada lado; o conteúdo tem 10 de
/// margem e fica no meio da altura.
SkRect headerContent(SkCanvas& c, const SkRect& area, float contentHeight) {
  const SkRect panel = SkRect::MakeLTRB(area.left() + 6, area.top(), area.right() - 6, area.bottom());
  headerPanel(c, panel, 16);
  return SkRect::MakeLTRB(panel.left() + 10, panel.centerY() - contentHeight / 2, panel.right() - 10, panel.centerY() + contentHeight / 2);
}

SkRect vcenter(float left, float width, float centerY, float height) {
  return SkRect::MakeXYWH(left, centerY - height / 2, width, height);
}

/// `.saturation(0)` e `.opacity(x)` juntos numa camada.
void beginLayer(SkCanvas& c, const SkRect& bounds, bool grayscale, float alpha) {
  SkPaint paint;
  paint.setAlphaf(alpha);
  if (grayscale) {
    SkColorMatrix matrix;
    matrix.setSaturation(0);
    paint.setColorFilter(SkColorFilters::Matrix(matrix));
  }
  // Sempre com limite: sem ele a camada ocupa toda a área que está sendo redesenhada.
  c.saveLayer(&bounds, &paint);
}

/// "Outra cor" do Config: o seletor de cor livre (no Mac é o painel de cores do sistema).
class ColorPanel : public juce::ColourSelector, private juce::ChangeListener {
public:
  ColorPanel(std::uint32_t current, std::function<void(std::uint32_t)> changed)
      : juce::ColourSelector(juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders |
                             juce::ColourSelector::showColourspace),
        changed_(std::move(changed)) {
    setColour(backgroundColourId, juce::Colour(0xFF131722));
    setCurrentColour(juce::Colour(0xFF000000 | current), juce::dontSendNotification);
    setSize(300, 380);
    addChangeListener(this);
  }
  ~ColorPanel() override { removeChangeListener(this); }

private:
  void changeListenerCallback(juce::ChangeBroadcaster*) override {
    if (changed_) changed_(getCurrentColour().getARGB() & 0xFFFFFF);
  }
  std::function<void(std::uint32_t)> changed_;
};

}  // namespace

PlayerView::PlayerView(AppModel& model, EngineHost& engine, juce::PropertiesFile& settings, sk_sp<SkImage> brand,
                       sk_sp<SkImage> libraryBackground)
    : model_(model),
      settings_(settings),
      brand_(std::move(brand)),
      settingsScreen_(model, engine, settings,
                      {[this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                       [this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                       [this](const std::string& what) { openTodo(what); },
                       [this] { showingSettings_ = false; redrawAll(); },
                       [this] { openUnlock(); },
                       [this] { redrawAll(); },
                       [this](const SkRect& r, std::uint32_t current, std::function<void(std::uint32_t)> changed) {
                         pickColor(r, current, std::move(changed));
                       }}),
      libraryScreen_(model, settings,
                     {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                      [this](const std::string& what) { openTodo(what); redrawAll(); },
                      [this] { showingLibrary_ = false; redrawAll(); },
                      [this] { openUnlock(); }}),
      unlockScreen_(model, *this, [this] { showingUnlock_ = false; redrawAll(); }, [this] { redrawAll(); }),
      playlistScreen_(model, *this,
                      {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                       [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                       [this] { showingPlaylist_ = false; redrawAll(); },
                       [this] { redrawAll(); }}),
      playlistSidebar_(model,
                       {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                        [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                        [this](const std::string& title, const std::string& value, std::function<void(const std::string&)> save) {
                          dialogs_.openName(title, value, std::move(save));
                          redrawAll();
                        },
                        [this](const std::string& what) { openTodo(what); },
                        [this] { redrawAll(); }}),
      vocoderLibrary_(model, settings,
                      {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                       [this](const std::string& what) { openTodo(what); redrawAll(); },
                       [this] { redrawAll(); },
                       [this] { openUnlock(); }}),
      moduleEditor_(model, {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                            [this](const std::string& what) { openTodo(what); redrawAll(); },
                            [this](std::shared_ptr<KnobFocus> focus) { openKnob(std::move(focus)); },
                            [this] { showingModuleEditor_ = false; focus_.reset(); model_.setSpectrumModule(std::nullopt); model_.setVocoderScreen(std::nullopt); redrawAll(); },
                            [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                            [this](PromptRequest request) { prompt_.open(std::move(request)); redrawAll(); },
                            [this](int slot) { return midiSlotName(slot); },
                            [&engine] { return engine.outputChannels(); }, &vocoderLibrary_}),
      drummerScreen_(model, *this,
                     {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                      [this](std::shared_ptr<KnobFocus> focus) { openKnob(std::move(focus)); },
                      [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                      [this] { showingDrummer_ = false; focus_.reset(); redrawAll(); },
                      [this] { redrawAll(); }}),
      cameraScreen_(model, settings,
                    {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                     [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                     [this] { showingCamera_ = false; redrawAll(); },
                     [this] { redrawAll(); },
                     [this](SkCanvas& c, Ui& ui, const SkRect& r, int first, int last) { keyboard(c, ui, r, first, last); },
                     [this] {
                       releaseFingerNotes();
                     }}),
      prompt_(*this, [this] { redrawAll(); }),
      synthScreen_(model, *this, [this] { redrawAll(); },
                   {[this] {
                      releaseFingerNotes();
                      showingSynth_ = false;
                      focus_.reset();
                      redrawAll();
                    },
                    [this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                    [this](std::shared_ptr<KnobFocus> focus) { openKnob(std::move(focus)); },
                    [this](SkCanvas& c, Ui& ui, const SkRect& r, int first, int last) { keyboard(c, ui, r, first, last, true); }}),
      organScreen_(model, {[this] {
                             showingOrgan_ = false;
                             focus_.reset();
                             redrawAll();
                           },
                           [this](std::shared_ptr<KnobFocus> focus) { openKnob(std::move(focus)); },
                           [this](MenuOverlay menu) { menu_ = std::move(menu); redrawAll(); },
                           [this](int slot) { return midiSlotName(slot); }}),
      padsScreen_(model, *this,
                  {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                   [this](const std::string& what) { openTodo(what); redrawAll(); },
                   [this](int bank) { renameFXBank(bank); },
                   [this] { redrawAll(); },
                   [this](const std::string& target) { dialogs_.openLearn(target); },
                   [this](std::shared_ptr<KnobFocus> focus) { openKnob(std::move(focus)); }}),
      dialogs_(model, *this,
               {[this](AlertOverlay alert) { alert_ = std::move(alert); redrawAll(); },
                [this](const std::string& what) { openTodo(what); redrawAll(); },
                [this] { redrawAll(); }}) {
  libraryScreen_.setBackground(std::move(libraryBackground));
  appearancePrefs::load(settings_, model_);
  // Segurar um knob com alvo (módulos, Organ, Synth) abre o MIDI Learn dele.
  setLearnHandler([this](const std::string& target) {
    dialogs_.openLearn(target);
    redrawAll();
  });
  showingKeyboard_ = settings_.getBoolValue("bronze.showKeyboard", false);
  showChords_ = settings_.getBoolValue("bronze.chordDisplay", false);
}

PlayerView::~PlayerView() {
  setLearnHandler({});
  releaseFingerNotes();
  organScreen_.releaseNotes();
}

std::string PlayerView::midiSlotName(int slot) const {
  const auto available = juce::MidiInput::getAvailableDevices();
  const auto selected = devicePrefs::midiDevices(settings_, available);
  if (slot < 0 || slot > 2 || selected[static_cast<std::size_t>(slot)].empty()) return "Nenhum";
  for (const auto& info : available)
    if (info.identifier.toStdString() == selected[static_cast<std::size_t>(slot)]) return info.name.toStdString();
  return "N\xC3\xA3o conectado";
}

void PlayerView::setKeyboardShown(bool shown) {
  if (!shown) releaseFingerNotes();
  showingKeyboard_ = shown;
  settings_.setValue("bronze.showKeyboard", shown);
}

void PlayerView::requestMetronome() {
  if (!model_.metronomeBlocked()) { model_.toggleMetronome(); return; }
  AlertOverlay alert;
  alert.title = "Metr\xC3\xB4nomo";
  alert.message = model_.loopPlaylistSelected() ? "Saia da playlist de loops para usar o metr\xC3\xB4nomo." : "Pare o loop para usar o metr\xC3\xB4nomo.";
  alert.buttons.push_back({"OK", AlertButton::Role::cancel, {}});
  alert_ = alert;
}

void PlayerView::togglePadsPage() {
  // Com os Pads + FX na lateral, o botão FX fecha a lateral e abre a página cheia.
  if (sidebar_ == Sidebar::pads) setSidebar(Sidebar::none);
  showingPads_ = !showingPads_;
  if (!showingPads_) padsScreen_.hidden();
}

void PlayerView::setSidebar(Sidebar sidebar) {
  if (sidebar == Sidebar::playlist && sidebar_ != Sidebar::playlist) playlistSidebar_.open();
  if (sidebar_ == Sidebar::pads && sidebar != Sidebar::pads) padsScreen_.sidebarHidden();
  sidebar_ = sidebar;
  // A janela fica do tamanho que está: a lateral divide o espaço que existe. (O Mac da loja alarga para
  // 1464, mas aqui há telas de 1366 e 1280, e a janela passaria da borda.)
  redrawAll();
}

void PlayerView::togglePadsSidebar() {
  // Segurar o Keyboard (Mac/iPad): Pads + FX ao lado, no lugar da playlist lateral; a página cheia fecha.
  if (sidebar_ == Sidebar::pads) { setSidebar(Sidebar::none); return; }
  if (showingPads_) togglePadsPage();
  setSidebar(Sidebar::pads);
}

void PlayerView::setChordsShown(bool shown) {
  showChords_ = shown;
  settings_.setValue("bronze.chordDisplay", shown);
}

void PlayerView::pickColor(const SkRect& r, std::uint32_t current, std::function<void(std::uint32_t)> changed) {
  // Os nomes das barras do seletor em português (o painel de cores do Mac segue o idioma do sistema).
  if (juce::LocalisedStrings::getCurrentMappings() == nullptr)
    juce::LocalisedStrings::setCurrentMappings(
        new juce::LocalisedStrings("\"red\" = \"vermelho\"\n\"green\" = \"verde\"\n\"blue\" = \"azul\"\n", false));
  auto panel = std::make_unique<ColorPanel>(current, [this, changed = std::move(changed)](std::uint32_t color) {
    changed(color);
    redrawAll();
  });
  juce::CallOutBox::launchAsynchronously(std::move(panel), localAreaToGlobal(juce::Rectangle<float>(r.left() * kUiScale, r.top() * kUiScale, r.width() * kUiScale, r.height() * kUiScale).toNearestInt()), nullptr);
}

void PlayerView::openUnlock() {
  // fullScreenCover por cima da biblioteca ou do Settings.
  unlockScreen_.open();
  showingUnlock_ = true;
  redrawAll();
}

void PlayerView::openKnob(std::shared_ptr<KnobFocus> focus) {
  focus->lastTouch = juce::Time::getMillisecondCounterHiRes() / 1000.0;
  focus_ = std::move(focus);
  redrawAll();
}

void PlayerView::overlays(SkCanvas& c, Ui& ui, SkSize size) {
  // Modal do knob, depois menus e avisos por cima de tudo.
  if (focus_) {
    auto focus = focus_;
    if (!drawKnobFocus(c, ui, size, focus, [this] { focus_.reset(); redrawAll(); }, [this] { redrawAll(); })) {
      // Fechou sozinho (2 s parado) num quadro parcial: a tela inteira é refeita em seguida.
      focus_.reset();
      juce::MessageManager::callAsync([safe = juce::Component::SafePointer<PlayerView>(this)] { if (safe) safe->redrawAll(); });
    }
  }
  if (menu_) drawMenu(c, ui, size, *menu_, [this] { menu_.reset(); redrawAll(); });
  if (alert_) drawAlert(c, ui, size, *alert_, brand_, [this] { closeAlert(); }, &alertField_);
}

void PlayerView::renameFXBank(int bank) {
  // .alert("Nome do banco") { TextField("Nome"); Cancelar; OK } do editor de efeitos.
  AlertOverlay alert;
  alert.title = "Nome do banco";
  alert.field = model_.fxBankName(bank);
  alert.placeholder = "Nome";
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
  AlertButton ok{"OK", AlertButton::Role::normal, {}};
  ok.withText = [this, bank](const std::string& name) { model_.renameFXBank(bank, name); };
  alert.buttons.push_back(ok);
  alert_ = alert;
  alertField_.show(*alert.field, alert.placeholder);
  alertField_.onReturn = [this, bank] {
    const std::string name = alertField_.text();
    closeAlert();
    model_.renameFXBank(bank, name);
  };
  alertField_.onEscape = [this] { closeAlert(); };
  redrawAll();
}

void PlayerView::closeAlert() {
  alert_.reset();
  alertField_.hide();
  redrawAll();
}

void PlayerView::presentReadyExport() {
  if (exportChooser_) return;
  auto ready = model_.takeReadyExport();
  if (!ready) return;
  const auto file = ready->file;
  const auto kind = ready->kind;
  using Kind = bk::AppModel::ReadyExport::Kind;
  const auto extension = file.getFileExtension().substring(1).toLowerCase();
  const auto start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(file.getFileName());
  // O painel Salvar do Mac (fileExporter) não tem título.
  exportChooser_ = std::make_unique<juce::FileChooser>(juce::String(), start, "*." + extension);
  exportChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                                  juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, file, kind, extension](const juce::FileChooser& chooser) {
                                savePicked(chooser, file, extension, [this, file, kind](Saved saved, juce::String where) {
                                  exportChooser_.reset();
                                  if (saved == Saved::failed) {
                                    const std::string message = "N\xC3\xA3o foi poss\xC3\xADvel salvar o arquivo em " + where.toStdString() + ".";
                                    if (kind == Kind::backup) model_.backupMessage = message;
                                    else if (kind == Kind::transfer) model_.presetTransferMessage = message;
                                    else model_.controlError = "N\xC3\xA3o foi poss\xC3\xADvel exportar a grava\xC3\xA7\xC3\xA3o.";
                                  }
                                  model_.finishExport(file);
                                  redrawAll();
                                });
                              });
}

void PlayerView::openTodo(const std::string& what) {
  AlertOverlay alert;
  alert.title = what;
  alert.message = "Esta parte ainda est\xC3\xA1 sendo passada para a vers\xC3\xA3o nativa.";
  alert.buttons.push_back({"OK", AlertButton::Role::cancel, {}});
  alert_ = alert;
}

bool PlayerView::keyDown(const juce::KeyPress& key) {
  if (key == juce::KeyPress::escapeKey) {
    if (menu_) { menu_.reset(); return true; }
    if (prompt_.isOpen()) { prompt_.close(); return true; }
    if (alert_) { closeAlert(); return true; }
    if (focus_) { focus_.reset(); return true; }
    if (dialogs_.escape()) { redrawAll(); return true; }
    if (showingSynth_ && synthScreen_.escape()) return true;
    if (showingDrummer_ && drummerScreen_.escape()) { redrawAll(); return true; }
    if (showingOrgan_ && organScreen_.escape()) { redrawAll(); return true; }
    if ((showingPads_ || sidebar_ == Sidebar::pads) && padsScreen_.escape()) { redrawAll(); return true; }
    if (showingPlaylist_) { playlistScreen_.back(); redrawAll(); return true; }
  }
  return false;
}

void PlayerView::goBack() {
  if (keyDown(juce::KeyPress(juce::KeyPress::escapeKey))) { redrawAll(); return; }
  const bool player = !(showingSynth_ || showingDrummer_ || showingOrgan_ || showingPlaylist_ || showingSettings_ || showingLibrary_ ||
                        showingModuleEditor_ || showingUnlock_ || showingCamera_ || dialogs_.coverOpen() || dialogs_.sheetOpen());
  if (player && showingPads_) showingPads_ = false;  // Pads + FX: volta para os módulos
  else tapBackButton();
  redrawAll();
}

// MARK: tela

void PlayerView::updateTitleBar(unsigned int rgb) {
  if (rgb == titleBarColor_) return;
  titleBarColor_ = rgb;
  // Fora do desenho: trocar a cor da janela no meio da pintura atrapalharia o quadro.
  juce::MessageManager::callAsync([safe = juce::Component::SafePointer<PlayerView>(this), rgb] {
    if (safe != nullptr && safe->getTopLevelComponent() != nullptr) setTitleBarColor(*safe->getTopLevelComponent(), rgb);
  });
}

PlayerView::TitleBackdrop PlayerView::titleBackdrop() const {
  // Na mesma ordem do render: a tela que está por cima decide.
  const unsigned int surface = 0x0A0C11;  // BronzeScreenBackground (BronzeTheme.surface)
  const TitleBackdrop cover{0x040406, TitlePicture::none};  // BronzeEditDialog: o fundo da janela escurecido (medido)
  if (showingCamera_ && cameraScreen_.isOpen()) return {0x000000, TitlePicture::none};
  if (showingUnlock_) return {0x000000, TitlePicture::none};  // BronzeNativeModal(solidBlack: true)
  if (prompt_.isOpen() || dialogs_.coverOpen()) return cover;
  if (showingLibrary_) {
    if (libraryScreen_.packOpen()) return {surface, TitlePicture::none};
    return {surface, TitlePicture::library, libraryScreen_.previewOpen() ? 0.75f : 0.0f};
  }
  if (showingPlaylist_) return {0x10131c, TitlePicture::playlist};
  if (showingSettings_) return settingsScreen_.coverOpen() ? cover : TitleBackdrop{surface, TitlePicture::none};
  if (showingSynth_) return synthScreen_.coverOpen() ? cover : TitleBackdrop{surface, TitlePicture::none};
  if (showingOrgan_) return organScreen_.coverOpen() ? cover : TitleBackdrop{surface, TitlePicture::none};
  if (showingDrummer_) return {surface, TitlePicture::none, 1 - std::pow(0.4f, static_cast<float>(drummerScreen_.floatingCount()))};
  if (showingModuleEditor_) return moduleEditor_.coverOpen() ? cover : TitleBackdrop{surface, TitlePicture::none, moduleEditor_.previewOpen() ? 0.75f : 0.0f};
  if ((showingPads_ || sidebar_ == Sidebar::pads) && padsScreen_.modalOpen())
    return padsScreen_.editorOpen() ? cover : TitleBackdrop{surface, TitlePicture::none};
  // BronzeAppearanceBackground do player, com as folhas (banco, andamento, nome) por cima.
  return {model_.appearanceBackground(), TitlePicture::none, 0, dialogs_.sheetOpen()};
}

void PlayerView::updateTitleBarPicture(const TitleBackdrop& backdrop, bool dimmed, const Ui& ui, SkSize size) {
#if JUCE_MAC
  // O fundo escuro do alerta cobre a janela toda no Mac, a barra de título também.
  const TitlePicture picture = backdrop.picture;
  const unsigned int color = backdrop.color;
  const bool show = picture != TitlePicture::none || dimmed || backdrop.dim > 0 || backdrop.sheet;
  const bool playlist = picture == TitlePicture::playlist;
  float scale = 2;
  if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect(getScreenBounds())) scale = static_cast<float>(display->scale);
  const int width = juce::roundToInt(static_cast<float>(getWidth()) * scale);
  const int height = juce::roundToInt(ui.windowTop * kUiScale * scale);
  const bool visible = show && width > 0 && height > 0;
  const std::string key = visible ? std::to_string(width) + "x" + std::to_string(height) + "/" + std::to_string(static_cast<int>(picture)) +
                                        "/" + std::to_string(color) + "/" + std::to_string(juce::roundToInt(backdrop.dim * 1000)) + (backdrop.sheet ? "s" : "") + (dimmed ? "d" : "") : "";
  if (key == titleBarPicture_) return;
  titleBarPicture_ = key;
  std::vector<unsigned char> pixels;
  if (visible) {
    SkBitmap bitmap;
    bitmap.allocPixels(SkImageInfo::Make(width, height, kBGRA_8888_SkColorType, kPremul_SkAlphaType));
    SkCanvas canvas(bitmap);
    canvas.clear(SkColorSetRGB((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF));
    canvas.scale(scale * kUiScale, scale * kUiScale);
    canvas.translate(0, ui.windowTop);
    if (playlist) PlaylistScreen::paintTitleBar(canvas, size, ui.windowTop);
    else if (picture == TitlePicture::library) libraryScreen_.paintTitleBar(canvas, size, ui.windowTop);
    if (backdrop.dim > 0) fill(canvas, SkRect::MakeLTRB(0, -ui.windowTop, size.width(), 0), black(backdrop.dim));
    if (backdrop.sheet) fill(canvas, SkRect::MakeLTRB(0, -ui.windowTop, size.width(), 0), Color{0.078f, 0.078f, 0.086f, 0.62f});
    if (dimmed) fill(canvas, SkRect::MakeLTRB(0, -ui.windowTop, size.width(), 0), hex(0x151515, 0.6f));
    pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int row = 0; row < height; ++row)
      std::memcpy(pixels.data() + static_cast<std::size_t>(row) * width * 4, bitmap.getAddr32(0, row), static_cast<std::size_t>(width) * 4);
  }
  juce::MessageManager::callAsync([safe = juce::Component::SafePointer<PlayerView>(this), pixels = std::move(pixels), width, height] {
    if (safe != nullptr && safe->getTopLevelComponent() != nullptr) setTitleBarPicture(*safe->getTopLevelComponent(), pixels, width, height);
  });
#else
  juce::ignoreUnused(backdrop, dimmed, ui, size);
#endif
}

#if JUCE_ANDROID
float PlayerView::zoom() const {
  // CAM: os botões do tamanho de um app de câmera, em pé e deitado.
  if (showingCamera_ && cameraScreen_.isOpen()) return std::min(1.0f, static_cast<float>(getWidth()) / 470.0f) / kBaseScale;
  if (showingUnlock_ || prompt_.isOpen() || dialogs_.coverOpen()) return 1.0f;
  // Até `most` vezes maior, sem passar da altura de que a tela precisa.
  auto fitting = [height = static_cast<float>(getHeight()) / kBaseScale](float most, float needed) {
    return std::clamp(height / needed, 1.0f, most);
  };
  if (showingLibrary_) return fitting(1.35f, 540);
  if (showingPlaylist_) return 1.0f;
  if (showingSettings_) return fitting(1.36f, settingsScreen_.neededHeight());
  if (showingSynth_ || showingOrgan_ || showingDrummer_) return 1.0f;
  if (showingModuleEditor_) return fitting(1.1f, 680);
  return 1.0f;
}
#endif

void PlayerView::render(SkCanvas& c, Ui& ui, SkSize size) {
  // No Mac o fundo da tela passa por baixo da barra de título: a barra fica na cor dele (ou com o desenho).
  const TitleBackdrop backdrop = titleBackdrop();
  updateTitleBar(backdrop.color);
  updateTitleBarPicture(backdrop, alert_.has_value() && !alert_->field, ui, size);
  TextField::cover(alert_.has_value() || menu_.has_value() || focus_ != nullptr || dialogs_.learnOpen(), &alertField_);
  if (showingCamera_ && cameraScreen_.isOpen()) {
    // CAM em tela cheia por cima do player (BronzeCameraPresenter); menus e avisos por cima dele.
    cameraScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingUnlock_) {
    unlockScreen_.render(c, ui, size);
    return;
  }
  if (prompt_.isOpen()) {
    // Diálogo de texto em fullScreenCover: nada de baixo aparece.
    prompt_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (dialogs_.coverOpen()) {
    // Editor do preset, MIDI Learn, SOLO e Metrônomo (fullScreenCover no Mac).
    dialogs_.renderCover(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingLibrary_) {
    // Biblioteca em tela cheia, como no Mac; avisos por cima.
    libraryScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingPlaylist_) {
    // Playlist em tela cheia (fullScreenCover no Mac); menus e avisos por cima.
    playlistScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingSettings_) {
    // Settings em tela cheia (fullScreenCover no Mac); menus e avisos por cima dele.
    settingsScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingSynth_) {
    // Bronze Synth em tela cheia (BronzeNativeModal do Mac); o modal do knob e os avisos por cima.
    synthScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingOrgan_) {
    // Organ · Bronze B3 em tela cheia (BronzeNativeModal do Mac); o modal do knob e os menus por cima.
    organScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingDrummer_) {
    // Bronze Drummer em tela cheia (fullScreenCover do Mac); menus, knobs e avisos por cima.
    drummerScreen_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if (showingModuleEditor_) {
    // Settings do módulo em tela cheia (moduleEditor do Mac).
    moduleEditor_.render(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  if ((showingPads_ || sidebar_ == Sidebar::pads) && padsScreen_.modalOpen()) {
    // Filter · Pads e o editor do efeito (fullScreenCover no Mac).
    padsScreen_.renderModal(c, ui, size);
    overlays(c, ui, size);
    return;
  }
  // No Mac a Playlist e o player usam o mesmo controlError: fora da tela da Playlist (MIDI, música que
  // acabou, a música escolhida ao abrir) o erro dela aparece como os outros do player.
  if (model_.controlError.empty() && !model_.playlistError.empty()) {
    model_.controlError = model_.playlistError;
    model_.playlistError.clear();
  }
  if (!model_.controlError.empty() && !alert_) {
    // Erro de uma ação do player (pads, efeitos): o alerta "Controle do módulo" do Mac.
    AlertOverlay alert;
    alert.title = "Controle do m\xC3\xB3" "dulo";
    alert.message = model_.controlError;
    alert.buttons.push_back({"OK", AlertButton::Role::normal, {}});
    alert_ = alert;
    model_.controlError.clear();
  }
  const float width = size.width(), height = size.height();
  fill(c, SkRect::MakeWH(width, height), hex(model_.appearanceBackground()));
  // VStack(spacing: 2) { transporte; conteúdo } com .padding(.bottom, 1); no Mac a altura nunca é "compacta".
  const float transportHeight = std::min(68.0f, std::max(56.0f, height * 0.08f));
  // HStack(spacing: 2) { lateral (30%); VStack com o resto (70% - 2) }
  float left = 0, panelWidth = width;
  if (sidebar_ != Sidebar::none) {
    const float sidebarWidth = width * 0.30f;
    const SkRect side = SkRect::MakeLTRB(0, 0, sidebarWidth, height - 1);
    if (sidebar_ == Sidebar::playlist) playlistSidebar_.render(c, ui, side);
    else padsScreen_.renderSidebar(c, ui, side);
    left = sidebarWidth + 2;
    panelWidth = std::max(0.0f, width * 0.70f - 2);
  }
  transport(c, ui, SkRect::MakeLTRB(left + 1, 3, width - 1, transportHeight), panelWidth);
  const SkRect content = SkRect::MakeLTRB(left + 1, transportHeight + 2, width - 1, height - 1);
#if JUCE_ANDROID
  const float headerHeight = 86;
#else
  const float headerHeight = std::min(84.0f, std::max(68.0f, height * 0.095f));
#endif
  mixerHeader(c, ui, SkRect::MakeLTRB(content.left(), content.top(), content.right(), content.top() + headerHeight), panelWidth);
  const SkRect below = SkRect::MakeLTRB(content.left(), content.top() + headerHeight + 2, content.right(), content.bottom());
  if (showingPads_) {
    padsScreen_.render(c, ui, below);
  } else {
    const float panelHeight = std::min(210.0f, std::max(96.0f, height * 0.23f));
    const SkRect presets = SkRect::MakeLTRB(below.left(), below.bottom() - panelHeight, below.right(), below.bottom());
    const SkRect modules = SkRect::MakeLTRB(below.left(), below.top(), below.right(), presets.top() - 2);
    // HStack(spacing: 2) com os módulos e uma linha bronze de 1 pt entre eles.
    const float slot = (modules.width() - 9 * 1 - 18 * 2) / 10;
    for (int position = 0; position < layout::moduleCount; ++position) {
      const float left = modules.left() + static_cast<float>(position) * (slot + 5);
      moduleColumn(c, ui, layout::moduleIDs[static_cast<std::size_t>(position)], SkRect::MakeXYWH(left, modules.top(), slot, modules.height()));
      if (position + 1 < layout::moduleCount) {
        const float lineHeight = modules.height() * 0.64f;
        fill(c, SkRect::MakeXYWH(left + slot + 2, modules.centerY() - lineHeight / 2, 1, lineHeight), theme::bronze());
      }
    }
    if (model_.isApplyingSnapshot()) ui.block(modules);
    presetPanel(c, ui, presets);
  }
  // Banco e BPM: sheet do Mac por cima do player escurecido.
  if (dialogs_.sheetOpen()) dialogs_.renderSheet(c, ui, size);
  overlays(c, ui, size);
}

// MARK: transporte

void PlayerView::transport(SkCanvas& c, Ui& ui, const SkRect& area, float width) {
  const SkRect row = headerContent(c, area, kControlHeight);
  const float buttonWidth = transportButtonWidth(width);
  const float brandWidth = std::min(172.0f, std::max(144.0f, width * 0.135f));
#if JUCE_ANDROID
  const float usageWidth = 37;  // celular: só a RAM
#else
  const float usageWidth = 37 * 2 + 6;
#endif
  const float pitchWidth = buttonWidth * 5 + 5 * 4;
  // HStack(spacing: 8) { marca; transporte; OCT/TRS + PANIC; CPU/RAM }
  const SkRect brand = SkRect::MakeXYWH(row.left(), row.top(), brandWidth, row.height());
  const SkRect usage = SkRect::MakeLTRB(row.right() - usageWidth, row.top(), row.right(), row.bottom());
  // Com a lateral aberta, OCT/TRS e PANIC somem e o transporte vai até o CPU/RAM.
  const bool compress = compressed();
  const SkRect pitch = compress ? SkRect::MakeLTRB(usage.left(), row.top(), usage.left(), row.bottom())
                                : SkRect::MakeLTRB(usage.left() - 8 - pitchWidth, row.top(), usage.left() - 8, row.bottom());
  const SkRect media = SkRect::MakeLTRB(brand.right() + 8, row.top(), pitch.left() - 8, row.bottom());

  // Marca: logo + "Bronze Keys"; segurar troca pela tela dos acordes do MIDI 1.
  const SkRect inner = inset(brand, 5);
  if (showChords_) {
    TextStyle style;
    style.size = 24;
    style.minScale = 0.5f;
    style.color = theme::bronzeLight();
    const std::string chord = model_.chordDisplay();
    text(c, chord.empty() ? "\xE2\x80\x93" : chord, inner, style);
  } else {
    // Só encolhe quando a marca não cabe (lateral aberta numa janela pequena).
    const float brandSize = std::min(17.0f, 17.0f * (inner.width() - 44) / textWidth("Bronze Keys", 17));
    const float textW = textWidth("Bronze Keys", brandSize);
    const float total = 40 + 4 + textW;
    const float left = inner.centerX() - total / 2;
    const float logoSide = std::min(40.0f, inner.height());
    image(c, brand_, SkRect::MakeXYWH(left + (40 - logoSide) / 2, inner.centerY() - logoSide / 2, logoSide, logoSide));
    textRuns(c, {{"Bronze", theme::bronzeLight()}, {" Keys", white()}}, SkRect::MakeLTRB(left + 44, inner.top(), left + 44 + textW + 2, inner.bottom()), brandSize,
             Align::leading);
  }
  if (showChords_) ui.markLive(brand);
  ui.tap("logo", brand, [this] { setSidebar(sidebar_ == Sidebar::playlist ? Sidebar::none : Sidebar::playlist); },
         [this] { setChordsShown(!showChords_); });

  transportMedia(c, ui, media);

  // OCT − / OCT + / TRS − / TRS + e PANIC.
  for (int index = 0; index < 4 && !compress; ++index) {
    const bool octave = index < 2;
    const int direction = index % 2 == 0 ? -1 : 1;
    const int value = octave ? model_.globalOctave() : model_.globalTranspose();
    const bool active = value * direction > 0;
    std::string label = std::string(octave ? "OCT " : "TRS ") + (direction < 0 ? kMinus : "+");
    if (active) label += std::to_string(std::abs(value));
    GlassStyle style;
    style.tint = hex(0x3ee07a);
    style.active = active;
    style.size = 17;
    style.radius = 12;
    glassButton(c, ui, "pitch." + std::to_string(index), SkRect::MakeXYWH(pitch.left() + static_cast<float>(index) * (buttonWidth + 5), row.top(), buttonWidth, row.height()),
                label, style, [this, octave, direction] { model_.shiftGlobalPitch(octave ? direction : 0, octave ? 0 : direction); });
  }
  GlassStyle panic;
  panic.tint = hex(0xff4d5e);
  panic.size = 17;
  panic.radius = 12;
  panic.idleTint = true;
  if (!compress)
    glassButton(c, ui, "panic", SkRect::MakeXYWH(pitch.left() + 4 * (buttonWidth + 5), row.top(), buttonWidth, row.height()), "PANIC", panic,
                [this] { model_.panic(); });

  ui.markLive(usage);
#if !JUCE_ANDROID
  transportUsage(c, SkRect::MakeXYWH(usage.left(), usage.top(), 37, usage.height()), "CPU", model_.cpuPercent());
#endif
  transportUsage(c, SkRect::MakeXYWH(usage.right() - 37, usage.top(), 37, usage.height()), "RAM", model_.memoryPercent());
}

void PlayerView::transportMedia(SkCanvas& c, Ui& ui, const SkRect& r) {
  if (const auto status = model_.downloadStatus()) {
    // Baixando timbres: o transporte vira o painel verde com o nome, "n/total", a porcentagem e a barra.
    const SkRRect shape = rounded(r, 13);
    fill(c, shape, hex(0x153323));
    const SkRect content = SkRect::MakeLTRB(r.left() + 7, r.top(), r.right() - 7, r.bottom());
    const float rowHeight = lineHeight(10), barHeight = 4;
    const float top = content.centerY() - (rowHeight + 4 + barHeight) / 2;
    // HStack(spacing: 4) { arrow.down.circle; nome; n/total; porcentagem }
    const auto fraction = status->fraction();
    const std::string count = std::to_string(std::min(status->total, status->completed + 1)) + "/" + std::to_string(status->total);
    const std::string percent = status->installing ? "Salvandoâ¦" : fraction ? std::to_string(static_cast<int>(*fraction * 100)) + "%" : "â¦";
    const float iconWidth = 10 * 1.2f;
    drawIcon(c, Icon::downloadCircle, {content.left() + iconWidth / 2, top + rowHeight / 2}, 10, white());
    TextStyle style;
    style.size = 10;
    style.color = white();
    style.align = Align::trailing;
    const float percentWidth = textWidth(percent, 10), countWidth = textWidth(count, 10);
    text(c, percent, SkRect::MakeLTRB(content.right() - percentWidth - 1, top, content.right(), top + rowHeight), style);
    const float countRight = content.right() - percentWidth - 4;
    text(c, count, SkRect::MakeLTRB(countRight - countWidth - 1, top, countRight, top + rowHeight), style);
    style.align = Align::leading;
    text(c, status->name, SkRect::MakeLTRB(content.left() + iconWidth + 4, top, countRight - countWidth - 4, top + rowHeight), style);
    // ProgressView(.linear).tint(.green)
    const SkRect track = SkRect::MakeXYWH(content.left(), top + rowHeight + 4, content.width(), barHeight);
    fill(c, capsule(track), white(0.16f));
    if (fraction && *fraction > 0)
      fill(c, capsule(SkRect::MakeXYWH(track.left(), track.top(), std::max(barHeight, track.width() * static_cast<float>(*fraction)), barHeight)),
           hex(0x30d158));
    ui.markLive(r);
    ui.block(r);
    return;
  }
  const bool recording = model_.recording();
  const SkRRect shape = rounded(r, 13);
  const Color glow = hex(recording ? 0xff4d5e : 0xc04dff);
  shadow(c, shape, opacity(glow, 0.25f), 6);
  fillVertical(c, shape, recording ? std::initializer_list<Color>{hex(0x8a1a1a), hex(0x3a0909)}
                                   : std::initializer_list<Color>{hex(0x2c1538), hex(0x120a1a)});
  strokeBorder(c, shape, opacity(glow, 0.5f), 1);
  // .padding(5).padding(.trailing, 5) e HStack(spacing: 8) { Play; nome + tempo; REC; CAM }
  const SkRect row = pad(r, 5, 5, 5, 10);
  const float deckWidth = 55;
  const bool hasMusic = model_.selectedLoopName().has_value();
  GlassStyle play;
  play.tint = hex(model_.loopPlaying() ? 0xff4d5e : 0x3ee07a);
  play.active = true;
  play.size = 17;
  play.radius = 10;
  const SkRect playRect = SkRect::MakeXYWH(row.left(), row.top(), deckWidth, row.height());
  const bool canPlay = model_.hasSelectedLoop() && !model_.loadingLoop();
  glassButton(c, ui, "transport.play", playRect, {}, play, [this] { model_.toggleLoopPlayback(); }, [this] { dialogs_.openLearn("transport"); }, canPlay,
              model_.loopPlaying() ? Icon::stop : Icon::play);
  // Clique direito abre o Learn do Play / Stop mesmo sem música (BronzeLearnOnHold).
  if (!canPlay) ui.tap("transport.play.learn", playRect, {}, [this] { dialogs_.openLearn("transport"); });
  float right = row.right();
  GlassStyle cam;
  cam.tint = hex(0x27b9ff);
  cam.size = 14;
  cam.radius = 10;
  cam.filled = true;
  cam.idleTint = true;
  const SkRect camRect = SkRect::MakeXYWH(right - deckWidth, row.top(), deckWidth, row.height());
  glassButton(c, ui, "transport.cam", camRect, "CAM", cam, [this] {
    cameraScreen_.open();
    showingCamera_ = true;
    redrawAll();
  }, {}, !recording);
  right = camRect.left() - 8;
  if (model_.recordingAvailable() || recording) {
    GlassStyle rec;
    rec.tint = hex(0xff4d5e);
    rec.active = recording;
    rec.size = 14;
    rec.radius = 10;
    rec.filled = true;
    rec.idleTint = true;
    const SkRect recRect = SkRect::MakeXYWH(right - deckWidth, row.top(), deckWidth, row.height());
    // BronzeRecButton: armar pede confirmação, parar não; gravando, pulsa (0,6 + 0,4·cos, 0,7 s).
    const bool canTap = recording || (!model_.recordingToName() && model_.persistenceAvailable());
    auto tap = [this] {
      if (model_.recording()) { model_.stopRecording(); redrawAll(); return; }
      AlertOverlay alert;
      alert.title = "Armar grava\xC3\xA7\xC3\xA3o?";
      alert.message = "Entra na grava\xC3\xA7\xC3\xA3o: " + model_.recordSourceNames() + ". Para mudar, abra Config Rec nas configura\xC3\xA7\xC3\xB5" "es.";
      alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, {}});
      alert.buttons.push_back({"Gravar", AlertButton::Role::normal, [this] { model_.startRecording(); }});
      alert_ = alert;
      redrawAll();
    };
    if (recording) {
      const double phase = juce::Time::getMillisecondCounterHiRes() / 1000.0 * 2 * juce::MathConstants<double>::pi / 0.7;
      c.saveLayerAlpha(nullptr, static_cast<U8CPU>(std::lround(255 * (0.6 + 0.4 * std::cos(phase)))));
      ui.markLive(recRect);
    }
    glassButton(c, ui, "transport.rec", recRect, "REC", rec, tap, [this] { dialogs_.openLearn("rec"); }, canTap);
    if (recording) c.restore();
    // Clique direito abre o Learn do REC mesmo desligado (BronzeLearnOnHold).
    if (!canTap) ui.tap("transport.rec.learn", recRect, {}, [this] { dialogs_.openLearn("rec"); });
    right = recRect.left() - 8;
  }
  // Nome da música (ou "Selecionar música") e o tempo que falta, em rosa neon; com música escolhida, a
  // barra com a bolinha embaixo (BronzeTransportSeekBar: bolinha 12, trilho 4, altura 16).
  const SkRect media = SkRect::MakeLTRB(row.left() + deckWidth + 8, row.top(), right, row.bottom());
  const SkRect name = hasMusic ? SkRect::MakeLTRB(media.left(), media.top(), media.right(), media.bottom() - 16) : media;
  ui.tap("transport.tracks", media, [this] { playlistScreen_.open(); showingPlaylist_ = true; redrawAll(); });
  const int seconds = std::max(0, static_cast<int>(model_.loopDuration() - model_.trackClock()));
  char clock[16];
  std::snprintf(clock, sizeof clock, "%02d:%02d", seconds / 60, seconds % 60);
  TextStyle timeStyle;
  timeStyle.size = 17;
  timeStyle.color = hex(0xff8fd8);
  timeStyle.align = Align::trailing;
  timeStyle.shadowColor = opacity(hex(0xff4fd8), 0.6f);
  timeStyle.shadowRadius = 3;
  const float clockWidth = textWidth(clock, 17);
  text(c, clock, name, timeStyle);
  TextStyle nameStyle;
  nameStyle.size = 17;
  nameStyle.align = Align::leading;
  text(c, hasMusic ? *model_.selectedLoopName() : "Selecionar m\xC3\xBAsica", SkRect::MakeLTRB(name.left(), name.top(), name.right() - clockWidth - 4, name.bottom()),
       nameStyle);
  if (hasMusic) {
    const SkRect bar = SkRect::MakeLTRB(media.left(), media.bottom() - 16, media.right(), media.bottom());
    const float knob = 12, usable = std::max(1.0f, bar.width() - knob);
    const double duration = model_.loopDuration();
    const double played = std::clamp(model_.trackClock() / std::max(0.001, duration), 0.0, 1.0);
    const float ratio = static_cast<float>(seekDrag_.value_or(played));
    const SkRect track = SkRect::MakeXYWH(bar.left(), bar.centerY() - 2, bar.width(), 4);
    fill(c, capsule(track), white(0.16f));
    const SkRect filled = SkRect::MakeXYWH(bar.left(), track.top(), knob / 2 + usable * ratio, 4);
    shadow(c, capsule(filled), hex(0xff4fd8), 3);
    fillGradient(c, capsule(filled), {bar.left(), track.centerY()}, {bar.right(), track.centerY()}, {{hex(0xc04dff), 0}, {hex(0xff4fd8), 1}});
    const SkRect ball = SkRect::MakeXYWH(bar.left() + usable * ratio, bar.centerY() - knob / 2, knob, knob);
    shadow(c, capsule(ball), opacity(hex(0xff4fd8), 0.8f), 4);
    fill(c, capsule(ball), white());
    const bool canSeek = !model_.loopPlaying() && !model_.loadingLoop() && duration > 0;
    if (canSeek)
      ui.drag("transport.seek", bar, [this, bar, knob, usable, duration](const DragInfo& drag) {
        if (drag.phase == DragPhase::ended) { seekDrag_.reset(); return; }
        const double next = std::clamp((drag.location.x() - bar.left() - knob / 2) / usable, 0.0f, 1.0f);
        seekDrag_ = next;
        model_.seekLoop(next * duration);
      });
  }
  // O tempo e a barra andam sozinhos enquanto a música toca: só esta área é redesenhada.
  ui.markLive(r, [this, r] {
    const double duration = model_.loopDuration();
    const int remaining = std::max(0, static_cast<int>(duration - model_.trackClock()));
    const int pixel = static_cast<int>(std::clamp(model_.trackClock() / std::max(0.001, duration), 0.0, 1.0) * r.width() * 2);
    std::string shown = std::to_string(remaining) + "/" + std::to_string(pixel);
    if (shown == transportShown_) return false;
    transportShown_ = shown;
    return true;
  });
}

void PlayerView::transportUsage(SkCanvas& c, const SkRect& r, const char* title, std::optional<int> percent) {
  const double fraction = std::min(1.0, std::max(0.0, (percent ? *percent : 0) / 100.0));
  const Color color = hex(fraction > 0.85 ? 0xff4d5e : fraction > 0.65 ? 0xffb02e : 0x3ee07a);
  const float line = lineHeight(11);
  const float total = line * 2 + 2 + 2 + 3;
  const float top = r.centerY() - total / 2;
  TextStyle titleStyle;
  titleStyle.size = 11;
  titleStyle.tracking = 1;
  titleStyle.color = white(0.55f);
  text(c, title, SkRect::MakeXYWH(r.left() - 4, top, r.width() + 8, line), titleStyle);
  TextStyle valueStyle;
  valueStyle.size = 11;
  text(c, percent ? std::to_string(*percent) + "%" : "--", SkRect::MakeXYWH(r.left() - 4, top + line + 2, r.width() + 8, line), valueStyle);
  const SkRect bar = SkRect::MakeXYWH(r.left() + 5, top + line * 2 + 4, r.width() - 10, 3);
  fill(c, capsule(bar), white(0.1f));
  if (fraction > 0) {
    const SkRect filled = SkRect::MakeXYWH(bar.left(), bar.top(), bar.width() * static_cast<float>(fraction), 3);
    shadow(c, capsule(filled), color, 3);
    fill(c, capsule(filled), color);
  }
}

// MARK: cabeçalho do mixer

void PlayerView::mixerHeader(SkCanvas& c, Ui& ui, const SkRect& area, float width) {
  // Com a lateral aberta: botão "FX" de 52, sem o STEREO e Spacers de no mínimo 5.
  const bool compress = compressed();
  const float minimumSpacing = compress ? 5.0f : std::min(12.0f, width * 0.006f);
  const float baseSignature = std::min(164.0f, std::max(116.0f, width * 0.088f));
  const float dialSide = std::min(57.0f, std::max(35.0f, std::min(area.height() * 0.59f, width * 0.043f)));
  const float baseStereo = compress ? 0.0f : transportButtonWidth(width);
  const float basePads = compress ? 52.0f : 150.0f;
  // Os volumes têm a largura do próprio conteúdo (.fixedSize); os Spacers dividem o que sobra.
  std::array<float, 5> busWidths{};
  const float buttons = basePads + baseStereo + baseSignature + kControlHeight + (kControlHeight * 3 + 78 + 4 * 3);
  float buses = 0;
  for (int bus = 0; bus < 5; ++bus) {
    busWidths[static_cast<std::size_t>(bus)] = std::max({textWidth(kBusNames[bus], 12), dialSide + 4 + 7, textWidth(busValue(model_.mixerLevel(bus)), 10)});
    buses += busWidths[static_cast<std::size_t>(bus)];
  }
  const float gaps = compress ? 8 : 9;
#if JUCE_ANDROID
  // Celular: os botões crescem até 40%, no que couber ao lado dos volumes.
  const float room = area.width() - 32 - buses - gaps * minimumSpacing;
  headerScale_ = std::clamp(room / buttons, 1.0f, 1.4f);
#endif
  const float k = headerScale_, control = kControlHeight * k;
  const float signatureWidth = baseSignature * k, stereoWidth = baseStereo * k, padsWidth = basePads * k;
  const SkRect row = headerContent(c, area, control);
  const float fixed = buttons * k + buses;
  const float spacer = std::max(minimumSpacing, (row.width() - fixed) / gaps);
  const float centerY = row.centerY();
  float x = row.left();

  GlassStyle pads;
  pads.tint = hex(0xffa040);
  pads.active = showingPads_;
  pads.size = 17 * k;
  pads.radius = 12;
  pads.idleTint = true;
  glassButton(c, ui, "pads.toggle", vcenter(x, padsWidth, centerY, control),
              compress ? "FX" : showingPads_ ? "M\xC3\xB3" "dulos" : "Pads - Efects", pads, [this] { togglePadsPage(); },
              [this] { dialogs_.openSoloLearn(); });
  x += padsWidth + spacer;

  if (!compress) {
    GlassStyle stereo;
    stereo.tint = hex(0x3ee07a);
    stereo.active = model_.globalMono();
    stereo.size = 17 * k;
    stereo.radius = 12;
    glassButton(c, ui, "stereo", vcenter(x, stereoWidth, centerY, control), model_.globalMono() ? "MONO" : "STEREO", stereo,
                [this] { model_.toggleGlobalMono(); });
    x += stereoWidth + spacer;
  }

  const float busHeight = lineHeight(12) + 1 + dialSide + 1 + lineHeight(10);
  for (int bus = 0; bus < 5; ++bus) {
    const float busWidth = busWidths[static_cast<std::size_t>(bus)];
    mixerBus(c, ui, bus, vcenter(x, busWidth, centerY, busHeight), dialSide);
    x += busWidth + spacer;
  }

  timeSignature(c, ui, vcenter(x, signatureWidth, centerY, control));
  x += signatureWidth + spacer;

  GlassStyle metronome;
  metronome.tint = hex(model_.metronomeEnabled() ? 0x3ee07a : 0x24b8ff);
  metronome.active = model_.metronomeEnabled();
  metronome.size = 22 * k;
  metronome.radius = 12;
  metronome.idleTint = true;
  glassButton(c, ui, "metronome", vcenter(x, control, centerY, control), {}, metronome, [this] { requestMetronome(); },
              [this] { dialogs_.openMetronome(); }, true, Icon::metronome, 22 * k);
  x += control + spacer;

  tempoControls(c, ui, vcenter(x, (kControlHeight * 3 + 78 + 12) * k, centerY, control));
}

void PlayerView::mixerBus(SkCanvas& c, Ui& ui, int bus, const SkRect& r, float dialSide) {
  const double level = model_.mixerLevel(bus);
  const Color tint = hex(kBusColors[static_cast<std::size_t>(bus)]);
  const float titleHeight = lineHeight(12);
  TextStyle title;
  title.size = 12;
  title.minScale = 0.85f;
  text(c, kBusNames[bus], SkRect::MakeXYWH(r.left() - 6, r.top(), r.width() + 12, titleHeight), title);
  // HStack(spacing: 4) { encoder; medidor de 7 pt }
  const float controlsWidth = dialSide + 4 + 7;
  const float controlsTop = r.top() + titleHeight + 1;
  const SkRect dial = SkRect::MakeXYWH(r.centerX() - controlsWidth / 2, controlsTop, dialSide, dialSide);
  const bool enabled = model_.mixerEnabled(bus);
  const SkRect dialLayer = dial.makeOutset(dialSide, dialSide);
  if (!enabled) c.saveLayerAlphaf(&dialLayer, 0.35f);
  encoder(c, ui, "bus." + std::to_string(bus), dial, level, tint, 1.0 / 90, [this, bus](double value) { model_.setMixerLevel(bus, value); },
          [this, bus, tint] {
            auto focus = std::make_shared<KnobFocus>();
            focus->label = std::string("Volume ") + kBusNames[bus];
            focus->tint = tint;
            focus->step = 1.0 / 90;
            focus->read = [this, bus] { return model_.mixerLevel(bus); };
            focus->write = [this, bus](double value) { model_.setMixerLevel(bus, value); };
            focus->format = [this, bus](double) { return busValue(model_.mixerLevel(bus)); };
            openKnob(focus);
          },
          [this, bus] { dialogs_.openLearn("output:" + std::to_string(bus)); });
  if (!enabled) c.restore();
  const float meterHeight = std::min(dialSide, 38.0f);
  const double peak = model_.outputLevel(bus);
  const SkRect meter = SkRect::MakeXYWH(dial.right() + 4, dial.centerY() - meterHeight / 2, 7, meterHeight);
  miniMeter(c, meter, peak, peak);
  ui.markLive(meter);
  TextStyle value;
  value.size = 10;
  value.color = tint;
  text(c, busValue(level), SkRect::MakeXYWH(r.left() - 6, controlsTop + dialSide + 1, r.width() + 12, lineHeight(10)), value);
}

void PlayerView::timeSignature(SkCanvas& c, Ui& ui, const SkRect& r) {
  const float k = headerScale_;
  const SkRRect shape = rounded(r, 12);
  fillVertical(c, shape, {white(0.075f), white(0.02f)});
  stroke(c, shape, white(0.09f), 1);
  TextStyle title;
  title.size = 12 * k;
  title.color = theme::bronzeLight();
  text(c, "Compasso", SkRect::MakeXYWH(r.left(), r.top() + 3 * k, r.width(), lineHeight(12 * k)), title);
  // HStack(spacing: 0) { numerador; "/"; denominador }, todos com .padding(.top, 14).
  const SkRect body = SkRect::MakeLTRB(r.left(), r.top() + 14 * k, r.right(), r.bottom());
  const float slashWidth = textWidth("/", 14 * k);
  const float menuWidth = (r.width() - slashWidth) / 2;
  TextStyle slash;
  slash.size = 14 * k;
  slash.color = theme::secondary();
  text(c, "/", SkRect::MakeXYWH(r.left() + menuWidth - 2, body.top(), slashWidth + 4, body.height()), slash);
  for (int part = 0; part < 2; ++part) {
    const bool numerator = part == 0;
    const int value = numerator ? model_.numerator() : model_.denominator();
    const SkRect menu = SkRect::MakeXYWH(r.left() + (numerator ? 0 : menuWidth + slashWidth), body.top(), menuWidth, body.height());
    const std::string label = std::to_string(value);
    const float labelWidth = textWidth(label, 16 * k);
    const float chevron = 7 * k;
    const float total = labelWidth + 4 + chevron;
    const float left = menu.centerX() - total / 2;
    TextStyle number;
    number.size = 16 * k;
    number.align = Align::leading;
    const std::string id = numerator ? "signature.numerator" : "signature.denominator";
    const SkRect pressedLayer = menu.makeOutset(4, 4);
    if (ui.pressed(id)) c.saveLayerAlphaf(&pressedLayer, 0.6f);
    text(c, label, SkRect::MakeXYWH(left, menu.top(), labelWidth + 2, menu.height()), number);
    drawIcon(c, Icon::chevronDown, {left + labelWidth + 4 + chevron / 2, menu.centerY()}, chevron, white());
    if (ui.pressed(id)) c.restore();
    ui.tap(id, menu, [this, menu, numerator, value] {
      MenuOverlay overlay;
      overlay.anchor = menu;
      overlay.swiftUI = true;
      for (int choice = 1; choice <= 16; ++choice) overlay.items.push_back(std::to_string(choice));
      overlay.selected = value - 1;
      overlay.choose = [this, numerator](int index) {
        const int chosen = index + 1;
        model_.setTimeSignature(numerator ? chosen : model_.numerator(), numerator ? model_.denominator() : chosen);
      };
      menu_ = overlay;
    });
  }
}

void PlayerView::tempoControls(SkCanvas& c, Ui& ui, const SkRect& r) {
  // HStack(spacing: 4) { −; BPM (tap tempo); +; engrenagem }
  const float k = headerScale_, control = kControlHeight * k, gap = 4 * k, tapWidth = 78 * k;
  float x = r.left();
  GlassStyle step;
  step.size = 18 * k;
  step.radius = 12;
  glassButton(c, ui, "tempo.minus", SkRect::MakeXYWH(x, r.top(), control, r.height()), kMinus, step, [this] { model_.setTempo(model_.tempo() - 1); });
  x += control + gap;
  const SkRect bpm = SkRect::MakeXYWH(x, r.top(), tapWidth, r.height());
  GlassStyle tap;
  tap.tint = hex(0xffa040);
  tap.size = 12 * k;
  tap.radius = 12;
  tap.idleTint = true;
  glassBackground(c, bpm, tap, ui.pressed("tempo.tap"));
  char tempo[16];
  const double value = model_.tempo();
  std::snprintf(tempo, sizeof tempo, "%.0f", value);
  const float big = lineHeight(25 * k), small = lineHeight(9 * k);
  const float top = bpm.centerY() - (big + small) / 2;
  TextStyle number;
  number.size = 25 * k;
  number.color = hex(0xffb45c);
  number.shadowColor = opacity(hex(0xff8a1f), 0.7f);
  number.shadowRadius = 4;
  number.minScale = 0.5f;
  text(c, tempo, SkRect::MakeXYWH(bpm.left() + 4, top, bpm.width() - 8, big), number);
  TextStyle label;
  label.size = 9 * k;
  label.tracking = 1.2f;
  label.color = white(0.55f);
  text(c, "BPM", SkRect::MakeXYWH(bpm.left(), top + big, bpm.width(), small), label);
  ui.tap("tempo.tap", bpm, [this] { model_.tapTempo(); }, [this] { dialogs_.openTempo(); });
  x += tapWidth + gap;
  glassButton(c, ui, "tempo.plus", SkRect::MakeXYWH(x, r.top(), control, r.height()), "+", step, [this] { model_.setTempo(model_.tempo() + 1); });
  x += control + gap;
  GlassStyle gear;
  gear.tint = hex(0xffa040);
  gear.size = 17 * k;
  gear.radius = 12;
  gear.idleTint = true;
  glassButton(c, ui, "settings", SkRect::MakeXYWH(x, r.top(), control, r.height()), {}, gear, [this] { settingsScreen_.open(); showingSettings_ = true; }, {}, true,
              Icon::gear, 17 * k);
}

// MARK: módulos

void PlayerView::moduleColumn(SkCanvas& c, Ui& ui, int index, const SkRect& slot) {
  const bool available = model_.moduleIsAvailable(index);
  const auto solo = model_.soloModule();
  const bool gray = !available || (solo && *solo != index);
  const float panelWidth = std::min(212.0f, slot.width() - 20);
  const SkRect panel = SkRect::MakeXYWH(slot.centerX() - panelWidth / 2, slot.top(), panelWidth, slot.height());
  const bool layered = gray || !available;
  if (layered) beginLayer(c, slot.makeOutset(20, 20), gray, available ? 1.0f : 0.58f);
  fill(c, rounded(panel, 14), hex(model_.appearanceModules()));
  const SkRect inner = pad(panel, 10, 10, 10, 10);
  const std::string prefix = "module." + std::to_string(index) + ".";
  float y = inner.top();

  // Número do módulo.
  TextStyle number;
  number.size = 14;
  number.color = hex(0xd7dce5);
  text(c, std::to_string(layout::moduleNumber(index)), SkRect::MakeXYWH(inner.left(), y, inner.width(), lineHeight(14)), number);
  y += lineHeight(14) + 6;

  // Settings em vidro laranja com o ícone dos ajustes.
  const SkRect settings = SkRect::MakeXYWH(inner.left(), y, inner.width(), 37);
  GlassStyle settingsStyle;
  settingsStyle.tint = moduleLook::settings();
  settingsStyle.size = 18;
  settingsStyle.radius = 8;
  settingsStyle.idleTint = true;
  const Color settingsText = glassBackground(c, settings, settingsStyle, ui.pressed(prefix + "settings"));
  {
    // .padding(.horizontal, 4) e minimumScaleFactor(0.5): só o texto encolhe quando o módulo é estreito.
    // O símbolo ocupa 1,24 do tamanho (com a margem dele) e fica a 5 pt do texto.
    const float iconSize = 17, iconWidth = iconSize * 1.24f, room = settings.width() - 8 - iconWidth - 5;
    const float natural = textWidth("Settings", 18);
    // Quando encolhe, o SwiftUI deixa o texto um pouco menor que o espaço (medido: 4%).
    const float fontSize = natural > room ? std::max(9.0f, 18 * room / natural * 0.96f) : 18.0f;
    const float label = textWidth("Settings", fontSize);
    // Janela pequena com a lateral aberta: nem no menor tamanho o texto cabe, fica só o ícone.
    const bool iconOnly = label > room + 1;
    const float total = iconOnly ? iconWidth : iconWidth + 5 + label;
    const float left = settings.centerX() - total / 2;
    drawIcon(c, Icon::sliders, {left + iconWidth / 2, settings.centerY()}, iconSize, settingsText);
    TextStyle style;
    style.size = fontSize;
    style.color = settingsText;
    style.align = Align::leading;
    if (!iconOnly) text(c, "Settings", SkRect::MakeXYWH(left + iconWidth + 5, settings.top(), label + 2, settings.height()), style);
  }
  ui.tap(prefix + "settings", settings, [this, index] {
    // Módulo com o Bronze Drummer: o Settings abre a tela da bateria.
    if (model_.isDrummer(index)) {
      drummerScreen_.open(index);
      showingDrummer_ = true;
    } else {
      moduleEditor_.open(index);
      showingModuleEditor_ = true;
    }
    redrawAll();
  },
         [this, index] { if (layout::isSampleModule(index)) dialogs_.openFavorite(index); });
  y += 37 + 6;

  // Timbre: vidro na cor do timbre com o LED na lateral; vazio ("+") fica tracejado.
  const std::string sound = model_.moduleSoundName(index);
  const bool empty = sound == "+";
  const auto soundTint = model_.moduleSoundTint(index);
  const Color accent = hex(soundTint.value_or(moduleLook::noSound));
  const SkRect soundRect = SkRect::MakeXYWH(inner.left(), y, inner.width(), 37);
  const SkRRect soundShape = rounded(soundRect, 7);
  if (!empty) shadow(c, soundShape, opacity(accent, 0.35f), 6);
  c.save();
  c.clipRRect(soundShape, true);
  fill(c, soundRect, hex(0x10131a));
  fillVertical(c, SkRRect::MakeRect(soundRect), {opacity(accent, empty ? 0.06f : 0.36f), opacity(accent, 0.07f)});
  fillGradient(c, SkRRect::MakeRect(soundRect), {soundRect.centerX(), soundRect.top()}, {soundRect.centerX(), soundRect.centerY()},
               {{white(0.1f), 0}, {clear(), 1}});
  if (!empty) {
    const SkRect led = SkRect::MakeLTRB(soundRect.left() + 4, soundRect.top() + 8, soundRect.left() + 7, soundRect.bottom() - 8);
    shadow(c, capsule(led), accent, 4);
    fill(c, capsule(led), accent);
  }
  c.restore();
  if (empty) dashedStroke(c, soundShape, opacity(accent, 0.55f), 1, 4, 3);
  else stroke(c, soundShape, opacity(accent, 0.75f), 1);
  if (ui.pressed(prefix + "sound")) fill(c, soundShape, white(0.08f));
  TextStyle soundStyle;
  soundStyle.size = empty ? 24 : 18;
  soundStyle.minScale = 0.8f;
  // lineLimit(2), mas só as linhas que cabem nos 37 pt (com a lateral aberta fica uma, com "…").
  soundStyle.lines = lineHeight(18 * 0.8f) * 2 <= soundRect.height() ? 2 : 1;
  soundStyle.color = empty ? accent : white();
  text(c, sound, SkRect::MakeLTRB(soundRect.left() + (empty ? 0 : 9), soundRect.top(), soundRect.right() - 4, soundRect.bottom()), soundStyle);
  ui.tap(prefix + "sound", soundRect, [this, index] {
    // B3 abre o Organ e o Synth abre os presets do Synth; os outros, a biblioteca.
    if (index == 7) { synthScreen_.open(); showingSynth_ = true; redrawAll(); return; }
    if (!layout::isSampleModule(index)) { organScreen_.open(); showingOrgan_ = true; redrawAll(); return; }
    libraryScreen_.open(index);
    showingLibrary_ = true;
    redrawAll();
  }, [this, index] { model_.toggleModuleSolo(index); });
  y += 37 + 6;

  // HStack(spacing: 4) { fader + ON; pares de botões }
  const SkRect body = SkRect::MakeLTRB(inner.left(), y, inner.right(), inner.bottom());
  // Com a lateral aberta os pares (faixa, OCT/TRS, HLD/MOD) somem e o fader + ON ocupam o módulo.
  const bool pairs = !compressed();
  const float column = pairs ? (body.width() - 4) / 2 : body.width();
  const SkRect left = SkRect::MakeXYWH(body.left(), body.top(), column, body.height());
  const SkRect on = SkRect::MakeLTRB(left.left(), left.bottom() - 31, left.right(), left.bottom());
  const auto level = model_.moduleLevel(index);
  ui.markLive(SkRect::MakeLTRB(left.left(), left.top(), left.right(), on.top() - 6));
  moduleFader(c, ui, prefix + "fader", SkRect::MakeLTRB(left.left(), left.top(), left.right(), on.top() - 6), model_.fader(index), ModuleGain::maximumValue,
              level[0], level[1], soundTint ? soundTint : std::optional<std::uint32_t>(moduleLook::noSound), model_.appearanceFader(),
              [this, index](double value) { model_.setModuleFader(index, value); }, [this, index] { dialogs_.openLearn("fader:" + std::to_string(index)); },
              false, {}, model_.liteMode());
  const bool receives = model_.moduleReceivesNotes(index);
  ModuleKeyStyle onStyle;
  onStyle.tint = moduleLook::on();
  onStyle.active = receives;
  onStyle.offTint = moduleLook::off();
  onStyle.led = true;
  onStyle.size = 17;
  moduleKey(c, ui, prefix + "on", on, receives ? "ON" : "OFF", onStyle, [this, index] { model_.toggleModuleEnabled(index); },
            [this, index] { dialogs_.openLearn("on:" + std::to_string(index)); });
  if (pairs) modulePairs(c, ui, index, SkRect::MakeXYWH(body.left() + column + 4, body.top(), column, body.height()), model_.performance(index));

  if (layered) c.restore();
  if (!available) ui.block(panel);
}

void PlayerView::modulePairs(SkCanvas& c, Ui& ui, int index, const SkRect& r, const Performance& config) {
  // VStack(spacing: 19) de três pares VStack(spacing: 4): faixa, OCT/TRS e HLD + MOD/BEND.
  const float pairSpacing = 19;
  const float buttonHeight = (r.height() - pairSpacing * 2 - 4 * 3) / 6;
  const auto view = model_.moduleView();
  const std::string prefix = "module." + std::to_string(index) + ".";
  auto slot = [&](int pair, int item) {
    const float top = r.top() + static_cast<float>(pair) * (buttonHeight * 2 + 4 + pairSpacing) + static_cast<float>(item) * (buttonHeight + 4);
    return SkRect::MakeXYWH(r.left(), top, r.width(), buttonHeight);
  };
  const float size = 15;

  // Faixa de notas: tocar espera a nota; segurar volta para A-1..C7.
  for (int item = 0; item < 2; ++item) {
    const bool low = item == 0;
    const bool learning = model_.rangeLearnModule() && *model_.rangeLearnModule() == index && model_.rangeLearnLow() == low;
    ModuleKeyStyle style;
    style.tint = moduleLook::learn();
    style.active = learning;
    style.filled = true;
    style.size = size;
    moduleKey(c, ui, prefix + (low ? "low" : "high"), slot(0, item), learning ? kEllipsis : noteName(low ? config.lowNote : config.highNote), style,
              [this, index, low] { model_.learnRange(index, low); }, [this, index] { model_.resetRange(index); }, {}, view.keyRange);
  }

  // OCT+/OCT−: segurar vira a página para TRS+/TRS− (e segurar de novo volta).
  const bool transpose = transposePages_.count(index) > 0;
  for (int item = 0; item < 2; ++item) {
    const bool up = item == 0;
    const int value = transpose ? config.transpose : config.octave;
    const bool active = up ? value > 0 : value < 0;
    ModuleKeyStyle style;
    style.tint = transpose ? moduleLook::transpose() : moduleLook::octave();
    style.active = active;
    style.size = size;
    const std::string name = std::string(transpose ? "TRS " : "OCT ") + (up ? "+" : kMinus);
    auto step = [this, index, transpose, up] {
      model_.editPerformance(index, [transpose, up](juce::DynamicObject& p) {
        if (transpose) {
          const int current = p.hasProperty("transpose") ? static_cast<int>(p.getProperty("transpose")) : 0;
          const int next = std::clamp(current + (up ? 1 : -1), -12, 12);
          if (next == 0) p.removeProperty("transpose"); else p.setProperty("transpose", next);
        } else {
          const int octave = static_cast<int>(p.getProperty("octave"));
          p.setProperty("octave", up ? std::min(3, octave + 1) : std::max(-3, octave - 1));
        }
      });
    };
    moduleKey(c, ui, prefix + (transpose ? "trs." : "oct.") + (up ? "up" : "down"), slot(1, item), name, style, step,
              [this, index] {
                if (transposePages_.count(index)) transposePages_.erase(index); else transposePages_.insert(index);
              },
              active ? signedAmount(value) : std::string(), view.octave);
  }

  // HLD (sustain) e MOD/BEND.
  ModuleKeyStyle hold;
  hold.tint = moduleLook::on();
  hold.active = config.sustain;
  hold.size = size;
  moduleKey(c, ui, prefix + "hold", slot(2, 0), "HLD", hold,
            [this, index] { model_.editPerformance(index, [](juce::DynamicObject& p) { p.setProperty("sustain", !static_cast<bool>(p.getProperty("sustain"))); }); },
            {}, {}, view.hold);
  const bool bend = bendPages_.count(index) > 0;
  ModuleKeyStyle mod;
  mod.tint = bend ? moduleLook::bend() : moduleLook::on();
  mod.active = bend ? config.pitchBendOn() : config.modulation;
  mod.size = size;
  moduleKey(c, ui, prefix + (bend ? "bend" : "mod"), slot(2, 1), bend ? "BEND" : "MOD", mod,
            [this, index, bend] {
              model_.editPerformance(index, [bend](juce::DynamicObject& p) {
                if (bend) {
                  const bool on = !p.hasProperty("pitchBend") || static_cast<bool>(p.getProperty("pitchBend"));
                  if (on) p.setProperty("pitchBend", false); else p.removeProperty("pitchBend");
                } else {
                  p.setProperty("modulation", !static_cast<bool>(p.getProperty("modulation")));
                }
              });
            },
            [this, index] {
              if (bendPages_.count(index)) bendPages_.erase(index); else bendPages_.insert(index);
            },
            {}, view.modulation);
}

// MARK: presets

void PlayerView::presetPanel(SkCanvas& c, Ui& ui, const SkRect& r) {
  studioPanel(c, r, 14);
  const SkRect inner = pad(r, 8, 8, 8, 8);
  // Fileira dos bancos: Copy, os 4 bancos e Keyboard, todos da mesma largura.
  const SkRect bankRow = SkRect::MakeXYWH(inner.left(), inner.top(), inner.width(), 35);
  const float buttonWidth = (bankRow.width() - 5 * 5) / 6;
  auto cell = [&](int i) { return SkRect::MakeXYWH(bankRow.left() + static_cast<float>(i) * (buttonWidth + 5), bankRow.top(), buttonWidth, bankRow.height()); };
  const bool copied = copiedPreset_.isObject();
  GlassStyle copy;
  copy.tint = hex(copied ? 0xffd60a : 0xff4d5e);
  copy.active = copied;
  copy.size = 12;
  copy.radius = 9;
  copy.filled = true;
  copy.idleTint = true;
  glassButton(c, ui, "preset.copy", cell(0), copied ? "Paste" : "Copy", copy,
              [this] {
                if (!copiedPreset_.isObject()) {
                  const auto active = model_.activePreset();
                  if (active && *active / 16 == model_.presetBank()) {
                    auto snapshot = model_.copyPreset(*active);
                    if (snapshot.isObject()) { copiedPreset_ = snapshot; copiedFrom_ = *active; selectedSlot_.reset(); }
                  }
                } else if (selectedSlot_ && *selectedSlot_ / 16 == model_.presetBank() && selectedSlot_ != copiedFrom_) {
                  requestPresetPaste(*selectedSlot_);
                } else {
                  choosingPasteTarget_ = true;
                }
              },
              [this, &ui] {
                // .contextMenu { Cancelar cópia }: menu de clique direito, abre no ponteiro (medido no Catalyst).
                MenuOverlay overlay;
                overlay.anchor = SkRect::MakeXYWH(ui.pointer.x(), ui.pointer.y(), 0, 0);
                overlay.atPointer = true;
                overlay.items = {"Cancelar c\xC3\xB3pia"};
                overlay.choose = [this](int) { cancelPresetCopy(); };
                menu_ = overlay;
              },
              !model_.isApplyingSnapshot() && !showingKeyboard_);
  for (int bank = 0; bank < layout::bankCount; ++bank) {
    GlassStyle style;
    style.tint = hex(kBankTints[static_cast<std::size_t>(bank)]);
    style.active = model_.presetBank() == bank;
    style.size = 15;
    style.radius = 9;
    style.led = true;
    style.idleTint = true;
    glassButton(c, ui, "bank." + std::to_string(bank), cell(bank + 1), model_.presetBankName(bank), style,
                [this, bank] {
                  model_.selectPresetBank(bank);
                  selectedSlot_.reset();
                  pasteTarget_.reset();
                },
                [this, bank] { dialogs_.openBankEditor(bank); });
  }
  GlassStyle keyboardStyle;
  // Com os Pads + FX ao lado o Keyboard fica verde e aceso.
  keyboardStyle.tint = hex(sidebar_ == Sidebar::pads ? 0x3ee07a : 0xc04dff);
  keyboardStyle.active = showingKeyboard_ || sidebar_ == Sidebar::pads;
  keyboardStyle.size = 12;
  keyboardStyle.radius = 9;
  keyboardStyle.idleTint = true;
  glassButton(c, ui, "keyboard.toggle", cell(5), showingKeyboard_ ? "Presets" : "Keyboard", keyboardStyle, [this] { setKeyboardShown(!showingKeyboard_); },
              [this] { togglePadsSidebar(); });

  const SkRect body = SkRect::MakeLTRB(inner.left(), bankRow.bottom() + 7, inner.right(), inner.bottom());
  if (showingKeyboard_) performanceKeyboard(c, ui, body);
  else presetGrid(c, ui, body);
}

void PlayerView::presetGrid(SkCanvas& c, Ui& ui, const SkRect& r) {
  SkRect grid = r;
  if (choosingPasteTarget_) {
    TextStyle hint;
    hint.size = 12;
    text(c, "Toque no preset de destino", SkRect::MakeXYWH(r.left(), r.top(), r.width(), lineHeight(12)), hint);
    grid = SkRect::MakeLTRB(r.left(), r.top() + lineHeight(12) + 5, r.right(), r.bottom());
  }
  const float rowHeight = (grid.height() - 5) / 2;
  const float columnWidth = (grid.width() - 5 * (layout::columns - 1)) / layout::columns;
  for (int row = 0; row < 2; ++row) {
    for (int column = 0; column < layout::columns; ++column) {
      const int index = model_.presetBank() * 16 + row * layout::columns + column;
      preset(c, ui, index, SkRect::MakeXYWH(grid.left() + static_cast<float>(column) * (columnWidth + 5), grid.top() + static_cast<float>(row) * (rowHeight + 5),
                                          columnWidth, rowHeight));
    }
  }
}

void PlayerView::preset(SkCanvas& c, Ui& ui, int index, const SkRect& r) {
  const auto slot = model_.preset(index);
  const bool unused = !slot.hasModules && slot.name == "Empty";
  const Color color = hex(kPresetHex[static_cast<std::size_t>(unused ? kPresetOrder[static_cast<std::size_t>(index % 16)] : std::clamp(slot.color, 0, 15))]);
  const bool active = model_.activePreset() && *model_.activePreset() == index;
  const SkRRect shape = rounded(r, theme::buttonCornerRadius);
  if (active) shadow(c, shape, opacity(color, 0.5f), 8);
  c.save();
  c.clipRRect(shape, true);
  if (active) {
    fillVertical(c, SkRRect::MakeRect(r), {color, opacity(color, 0.72f)});
    fillGradient(c, SkRRect::MakeRect(r), {r.centerX(), r.top()}, {r.centerX(), r.centerY()}, {{white(0.25f), 0}, {clear(), 1}});
  } else {
    fill(c, r, hex(0x10131a));
    fillGradient(c, SkRRect::MakeRect(r), {r.left(), r.top()}, {r.right(), r.bottom()}, {{opacity(color, 0.16f), 0}, {white(0.02f), 1}});
  }
  const SkRect led = SkRect::MakeLTRB(r.left() + 5, r.top() + 8, r.left() + 8, r.bottom() - 8);
  if (!active) shadow(c, capsule(led), color, 4);
  fill(c, capsule(led), active ? white(0.85f) : color);
  c.restore();
  stroke(c, shape, active ? color : opacity(color, 0.28f), 1);
  const std::string id = "preset." + std::to_string(index);
  if (ui.pressed(id)) fill(c, shape, white(0.1f));
  // HStack(spacing: 8) { "01"; nome } com .padding(.leading, 13).padding(.trailing, 6)
  char numberText[8];
  std::snprintf(numberText, sizeof numberText, "%02d", index % 16 + 1);
  const float numberWidth = textWidth(numberText, 11);
  TextStyle number;
  number.size = 11;
  number.align = Align::leading;
  number.color = active ? black(0.65f) : opacity(color, 0.9f);
  text(c, numberText, SkRect::MakeXYWH(r.left() + 13, r.top(), numberWidth + 2, r.height()), number);
  TextStyle name;
  name.size = 13;
  name.align = Align::leading;
  name.minScale = 0.6f;
  name.color = active ? black() : white(0.88f);
  text(c, unused ? "Preset" : slot.name, SkRect::MakeLTRB(r.left() + 13 + numberWidth + 8, r.top(), r.right() - 6, r.bottom()), name);
  const auto highlighted = copiedPreset_.isObject() ? selectedSlot_ : model_.activePreset();
  if (highlighted && *highlighted == index) rainbowBorder(c, ui, r, theme::buttonCornerRadius);
  ui.tap(id, r, [this, index] { selectSlot(index); }, [this, index] {
    selectedSlot_ = index;
    dialogs_.openPresetEditor(index);
  });
}

void PlayerView::selectSlot(int index) {
  selectedSlot_ = index;
  if (!copiedPreset_.isObject()) model_.recallPreset(index);
  else if (choosingPasteTarget_ && copiedFrom_ != index) requestPresetPaste(index);
}

void PlayerView::requestPresetPaste(int index) {
  choosingPasteTarget_ = false;
  pasteTarget_ = index;
  if (!model_.preset(index).hasModules) { paste(); return; }
  AlertOverlay alert;
  alert.title = "Substituir este preset?";
  alert.message = "O preset copiado ser\xC3\xA1 salvo na posi\xC3\xA7\xC3\xA3o selecionada.";
  alert.buttons.push_back({"Cancelar", AlertButton::Role::cancel, [this] { pasteTarget_.reset(); }});
  alert.buttons.push_back({"Colar", AlertButton::Role::destructive, [this] { paste(); }});
  alert_ = alert;
}

void PlayerView::cancelPresetCopy() {
  choosingPasteTarget_ = false;
  pasteTarget_.reset();
  copiedPreset_ = juce::var();
  copiedFrom_.reset();
  selectedSlot_.reset();
}

void PlayerView::paste() {
  if (!pasteTarget_ || !copiedPreset_.isObject()) return;
  model_.pastePreset(copiedPreset_, *pasteTarget_);
  cancelPresetCopy();
}

// MARK: teclado da tela

void PlayerView::performanceKeyboard(SkCanvas& c, Ui& ui, const SkRect& r) {
  // HStack(spacing: 5) { Pitch; Mod; teclado }
  expressionWheel(c, ui, SkRect::MakeXYWH(r.left(), r.top(), 44, r.height()), true);
  expressionWheel(c, ui, SkRect::MakeXYWH(r.left() + 49, r.top(), 44, r.height()), false);
  // Com a lateral aberta o teclado mostra C1–C6 (splitRange 36...96).
  keyboard(c, ui, SkRect::MakeLTRB(r.left() + 98, r.top(), r.right(), r.bottom()), compressed() ? 36 : kFullFirst, compressed() ? 96 : kFullLast);
}

void PlayerView::expressionWheel(SkCanvas& c, Ui& ui, const SkRect& r, bool spring) {
  const Color violet = hex(0x7c3aff), purple = hex(0xc04dff), pink = hex(0xff4fd8);
  const double value = spring ? model_.keyboardPitch() : model_.keyboardModulation();
  TextStyle title;
  title.size = 9;
  title.tracking = 1.2f;
  title.color = hex(0xd9b8ff);
  text(c, spring ? "PITCH" : "MOD", SkRect::MakeXYWH(r.left() - 4, r.top(), r.width() + 8, lineHeight(9)), title);
  const SkRect wheel = SkRect::MakeLTRB(r.left(), r.top() + lineHeight(9) + 3, r.right(), r.bottom());
  const float height = wheel.height();
  const float thumb = std::min(34.0f, height * 0.3f);
  const float travel = std::max(1.0f, height - thumb);
  const SkRRect shape = rounded(wheel, 8);
  c.save();
  c.clipRRect(shape, true);
  fillGradient(c, SkRRect::MakeRect(wheel), {wheel.left(), wheel.centerY()}, {wheel.right(), wheel.centerY()},
               {{hex(0x06030c), 0}, {hex(0x1a1030), 0.5f}, {hex(0x06030c), 1}});
  if (spring) {
    const float delta = static_cast<float>(value - 0.5) * height;
    if (std::abs(delta) > 0.01f) {
      const SkRect band = SkRect::MakeXYWH(wheel.left(), wheel.top() + (delta > 0 ? height / 2 - delta : height / 2), wheel.width(), std::abs(delta));
      shadow(c, SkRRect::MakeRect(band), opacity(purple, 0.7f), 6);
      fillGradient(c, SkRRect::MakeRect(band), {band.centerX(), band.top()}, {band.centerX(), band.bottom()}, {{pink, 0}, {purple, 0.5f}, {violet, 1}});
    }
    fill(c, SkRect::MakeXYWH(wheel.left(), wheel.top() + height / 2 - 0.75f, wheel.width(), 1.5f), opacity(purple, 0.85f));
  } else {
    const float filled = height * static_cast<float>(std::min(1.0, std::max(0.0, value)));
    if (filled > 0.01f) {
      const SkRect band = SkRect::MakeXYWH(wheel.left(), wheel.bottom() - filled, wheel.width(), filled);
      shadow(c, SkRRect::MakeRect(band), opacity(purple, 0.7f), 6);
      fillGradient(c, SkRRect::MakeRect(band), {band.centerX(), band.bottom()}, {band.centerX(), band.top()}, {{violet, 0}, {purple, 0.5f}, {pink, 1}});
    }
  }
  for (int line = 0; line < 12; ++line) {
    const float y = wheel.top() + (static_cast<float>(line) + 0.5f) * height / 12;
    fill(c, SkRect::MakeXYWH(wheel.left() + 6, y - 0.5f, wheel.width() - 12, 1), white(0.07f));
  }
  const SkRect knob = SkRect::MakeXYWH(wheel.left() + 2, wheel.top() + static_cast<float>(1 - value) * travel, wheel.width() - 4, thumb);
  const SkRRect knobShape = rounded(knob, 6);
  shadow(c, knobShape, black(0.6f), 3, 0, 2);
  fillVertical(c, knobShape, {hex(0x3b2a63), hex(0x160d29)});
  stroke(c, knobShape, opacity(hex(0xd9a6ff), 0.55f), 1);
  const SkRect mark = SkRect::MakeXYWH(knob.left() + 7, knob.top() + 3, knob.width() - 14, 2);
  shadow(c, capsule(mark), purple, 4);
  fill(c, capsule(mark), purple);
  TextStyle letter;
  letter.size = 13;
  letter.color = hex(0xf0d6ff);
  letter.shadowColor = purple;
  letter.shadowRadius = 4;
  text(c, spring ? "B" : "K", knob, letter);
  c.restore();
  stroke(c, shape, opacity(purple, 0.45f), 1);
  ui.drag(spring ? "wheel.pitch" : "wheel.mod", wheel, [this, wheel, thumb, travel, spring](const DragInfo& info) {
    if (info.phase == DragPhase::ended) {
      if (spring) model_.setKeyboardPitch(0.5);
      return;
    }
    const double next = std::min(1.0, std::max(0.0, 1.0 - (info.location.y() - wheel.top() - thumb / 2) / travel));
    if (spring) model_.setKeyboardPitch(next); else model_.setKeyboardModulation(next);
  });
}

void PlayerView::drawClassicKeys(SkCanvas& k, const KeyList& whites, const KeyList& blacks, const std::set<int>& held, int first, int last) {
  // Igual ao paintClassic do Swift: só degradês simples e contornos.
  for (const auto& [note, key] : whites) {
    const bool down = held.count(note) > 0;
    const SkRect body = key.makeInset(0.6f, 0.5f);
    if (down) fillGradient(k, SkRRect::MakeRect(body), {key.left(), body.centerY()}, {key.right(), body.centerY()},
                           {{hex(0x69f796), 0}, {hex(0x14a64a), 1}});
    else fillGradient(k, SkRRect::MakeRect(body), {key.left(), body.centerY()}, {key.right(), body.centerY()},
                      {{hex(0x050505), 0}, {hex(0x292929), 0.5f}, {hex(0x060606), 1}});
    stroke(k, SkRRect::MakeRect(body), hex(0x555555), 1);
    if (note % 12 == 0 || note == first || note == last) {
      TextStyle label;
      label.size = 9;
      label.align = Align::leading;
      label.color = hex(0xaaaaaa);
      text(k, noteName(note), SkRect::MakeXYWH(key.left() + 3, key.bottom() - 17, key.width(), lineHeight(9)), label);
    }
  }
  for (const auto& [note, key] : blacks) {
    SkRRect shape;
    const SkVector radii[4] = {{0, 0}, {0, 0}, {2, 2}, {2, 2}};
    shape.setRectRadii(key.makeInset(0.5f, 0), radii);
    fill(k, shape, held.count(note) > 0 ? hex(0x57d678) : hex(0xe6e6e6));
    stroke(k, shape, hex(0x555555), 0.8f);
  }
}

void PlayerView::drawKeys(SkCanvas& k, const SkRect& r, const std::vector<std::pair<int, SkRect>>& whites,
                          const std::vector<std::pair<int, SkRect>>& blacks, const std::set<int>& held, int first, int last) {
  const Color separator = hex(0x0b0614, 0.92f);
  for (const auto& [note, key] : whites) {
    const bool down = held.count(note) > 0;
    fillGradient(k, SkRRect::MakeRect(key), {key.centerX(), key.top()}, {key.centerX(), key.bottom()},
                 {{black(0.42f), 0}, {black(0.04f), 0.5f}, {white(0.10f), 0.9f}, {black(0.38f), 1}});
    if (down) fillGradient(k, SkRRect::MakeRect(key), {key.centerX(), key.top()}, {key.centerX(), key.bottom()},
                           {{hex(0xffd54a, 0.92f), 0}, {hex(0xff6a00, 0.95f), 0.55f}, {hex(0xff4300), 1}});
    fill(k, SkRect::MakeXYWH(key.right() - 0.75f, key.top(), 1.5f, key.height()), separator);
    if (note % 12 == 0 || note == first || note == last) {
      TextStyle label;
      label.size = 9;
      label.align = Align::leading;
      label.color = down ? hex(0x3a1000) : white(0.85f);
      text(k, noteName(note), SkRect::MakeXYWH(key.left() + 3, key.bottom() - 17, key.width(), lineHeight(9)), label);
    }
  }
  fillGradient(k, SkRRect::MakeRect(SkRect::MakeXYWH(r.left(), r.top(), r.width(), std::min(10.0f, r.height() * 0.08f))), {r.centerX(), r.top()},
               {r.centerX(), r.top() + std::min(10.0f, r.height() * 0.08f)}, {{black(0.55f), 0}, {black(0), 1}});
  for (const auto& [note, key] : blacks) {
    const bool down = held.count(note) > 0;
    const SkRect body = key.makeInset(0.5f, 0);
    SkRRect shape;
    const SkVector radii[4] = {{0, 0}, {0, 0}, {3, 3}, {3, 3}};
    shape.setRectRadii(body, radii);
    if (down) shadow(k, shape, hex(0xff5a00, 0.95f), 12);
    else shadow(k, shape, black(0.6f), 4, 0, 2);
    fill(k, shape, hex(down ? 0xff6a00 : 0x120a20));
    k.save();
    k.clipRRect(shape, true);
    if (down) {
      fillGradient(k, SkRRect::MakeRect(body), {body.centerX(), body.top()}, {body.centerX(), body.bottom()},
                   {{hex(0xffd54a), 0}, {hex(0xff6a00), 0.55f}, {hex(0xd61f0a), 1}});
    } else {
      fillGradient(k, SkRRect::MakeRect(body), {body.centerX(), body.top()}, {body.centerX(), body.bottom()},
                   {{hex(0x2c1d48), 0}, {hex(0x140b24), 0.7f}, {hex(0x07040d), 1}});
      const SkRect front = SkRect::MakeXYWH(body.left(), body.bottom() - body.height() * 0.13f, body.width(), body.height() * 0.13f);
      fillGradient(k, SkRRect::MakeRect(front), {front.centerX(), front.top()}, {front.centerX(), front.bottom()}, {{white(0.10f), 0}, {white(0.03f), 1}});
    }
    fill(k, SkRect::MakeXYWH(body.left() + body.width() * 0.18f, body.top() + 3, std::max(1.0f, body.width() * 0.1f), body.height() * 0.68f),
         white(down ? 0.35f : 0.10f));
    k.restore();
    stroke(k, shape, down ? hex(0xffb36b, 0.95f) : hex(0xc58cff, 0.35f), 0.8f);
  }
}

namespace {

const std::uint32_t kNeonCycle[] = {0x7c3aff, 0xc04dff, 0xff4fd8, 0xa855ff, 0x5b6cff, 0x8b3dff};

/// Degradê neon que anda devagar (uma largura a cada 16 s, sem emenda): duas voltas das seis cores.
sk_sp<SkShader> neonShader(const SkRect& r, float shift) {
  std::vector<SkColor4f> colors;
  for (int lap = 0; lap < 2; ++lap) for (auto value : kNeonCycle) colors.push_back(hex(value));
  colors.push_back(hex(kNeonCycle[0]));
  const SkPoint points[2] = {{r.left() + shift, r.centerY()}, {r.left() + shift + r.width() * 2, r.centerY()}};
  SkGradient gradient(SkGradient::Colors(SkSpan<const SkColor4f>(colors.data(), colors.size()), SkTileMode::kClamp),
                      SkGradient::Interpolation{SkGradient::Interpolation::InPremul::kYes});
  return SkShaders::LinearGradient(points, gradient);
}

float neonProgress(double time) { return static_cast<float>(std::fmod(time, 16.0) / 16.0); }

inline std::uint32_t mixPixel(std::uint32_t a, std::uint32_t b, unsigned t) {  // a*(1-t) + b*t, t em 0…255
  std::uint32_t out = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const unsigned ca = (a >> shift) & 0xff, cb = (b >> shift) & 0xff;
    out |= static_cast<std::uint32_t>((ca * (255 - t) + cb * t + 127) / 255) << shift;
  }
  return out;
}

inline std::uint32_t overPixel(std::uint32_t top, std::uint32_t bottom) {  // premultiplicado, top por cima
  const unsigned alpha = top >> 24;
  if (alpha == 255) return top;
  std::uint32_t out = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const unsigned ct = (top >> shift) & 0xff, cb = (bottom >> shift) & 0xff;
    out |= static_cast<std::uint32_t>(std::min(255u, ct + (cb * (255 - alpha) + 127) / 255)) << shift;
  }
  return out;
}

}  // namespace

void PlayerView::ensureKeysImage(const SkMatrix& matrix, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last) {
  // As teclas (sombras, divisões, nomes, pretas e as tocadas) ficam prontas numa imagem que só é
  // refeita quando muda a nota tocada ou o tamanho; a cada quadro só o neon é desenhado de novo.
  const auto& midi = model_.midiKeyboardNotes();
  std::set<int> down;
  for (int note = first; note <= last; ++note)
    if (fingerOn(note) || midi.count(note) > 0) down.insert(note);
  const float scale = matrix.getScaleX();
  const SkIRect pixels = matrix.mapRect(r).roundOut();
  if (keyboardKeys_ && keyboardKeysRect_ == pixels && keyboardKeysHeld_ == down && keyboardKeysScale_ == scale &&
      keyboardKeysRange_ == first * 1000 + last)
    return;
  // BGRA, o mesmo formato da memória da tela (o quadro rápido mistura os pixels direto).
  auto surface = SkSurfaces::Raster(workingInfo(pixels.width(), pixels.height()));
  if (!surface) return;
  SkCanvas& k = *surface->getCanvas();
  k.clear(SK_ColorTRANSPARENT);
  k.translate(static_cast<float>(-pixels.left()), static_cast<float>(-pixels.top()));
  k.concat(matrix);
  k.clipRRect(rounded(r, 6), true);
  drawKeys(k, r, whites, blacks, down, first, last);
  keyboardKeys_ = surface->makeImageSnapshot();
  keyboardKeysRect_ = pixels;
  keyboardKeysHeld_ = down;
  keyboardKeysScale_ = scale;
  keyboardKeysRange_ = first * 1000 + last;
}

void PlayerView::drawKeyboardLayer(SkCanvas& c, double time, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last) {
  SkPaint paint;
  paint.setAntiAlias(true);
  paint.setShader(neonShader(r, -r.width() * neonProgress(time)));
  c.drawRRect(rounded(r, 6), paint);
  const SkMatrix matrix = c.getTotalMatrix();
  ensureKeysImage(matrix, r, whites, blacks, first, last);
  if (keyboardKeys_) {
    c.save();
    c.resetMatrix();
    c.drawImage(keyboardKeys_, static_cast<float>(keyboardKeysRect_.left()), static_cast<float>(keyboardKeysRect_.top()));
    c.restore();
  }
}

bool PlayerView::fastKeyboardFrame(SkCanvas& c, double time, const SkRect& r, const KeyList& whites, const KeyList& blacks, int first, int last) {
  const SkMatrix matrix = c.getTotalMatrix();
  SkPixmap screen;
  if (!matrix.isScaleTranslate() || matrix.getTranslateX() != 0 || matrix.getTranslateY() != 0 || !c.peekPixels(&screen) ||
      screen.colorType() != kBGRA_8888_SkColorType)
    return false;
  const SkIRect pixels = matrix.mapRect(r).roundOut();
  if (pixels != keyboardBackgroundRect_ || keyboardBackground_.colorType() != kBGRA_8888_SkColorType ||
      !SkIRect::MakeWH(screen.width(), screen.height()).contains(pixels))
    return false;
  const int width = pixels.width(), height = pixels.height();
  const float scale = matrix.getScaleX();
  if (neonRect_ != pixels || neonStrip_.width() != width * 2 + 4) {
    // Uma linha do degradê parado (as duas voltas) e a cobertura do contorno arredondado.
    neonStrip_.allocPixels(workingInfo(width * 2 + 4, 1));
    {
      SkCanvas strip(neonStrip_);
      strip.translate(static_cast<float>(-pixels.left()), 0);
      strip.scale(scale, 1);
      SkPaint paint;
      paint.setShader(neonShader(r, 0));
      strip.drawPaint(paint);
    }
    neonCoverage_.allocPixels(SkImageInfo::MakeA8(width, height));
    neonCoverage_.eraseColor(SK_ColorTRANSPARENT);
    {
      SkCanvas mask(neonCoverage_);
      mask.translate(static_cast<float>(-pixels.left()), static_cast<float>(-pixels.top()));
      mask.concat(matrix);
      SkPaint paint;
      paint.setAntiAlias(true);
      mask.drawRRect(rounded(r, 6), paint);
    }
    neonFullLeft_.assign(static_cast<std::size_t>(height), width);
    neonFullRight_.assign(static_cast<std::size_t>(height), width);
    for (int y = 0; y < height; ++y) {
      const std::uint8_t* row = neonCoverage_.getAddr8(0, y);
      int left = 0;
      while (left < width && row[left] != 255) ++left;
      int right = width;
      while (right > left && row[right - 1] != 255) --right;
      neonFullLeft_[static_cast<std::size_t>(y)] = left;
      neonFullRight_[static_cast<std::size_t>(y)] = right;
    }
    neonRect_ = pixels;
  }
  ensureKeysImage(matrix, r, whites, blacks, first, last);
  SkPixmap keys;
  if (!keyboardKeys_ || keyboardKeysRect_ != pixels || !keyboardKeys_->peekPixels(&keys) || keys.colorType() != kBGRA_8888_SkColorType)
    return false;

  const int travel = static_cast<int>(std::lround(static_cast<double>(r.width() * scale) * neonProgress(time)));
  const int offset = std::max(0, std::min(neonStrip_.width() - width, travel));
  const std::uint32_t* strip = neonStrip_.getAddr32(offset, 0);
  for (int y = 0; y < height; ++y) {
    std::uint32_t* out = screen.writable_addr32(pixels.left(), pixels.top() + y);
    const std::uint32_t* key = keys.addr32(0, y);
    const int left = neonFullLeft_[static_cast<std::size_t>(y)], right = neonFullRight_[static_cast<std::size_t>(y)];
    // Dentro do contorno: teclas por cima do neon.
    for (int x = left; x < right; ++x) out[x] = overPixel(key[x], strip[x]);
    // Borda e cantos: o neon só cobre parte do pixel; o resto é o painel por baixo.
    if (left > 0 || right < width) {
      const std::uint8_t* coverage = neonCoverage_.getAddr8(0, y);
      const std::uint32_t* back = keyboardBackground_.getAddr32(0, y);
      auto edge = [&](int from, int to) {
        for (int x = from; x < to; ++x) out[x] = overPixel(key[x], mixPixel(back[x], strip[x], coverage[x]));
      };
      edge(0, left);
      edge(std::max(left, right), width);
    }
  }
  return true;
}

void PlayerView::releaseFingerNote(int source) {
  const auto found = fingerNotes_.find(source);
  if (found == fingerNotes_.end()) return;
  const FingerNote finger = found->second;
  fingerNotes_.erase(found);
  // Outro dedo ainda segura a mesma tecla: ela continua.
  for (const auto& [other, held] : fingerNotes_) if (held.note == finger.note && held.synth == finger.synth) return;
  if (finger.synth) model_.setSynthKeyboardNote(finger.note, false, 0);
  else model_.setKeyboardNote(finger.note, false, 0);
}

void PlayerView::releaseFingerNotes() {
  while (!fingerNotes_.empty()) releaseFingerNote(fingerNotes_.begin()->first);
}

void PlayerView::keyboard(SkCanvas& c, Ui& ui, const SkRect& r, int first, int last, bool synthOnly) {
  static const std::set<int> blackOffsets{1, 3, 6, 8, 10};
  auto isBlack = [](int note) { return blackOffsets.count(note % 12) > 0; };
  int whiteCount = 0;
  for (int note = first; note <= last; ++note) if (!isBlack(note)) ++whiteCount;
  const float whiteWidth = r.width() / static_cast<float>(std::max(1, whiteCount));
  const float blackWidth = whiteWidth * 0.62f;
  const float blackHeight = r.height() * 0.62f;
  KeyList whites, blacks;
  int whiteIndex = 0;
  for (int note = first; note <= last; ++note) {
    if (isBlack(note)) {
      blacks.push_back({note, SkRect::MakeXYWH(r.left() + static_cast<float>(whiteIndex) * whiteWidth - blackWidth / 2, r.top(), blackWidth, blackHeight)});
    } else {
      whites.push_back({note, SkRect::MakeXYWH(r.left() + static_cast<float>(whiteIndex) * whiteWidth, r.top(), whiteWidth, r.height())});
      ++whiteIndex;
    }
  }
  if (model_.liteMode()) {
    // Modo Lite: teclado antigo, sem o neon andando (nada de quadro a quadro); a tela redesenha
    // quando chega nota, como o resto.
    const auto& midi = model_.midiKeyboardNotes();
    std::set<int> down;
    for (int note = first; note <= last; ++note)
      if (fingerOn(note) || midi.count(note) > 0) down.insert(note);
    c.save();
    c.clipRect(r);
    fill(c, r, hex(0x000000));
    drawClassicKeys(c, whites, blacks, down, first, last);
    c.restore();
  } else {
  // O painel por baixo (só aparece nos cantos) é guardado quando esta área inteira está sendo
  // refeita; o quadro do neon redesenha só o teclado em cima dele, sem refazer a tela toda.
  const SkIRect pixels = c.getTotalMatrix().mapRect(r).roundOut();
  if (ui.paintRegion.contains(pixels)) {
    SkBitmap background;
    if (background.tryAllocPixels(workingInfo(pixels.width(), pixels.height())) &&
        c.readPixels(background.pixmap(), pixels.left(), pixels.top())) {
      keyboardBackground_ = background;
      keyboardBackgroundRect_ = pixels;
    }
  }
  drawKeyboardLayer(c, ui.time(), r, whites, blacks, first, last);
  // Anda ~3 pt por quadro: 30 Hz basta para ficar liso. Com menu ou aviso aberto por cima, o quadro
  // refaz a área do jeito normal.
  const bool fast = !keyboardBackground_.drawsNothing() && keyboardBackgroundRect_ == pixels && !menu_ && !alert_;
  if (fast) {
    ui.animate(r, 2, 0, [this, r, whites, blacks, first, last](SkCanvas& k, const Ui& now) {
      if (fastKeyboardFrame(k, now.time(), r, whites, blacks, first, last)) return;
      SkPaint copy;
      copy.setBlendMode(SkBlendMode::kSrc);
      k.save();
      k.resetMatrix();
      k.drawImage(keyboardBackground_.asImage(), static_cast<float>(keyboardBackgroundRect_.left()),
                  static_cast<float>(keyboardBackgroundRect_.top()), SkSamplingOptions(), &copy);
      k.restore();
      drawKeyboardLayer(k, now.time(), r, whites, blacks, first, last);
    });
  } else {
    ui.animate(r, 2, 0);
  }
  }

  // Mouse: a nota embaixo do ponteiro; arrastar passa de tecla em tecla. Velocity pela altura do toque.
  auto noteAt = [whites, blacks](SkPoint point) -> std::optional<std::pair<int, SkRect>> {
    for (const auto& entry : blacks) if (entry.second.contains(point.x(), point.y())) return entry;
    for (const auto& entry : whites) if (entry.second.contains(point.x(), point.y())) return entry;
    return std::nullopt;
  };
  ui.drag("keyboard", r, [this, noteAt, synthOnly](const DragInfo& info) {
    if (info.phase == DragPhase::ended) {
      releaseFingerNote(info.source);
      return;
    }
    const auto hit = noteAt(info.location);
    const auto finger = fingerNotes_.find(info.source);
    if (finger == fingerNotes_.end() ? !hit : hit && hit->first == finger->second.note) return;
    releaseFingerNote(info.source);
    if (hit) {
      fingerNotes_[info.source] = {hit->first, synthOnly};
      const float ratio = std::min(1.0f, std::max(0.0f, (info.location.y() - hit->second.top()) / std::max(1.0f, hit->second.height())));
      const int velocity = std::min(127, std::max(1, static_cast<int>(std::lround(1 + ratio * 126))));
      if (synthOnly) model_.setSynthKeyboardNote(hit->first, true, velocity);
      else model_.setKeyboardNote(hit->first, true, velocity);
    }
  });
}

}  // namespace bk
