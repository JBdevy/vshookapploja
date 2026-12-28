#pragma once

// Bronze Drummer (BronzeDrummer.swift do Mac): tipos de peça, canais, kit, Edit Map, presets e o
// catálogo do pacote (BronzeDrummer/pack.json). O JSON é o mesmo do Mac e do web (chave appleDrummer
// do backup), então kits e presets vão e voltam entre as plataformas sem conversão.

#include <juce_core/juce_core.h>

#include <array>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bk::drummer {

enum class Family { kick, snare, hihat, tom, floortom, cymbal, percussion };
constexpr std::array<Family, 7> kFamilies{Family::kick, Family::snare, Family::hihat, Family::tom, Family::floortom, Family::cymbal, Family::percussion};
const char* familyKey(Family family);
const char* familyTitle(Family family);
std::optional<Family> familyFrom(const juce::String& raw);

/// BronzeDrummerDrumSize: as medidas de tom/surdo e as pastas dos pratos.
enum class Size { tom8, tom10, tom12, surdo14, surdo16, ride, crash, chinaSplash };
constexpr std::array<Size, 8> kSizes{Size::tom8, Size::tom10, Size::tom12, Size::surdo14, Size::surdo16, Size::ride, Size::crash, Size::chinaSplash};
const char* sizeKey(Size size);  // rawValue salvo ("Tom 8"…)
std::string sizeTitle(Size size);  // "Tom 1"… na tela
Family sizeFamily(Size size);
int sizeNote(Size size);
std::optional<int> sizeInches(Size size);
std::optional<Size> sizeFrom(const juce::var& raw);

/// BronzeDrummerCategory: os 13 canais do mixer e o HiHat Pedal (só no Edit Map).
enum class Category { kick, snare1, hihat, tom1, tom2, tom3, surdo1, surdo2, extra1, extra2, extra3, fx2, fx3, hihatPedal };
constexpr std::array<Category, 13> kCategories{Category::kick, Category::snare1, Category::hihat, Category::tom1, Category::tom2, Category::tom3,
                                                Category::surdo1, Category::surdo2, Category::extra1, Category::extra2, Category::extra3,
                                                Category::fx2, Category::fx3};
const char* categoryKey(Category category);
std::string categoryTitle(Category category);
std::optional<Category> categoryFrom(const juce::var& raw);

/// Item do seletor de tipo da peça: o tipo e, em Tom/Surdo/pratos, a medida ou a pasta.
struct PieceType {
  Family family;
  std::optional<Size> size;
  std::string id() const { return size ? sizeKey(*size) : familyKey(family); }
  std::string title() const { return size ? sizeTitle(*size) : familyTitle(family); }
  bool operator==(const PieceType& other) const { return family == other.family && size == other.size; }
};
std::vector<PieceType> pieceTypes(Category category);

enum class Articulation { normal, hihatOpen, hihatSemiOpen, hihatClosed };
const char* articulationKey(Articulation articulation);
std::optional<std::string> articulationTitle(Articulation articulation);
constexpr int kHihatClosedKey = 42, kHihatSemiOpenKey = 44, kHihatOpenKey = 46;
std::optional<int> hihatKey(Articulation articulation);

/// Uma peça do catálogo: um SF2 (ou WAV na FX Percussion) da pasta "22-Bronze Drummer/" do R2.
struct Piece {
  std::string key, name;
  bool electronic = false, wave = false, sideStick = false;
  int acousticIndex = 0;
};

struct PackFile {
  std::string key;
  std::int64_t size = 0;
};

/// BronzeDrummerCatalog: as listas de cada pasta, montadas do pack.json do app.
class Catalog {
public:
  static constexpr const char* prefix = "22-Bronze Drummer/";
  void load(const juce::File& manifest);
  int version() const { return version_; }
  const std::vector<PackFile>& files() const { return files_; }
  std::int64_t totalBytes() const;
  const std::vector<Piece>& pieces(Family family, std::optional<Size> size) const;
  static std::string image(const Piece& piece, Family family);

private:
  int version_ = 0;
  std::vector<PackFile> files_;
  std::map<std::string, std::vector<Piece>> folders_;
};
const Catalog& catalog();
/// O app chama uma vez no começo, com a pasta BronzeDrummer dos recursos.
void loadCatalog(const juce::File& folder);

