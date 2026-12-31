#pragma once

// Estado do Bronze Keys desktop: a mesma sessão do app do Mac (native-session.json, formato do
// BronzeNativeSession do Swift) e as ações do player, portadas do BronzeNativeAppModel.swift.
// A sessão fica num juce::var: campos que esta versão ainda não usa continuam salvos como vieram.

#include <juce_core/juce_core.h>

#include "engine/EngineHost.h"
#include "model/AudioDecode.h"
#include "model/Catalog.h"
#include "model/Drummer.h"
#include "model/ModuleEngine.h"
#include "model/Vocoder.h"

#include <array>
#include <functional>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace bk {

namespace layout {
constexpr int moduleCount = 10;
// Posições do motor: 0-5, 8 e 9 são timbres (SF2), 6 é o Organ e 7 o Synth.
constexpr std::array<int, 10> moduleIDs{0, 1, 2, 3, 4, 5, 8, 9, 6, 7};
constexpr int bankCount = 4;
constexpr int slotsPerBank = 16;
constexpr int columns = slotsPerBank / 2;
inline bool isSampleModule(int index) { return index >= 0 && index < moduleCount && index != 6 && index != 7; }
inline int moduleNumber(int id) {
  for (int i = 0; i < 10; ++i) if (moduleIDs[static_cast<std::size_t>(i)] == id) return i + 1;
  return id + 1;
}
}  // namespace layout

/// BronzeModuleGain: 0 dB no topo do fader (valor 1), -36 dB perto do fim, -90 dB em 0.
struct ModuleGain {
  static constexpr double maximumValue = 1.0;
  static double decibels(double value) { return value <= 0 ? -90 : 36 * value - 36; }
};

/// O pedaço do BronzeModulePerformance que o player usa direto.
struct Performance {
  int input = -1, lowNote = 21, highNote = 108, octave = 0, polyphony = 70, outputStart = 0, outputCount = 2, mode = 0;
  int modulationMode = 1;  // 0 User, 1 LFO, 2 Tremolo, 3 Pan, 4 Wheel Rotary
  bool sustain = true, modulation = true, noSens = false, dualMono = false;
  std::optional<bool> pitchBend;
  bool pitchBendOn() const { return pitchBend.value_or(true); }
  int transpose = 0;
};

struct PresetSlot {
  std::string name = "Empty";
  int color = 0;
  bool hasModules = false;
};

/// Um SF2 salvo em UserSoundFonts/<UUID>/<arquivo>.sf2 (timbre da biblioteca ou do usuário).
struct UserFont {
  std::string key;   // "UUID/arquivo.sf2", o soundFontKey da sessão
  std::string path;  // caminho completo
  std::string name;  // nome do arquivo sem .sf2
  std::int64_t bytes = 0;
};

/// Download dos timbres da biblioteca (um por vez, em fila), como o do Mac.
struct DownloadStatus {
  std::string id, name;
  std::int64_t received = 0, expected = 0;
  int completed = 0, total = 0;
  bool installing = false;
  std::optional<double> fraction() const {
    if (expected <= 0) return std::nullopt;
    return std::clamp(static_cast<double>(received) / static_cast<double>(expected), 0.0, 1.0);
  }
  double overall() const {
    if (total <= 0) return 0;
    return std::clamp((completed + fraction().value_or(0)) / total, 0.0, 1.0);
  }
};

/// BronzeUserWorkspace.name: sem nulos nem espaços nas pontas, até 120 caracteres; vazio = `fallback`.
std::string cleanName(const std::string& value, const std::string& fallback);
/// BronzeUserMediaStore.validateKey: "UUID/arquivo.ext" com uma extensão de áudio.
bool validMediaKey(const std::string& key);

class CatalogDownloadJob;
class LibraryRequest;
class LoopDownloadJob;
class TrackLoader;
class MediaImporter;

class AppModel {
public:
  AppModel(EngineHost& engine, std::string resources, std::string dataDirectory);
  ~AppModel();

  /// Sessão salva (ou a de fábrica) aplicada ao motor.
  void start();
  /// 30 Hz: medidores, MIDI recebido e salvamento automático.
  void tick();
  std::function<void()> changed;  // pede redesenho da tela
  std::function<void()> live;     // só medidores, notas MIDI e acordes mudaram (redesenho parcial)

  // MARK: módulos
  bool moduleIsAvailable(int index) const;
  bool moduleReceivesNotes(int index) const;
  std::string moduleSoundName(int index) const;   // "+" quando vazio
  std::optional<std::uint32_t> moduleSoundTint(int index) const;
  Performance performance(int index) const;
  void editPerformance(int index, const std::function<void(juce::DynamicObject&)>& change);
  double fader(int index) const;
  void setModuleFader(int index, double value);

