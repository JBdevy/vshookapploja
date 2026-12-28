// Playlist e músicas, portadas do BronzeNativeAppModel.swift (selectLoop, toggleLoopPlayback,
// refreshLoopPosition, selectUserTrack, advanceUserTrack, importTracks, savePlaylist, downloadCatalogLoop…)
// e do BronzeUserWorkspace.swift. Os dados ficam na sessão no mesmo formato do Mac.

#include "model/AppModel.h"
#include "model/LibraryJobs.h"

#include <algorithm>
#include <cmath>

namespace bk {

namespace {

constexpr std::uint32_t kTrackSource = 100;  // id das músicas do usuário no motor (como no Mac)

std::string stringOf(const juce::var& object, const char* key) {
  const auto value = object.getProperty(key, juce::var());
  return value.isString() ? value.toString().toStdString() : std::string();
}

bool flagOf(const juce::var& object, const char* key, bool fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isBool() || value.isInt() || value.isInt64() || value.isDouble() ? static_cast<bool>(value) : fallback;
}

int numberOf(const juce::var& object, const char* key, int fallback) {
  const auto value = object.getProperty(key, juce::var());
  return value.isInt() || value.isInt64() || value.isDouble() ? static_cast<int>(value) : fallback;
}

/// UUID como o Swift grava (maiúsculas), para comparar ids de qualquer origem.
std::string upper(const std::string& id) { return juce::String(id).toUpperCase().toStdString(); }

std::string newID() { return juce::Uuid().toDashedString().toUpperCase().toStdString(); }

juce::var playlistVar(const AppModel::Playlist& list) {
  auto* object = new juce::DynamicObject();
  object->setProperty("id", juce::String(list.id));
  object->setProperty("name", juce::String(list.name));
  object->setProperty("isLoop", list.isLoop);
  juce::Array<juce::var> tracks;
  for (const auto& track : list.tracks) {
    auto* item = new juce::DynamicObject();
    item->setProperty("id", juce::String(track.id));
    item->setProperty("name", juce::String(track.name));
    item->setProperty("key", juce::String(track.key));
    tracks.add(juce::var(item));
  }
  object->setProperty("tracks", tracks);
  object->setProperty("repeatEnabled", list.repeatEnabled);
  object->setProperty("autoAdvance", list.autoAdvance);
  object->setProperty("numerator", list.numerator);
  object->setProperty("denominator", list.denominator);
  return juce::var(object);
}

/// Caminho do R2 com cada parte escapada ("23-Loops/Beat 1 4.4 110bpm.wav").
juce::String escapedPath(const std::string& key) {
  juce::StringArray parts;
  parts.addTokens(juce::String(key), "/", "");
  for (auto& part : parts) part = juce::URL::addEscapeChars(part, false);
  return parts.joinIntoString("/");
}

}  // namespace

// MARK: dados

juce::var AppModel::trackVar(const Track& track) {
  auto* item = new juce::DynamicObject();
  item->setProperty("id", juce::String(track.id));
  item->setProperty("name", juce::String(track.name));
  item->setProperty("key", juce::String(track.key));
  return juce::var(item);
}

juce::Array<juce::var>& AppModel::playlistsArray() {
  auto& space = workspace();
  if (!space.getProperty("playlists").isArray()) space.setProperty("playlists", juce::Array<juce::var>());
  return *space.getProperties().getVarPointer("playlists")->getArray();
}

juce::DynamicObject* AppModel::playlistObject(const std::string& id) {
  for (auto& value : playlistsArray())
    if (value.isObject() && upper(stringOf(value, "id")) == id) return value.getDynamicObject();
  return nullptr;
}

AppModel::Playlist AppModel::playlistFrom(const juce::var& value) {
  Playlist list;
  list.id = upper(stringOf(value, "id"));
  list.name = stringOf(value, "name");
  list.isLoop = flagOf(value, "isLoop", false);
  list.repeatEnabled = flagOf(value, "repeatEnabled", false);
  list.autoAdvance = flagOf(value, "autoAdvance", false);
  list.numerator = std::clamp(numberOf(value, "numerator", 4), 1, 16);
  list.denominator = std::clamp(numberOf(value, "denominator", 4), 1, 16);
  const auto tracks = value.getProperty("tracks", juce::var());
  if (tracks.isArray())
    for (const auto& track : *tracks.getArray())
      if (track.isObject()) list.tracks.push_back({upper(stringOf(track, "id")), stringOf(track, "name"), stringOf(track, "key")});
  return list;
}

std::vector<AppModel::Playlist> AppModel::playlists() const {
  std::vector<Playlist> out;
  for (const auto& value : const_cast<AppModel*>(this)->playlistsArray())
    if (value.isObject()) out.push_back(playlistFrom(value));
  return out;
}

std::vector<AppModel::Track> AppModel::allLibraryTracks() const {
  std::vector<Track> out;
  std::set<std::string> keys;
  const auto library = const_cast<AppModel*>(this)->workspace().getProperty("libraryTracks");
  if (library.isArray())
    for (const auto& track : *library.getArray())
      if (track.isObject() && keys.insert(stringOf(track, "key")).second)
        out.push_back({upper(stringOf(track, "id")), stringOf(track, "name"), stringOf(track, "key")});
  for (const auto& list : playlists()) {
    if (isFixedPlaylist(list.id)) continue;
    for (const auto& track : list.tracks)
      if (keys.insert(track.key).second) out.push_back(track);
  }
  return out;
}

void AppModel::setLibraryTracks(const std::vector<Track>& tracks) {
  juce::Array<juce::var> list;
  for (const auto& track : tracks) list.add(trackVar(track));
  workspace().setProperty("libraryTracks", list);
}

std::optional<AppModel::Playlist> AppModel::playlist(const std::string& id) const {
  if (id == libraryPlaylistID) {
    Playlist all;
    all.id = libraryPlaylistID;
    all.name = "All";
    all.tracks = allLibraryTracks();
    const auto sidebar = playlistSidebar();
    all.repeatEnabled = sidebar.repeatEnabled;
    all.autoAdvance = sidebar.autoAdvance;
    return all;
  }
  for (const auto& value : const_cast<AppModel*>(this)->playlistsArray())
    if (value.isObject() && upper(stringOf(value, "id")) == id) return playlistFrom(value);
  return std::nullopt;
}

std::string AppModel::selectedPlaylistID() const {
  const auto id = upper(stringOf(juce::var(&const_cast<AppModel*>(this)->workspace()), "selectedPlaylist"));
  // No player (como no celular e no Mac) nada escolhido é a All.
  if (id.empty() || !playlist(id)) return libraryPlaylistID;
  return id;
}

AppModel::PlaylistSidebar AppModel::playlistSidebar() const {
  PlaylistSidebar sidebar;
  const auto value = const_cast<AppModel*>(this)->workspace().getProperty("playlistSidebar");
  if (!value.isObject()) return sidebar;
  const auto scope = stringOf(value, "scope");
  sidebar.scope = scope.empty() ? "all" : scope;
  sidebar.repeatEnabled = flagOf(value, "repeatEnabled", false);
  sidebar.autoAdvance = flagOf(value, "autoAdvance", false);
  return sidebar;
}

void AppModel::editPlaylistSidebar(const std::function<void(juce::DynamicObject&)>& change) {
  auto& space = workspace();
  if (!space.getProperty("playlistSidebar").isObject()) {
    auto* sidebar = new juce::DynamicObject();
    sidebar->setProperty("scope", "all");
    sidebar->setProperty("repeatEnabled", false);
    sidebar->setProperty("autoAdvance", false);
    sidebar->setProperty("blocks", juce::Array<juce::var>());
    sidebar->setProperty("order", juce::var(new juce::DynamicObject()));
    space.setProperty("playlistSidebar", juce::var(sidebar));
  }
  change(*space.getProperty("playlistSidebar").getDynamicObject());
  applyMetronome(false);
  if (selectedLoop_ && !selectedLoop_->isLoop) {
    const auto sidebar = playlistSidebar();
    bool repeat = sidebar.repeatEnabled;
    if (sidebar.scope != "all") {
      const auto list = playlist(selectedLoop_->playlistID);
      repeat = list && selectedLoop_->playlistID != libraryPlaylistID && list->repeatEnabled;
    }
    (void)trackControl([repeat](hook_keys::TrackPlayer& player) { player.setLoop(kTrackSource, repeat); return true; });
  }
  scheduleSave();
}

// MARK: lateral da playlist (BronzeNativePlaylistSidebar)

std::optional<AppModel::Playlist> AppModel::sidebarPlaylist(const std::string& scope) const {
  if (scope == "all" || scope == "bundled" || upper(scope) == libraryPlaylistID) return std::nullopt;
  return playlist(upper(scope));
}

std::vector<AppModel::SidebarTrack> AppModel::sidebarTracks(const std::string& scope) const {
  std::vector<SidebarTrack> out;
  if (const auto list = sidebarPlaylist(scope)) {
    for (const auto& track : list->tracks) out.push_back({list->id, track});
    return out;
  }
  // allSidebarTracks: a All na ordem que o Edit arrumou.
  const auto tracks = allLibraryTracks();
  std::map<std::string, int> ranks;
  int count = 0;
  const auto order = const_cast<AppModel*>(this)->workspace().getProperty("playlistSidebar").getProperty("order", juce::var()).getProperty("all", juce::var());
  if (order.isArray())
    for (const auto& id : *order.getArray()) ranks.emplace(upper(id.toString().toStdString()), count++);
  std::vector<std::pair<int, Track>> ranked;
  for (std::size_t index = 0; index < tracks.size(); ++index) {
    const auto found = ranks.find(tracks[index].id);
    ranked.push_back({found != ranks.end() ? found->second : count + static_cast<int>(index), tracks[index]});
  }
  std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& entry : ranked) out.push_back({libraryPlaylistID, entry.second});
  return out;
}

