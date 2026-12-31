// Atualização do app antigo do Android (WebView) para o nativo. O Migration.java deixa em `migration/`:
// info.json (desbloqueio, cores, timbres baixados e gravações) e backup.zip (o mesmo ZIP do backup, com
// todos os SF2 do usuário). Os timbres e as gravações mudam de pasta na hora; o ZIP entra pelo importBackup.

#include "model/AppModel.h"

namespace bk {

namespace {

juce::File migrationFolder(const std::string& data) { return juce::File(juce::String::fromUTF8(data.c_str())).getChildFile("migration"); }

std::optional<std::uint32_t> color(const juce::var& colors, const char* key) {
  const auto text = colors.getProperty(key, juce::var()).toString();
  if (text.length() != 7 || text[0] != '#' || !text.substring(1).containsOnly("0123456789abcdefABCDEF")) return std::nullopt;
  return static_cast<std::uint32_t>(text.substring(1).getHexValue32());
}

}  // namespace

void AppModel::adoptMigration() {
  const auto folder = migrationFolder(dataDirectory_);
  const auto file = folder.getChildFile("info.json"), adopted = folder.getChildFile("adopted.json");
  if (!file.existsAsFile()) {
    // O app fechou no meio da importação: os timbres já mudaram de pasta, falta só o ZIP.
    if (adopted.existsAsFile()) migration_ = Migration::waiting;
    return;
  }
  const auto info = juce::JSON::parse(file);
  // A pasta do app antigo: files/ (este app guarda tudo em files/native).
  const auto old = juce::File(juce::String::fromUTF8(dataDirectory_.c_str())).getParentDirectory();

  if (static_cast<bool>(info.getProperty("unlocked", false)) && !libraryUnlocked_) {
    libraryUnlocked_ = true;
    const auto token = info.getProperty("token", juce::var()).toString();
    if (token.length() == 64 && token.containsOnly("0123456789abcdef")) libraryToken_ = token.toStdString();
    saveLibraryState();
  }
  const auto colors = info.getProperty("colors", juce::var());
  if (const auto value = color(colors, "background")) setAppearanceBackground(*value);
  if (const auto value = color(colors, "modules")) setAppearanceModules(*value);
  if (const auto value = color(colors, "fader")) setAppearanceFader(*value);

  if (const auto* sounds = info.getProperty("fixed", juce::var()).getArray()) {
    for (const auto& row : *sounds) {
      const auto* sound = catalog_.sound(row.getProperty("id", juce::var()).toString().toStdString());
      const auto key = row.getProperty("key", juce::var()).toString(), name = row.getProperty("file", juce::var()).toString();
      juce::File source;
      if (key.length() == 64 && key.containsOnly("0123456789abcdef")) source = old.getChildFile("soundfonts/asset-" + key + ".sf2");
      else if (name.isNotEmpty() && juce::File::createLegalFileName(name) == name) source = folder.getChildFile("sounds").getChildFile(name);
      if (sound != nullptr && source != juce::File() && source.existsAsFile()) installDownload(source, *sound);
    }
    // Aqui nenhum timbre "acabou de baixar": é tudo do app antigo.
    downloadedSoundID_.reset();
    downloadError_.clear();
  }

  if (const auto* rows = info.getProperty("recordings", juce::var()).getArray()) {
    for (const auto& row : *rows) {
      const auto name = row.getProperty("file", juce::var()).toString();
      const auto source = old.getChildFile("bronze-recordings").getChildFile(name);
      if (!name.startsWith("rec-") || juce::File::createLegalFileName(name) != name || !source.existsAsFile()) continue;
      const auto id = juce::Uuid().toDashedString().toUpperCase();
      const auto target = userMediaDirectory().getChildFile(id).getChildFile("Recording.wav");
      if (!target.getParentDirectory().createDirectory() || !source.moveFileTo(target)) continue;
      recordingToName_ = (id + "/Recording.wav").toStdString();
      saveRecording(*recordingToName_, row.getProperty("name", juce::var()).toString().toStdString());
    }
  }
  if (!static_cast<bool>(info.getProperty("backup", false))) {
    folder.deleteRecursively();
    return;
  }
  migration_ = Migration::waiting;
  (void)file.moveFileTo(adopted);
}

void AppModel::pollMigration() {
  if (migration_ == Migration::none) return;
  const auto folder = migrationFolder(dataDirectory_);
  const auto backup = folder.getChildFile("backup.zip");
  if (migration_ == Migration::waiting) {
    if (applying_ || importingMedia_ || loadingFXBank_ || download_ || backupWork_) return;
    migration_ = Migration::importing;
    importBackup(backup);
    return;
  }
  if (backupWork_) return;
  migration_ = Migration::none;
  // Só avisa quando algo ficou de fora; deu tudo certo, o player abre com os bancos do usuário.
  if (backupMessage != "Backup importado.") controlError = backupMessage;
  backupMessage.clear();
  folder.deleteRecursively();
  notify();
}

}  // namespace bk