  // MARK: Settings do módulo (editor das páginas Envelope, EQ, efeitos…)
  enum class Part { envelope, tone, equalizer, reverb, delay, soundEffects, pulse, arpeggiator };
  /// Cópia de uma parte do módulo (o objeto Codable do Swift: BronzeEnvelope, BronzeTone…).
  juce::var modulePart(int index, Part part) const;
  /// Muda a parte, manda ao motor (volta como estava se ele recusar) e salva.
  void editModulePart(int index, Part part, const std::function<void(juce::DynamicObject&)>& change);
  /// Os padrões do timbre (catálogo) ou os de fábrica: BronzeModuleSettings do Mac.
  juce::var moduleDefaults(int index) const;
  /// Só os padrões do timbre (catálogo ou categoria dos timbres User); nada quando não há.
  std::optional<juce::var> timbreDefaults(int index) const;
  /// Reset da página Envelope, como o do Mac.
  void resetEnvelopePage(int index);
  /// Troca a parte inteira (Reset da página).
  void replaceModulePart(int index, Part part, const juce::var& value);
  static const char* partKey(Part part);
  /// Espectro do EQ (entrada e saída, 384 faixas cada, 0..1) lido a 30 Hz enquanto a página EQ
  /// do módulo está aberta; nada = parar de ler.
  void setSpectrumModule(std::optional<int> module, int drummerChannel = -1);
  const std::vector<float>& spectrum() const { return spectrum_; }
  /// Cópia do BronzeModulePerformance inteiro do módulo.
  juce::var performanceValue(int index) const;
  /// Troca o performance inteiro (Reset) e manda ao motor.
  void replacePerformance(int index, const juce::var& value);
  /// factory.performance ?? BronzeModulePerformance.initial(index): os valores do Reset das telas
  /// Velocity, Glide, Mod e Amp.
  juce::var performanceDefaults(int index) const;
  /// Velocity Global (workspace.globalVelocity): a curva e as posições dos cinco pontos.
  struct GlobalVelocity { std::vector<int> curve{0, 32, 64, 96, 127}; std::optional<std::vector<int>> inputs; bool saved = false; };
  GlobalVelocity globalVelocity() const;
  /// Muda a curva Global e leva a mudança a todos os módulos que estão em Global.
  void setGlobalVelocity(const GlobalVelocity& value);
  bool pedalNoiseAvailable(int index) const;
  bool releaseNoiseAvailable(int index) const;
  bool feltAvailable(int index) const;
  // MARK: Organ (Bronze B3)
  /// BronzeOrganRotary: velocidade (0 parado, 1 lento, 2 rápido), Slow/Fast em Hz, aceleração e profundidade.
  struct OrganRotary { int speed = 1; double slowHz = 1.12, fastHz = 7.75, rampSeconds = 1.2, depth = 1.0; };
  OrganRotary organRotary() const;
  bool organRotaryFast() const { return organRotary().speed == 2; }
  void setOrganRotary(const OrganRotary& value);
  void toggleOrganRotarySpeed();
  /// Drawbars do manual de cima (Upper) ou do de baixo (Lower), 0 a 8.
  std::array<int, 9> organDrawbars(bool lower) const;
  void setOrganDrawbar(bool lower, int index, int position);
  bool organCabinetEnabled() const;
  void toggleOrganCabinet();
  /// Map Keyboard: dispositivo que toca cada manual (-2 = o do módulo, 0 a 2 = MIDI 1 a 3).
  int organManualInput(bool lower) const;
  void setOrganManualInputs(int upper, int lower);
  /// Manuais do B3 na tela: cada um toca como o dispositivo dele.
  void setOrganManualNote(bool lower, int note, bool pressed, int velocity);
  /// O teclado de dentro da tela do Synth: toca só o Synth.
  void setSynthKeyboardNote(int note, bool pressed, int velocity);
  void releaseModuleScreenNotes();
  // MARK: Bronze Synth (módulo 7)
  /// BronzeCatSynthCatalog (CatSynth.json): presets de fábrica, cores, os 34 controles e as seções.
  struct SynthCatalog {
    struct Preset { std::string name; int color = 0; double holdMs = 0; std::vector<double> values; };
    struct Section { std::string name, tab; std::vector<int> indices; };
    struct Control {
      std::string name;
      double minimum = 0, maximum = 1, scale = 1;
      std::string unit;
      std::vector<std::string> choices;
      double quantize(double value) const;
    };
    std::vector<Preset> presets;
    std::vector<std::pair<std::string, std::uint32_t>> colors;
    std::vector<Control> controls;
    std::vector<Section> sections;
    int bankRevision = 1;
  };
  const SynthCatalog& synthCatalog() const { return synthCatalog_; }
  /// BronzeSynth: o patch de 34 valores, o Hold, os OSC desligados e o Glide Auto.
  struct Synth { std::vector<double> patch; double holdMs = 0; std::array<bool, 3> oscillatorsOff{}; bool glideAuto = false; };
  Synth synth() const;
  bool setSynth(const Synth& next);
  /// Attack/Hold/Decay/Sustain/Release do Amp Env: vão ao motor como o envelope do módulo 7.
  void setSynthEnvelope(double attackMs, double holdMs, double decayMs, double sustainDb, double releaseMs);
  int activeSynthPreset() const;
  std::string synthPresetName(int index) const;
  int synthPresetColor(int index) const;
  std::uint32_t synthColor(int color) const;
  std::string synthColorName(int color) const;
  void recallSynthPreset(int index);
  void resetSynthPreset(int index);
  void renameSynthPreset(int index, const std::string& name, int color);
  // MARK: Pads - Efects
  /// Pads contínuos: banco escolhido (Pads 1/Pads 2), o pad que toca e o filtro (Low/High Cut, 0..1).
  int selectedPadBank() const;
  void selectPadBank(int bank);
  bool isPadActive(int index) const;
  void togglePad(int index);
  double padFilter(bool low) const;
  void setPadFilter(bool low, double normalized);
  static std::string padFilterText(double normalized);
  /// BronzeUserFX: um efeito do banco (nome, arquivo importado, volume, cor e o modo).
  struct FXPad {
    std::string name = "Empty";
    std::optional<std::string> key;
    double gainDb = 0;
    int color = 0;
    std::optional<std::string> triggerMode, gateRelease;
    /// 0 one-shot, 1 toggle, 2 gate enquanto pressionado (o banco Church é sempre one-shot).
    int mode(int bank) const;
  };
  static constexpr int fxBankCount = 8;
  int fxBank() const;
  std::string fxBankName(int bank) const;
  FXPad fxPad(int bank, int index) const;
  bool isFXReady(int index) const;
  bool loadingFXBank() const { return loadingFXBank_; }
  bool importingMedia() const { return importingMedia_; }
  void selectFXBank(int bank);
  void setEffectPadGain(int bank, int index, double gain);
  void editFX(int bank, int index, const std::string& name, double gain, int color, const std::string& triggerMode,
              const std::string& gateRelease);
  void renameFXBank(int bank, const std::string& name);
  void importFX(const juce::File& file, int bank, int index);
  void triggerEffect(int index, bool pressed);
  void endEffectTouches();
  bool effectPressed(int index) const { return pressedEffects_.count(index) > 0; }
  /// O som do efeito está tocando (effectActivity do motor), lido a 30 Hz com a página aberta.
  bool effectActive(int index) const { return index >= 0 && index < 12 && effectLevels_[static_cast<std::size_t>(index)]; }
  void setPadsPageVisible(bool visible);
  /// Learn Note do efeito: a nota do canal 10 mapeada para ele.
  std::optional<int> fxNoteMapping(int bank, int index) const;
  void clearFXMapping(int bank, int index);
  void toggleModuleEnabled(int index);
  void toggleModuleSolo(int index);
  std::optional<int> soloModule() const { return solo_; }
  void learnRange(int module, bool low);
  void resetRange(int module);
  std::optional<int> rangeLearnModule() const { return rangeLearnModule_; }
  bool rangeLearnLow() const { return rangeLearnLow_; }
  std::array<double, 2> moduleLevel(int index) const { return moduleLevels_[static_cast<std::size_t>(index)]; }