std::vector<AppModel::SidebarBlock> AppModel::sidebarBlocks(const std::string& scope) const {
  std::vector<SidebarBlock> out;
  if (const auto list = sidebarPlaylist(scope); list && list->id == loopsPlaylistID) return out;
  const auto blocks = const_cast<AppModel*>(this)->workspace().getProperty("playlistSidebar").getProperty("blocks", juce::var());
  if (!blocks.isArray()) return out;
  for (const auto& block : *blocks.getArray())
    if (stringOf(block, "scope") == scope) out.push_back({upper(stringOf(block, "id")), scope, stringOf(block, "name")});
  return out;
}

std::vector<std::string> AppModel::sidebarItems(const std::string& scope) const {
  std::vector<std::string> available;
  for (const auto& entry : sidebarTracks(scope)) available.push_back(entry.track.id);
  for (const auto& block : sidebarBlocks(scope)) available.push_back(block.id);
  std::vector<std::string> items;
  const auto order = const_cast<AppModel*>(this)->workspace().getProperty("playlistSidebar").getProperty("order", juce::var()).getProperty(
      juce::Identifier(juce::String(scope.empty() ? "all" : scope)), juce::var());
  if (order.isArray())
    for (const auto& value : *order.getArray()) {
      const auto id = upper(value.toString().toStdString());
      if (std::find(available.begin(), available.end(), id) != available.end() && std::find(items.begin(), items.end(), id) == items.end())
        items.push_back(id);
    }
  for (const auto& id : available)
    if (std::find(items.begin(), items.end(), id) == items.end()) items.push_back(id);
  return items;
}