struct Envelope {
  bool enabled = true;
  double attackMs = 0, decayMs = 320, sustainDb = -5, sustainTimeMs = 30, releaseMs = 2000;
  std::optional<double> pitch;
  static Envelope factoryDefault();
  static std::string pitchText(double value);
  /// 0 Attack, 1 Decay, 2 Sus.Lev, 3 Sus.Time, 4 Release.
  std::string text(int parameter) const;
  bool operator==(const Envelope& other) const;
};

/// BronzeDrummerVelocity: a curva de velocity do mapeamento e o limitador.
struct Velocity {
  static constexpr std::array<const char*, 5> modes{"Soft", "Middle", "Hard", "Fixed", "User"};
  int mode = 1;
  std::vector<int> userCurve{0, 32, 64, 96, 127};
  std::vector<int> userInputs{0, 32, 64, 96, 127};
  int fixed = 100, ceiling = 127;
  std::optional<bool> inverted;
  std::vector<int> points() const;
  std::vector<int> inputs() const;
  int apply(int velocity) const;
  bool operator==(const Velocity& other) const;
};

struct Mapping {
  static constexpr int limit = 3;
  std::string id;
  bool cc = false;
  int number = 0;
  int channel = 0;  // 1-16; 0 = qualquer canal
  Velocity velocity;
  std::optional<Articulation> articulation;
  std::string title() const;
  std::string channelText() const;
  bool matches(bool isCC, int value, int midiChannel) const { return cc == isCC && number == value && (channel == 0 || channel == midiChannel); }
  bool sameSource(const Mapping& other) const { return cc == other.cc && number == other.number && channel == other.channel; }
  static std::string noteName(int note);
  bool operator==(const Mapping& other) const;
};
using MapTable = std::map<std::string, std::vector<Mapping>>;

struct Channel {
  std::string name;
  std::optional<Category> category;  // nada = Master
  std::optional<Family> extraFamily;
  std::optional<Size> size;
  int piece = 0;
  std::optional<std::string> pieceKey;
  double volume = 30.0 / 36.0;  // -6 dB
  std::optional<double> pan;
  bool enabled = true;
  Envelope envelope;
  std::optional<std::map<std::string, std::string>> presetNames;
  std::optional<std::vector<Mapping>> mappings;
  // Os efeitos ficam no JSON do Mac (BronzeEqualizer, BronzeProcessor, BronzeReverb, BronzeDelay):
  // as páginas do Settings do módulo editam os mesmos objetos.
  juce::var equalizer, compressor, reverb, delay;

  Channel();
  Channel(std::string name, std::optional<Category> category, int piece = 0, double volume = 30.0 / 36.0);
  std::optional<Family> family() const;
  bool monophonic() const;
  /// 2 mono (Kick, Snare, Toms), 1 duas vozes por nota (FX Percussion), 0 livre (pratos e hihat).
  int strikeMode() const;
  std::optional<Size> drumSize() const;
  const std::vector<Piece>& catalogPieces() const;
  const Piece* catalogPiece() const;
  std::optional<PieceType> pieceType() const;
  std::string pieceTitle(int index) const;
  std::optional<std::string> pieceImage(int index) const;
  /// O didSet do Mac: depois de mudar a peça, o tipo ou a medida, a chave do arquivo acompanha.
  void refreshPieceKey();
};

/// BronzeDrummerSample: o SF2 (ou WAV) e a tecla que o motor toca.
struct Sample {
  std::string soundFont;
  std::optional<int> key;  // nada = WAV (toca inteiro)
  bool wave = false;
};
std::optional<Sample> sampleFor(const Channel& channel, Articulation articulation = Articulation::normal);

struct Kit {
  static constexpr int channelCount = 13;
  static constexpr int masterIndex = 13;
  static constexpr int hihatPedalIndex = 14;
  static constexpr int snare1Index = 1;
  static constexpr int hihatIndex = 2;
  std::string presetName = "Default Kit";
  std::optional<int> ampDepth;
  std::optional<std::string> image;
  std::vector<Channel> channels;
  Channel master;
  std::optional<Channel> hihatPedal;
  std::optional<std::string> mapPresetName;