  // MARK: mixer e transporte
  double mixerLevel(int bus) const;
  bool mixerEnabled(int bus) const;
  void setMixerLevel(int bus, double value);
  int globalOctave() const;
  int globalTranspose() const;
  bool globalMono() const;
  void shiftGlobalPitch(int octave, int transpose);
  void toggleGlobalMono();
  double outputLevel(int bus) const { return outputLevels_[static_cast<std::size_t>(bus)]; }
  double tempo() const { return tempo_; }
  void setTempo(double value);
  void tapTempo();
  bool metronomeEnabled() const { return metronomeEnabled_; }
  void toggleMetronome();
  /// Com a playlist de loops ou um loop tocando o metrônomo não liga (o player mostra o aviso "Metrônomo").
  bool metronomeBlocked() const { return loopPlaylistSelected() || (loopPlaying_ && selectedLoop_ && selectedLoop_->isLoop); }
  int numerator() const { return numerator_; }
  int denominator() const { return denominator_; }
  void setTimeSignature(int numerator, int denominator);
  bool metronomeAccent() const;
  bool metronomeDoubleTime() const;
  int metronomeClickSound() const;
  void setMetronomeOptions(bool accent, bool doubleTime);
  void selectMetronomeClick(int sound);
  void panic();
  // Settings
  int compatibilityMode() const;                 // 0 Desligado, 1 CC 91, 2 PC Sy, 3 Learn Note
  void setCompatibilityMode(int mode);
  bool seamlessPresets() const;
  void setSeamlessPresets(bool enabled);
  bool liteMode() const;
  void setLiteMode(bool enabled);
  int routeStart(int bus) const;
  int routeCount(int bus) const;
  void setMixerRoute(int bus, int start, int count);
  /// O motor foi refeito (outra taxa de amostragem): manda a sessão inteira de novo.
  void engineRebuilt();
  std::optional<int> cpuPercent() const { return cpu_; }
  std::optional<int> memoryPercent() const { return memory_; }

  // MARK: presets
  int presetBank() const { return presetBank_; }
  std::optional<int> activePreset() const { return activePreset_; }
  PresetSlot preset(int index) const;
  std::string presetBankName(int bank) const;
  void selectPresetBank(int bank);
  void recallPreset(int index);
  /// Cópia do preset (void quando ele está vazio). O ativo é salvo antes, como no Mac.
  juce::var copyPreset(int index);
  void pastePreset(const juce::var& preset, int index);
  void savePreset(int index, const std::string& name, int color);
  void renamePreset(int index, const std::string& name, int color);
  void renamePresetBank(int bank, const std::string& name);
  bool isApplyingSnapshot() const { return applying_; }
  bool persistenceAvailable() const { return persistenceAvailable_; }
  /// Copiar banco: os 16 presets, o nome e os faders do banco (BronzeBankClipboard).
  juce::var copyBank(int bank);
  void pasteBank(const juce::var& copy, int bank);
  /// Salvar nos Favoritos (Favorites › Presets): devolve a mensagem que a tela mostra.
  std::string savePresetFavorite(int index);

  // Favorites da biblioteca: módulos salvos (o timbre com todos os ajustes) e presets inteiros.
  struct Favorite {
    std::string id, name;
    juce::var data;  // o módulo (moduleFavorites) ou o preset (presetFavorites)
  };
  struct FavoriteSection {
    std::string name;
    std::optional<std::uint32_t> color;  // sem cor: os SF2 do User
    std::vector<Favorite> items;
  };
  std::vector<Favorite> moduleFavorites() const;
  std::vector<Favorite> presetFavorites() const;
  /// "001 - Timbre": numerados na ordem em que foram salvos.
  static std::string favoriteLabel(int position, const std::string& name);
  std::string moduleFavoriteLabel(const Favorite& favorite) const;
  std::string presetFavoriteLabel(const Favorite& favorite) const;
  /// Os favoritos separados pela categoria do timbre (Premium junto com a categoria da mesma cor), User no fim.
  std::vector<FavoriteSection> favoriteSections() const;
  /// Selo do favorito: a pasta do timbre (Pro, Premium...) ou User.
  std::string favoriteOrigin(const Favorite& favorite) const;
  /// Salva o módulo (1 a 6, com timbre) em Favorites; vazio = o nome do timbre.
  bool saveModuleFavorite(int module, const std::string& name);
  void removeModuleFavorite(const std::string& id);
  void removePresetFavorite(const std::string& id);
  /// O timbre e os ajustes voltam para o módulo (o volume e o ON/OFF ficam). Falha: controlError.
  bool applyModuleFavorite(const std::string& id, int module);
  /// O preset favorito entra no preset que está tocando (nome, cor e módulos). Falha: controlError.
  bool applyPresetFavorite(const std::string& id);
  /// Banco anterior (-1) ou próximo (+1), dando a volta.
  void stepPresetBank(int direction);
  /// BronzeBankFaderMode: 0 Default, 1 Master (volumes do banco), 2 Remap (mapeamentos por preset).
  int bankFaderMode(int bank) const;
  void setBankFaderMode(int bank, int mode);

  // MARK: MIDI Learn (BronzeMIDISettings: controls e notes)
  /// BronzeCCMapping: CC, Program Change (presets e bancos) ou nota (presets no Modo Learn Note).
  struct CCMapping {
    std::string device;
    int channel = 0, controller = 0;
    double minimum = 0, maximum = 1;
    bool inverted = false, program = false, note = false;
    std::optional<int> bankMSB, bankLSB;
    std::string label() const;
    double normalized(int value) const;
  };
  std::optional<CCMapping> controlMapping(const std::string& target) const;
  /// Nota (canal 10) aprendida para "note:<tipo>:<banco>:<item>" (1 pad, 2 efeito).
  std::optional<int> noteMapping(const std::string& target) const;
  /// Nome do alvo (título do Learn); vazio quando ele não está na lista do Mac.
  std::string midiTargetName(const std::string& target) const;
  static bool midiTargetContinuous(const std::string& target);
  /// O Learn aberto: o que chegar do teclado fica como candidato até o OK.
  void beginMidiLearn(const std::string& target);
  void cancelMidiLearn();
  void commitMidiLearn(const std::string& target, double minimum, double maximum, bool inverted);
  void clearMidiMapping(const std::string& target);
  std::optional<CCMapping> learnCandidate() const { return learnCandidate_; }
  std::optional<int> learnNoteCandidate() const { return learnNoteCandidate_; }
  const std::string& midiLearnMessage() const { return learnMessage_; }
  /// O valor que o CC mapeado dá ao alvo num ponto do curso (dB, Hz, ms…), para o mínimo e o máximo.
  std::string mappedControlText(const std::string& target, double normalized) const;