void AppModel::preparePlaylistSidebar() {
  if (!workspace().getProperty("playlistSidebar").isObject()) editPlaylistSidebar([](juce::DynamicObject&) {});
}

void AppModel::setSidebarScope(const std::string& scope) {
  editPlaylistSidebar([&](juce::DynamicObject& sidebar) { sidebar.setProperty("scope", juce::String(scope)); });
  if (scope == "all") selectPlaylist(libraryPlaylistID);
  else if (scope == "bundled") selectPlaylist({});
  else selectPlaylist(upper(scope));
  notify();
}

void AppModel::toggleSidebarRepeat() {
  const auto scope = playlistSidebar().scope;
  if (auto list = sidebarPlaylist(scope)) {
    if (list->id == loopsPlaylistID) return;  // Loops: o repeat fica armado e travado.
    list->repeatEnabled = !list->repeatEnabled;
    editPlaylist(*list);
  } else {
    editPlaylistSidebar([](juce::DynamicObject& sidebar) { sidebar.setProperty("repeatEnabled", !flagOf(juce::var(&sidebar), "repeatEnabled", false)); });
  }
  notify();
}

void AppModel::toggleSidebarAuto() {
  const auto scope = playlistSidebar().scope;
  if (auto list = sidebarPlaylist(scope)) {
    list->autoAdvance = !list->autoAdvance;
    editPlaylist(*list);
  } else {
    editPlaylistSidebar([](juce::DynamicObject& sidebar) { sidebar.setProperty("autoAdvance", !flagOf(juce::var(&sidebar), "autoAdvance", false)); });
  }
  notify();
}

namespace {

/// order[scope] da lateral como lista de textos.
void setSidebarOrder(juce::DynamicObject& sidebar, const std::string& scope, const std::vector<std::string>& ids) {
  if (!sidebar.getProperty("order").isObject()) sidebar.setProperty("order", juce::var(new juce::DynamicObject()));
  juce::Array<juce::var> list;
  for (const auto& id : ids) list.add(juce::String(id));
  sidebar.getProperty("order").getDynamicObject()->setProperty(juce::Identifier(juce::String(scope)), list);
}

}  // namespace

void AppModel::addSidebarBlock() {
  const auto scope = playlistSidebar().scope;
  if (const auto list = sidebarPlaylist(scope); list && list->id == loopsPlaylistID) return;
  const std::string id = newID();
  const std::string name = "Bloco " + std::to_string(sidebarBlocks(scope).size() + 1);
  auto items = sidebarItems(scope);
  items.push_back(id);
  editPlaylistSidebar([&](juce::DynamicObject& sidebar) {
    if (!sidebar.getProperty("blocks").isArray()) sidebar.setProperty("blocks", juce::Array<juce::var>());
    auto* block = new juce::DynamicObject();
    block->setProperty("id", juce::String(id));
    block->setProperty("scope", juce::String(scope));
    block->setProperty("name", juce::String(name));
    sidebar.getProperty("blocks").getArray()->add(juce::var(block));
    setSidebarOrder(sidebar, scope, items);
  });
  notify();
}

void AppModel::renameSidebarBlock(const std::string& id, const std::string& name) {
  editPlaylistSidebar([&](juce::DynamicObject& sidebar) {
    const auto blocks = sidebar.getProperty("blocks");
    if (!blocks.isArray()) return;
    for (auto& block : *blocks.getArray())
      if (upper(stringOf(block, "id")) == id) block.getDynamicObject()->setProperty("name", juce::String(cleanName(name, "Bloco")));
  });
  notify();
}

void AppModel::deleteSidebarBlock(const std::string& id) {
  const auto scope = playlistSidebar().scope;
  editPlaylistSidebar([&](juce::DynamicObject& sidebar) {
    const auto blocks = sidebar.getProperty("blocks");
    if (blocks.isArray()) {
      auto& array = *blocks.getArray();
      for (int index = array.size(); --index >= 0;)
        if (upper(stringOf(array[index], "id")) == id) array.remove(index);
    }
    const auto order = sidebar.getProperty("order").getProperty(juce::Identifier(juce::String(scope)), juce::var());
    if (order.isArray()) {
      auto& array = *order.getArray();
      for (int index = array.size(); --index >= 0;)
        if (upper(array[index].toString().toStdString()) == id) array.remove(index);
    }
  });
  notify();
}