  Kit();
  int velocityDepth() const { return std::clamp(ampDepth.value_or(100), 0, 100); }
  std::string photo() const { return image.value_or("kit"); }
  Channel& at(int index);
  Channel at(int index) const;
  MapTable mappings() const;
  void setMappings(const MapTable& map);
  static std::string mapKey(int index);
  static std::vector<int> mappableIndices();
  static std::vector<std::string> photos();
  static std::string randomPhoto(const std::optional<std::string>& excluding);
  static std::string photoForName(const std::string& name);
  Kit migrated() const;
};

juce::var toVar(const Kit& kit);
std::optional<Kit> kitFrom(const juce::var& value);
juce::var toVar(const Mapping& mapping);
juce::var toVar(const std::vector<Mapping>& list);
std::vector<Mapping> mappingsFrom(const juce::var& value);
juce::var toVar(const MapTable& map);
MapTable mapFrom(const juce::var& value);
juce::var toVar(const Envelope& envelope);
Envelope envelopeFrom(const juce::var& value);
juce::var equalizerFrom(const juce::var& value);
juce::var compressorFrom(const juce::var& value);
juce::var reverbFrom(const juce::var& value);
juce::var delayFrom(const juce::var& value);
juce::var defaultEqualizer();
juce::var kitEqualizer();
std::string json(const juce::var& value);
std::string newID();
/// Kits por módulo ({"0": kit, ...}): só os módulos de timbre, só kits com os 13 canais.
std::map<int, Kit> kitTableFrom(const std::string& text);
std::string kitTableText(const std::map<int, Kit>& kits);
bool sameKit(const Kit& a, const Kit& b);

/// BronzeDrummerParameterPreset.
enum class PresetKind { envelope, equalizer, compressor, reverb, delay, kit, map };
const char* presetKindKey(PresetKind kind);
const char* presetKindTitle(PresetKind kind);
struct Preset {
  std::string id;
  PresetKind kind = PresetKind::kit;
  std::string name;
  std::optional<Envelope> envelope;
  juce::var equalizer, compressor, reverb, delay;  // void = nada
  std::optional<Kit> kit;
  std::optional<MapTable> map;
};
std::vector<Preset> presetListFrom(const std::string& text);
std::string presetListText(const std::vector<Preset>& presets);

namespace presets {
constexpr const char* defaultEnvelopeName = "Default";
constexpr const char* gmMapName = "GM";
constexpr const char* emptyMapName = "Empty";
constexpr const char* firstOpenKitName = "Bronze Kit";
const MapTable& gmMap();
const Preset& gm();
const Preset& empty();
const Preset& defaultEnvelope();
/// Kits Bronze de fábrica (BronzeDrummer/presets.json).
const std::vector<Preset>& factoryKits();
/// Categoria Bronze do Edit Map: o GM (não há maps.json no app).
std::vector<Preset> bronzeMaps();
bool isBuiltIn(const Preset& preset);
std::vector<Preset> builtIns(PresetKind kind);
bool isReservedName(const std::string& name, PresetKind kind);
std::string defaultName(PresetKind kind);
Kit firstOpenKit();
void loadFactoryKits(const juce::File& file);
}  // namespace presets

/// Curva do Amp do kit: volume relativo de um velocity com a curva Middle e o % do Amp.
double ampGain(double velocity, int depth);
/// Texto do Pan: L50 ... C ... R50.
std::string panText(double pan);
/// BronzeModuleGain.value(decibels:).
inline double faderValue(double decibels) { return std::clamp((decibels + 36) / 36, 0.0, 1.0); }
inline double faderDecibels(double value) { return value <= 0 ? -90 : 36 * value - 36; }

/// Comparação "localizedStandardCompare": sem diferença de maiúsculas, números pelo valor.
int naturalCompare(const std::string& a, const std::string& b);
bool sameName(const std::string& a, const std::string& b);

}  // namespace bk::drummer