  // MARK: teclado da tela
  void setKeyboardNote(int note, bool pressed, int velocity);
  const std::set<int>& midiKeyboardNotes() const { return midiNotes_; }
  double keyboardPitch() const { return pitch_; }
  double keyboardModulation() const { return modulation_; }
  void setKeyboardPitch(double normalized);
  void setKeyboardModulation(double normalized);
  std::string chordDisplay() const { return chord_; }

  // MARK: biblioteca (SF2)
  const Catalog& catalog() const { return catalog_; }
  bool libraryUnlocked() const { return libraryUnlocked_; }
  bool canAccess(const CatalogSound& sound) const { return libraryUnlocked_ || catalog_.isFree(sound.id); }
  const std::vector<UserFont>& userFonts() const { return userFonts_; }
  std::vector<const UserFont*> userOnlyFonts() const;
  std::int64_t userOnlyBytes() const;
  const UserFont* fontForKey(const std::string& key) const;
  const UserFont* catalogFont(const std::string& soundID) const;
  bool catalogNeedsUpdate(const CatalogSound& sound) const;
  const UserFont* moduleFont(int index) const;
  const CatalogSound* catalogSound(int index) const;
  /// Coloca o SF2 no módulo (os padrões do catálogo entram quando a categoria muda). `vocoder`: o timbre vira o
  /// som do Vocoder que está no módulo (aba Biblioteca dele); sem isso, ele entra no lugar do Vocoder.
  bool selectSoundFont(int module, const std::string& key, const CatalogSound* sound, bool vocoder = false);
  /// Clean: tira o timbre do módulo e desliga o módulo.
  void clearSoundFont(int module);
  /// Add SF2: copia para UserSoundFonts/<UUID>/ e coloca no módulo.
  bool importSoundFont(int module, const juce::File& file);
  void removeUserFont(const std::string& key);
  void removeCatalogSounds(const std::vector<const CatalogSound*>& sounds);
  static constexpr int lockedUserFontLimit = 10;
  bool userFontLimitReached() const { return !libraryUnlocked_ && static_cast<int>(userOnlyFonts().size()) >= lockedUserFontLimit; }
  void downloadCatalogSounds(const std::vector<const CatalogSound*>& sounds);
  void cancelCatalogDownload();
  std::optional<DownloadStatus> downloadStatus() const { return download_; }
  bool downloadQueued(const std::string& soundID) const;
  std::string downloadError() const { return downloadError_; }
  std::optional<std::string> downloadedSoundID() const { return downloadedSoundID_; }
  void clearDownloadHighlight() { downloadedSoundID_.reset(); }
  /// Desbloqueio pelo e-mail e CPF da compra (mesmo servidor do Mac). done(ok, mensagem) volta na thread da tela.
  void unlockLibrary(const std::string& email, const std::string& cpf, std::function<void(bool, std::string)> done);
  bool libraryRequestRunning() const { return request_ != nullptr; }
  std::string controlError;  // erro da última ação da biblioteca (mostrado num alerta)
  std::function<void()> libraryChanged;  // download andou: redesenha a biblioteca

  // MARK: aparência (Config)
  std::uint32_t appearanceBackground() const { return background_; }
  std::uint32_t appearanceModules() const { return modulesColor_; }
  std::uint32_t appearanceFader() const { return faderColor_; }
  struct ModuleView { bool keyRange = true, octave = true, hold = true, modulation = true; };
  ModuleView moduleView() const { return moduleView_; }
  /// Guardados no ui.settings deste computador (UserDefaults bronze.appearance.* no Mac), fora da sessão.
  void setAppearanceBackground(std::uint32_t color) { background_ = color & 0xFFFFFF; }
  void setAppearanceModules(std::uint32_t color) { modulesColor_ = color & 0xFFFFFF; }
  void setAppearanceFader(std::uint32_t color) { faderColor_ = color & 0xFFFFFF; }
  void setModuleView(ModuleView view) { moduleView_ = view; }