void AppModel::moveSidebarItem(const std::string& source, const std::string& destination) {
  const auto scope = playlistSidebar().scope;
  auto order = sidebarItems(scope);
  const auto from = std::find(order.begin(), order.end(), source);
  const auto to = std::find(order.begin(), order.end(), destination);
  if (from == order.end() || to == order.end() || from == to) return;
  const auto target = static_cast<std::size_t>(to - order.begin());
  order.erase(from);
  order.insert(order.begin() + static_cast<std::ptrdiff_t>(target), source);
  editPlaylistSidebar([&](juce::DynamicObject& sidebar) { setSidebarOrder(sidebar, scope, order); });
  if (auto list = sidebarPlaylist(scope)) {
    std::vector<Track> tracks;
    for (const auto& id : order)
      for (const auto& track : list->tracks)
        if (track.id == id) { tracks.push_back(track); break; }
    list->tracks = tracks;
    editPlaylist(*list);
  }
  notify();
}

bool AppModel::loopPlaylistSelected() const {
  const auto value = const_cast<AppModel*>(this)->workspace().getProperty("playlistSidebar");
  if (value.isObject()) {
    const auto scope = upper(stringOf(value, "scope"));
    if (scope == "BUNDLED") return true;
    for (const auto& list : playlists())
      if (list.id == scope) return list.isLoop;
    return false;
  }
  const auto selected = selectedUserPlaylist();
  return selected && selected->isLoop;
}

void AppModel::ensureMyRecord() {
  if (playlistObject(myRecordPlaylistID) != nullptr) return;
  Playlist records;
  records.id = myRecordPlaylistID;
  records.name = "My Record";
  playlistsArray().insert(0, playlistVar(records));
}

void AppModel::ensureLoops() {
  if (auto* loops = playlistObject(loopsPlaylistID)) {
    loops->setProperty("name", "Loops");
    loops->setProperty("isLoop", false);
    loops->setProperty("repeatEnabled", true);
    loops->setProperty("autoAdvance", false);
    return;
  }
  Playlist loops;
  loops.id = loopsPlaylistID;
  loops.name = "Loops";
  loops.repeatEnabled = true;
  auto& lists = playlistsArray();
  int after = 0;
  for (int index = 0; index < lists.size(); ++index)
    if (upper(stringOf(lists[index], "id")) == myRecordPlaylistID) after = index + 1;
  lists.insert(after, playlistVar(loops));
}

/// prepareForPlayer do Mac (layout do celular, o mesmo do Mac): My Record e Loops fixas, a All escolhida
/// quando nada está, e nenhuma playlist de loop.
void AppModel::preparePlaylists() {
  // BronzeRecordingSupport.available do Mac: no app (nunca no AU) a My Record existe desde o começo,
  // com ou sem a biblioteca liberada; só o botão REC depende dela.
  ensureMyRecord();
  ensureLoops();
  auto& space = workspace();
  if (stringOf(juce::var(&space), "selectedPlaylist").empty()) space.setProperty("selectedPlaylist", juce::String(libraryPlaylistID));
  if (playlistSidebar().scope == "bundled") editPlaylistSidebar([](juce::DynamicObject& sidebar) { sidebar.setProperty("scope", "all"); });
  for (auto& value : playlistsArray())
    if (auto* list = value.getDynamicObject()) list->setProperty("isLoop", false);
  loadLoopCatalog();
}

// MARK: seleção e reprodução

bool AppModel::trackControl(const std::function<bool(hook_keys::TrackPlayer&)>& action) {
  auto* runtime = engine_.runtime();
  if (runtime == nullptr || !runtime->tracks().hasSource(kTrackSource)) return false;
  return action(runtime->tracks());
}

void AppModel::selectPlaylist(const std::string& id, bool preserveSidebarScope) {
  if (loadingLoop_ || importingMedia_) return;
  auto& space = workspace();
  space.setProperty("selectedPlaylist", juce::String(id));
  space.removeProperty("selectedTrack");
  if (!preserveSidebarScope)
    editPlaylistSidebar([&](juce::DynamicObject& sidebar) {
      sidebar.setProperty("scope", juce::String(id == libraryPlaylistID ? "all" : id.empty() ? "bundled" : id));
    });
  applyMetronome(false);
  scheduleSave();
  notify();
}

void AppModel::selectUserTrack(const std::string& trackID, bool autoplay) {
  const auto list = selectedUserPlaylist();
  if (!list || loadingLoop_) return;
  const auto track = std::find_if(list->tracks.begin(), list->tracks.end(), [&](const Track& item) { return item.id == trackID; });
  if (track == list->tracks.end()) return;
  if (list->id == loopsPlaylistID && !libraryUnlocked_) {
    playlistError = "Desbloqueie a biblioteca para tocar os loops.";
    notify();
    return;
  }
  workspace().setProperty("selectedTrack", juce::String(trackID));
  scheduleSave();
  SelectedTrackState loop;
  loop.name = track->name;
  loop.key = track->key;
  loop.playlistID = list->id;
  loop.trackID = trackID;
  loop.isLoop = list->isLoop;
  loop.numerator = list->numerator;
  loop.denominator = list->denominator;
  selectLoop(loop, autoplay);
}

void AppModel::selectLoop(const SelectedTrackState& loop, bool autoplay) {
  auto* runtime = engine_.runtime();
  if (loadingLoop_ || runtime == nullptr) return;
  if (selectedLoop_ && selectedLoop_->key == loop.key && selectedLoop_->playlistID == loop.playlistID && selectedLoop_->isLoop == loop.isLoop) {
    // A mesma música (outra linha com o mesmo arquivo): só passa a marcar a nova.
    selectedLoop_->trackID = loop.trackID;
    notify();
    return;
  }
  const juce::File file = validMediaKey(loop.key) ? userMediaDirectory().getChildFile(loop.key) : juce::File();
  if (file == juce::File() || !file.existsAsFile()) {
    playlistError = "O arquivo de " + loop.name + " n\xC3\xA3o foi encontrado no app.";
    notify();
    return;
  }
  loadingLoop_ = true;
  if (!trackLoader_) trackLoader_ = std::make_unique<TrackLoader>();
  static int ticket = 0;
  PendingLoad pending;
  pending.generation = ++ticket;
  pending.engineGeneration = engineGeneration_;
  pending.loop = loop;
  pending.autoplay = autoplay;
  pendingLoad_ = pending;
  trackLoader_->request(pending.generation, file, runtime->tracks().sampleRate());
  notify();
}

void AppModel::seekLoop(double seconds) {
  auto* runtime = engine_.runtime();
  if (!selectedLoop_ || loadingLoop_ || loopPlaying_ || !std::isfinite(seconds) || runtime == nullptr) return;
  const double position = std::min(loopDuration_, std::max(0.0, seconds));
  const double rate = runtime->tracks().sampleRate();
  if (trackControl([&](hook_keys::TrackPlayer& player) { return player.seek(kTrackSource, static_cast<std::uint64_t>(std::llround(position * rate))); }))
    loopPosition_ = position;
  notify();
}

void AppModel::toggleLoopPlayback() {
  auto* runtime = engine_.runtime();
  if (!selectedLoop_ || loadingLoop_ || runtime == nullptr) return;
  if (loopPlaying_) {
    if (!trackControl([](hook_keys::TrackPlayer& player) { player.pause(kTrackSource); return true; })) return;
    loopPlaying_ = false;
    loopPosition_ = 0;
    applyMetronome(false);
    notify();
    return;
  }
  // O click dos loops vem do arquivo, sem sincronizar o metrônomo.
  applyLoopChannelMode();
  const auto& loop = *selectedLoop_;
  bool shouldRepeat = loop.isLoop;
  if (!shouldRepeat) {
    const bool sidebarAll = workspace().getProperty("playlistSidebar").isObject() && playlistSidebar().scope == "all";
    if (sidebarAll) {
      shouldRepeat = playlistSidebar().repeatEnabled;
    } else if (loop.playlistID != libraryPlaylistID) {
      const auto list = playlist(loop.playlistID);
      shouldRepeat = list && list->repeatEnabled;
    }
  }
  const float rate = loop.isLoop ? static_cast<float>(tempo_ / 120.0) : 1.0f;
  const double sampleRate = runtime->tracks().sampleRate();
  const bool prepared = trackControl([&](hook_keys::TrackPlayer& player) {
    player.setLoop(kTrackSource, shouldRepeat);
    player.setPlaybackRate(kTrackSource, rate);
    return player.seek(kTrackSource, static_cast<std::uint64_t>(std::llround(loopPosition_ * sampleRate)));
  });
  if (!prepared) {
    playlistError = "N\xC3\xA3o foi poss\xC3\xADvel preparar o loop.";
    notify();
    return;
  }
  loopPlaying_ = true;
  applyMetronome(false);
  if (!trackControl([](hook_keys::TrackPlayer& player) { return player.play(kTrackSource, false); })) {
    loopPlaying_ = false;
    applyMetronome(false);
    playlistError = "N\xC3\xA3o foi poss\xC3\xADvel iniciar o loop.";
  }
  notify();
}

void AppModel::stopSelectedTrack() {
  if (selectedLoop_) (void)trackControl([](hook_keys::TrackPlayer& player) { player.pause(kTrackSource); return true; });
  loopPlaying_ = false;
  selectedLoop_.reset();
  loopPosition_ = 0;
  loopDuration_ = 0;
  applyMetronome(false);
}

void AppModel::advanceUserTrack() {
  const auto sidebar = playlistSidebar();
  if (workspace().getProperty("playlistSidebar").isObject() && sidebar.scope == "all") {
    if (!sidebar.autoAdvance || !selectedLoop_ || selectedLoop_->isLoop) return;
    const auto ranked = sidebarTracks("all");
    for (std::size_t index = 0; index + 1 < ranked.size(); ++index) {
      if (ranked[index].track.id != selectedLoop_->trackID) continue;
      const auto next = ranked[index + 1].track.id;
      selectPlaylist(libraryPlaylistID, true);
      selectUserTrack(next, true);
      return;
    }
    return;
  }
  if (!selectedLoop_) return;
  const auto list = playlist(selectedLoop_->playlistID);
  if (!list || list->isLoop || !list->autoAdvance) return;
  for (std::size_t index = 0; index + 1 < list->tracks.size(); ++index) {
    if (list->tracks[index].id != selectedLoop_->trackID) continue;
    workspace().setProperty("selectedPlaylist", juce::String(list->id));
    selectUserTrack(list->tracks[index + 1].id, true);
    return;
  }
}