  // MARK: playlist e transporte (BronzeUserWorkspace: playlists, libraryTracks, selectedPlaylist…)
  static constexpr const char* libraryPlaylistID = "00000000-0000-0000-0000-000000000001";
  static constexpr const char* myRecordPlaylistID = "00000000-0000-0000-0000-000000000002";
  static constexpr const char* loopsPlaylistID = "00000000-0000-0000-0000-000000000003";
  static bool isFixedPlaylist(const std::string& id) { return id == myRecordPlaylistID || id == loopsPlaylistID; }
  /// BronzeUserTrack: música importada (UserMedia/<UUID>/<arquivo>).
  struct Track { std::string id, name, key; };
  /// BronzeUserPlaylist.
  struct Playlist {
    std::string id, name;
    bool isLoop = false, repeatEnabled = false, autoAdvance = false;
    int numerator = 4, denominator = 4;
    std::vector<Track> tracks;
  };
  /// BronzePlaylistSidebarSettings: o set da lateral ("all", "bundled" ou o id da playlist) e o repeat/Auto da All.
  struct PlaylistSidebar { std::string scope = "all"; bool repeatEnabled = false, autoAdvance = false; };
  /// BronzePlaylistBlock: faixa com nome que separa as músicas na lateral.
  struct SidebarBlock { std::string id, scope, name; };
  /// Linha de música da lateral: a música e a playlist dela (na All, a biblioteca).
  struct SidebarTrack { std::string playlistID; Track track; };
  /// Loop do R2 (BronzeLoops/r2-loops.json).
  struct CatalogLoop { std::string key, name; std::int64_t size = 0; };
  std::vector<Playlist> playlists() const;
  /// All: as músicas da biblioteca e as das playlists do usuário, sem repetir arquivo.
  std::vector<Track> allLibraryTracks() const;
  /// A playlist (a All é montada na hora); nada quando não existe.
  std::optional<Playlist> playlist(const std::string& id) const;
  std::string selectedPlaylistID() const;
  std::optional<Playlist> selectedUserPlaylist() const { return playlist(selectedPlaylistID()); }
  PlaylistSidebar playlistSidebar() const;
  bool loopPlaylistSelected() const;
  /// A playlist do set da lateral (nada na All).
  std::optional<Playlist> sidebarPlaylist(const std::string& scope) const;
  /// As músicas do set da lateral; na All (ou num set que não existe mais), a biblioteca na ordem arrumada.
  std::vector<SidebarTrack> sidebarTracks(const std::string& scope) const;
  std::vector<SidebarBlock> sidebarBlocks(const std::string& scope) const;
  /// Músicas e blocos na ordem da lateral (o que não está na ordem vai no fim).
  std::vector<std::string> sidebarItems(const std::string& scope) const;
  /// A lateral abriu: cria a configuração dela se ainda não existe (onAppear do Mac).
  void preparePlaylistSidebar();
  void setSidebarScope(const std::string& scope);
  void toggleSidebarRepeat();
  void toggleSidebarAuto();
  void addSidebarBlock();
  void renameSidebarBlock(const std::string& id, const std::string& name);
  void deleteSidebarBlock(const std::string& id);
  /// Arrastar no Edit: a linha `source` vai para o lugar de `destination`.
  void moveSidebarItem(const std::string& source, const std::string& destination);
  void selectPlaylist(const std::string& id, bool preserveSidebarScope = false);
  void selectUserTrack(const std::string& trackID, bool autoplay = false);
  void toggleLoopPlayback();
  void seekLoop(double seconds);
  void importTracks(const juce::Array<juce::File>& files, const std::string& playlistID);
  void savePlaylist(const std::string& id, const std::string& name, bool loop, const std::set<std::string>& trackIDs);
  void deletePlaylist(const std::string& id);
  void removeTrack(const std::string& trackID, const std::string& playlistID);
  void removeLibraryTrack(const std::string& trackID);
  /// Loops do R2 que ainda não foram baixados, na ordem do catálogo.
  std::vector<CatalogLoop> pendingCatalogLoops() const;
  bool loopDownloading(const std::string& key) const { return loopJobs_.count(key) > 0; }
  void downloadCatalogLoop(const CatalogLoop& item);
  void deleteCatalogLoop(const std::string& trackID);
  bool loopClickEnabled() const;
  void setLoopClickEnabled(bool enabled);
  std::optional<std::string> selectedLoopName() const { return selectedLoop_ ? std::optional<std::string>(selectedLoop_->name) : std::nullopt; }
  std::optional<std::string> selectedTrackID() const { return selectedLoop_ ? std::optional<std::string>(selectedLoop_->trackID) : std::nullopt; }
  bool hasSelectedLoop() const { return selectedLoop_.has_value(); }
  bool loadingLoop() const { return loadingLoop_; }
  bool loopPlaying() const { return loopPlaying_; }
  double loopDuration() const { return loopDuration_; }
  double trackClock() const { return loopPosition_; }
  /// Mensagem da playlist (alerta "Playlist" do Mac); a tela mostra e limpa.
  std::string playlistError;

  // MARK: REC (BronzeNativeAppModel.swift, MARK: Rec): WAV L/R do motor na playlist My Record.
  struct RecordSource { int bit; const char* name; const char* detail; };
  /// BronzeRecordingSupport.sources: Playlist, Pads, Efects, Click e Módulos.
  static const std::array<RecordSource, 5>& recordSourceList();
  /// Bits das fontes ligadas na Config Rec (padrão: todas).
  int recordSources() const;
  void setRecordSource(int bit, bool enabled);
  /// "Playlist, Pads, …" das fontes ligadas (o texto do "Armar gravação?").
  std::string recordSourceNames() const;
  /// REC só existe para quem tem a biblioteca desbloqueada.
  bool recordingAvailable() const { return libraryUnlocked_; }
  bool recording() const { return recording_; }
  /// "Rec - 001", "Rec - 002"… (o próximo número livre em My Record).
  std::string nextRecordingName() const;
  /// Gravação parada esperando o nome (a chave do arquivo em UserMedia).
  const std::optional<std::string>& recordingToName() const { return recordingToName_; }
  void startRecording();
  void stopRecording();
  /// REC mapeado no MIDI: arma e para direto, sem a confirmação da tela.
  void toggleRecordingFromMIDI();
  void saveRecording(const std::string& key, const std::string& name);
  void deleteRecording(const std::string& trackID);
  /// Exportar (WAV ou MP3 · 320 kbps): prepara o arquivo e entrega pelo takeReadyExport(); origin é a linha que pediu.
  void exportRecording(const std::string& trackID, bool mp3, const std::string& origin);
  std::optional<std::string> recordingExportBusy() const;
  // CAM: o áudio do motor (as fontes da Config Rec) num WAV para o vídeo.
  bool startCameraAudio(const juce::File& file);
  void stopCameraAudio();
  bool cameraAudioRunning() const;
  /// Com o CAM aberto, o REC mapeado no MIDI liga e desliga o vídeo.
  std::function<void()> cameraRecordToggle;

  // MARK: Bronze Drummer (BronzeDrummer.swift): kit de cada módulo, presets, pacote adicional e o motor.
  static constexpr const char* drummerName = "Bronze Drummer";
  /// Fotos das peças e do kit: primeiro a pasta baixada (dados/BronzeDrummer), depois a do app.
  juce::File drummerImageFile(const std::string& name) const;
  static constexpr std::uint32_t drummerColor = 0xcd7f32;
  /// O Drummer só funciona com a biblioteca desbloqueada; bloqueada, o kit fica guardado mas não toca.
  bool isDrummer(int index) const;
  /// O kit do módulo (nullptr = sem kit).
  const drummer::Kit* drummerKit(int index) const;
  /// Muda o kit: grava quando a mão para e manda ao motor o que mudou.
  void editDrummerKit(int index, const std::function<void(drummer::Kit&)>& change);
  /// Um canal só: volume, Pan, envelope e efeitos vão ao motor sem refazer os mapas e as outras peças.
  void editDrummerChannel(int index, int channel, const std::function<void(drummer::Channel&)>& change);
  /// Coloca o Bronze Drummer no módulo: o último kit salvo dele, ou o Bronze Kit de fábrica.
  void selectBronzeDrummer(int index);
  bool drummerHasChanges(int index) const;
  void saveDrummer(int index);
  /// Toca a peça pela tela (a abertura do hihat segue o pedal quando `fixed` é nada).
  bool playDrummerPiece(int module, int channel, int velocity = 100, std::optional<drummer::Articulation> fixed = std::nullopt);
  drummer::Articulation drummerHihatArticulation(int module) const;
  DrummerRealtime::Stage drummerPedalStage(int module) const;
  /// Última batida (a aba Kit acende a peça).
  struct DrummerHit { int module = -1, channel = -1, velocity = 0; drummer::Articulation articulation = drummer::Articulation::normal; std::uint64_t serial = 0; double time = 0; };
  const DrummerHit& lastDrummerHit() const { return drummerHit_; }
  // Presets dos parâmetros (Kit, Map, Envelope, EQ, Compressor, Reverb, Delay) do usuário.
  std::vector<drummer::Preset> drummerPresets(drummer::PresetKind kind) const;
  bool drummerPresetExists(const std::string& name, drummer::PresetKind kind) const;
  /// "Criar outro": o mesmo nome com o próximo sufixo livre (Preset - EQ 001 → 002…).
  std::string nextDrummerPresetName(const std::string& name, drummer::PresetKind kind) const;
  /// Salvar com um nome que já existe substitui o preset antigo.
  void storeDrummerPreset(drummer::Preset preset);
  void deleteDrummerPreset(const std::string& id);
  // Pacote adicional (SF2 e WAV do R2, pasta 22-Bronze Drummer).
  bool drummerPackInstalled() const;
  std::int64_t drummerPackMissingBytes() const;
  std::int64_t drummerPackTotalBytes() const { return drummer::catalog().totalBytes(); }
  bool drummerPackDownloading() const;
  std::int64_t drummerPackDone() const;
  const std::string& drummerPackMessage() const { return drummerPackMessage_; }
  void startDrummerPack(std::function<void()> finished);
  void cancelDrummerPack();
  /// Tela do Drummer aberta (ou fechada): os medidores seguem o módulo e as peças são conferidas de novo.
  void setDrummerScreen(std::optional<int> module);
  std::optional<int> drummerScreen() const { return drummerScreen_; }
  /// Medidores do mixer do Drummer aberto: canais 0-12 e o Master (13).
  const std::array<std::array<double, 2>, 14>& drummerLevels() const { return drummerLevels_; }
  // Captura do Edit Map: a última nota ou CC tocado desde que a captura começou.
  void startDrummerCapture();
  void stopDrummerCapture();
  const std::optional<drummer::Mapping>& drummerCaptured() const { return drummerCaptured_; }

  // MARK: Vocoder (BronzeVocoder.swift): a voz da entrada molda o som do módulo.
  bool isVocoder(int index) const;
  /// Os ajustes do módulo (os iniciais quando ele não tem Vocoder).
  Vocoder vocoder(int index) const;
  /// Põe o Vocoder no módulo, no lugar do timbre ou do Drummer.
  void selectVocoder(int index);
  void editVocoder(int index, const std::function<void(Vocoder&)>& change);
  /// O som de um preset do Bronze Synth vira a onda do Vocoder.
  void setVocoderSynth(int index, int preset);
  /// Categorias da aba Biblioteca do Vocoder: Synth, Synth Pad e Lead.
  std::vector<const CatalogCategory*> vocoderCategories() const;
  /// Voz e bandas do Vocoder aberto no Settings, lidas a 30 Hz.
  struct VocoderLevels { double voice = 0; bool open = false; std::array<double, 32> bands{}; };
  void setVocoderScreen(std::optional<int> module);
  const VocoderLevels& vocoderLevels() const { return vocoderLevels_; }
  /// O microfone está bloqueado na privacidade do sistema.
  bool voiceInputDenied() const { return voiceInputDenied_; }
  static void openMicrophoneSettings();