bool AppModel::loopClickEnabled() const { return flagOf(session_, "loopClickEnabled", true); }

void AppModel::setLoopClickEnabled(bool enabled) {
  session_.getDynamicObject()->setProperty("loopClickEnabled", enabled);
  applyLoopChannelMode();
  scheduleSave();
  notify();
}

void AppModel::applyLoopChannelMode() {
  if (!selectedLoop_) return;
  const bool rightOnly = selectedLoop_->isLoop && !loopClickEnabled();
  (void)trackControl([rightOnly](hook_keys::TrackPlayer& player) { player.setRightChannelOnly(rightOnly); return true; });
}

/// No tick (60 Hz): a música que acabou de abrir, a posição da que toca, as importações e os loops baixados.
void AppModel::pollTracks() {
  auto* runtime = engine_.runtime();
  if (trackLoader_) {
    for (auto& result : trackLoader_->take()) {
      if (!pendingLoad_ || result.ticket != pendingLoad_->generation) continue;
      auto pending = *pendingLoad_;
      if (pending.engineGeneration != engineGeneration_ && runtime != nullptr) {
        // O motor foi refeito no meio: abre de novo na taxa nova.
        pendingLoad_->engineGeneration = engineGeneration_;
        trackLoader_->request(pending.generation, userMediaDirectory().getChildFile(pending.loop.key), runtime->tracks().sampleRate());
        continue;
      }
      pendingLoad_.reset();
      loadingLoop_ = false;
      double duration = -1;
      if (result.decoder && runtime != nullptr) {
        const auto frames = result.decoder->frameCount();
        if (runtime->tracks().load(kTrackSource, std::move(result.decoder))) duration = static_cast<double>(frames) / runtime->tracks().sampleRate();
      }
      if (!(duration > 0)) {
        playlistError = "N\xC3\xA3o foi poss\xC3\xADvel carregar " + pending.loop.name + ".";
        notify();
        continue;
      }
      selectedLoop_ = pending.loop;
      applyLoopChannelMode();
      loopDuration_ = duration;
      loopPosition_ = 0;
      loopPlaying_ = false;
      if (pending.loop.isLoop) setTimeSignature(pending.loop.numerator, pending.loop.denominator);
      applyMetronome(false);
      if (pending.autoplay) toggleLoopPlayback();
      notify();
    }
  }
  if (loopPlaying_ && !loadingLoop_ && selectedLoop_ && runtime != nullptr) {
    const auto status = runtime->tracks().status();
    if (status.activeId == kTrackSource) {
      loopPosition_ = static_cast<double>(status.positionFrames) / runtime->tracks().sampleRate();
      if (status.ended) {
        // Música terminou: a barra de progresso volta ao começo.
        loopPosition_ = 0;
        loopPlaying_ = false;
        applyMetronome(false);
        advanceUserTrack();
        notify();
      }
    }
  }
  if (mediaImporter_ && mediaImporter_->done()) {
    std::vector<Track> results;
    for (const auto& item : mediaImporter_->imported()) results.push_back({newID(), cleanName(item.name, "Audio"), item.key});
    const int failures = mediaImporter_->failures();
    mediaImporter_.reset();
    auto library = allLibraryTracks();
    library.insert(library.end(), results.begin(), results.end());
    setLibraryTracks(library);
    if (auto* list = playlistObject(importPlaylist_)) {
      auto tracks = list->getProperty("tracks");
      if (!tracks.isArray()) { list->setProperty("tracks", juce::Array<juce::var>()); tracks = list->getProperty("tracks"); }
      const int available = std::max(0, 2000 - tracks.size());
      for (int index = 0; index < std::min(available, static_cast<int>(results.size())); ++index)
        tracks.getArray()->add(trackVar(results[static_cast<std::size_t>(index)]));
      if (static_cast<int>(results.size()) > available) playlistError = "Limite de 2000 m\xC3\xBAsicas por playlist.";
    }
    importingMedia_ = false;
    if (failures > 0)
      playlistError = std::to_string(failures) + " arquivo(s) n\xC3\xA3o foram importados. Use MP3, WAV, M4A, AIFF ou CAF.";
    scheduleSave();
    notify();
  }
  for (auto it = loopJobs_.begin(); it != loopJobs_.end();) {
    const auto state = it->second->state();
    if (state == LoopDownloadJob::running) { ++it; continue; }
    const std::string key = it->second->key(), name = it->second->name();
    it = loopJobs_.erase(it);
    if (state == LoopDownloadJob::failed) {
      playlistError = "N\xC3\xA3o foi poss\xC3\xADvel baixar \"" + name + "\". Confira a internet e tente de novo.";
    } else {
      ensureLoops();
      auto* loops = playlistObject(loopsPlaylistID);
      const auto list = loops != nullptr ? playlistFrom(juce::var(loops)) : Playlist{};
      const bool duplicate = std::any_of(list.tracks.begin(), list.tracks.end(), [&](const Track& track) { return track.name == name; });
      if (loops == nullptr || duplicate) {
        userMediaDirectory().getChildFile(key).getParentDirectory().deleteRecursively();
      } else {
        auto tracks = loops->getProperty("tracks");
        if (!tracks.isArray()) { loops->setProperty("tracks", juce::Array<juce::var>()); tracks = loops->getProperty("tracks"); }
        tracks.getArray()->add(trackVar({newID(), cleanName(name, "Loop"), key}));
        saveNow();
      }
    }
    notify();
  }
}