  // MARK: backup e Export preset/banco (BronzePortableBackup do Mac: o mesmo ZIP do Mac, iPad e Android)
  /// Exportar backup: monta o ZIP numa pasta temporária (botões desligados enquanto isso); depois
  /// takeReadyExport() entrega o arquivo para o painel Salvar, como o fileExporter do Mac.
  void exportBackup(const juce::var& computerState);
  /// Export preset / Exportar banco: os presets com todos os ajustes e os SF2 do usuário, sem MIDI.
  void exportPresetTransfer(bool bank, int index);
  struct ReadyExport {
    enum class Kind { backup, transfer, recording };
    juce::File file;
    Kind kind = Kind::backup;
  };
  std::optional<ReadyExport> takeReadyExport();
  /// Depois do painel Salvar (salvo ou cancelado): apaga a pasta temporária.
  void finishExport(const juce::File& file);
  /// O texto do "Importar backup?"; nullopt quando o arquivo não serve (backupMessage explica).
  std::optional<std::string> inspectBackup(const juce::File& source);
  void importBackup(const juce::File& source);
  /// Android: os dados do app antigo que a abertura deixou na pasta `migration` (depois do start()).
  void adoptMigration();
  /// O texto do "Importar preset?"/"Importar banco?" e se dá para importar; nullopt quando o arquivo não serve.
  std::optional<std::pair<std::string, bool>> inspectPresetTransfer(const juce::File& source, bool bank, int index);
  void importPresetTransfer(const juce::File& source, bool bank, int index);
  bool backupBusy() const { return backupWork_ != nullptr && !backupTransfer_; }
  bool presetTransferBusy() const { return backupWork_ != nullptr && backupTransfer_; }
  std::string backupMessage, presetTransferMessage;
  /// Depois do Importar backup: o que fica no computador e não na sessão (View dos módulos e da biblioteca, CAM).
  std::function<void(const juce::var& state)> backupRestored;

private:
  // Vocoder
  std::shared_ptr<int> alive_ = std::make_shared<int>(0);
  std::array<std::vector<double>, layout::moduleCount> sentVocoders_{};  // o que o motor já tem de cada um
  bool voiceInputOpen_ = false, voiceInputDenied_ = false, voiceInputAsking_ = false;
  double voiceDeniedCheck_ = 0;
  std::optional<int> vocoderScreen_;
  VocoderLevels vocoderLevels_;
  void syncVocoderEngine();
  /// Módulo vindo de um arquivo: o Vocoder dele (ou o do Android/Windows, em settings.vocoder) entra conferido.
  void adoptVocoder(juce::var& module, const juce::var& settings, int index) const;
  void updateVoiceInput();
  bool pollVocoder(double elapsed);
  // Bronze Drummer
  struct DrummerEngine;
  std::shared_ptr<DrummerEngine> drummerEngine_;
  std::map<int, drummer::Kit> drummerKits_, drummerSavedKits_;
  std::vector<drummer::Preset> drummerPresets_;
  double drummerSaveAt_ = 0;
  /// Resposta do drummerHasChanges já calculada (comparar dois kits inteiros a cada quadro pesava no arraste).
  struct DrummerChanges { bool dirty = false, value = false; };
  mutable std::map<int, DrummerChanges> drummerChanges_;
  std::optional<int> drummerScreen_;
  std::array<std::array<double, 2>, 14> drummerLevels_{};
  DrummerHit drummerHit_;
  std::map<int, DrummerRealtime::Stage> drummerStages_;
  bool drummerCapturing_ = false;
  std::optional<drummer::Mapping> drummerCaptured_;
  std::string drummerPackMessage_;
  int spectrumDrummerChannel_ = -1;
  void loadDrummer();
  /// Motor novo: nada do Drummer foi mandado a ele ainda.
  void resetDrummerEngine();
  void saveDrummerKits(bool saved);
  void saveDrummerPresets();
  void removeDrummerKit(int index);
  /// Um SF2 no módulo tira o Bronze Drummer dele.
  void pruneDrummerKits();
  void refreshDrummerRealtime();
  void syncDrummerEngine();
  void syncDrummer(int module, const drummer::Kit& kit, int only = -1);
  void pollDrummer();
  void receiveDrummerMidi(int type, int channel, int data1, int data2);
  juce::File drummerFile(const char* name) const;
  juce::File drummerPackFolder() const;
  juce::var drummerBackupState() const;
  bool restoreDrummer(const juce::var& state);
  bool recording_ = false;
  std::string recordingKey_;
  std::optional<std::string> recordingToName_;
  struct RecordingExportWork;
  std::shared_ptr<RecordingExportWork> recordingExport_;
  void finishRecording(std::optional<double> seconds);
  void pollRecording();
  void pollRecordingExport();
  struct BackupWork;
  std::shared_ptr<BackupWork> backupWork_;
  bool backupTransfer_ = false;
  std::optional<ReadyExport> readyExport_;
  void pollBackup();
  void continueBackupImport();
  void continueTransferImport();
  juce::var restoredBackupSession(BackupWork& work, std::vector<std::string>& skipped);
  void adoptImportedSession(const juce::var& session);
  juce::var& modules();
  juce::var& moduleVar(int index);
  juce::DynamicObject& performanceObject(int index);
  juce::var factoryModule(int index) const;
  juce::var defaultSession() const;
  void loadSession();
  void applyAll();
  void scheduleSave();
  void saveNow();
  juce::DynamicObject& workspace();
  juce::DynamicObject& mixerObject();
  void loadSynthCatalog();
  Synth synthFrom(const juce::var& stored) const;
  static juce::var synthVar(const Synth& synth);
  static juce::var synthEnvelope(const Synth& synth);
  bool validSynth(const Synth& synth) const;
  juce::Array<juce::var>& synthPresetsArray();
  juce::var factorySynthPreset(int index) const;
  juce::var synthPreset(int index) const;
  static bool synthPresetHasSound(const juce::var& preset);
  void storeActiveSynth(const Synth& sound);

  bool sendPerformance(int index);
  void applyModuleActivation();
  void applyModuleSettings(int index);
  void applySnapshot(const juce::var& modulesValue);
  void applyMixer();
  void applyMetronome(bool restart);
  void applyOrganFactoryDefaults();
  void applyOrganManualInputs();
  void setModuleScreenNote(std::uint8_t input, int note, bool pressed, int velocity);
  // Pads - Efects
  juce::Array<juce::var>& fxBanksArray();
  juce::var fxBanksValue() const;
  void editFXPad(int bank, int index, const std::function<void(juce::DynamicObject&)>& change);
  void applyPerformanceMappings();
  void loadBundledEffects();
  void loadSelectedFXBank();
  void receiveEffects();
  juce::File userMediaDirectory() const;
  juce::Array<juce::var>& presetsArray();
  bool bankSharesVolumes(int bank) const;
  std::vector<double> bankVolumes(int bank) const;
  juce::var modulesForSavingPreset(int index);
  void storeActivePreset();
  void recall(int index, const juce::var& replacement);
  void receiveMidi(const MidiEvent& event);
  // MIDI Learn
  juce::DynamicObject& midiObject();
  std::optional<int> scopedFaderSlot(const std::string& target) const;
  void writeControlMapping(const std::optional<CCMapping>& mapping, const std::string& target);
  std::vector<std::pair<std::string, CCMapping>> activeMappings() const;
  void receiveControl(int slot, const std::string& device, int channel, int cc, int value);
  void receiveProgram(const std::string& device, int channel, int program);
  void receivePresetNote(const std::string& device, int channel, int note, int velocity);
  void receiveLearnNote(int channel, int note, int velocity);
  void applyMappedControl(const std::string& target, double normalized);
  void syncBlockedNotes();
  /// Wheel Rotary: a roda de modulação troca o Leslie entre Slow e Fast (receiveOrganModulation do Mac).
  bool receiveOrganModulation(int value, int slot);
  void acceptRangeNote(int note);
  int keyboardInputSlot() const;
  void updateChordDisplay();
  void refreshMeters();
  void notify() { if (changed) changed(); }
  ModuleContext moduleContext(int index, const juce::var& module) const;
  void refreshPulseClock();
  // playlist
  struct SelectedTrackState {
    std::string name, key, playlistID, trackID;
    bool isLoop = false;
    int numerator = 4, denominator = 4;
  };
  juce::Array<juce::var>& playlistsArray();
  juce::DynamicObject* playlistObject(const std::string& id);
  static Playlist playlistFrom(const juce::var& value);
  static juce::var trackVar(const Track& track);
  void setLibraryTracks(const std::vector<Track>& tracks);
  void ensureMyRecord();
  void pollMigration();
  enum class Migration { none, waiting, importing };
  Migration migration_ = Migration::none;
  void ensureLoops();
  void preparePlaylists();
  void editPlaylistSidebar(const std::function<void(juce::DynamicObject&)>& change);
  void editPlaylist(const Playlist& next);
  void selectLoop(const SelectedTrackState& loop, bool autoplay);
  void stopSelectedTrack();
  void advanceUserTrack();
  void applyLoopChannelMode();
  void pollTracks();
  void loadLoopCatalog();
  bool trackControl(const std::function<bool(hook_keys::TrackPlayer&)>& action);
  // biblioteca
  void loadLibrary();
  void scanUserFonts();
  juce::File soundFontDirectory() const;
  juce::File libraryStateFile() const;
  void saveLibraryState();
  bool lockedKey(const std::string& key) const;
  std::optional<std::string> soundIDForKey(const std::string& key) const;
  juce::var catalogDownloadsVar() const;
  juce::var settingsForSound(const CatalogSound* sound, int index) const;
  juce::var selectingLibrarySound(const juce::var& module, const std::string& key, const CatalogSound* sound,
                                  const CatalogSound* previous, int index) const;
  void forgetRemovedFonts(const std::set<std::string>& keys);
  void startNextDownload();
  void pollDownload();
  void installDownload(const juce::File& file, const CatalogSound& sound);
  void retireReplacedFonts(const std::map<std::string, std::string>& replacements);
  void pollRequest();

  EngineHost& engine_;
  std::string resources_;
  std::string dataDirectory_;
  juce::var session_;
  juce::var factory_;
  SynthCatalog synthCatalog_;
  bool persistenceAvailable_ = false;
  double saveAt_ = 0;

  std::optional<int> solo_;
  std::optional<int> rangeLearnModule_;
  bool rangeLearnLow_ = true;
  std::array<std::array<double, 2>, 10> moduleLevels_{};
  std::array<double, 5> outputLevels_{};
  std::optional<int> spectrumModule_;
  std::vector<float> spectrum_;
  double lastMeterTime_ = 0;
  int meterFrame_ = 0;

  double tempo_ = 120;
  bool metronomeEnabled_ = false;
  int numerator_ = 4, denominator_ = 4;
  std::vector<double> taps_;
  std::optional<int> cpu_, memory_;

  int presetBank_ = 0;
  std::optional<int> activePreset_;
  // MIDI Learn
  std::optional<std::string> learningTarget_;
  bool learnDraft_ = false;
  std::optional<CCMapping> learnCandidate_;
  std::optional<int> learnNoteCandidate_;
  std::string learnMessage_;
  std::map<std::string, std::pair<int, int>> mx61Banks_;        // entrada:canal -> Bank Select MSB/LSB (-1 = nenhum)
  std::map<std::string, std::pair<int, double>> ccPrevious_;    // entrada:canal:cc -> último valor e quando
  bool applying_ = false;

  std::set<int> touchNotes_;
  std::map<int, int> keyboardNoteRoutes_;
  // Teclados de dentro das telas do B3 e do Synth: (entrada própria do motor, nota).
  std::set<std::pair<std::uint8_t, int>> moduleScreenNotes_;
  std::optional<int> modulationRoute_;   // entrada da roda de modulação da tela fora do zero
  // Pads - Efects
  std::optional<int> activePad_;
  int activePadBank_ = 0;
  std::set<int> readyFX_;             // banco * 12 + efeito já carregados no motor (bancos 1-7)
  bool bundledEffectsReady_ = false;  // os 12 do banco Church
  bool loadingFXBank_ = false;
  bool importingMedia_ = false;
  struct PendingImport { int bank = 0, index = 0; std::string key, name; };
  std::optional<PendingImport> pendingImport_;
  std::set<int> pressedEffects_;
  std::array<bool, 12> effectLevels_{};
  bool padsPageVisible_ = false;
  int engineGeneration_ = 0;
  std::unique_ptr<EffectDecoder> effectDecoder_;
  int keyboardMidiSlot_ = 0;  // bronze.keyboardMidiSlot (0 = MIDI 1)
  std::set<int> midiNotes_;
  std::array<std::set<int>, 3> chordNotes_;
  std::set<int> chordHeld_;
  bool chordPedal_ = false;
  std::string chord_;
  double pitch_ = 0.5, modulation_ = 0;

  Catalog catalog_;
  std::vector<UserFont> userFonts_;
  bool libraryUnlocked_ = false;
  std::string libraryToken_;
  std::array<std::string, 10> loadedKeys_{};  // SF2 que o motor tem em cada módulo
  std::vector<std::string> downloadQueue_;
  std::optional<DownloadStatus> download_;
  std::unique_ptr<CatalogDownloadJob> job_;
  std::string downloadError_;
  std::optional<std::string> downloadedSoundID_;
  std::map<std::string, std::string> pendingReplacements_;
  std::unique_ptr<LibraryRequest> request_;
  std::function<void(bool, std::string)> requestDone_;

  // playlist
  std::optional<SelectedTrackState> selectedLoop_;
  bool loadingLoop_ = false, loopPlaying_ = false;
  double loopPosition_ = 0, loopDuration_ = 0;
  struct PendingLoad { int generation = 0, engineGeneration = 0; SelectedTrackState loop; bool autoplay = false; };
  std::unique_ptr<TrackLoader> trackLoader_;
  std::optional<PendingLoad> pendingLoad_;
  std::unique_ptr<MediaImporter> mediaImporter_;
  std::string importPlaylist_;
  std::vector<CatalogLoop> loopCatalog_;
  std::string loopHost_;
  std::map<std::string, std::unique_ptr<LoopDownloadJob>> loopJobs_;

  std::uint32_t background_ = 0x000000, modulesColor_ = 0x0A0C11, faderColor_ = 0x61187C;
  ModuleView moduleView_;
};

}  // namespace bk