// MARK: importar e editar

void AppModel::importTracks(const juce::Array<juce::File>& files, const std::string& playlistID) {
  if (importingMedia_ || applying_ || !playlist(playlistID) || isFixedPlaylist(playlistID) || files.size() > 2000 || files.isEmpty()) return;
  if (static_cast<int>(allLibraryTracks().size()) + files.size() > 10000) {
    playlistError = "Limite de 10000 m\xC3\xBAsicas na biblioteca.";
    notify();
    return;
  }
  importingMedia_ = true;
  importPlaylist_ = playlistID;
  mediaImporter_ = std::make_unique<MediaImporter>(files, userMediaDirectory(), [](const std::string& key) { return validMediaKey(key); });
  mediaImporter_->startThread();
  notify();
}

void AppModel::editPlaylist(const Playlist& value) {
  auto next = value;
  // Loops: o repeat fica sempre ligado.
  if (next.id == loopsPlaylistID) { next.repeatEnabled = true; next.autoAdvance = false; next.isLoop = false; }
  if (importingMedia_) return;
  auto& lists = playlistsArray();
  for (int index = 0; index < lists.size(); ++index) {
    if (upper(stringOf(lists[index], "id")) != next.id) continue;
    lists.set(index, playlistVar(next));
    applyMetronome(false);
    if (selectedLoop_ && selectedLoop_->playlistID == next.id) {
      const bool repeat = next.isLoop || next.repeatEnabled;
      (void)trackControl([repeat](hook_keys::TrackPlayer& player) { player.setLoop(kTrackSource, repeat); return true; });
    }
    scheduleSave();
    return;
  }
}

void AppModel::savePlaylist(const std::string& id, const std::string& name, bool loop, const std::set<std::string>& trackIDs) {
  if (importingMedia_ || loadingLoop_ || id == libraryPlaylistID || isFixedPlaylist(id)) return;
  const auto library = allLibraryTracks();
  const auto old = id.empty() ? std::nullopt : playlist(id);
  Playlist next;
  if (old) next = *old;
  else { next.id = newID(); next.name = "Playlist"; }
  next.name = cleanName(juce::String::fromUTF8(name.c_str()).substring(0, 40).toStdString(), "Playlist");
  next.isLoop = loop;
  if (loop) { next.repeatEnabled = false; next.autoAdvance = false; }
  std::vector<Track> selected;
  std::set<std::string> selectedKeys;
  for (const auto& track : library)
    if (trackIDs.count(track.id) > 0) { selected.push_back(track); selectedKeys.insert(track.key); }
  std::vector<Track> tracks;
  std::set<std::string> retained;
  if (old)
    for (const auto& track : old->tracks)
      if (selectedKeys.count(track.key) > 0) { tracks.push_back(track); retained.insert(track.key); }
  for (const auto& track : selected)
    if (retained.count(track.key) == 0) tracks.push_back({newID(), track.name, track.key});
  if (tracks.size() > 2000) {
    playlistError = "Limite de 2000 m\xC3\xBAsicas por playlist.";
    notify();
    return;
  }
  next.tracks = tracks;
  setLibraryTracks(library);
  if (auto* object = playlistObject(next.id)) {
    auto& lists = playlistsArray();
    for (int index = 0; index < lists.size(); ++index)
      if (lists[index].getDynamicObject() == object) { lists.set(index, playlistVar(next)); break; }
  } else {
    if (playlistsArray().size() >= 256) return;
    playlistsArray().add(playlistVar(next));
  }
  workspace().setProperty("selectedPlaylist", juce::String(next.id));
  workspace().removeProperty("selectedTrack");
  if (selectedLoop_ && selectedLoop_->playlistID == next.id &&
      std::none_of(next.tracks.begin(), next.tracks.end(), [&](const Track& track) { return track.id == selectedLoop_->trackID; }))
    stopSelectedTrack();
  editPlaylist(next);
  selectPlaylist(next.id);
}

void AppModel::removeLibraryTrack(const std::string& trackID) {
  if (importingMedia_ || loadingLoop_) return;
  auto library = allLibraryTracks();
  const auto found = std::find_if(library.begin(), library.end(), [&](const Track& track) { return track.id == trackID; });
  if (found == library.end()) return;
  const std::string key = found->key;
  library.erase(std::remove_if(library.begin(), library.end(), [&](const Track& track) { return track.key == key; }), library.end());
  setLibraryTracks(library);
  if (selectedLoop_ && selectedLoop_->key == key) stopSelectedTrack();
  for (auto& value : playlistsArray()) {
    auto tracks = value.getProperty("tracks", juce::var());
    if (!tracks.isArray()) continue;
    auto& array = *tracks.getArray();
    for (int index = array.size(); --index >= 0;)
      if (stringOf(array[index], "key") == key) array.remove(index);
  }
  const auto selected = upper(stringOf(juce::var(&workspace()), "selectedTrack"));
  if (!selected.empty()) {
    const auto list = selectedUserPlaylist();
    if (!list || std::none_of(list->tracks.begin(), list->tracks.end(), [&](const Track& track) { return track.id == selected; }))
      workspace().removeProperty("selectedTrack");
  }
  scheduleSave();
  notify();
}

void AppModel::deletePlaylist(const std::string& id) {
  if (importingMedia_ || loadingLoop_ || isFixedPlaylist(id) || id == libraryPlaylistID) return;
  if (selectedLoop_ && selectedLoop_->playlistID == id) stopSelectedTrack();
  setLibraryTracks(allLibraryTracks());
  auto& lists = playlistsArray();
  for (int index = lists.size(); --index >= 0;)
    if (upper(stringOf(lists[index], "id")) == id) lists.remove(index);
  if (upper(stringOf(juce::var(&workspace()), "selectedPlaylist")) == id) {
    workspace().removeProperty("selectedPlaylist");
    workspace().removeProperty("selectedTrack");
  }
  // Os arquivos continuam guardados (o backup ainda os leva), como no Mac.
  scheduleSave();
  notify();
}

void AppModel::removeTrack(const std::string& trackID, const std::string& playlistID) {
  auto* list = playlistObject(playlistID);
  if (list == nullptr || importingMedia_ || loadingLoop_) return;
  if (selectedLoop_ && selectedLoop_->trackID == trackID) stopSelectedTrack();
  setLibraryTracks(allLibraryTracks());
  auto tracks = list->getProperty("tracks");
  if (tracks.isArray()) {
    auto& array = *tracks.getArray();
    for (int index = array.size(); --index >= 0;)
      if (upper(stringOf(array[index], "id")) == trackID) array.remove(index);
  }
  if (upper(stringOf(juce::var(&workspace()), "selectedTrack")) == trackID) workspace().removeProperty("selectedTrack");
  scheduleSave();
  notify();
}

// MARK: Loops do R2

void AppModel::loadLoopCatalog() {
  loopCatalog_.clear();
  const auto value = juce::JSON::parse(juce::File(resources_).getChildFile("BronzeLoops").getChildFile("r2-loops.json"));
  loopHost_ = stringOf(value, "host");
  const auto files = value.getProperty("files", juce::var());
  if (!files.isArray()) return;
  for (const auto& file : *files.getArray()) {
    CatalogLoop item;
    item.key = stringOf(file, "key");
    item.name = stringOf(file, "name");
    item.size = static_cast<std::int64_t>(file.getProperty("size", 0));
    if (!item.key.empty() && !item.name.empty()) loopCatalog_.push_back(item);
  }
}

std::vector<AppModel::CatalogLoop> AppModel::pendingCatalogLoops() const {
  std::set<std::string> downloaded;
  if (const auto loops = playlist(loopsPlaylistID))
    for (const auto& track : loops->tracks) downloaded.insert(track.name);
  std::vector<CatalogLoop> out;
  for (const auto& item : loopCatalog_)
    if (downloaded.count(item.name) == 0) out.push_back(item);
  return out;
}

void AppModel::downloadCatalogLoop(const CatalogLoop& item) {
  if (!libraryUnlocked_) {
    playlistError = "Desbloqueie a biblioteca para baixar os loops.";
    notify();
    return;
  }
  const auto pending = pendingCatalogLoops();
  if (!persistenceAvailable_ || applying_ || loopJobs_.count(item.key) > 0 || loopHost_.empty() ||
      std::none_of(pending.begin(), pending.end(), [&](const CatalogLoop& loop) { return loop.key == item.key; }))
    return;
  const auto fileName = juce::String(item.key).fromLastOccurrenceOf("/", false, false).toStdString();
  const std::string key = newID() + "/" + fileName;
  if (!validMediaKey(key)) return;
  auto job = std::make_unique<LoopDownloadJob>(juce::URL("https://" + juce::String(loopHost_) + "/" + escapedPath(item.key)),
                                              userMediaDirectory().getChildFile(key), key, item.name);
  job->startThread();
  loopJobs_[item.key] = std::move(job);
  notify();
}

void AppModel::deleteCatalogLoop(const std::string& trackID) {
  const auto loops = playlist(loopsPlaylistID);
  if (!loops || loadingLoop_ || importingMedia_) return;
  const auto track = std::find_if(loops->tracks.begin(), loops->tracks.end(), [&](const Track& item) { return item.id == trackID; });
  if (track == loops->tracks.end()) return;
  const std::string key = track->key;
  removeTrack(trackID, loopsPlaylistID);
  if (validMediaKey(key)) userMediaDirectory().getChildFile(key).getParentDirectory().deleteRecursively();
  saveNow();
}

}  // namespace bk
