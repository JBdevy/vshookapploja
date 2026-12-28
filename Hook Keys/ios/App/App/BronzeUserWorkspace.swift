import Foundation

struct BronzeSynthPreset: Codable, Equatable, Sendable {
    var name = "Empty"
    var sound: BronzeSynth?
    var envelope = BronzeEnvelope()
    var color = 0
}

extension BronzeSynthPreset {
    func displayName(at index: Int) -> String {
        let presets = BronzeCatSynthCatalog.shared.presets
        if sound == nil, presets.indices.contains(index), name == "Empty" {
            return presets[index].name
        }
        return name
    }

    init(from decoder: Decoder) throws {
        let fields = try decoder.container(keyedBy: CodingKeys.self)
        name = try fields.decodeIfPresent(String.self, forKey: .name) ?? "Empty"
        color = try fields.decodeIfPresent(Int.self, forKey: .color) ?? 0
        envelope = try fields.decodeIfPresent(BronzeEnvelope.self, forKey: .envelope) ?? BronzeEnvelope()
        if fields.contains(.sound), try !fields.decodeNil(forKey: .sound) {
            enum PatchKey: String, CodingKey { case catPatch }
            let patch = try fields.nestedContainer(keyedBy: PatchKey.self, forKey: .sound)
            if patch.contains(.catPatch) { sound = try fields.decode(BronzeSynth.self, forKey: .sound) }
        }
    }

    static func factory(_ index: Int) -> Self? {
        let bank = BronzeCatSynthCatalog.shared.presets
        guard bank.indices.contains(index) else { return nil }
        let sound = BronzeSynth(catPatch: bank[index].values, holdMs: bank[index].holdMs)
        return Self(name: bank[index].name, sound: sound, envelope: sound.envelope, color: bank[index].color)
    }
}

struct BronzeUserTrack: Codable, Equatable, Sendable, Identifiable {
    var id = UUID()
    var name: String
    var key: String
}

struct BronzeUserPlaylist: Codable, Equatable, Sendable, Identifiable {
    var id = UUID()
    var name: String
    var isLoop = false
    var tracks: [BronzeUserTrack] = []
    var repeatEnabled = false
    var autoAdvance = false
    var numerator = 4
    var denominator = 4
}

struct BronzePlaylistBlock: Codable, Equatable, Sendable, Identifiable {
    var id = UUID()
    var scope: String
    var name: String
}

struct BronzePlaylistSidebarSettings: Codable, Equatable, Sendable {
    var scope = "all"
    var repeatEnabled = false
    var autoAdvance = false
    var blocks: [BronzePlaylistBlock] = []
    var order: [String: [String]] = [:]

    func validate() throws {
        guard blocks.count <= 2000, Set(blocks.map(\.id)).count == blocks.count,
              scope.count <= 64, order.count <= 258 else { throw BronzeSessionError.invalid }
        for block in blocks {
            try BronzeUserWorkspace.validateName(block.name)
            guard block.scope.count <= 64 else { throw BronzeSessionError.invalid }
        }
        for (key, ids) in order {
            guard key.count <= 64, ids.count <= 10000, Set(ids).count == ids.count,
                  ids.allSatisfy({ $0.count <= 64 }) else { throw BronzeSessionError.invalid }
        }
    }
}

struct BronzeUserFX: Codable, Equatable, Sendable {
    var triggerMode: String?
    var gateRelease: String?
    func mode(bank: Int) -> Int {
        if bank == 0 { return 0 }
        return (triggerMode ?? "toggle") == "toggle" ? 1 : gateRelease == "continue-press" ? 2 : 0
    }
    var name = "Empty"
    var key: String?
    var gainDb = 0.0
    var color = 0
}

struct BronzeFXBank: Codable, Equatable, Sendable {
    var name: String
    var pads = (0..<12).map { BronzeUserFX(name: "FX \($0 + 1)", color: $0 % 8) }
}

enum BronzeBankFaderMode: String, Codable, CaseIterable {
    case standard = "default"
    case master
    case remap = "bank2" // Stored key of the original Bank mode.

    var sharesVolumes: Bool { self == .master }
    var usesPresetMappings: Bool { self == .remap }

    var label: String {
        switch self {
        case .standard: return "Default"
        case .master: return "Master"
        case .remap: return "Remap"
        }
    }

    /// Reads a stored mode. The retired "remap2" (Remap 2) opens as Remap.
    init?(stored value: String) {
        self.init(rawValue: value == "remap2" ? Self.remap.rawValue : value)
    }

    init(from decoder: Decoder) throws {
        let value = try decoder.singleValueContainer().decode(String.self)
        guard let mode = Self(stored: value) else {
            throw DecodingError.dataCorrupted(.init(codingPath: decoder.codingPath,
                                                    debugDescription: "Unknown fader mode \(value)"))
        }
        self = mode
    }
}

struct BronzeBankFaders: Codable, Equatable, Sendable {
    var mode: BronzeBankFaderMode = .standard
    var volumes = Array(repeating: 1.0, count: BronzePlayerLayout.moduleCount)

    init(mode: BronzeBankFaderMode = .standard, volumes: [Double] = Array(repeating: 1.0, count: BronzePlayerLayout.moduleCount)) {
        self.mode = mode; self.volumes = Self.filled(volumes)
    }

    // Bancos salvos com 8 faders ganham as posições dos módulos novos em 0 dB.
    static func filled(_ volumes: [Double]) -> [Double] {
        volumes.count < BronzePlayerLayout.moduleCount
            ? volumes + Array(repeating: 1.0, count: BronzePlayerLayout.moduleCount - volumes.count) : volumes
    }

    // Volumes salvos quando o fader ia até +6 dB abrem em 0 dB.
    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        mode = try values.decode(BronzeBankFaderMode.self, forKey: .mode)
        volumes = Self.filled(try values.decode([Double].self, forKey: .volumes).map { min(BronzeModuleGain.maximumValue, $0) })
    }

    func playbackModules(_ modules: [BronzeModuleSnapshot]) -> [BronzeModuleSnapshot] {
        guard mode.sharesVolumes, volumes.count == modules.count else { return modules }
        return zip(modules, volumes).map { module, level in
            var result = module
            result.fader = level
            return result
        }
    }
}

/// A module saved in Favorites: its timbre and every setting made on it.
struct BronzeModuleFavorite: Codable, Equatable, Identifiable, Sendable {
    var id = UUID()
    var name: String
    var module: BronzeModuleSnapshot
}

/// A preset saved in Favorites (categoria Presets): o preset inteiro, com todos os módulos.
struct BronzePresetFavorite: Codable, Equatable, Identifiable, Sendable {
    var id = UUID()
    var name: String
    var preset: BronzePresetSlot
}

struct BronzeUserWorkspace: Codable, Equatable, Sendable {
    var bankFaders: [Int: BronzeBankFaders]?
    // Velocity Global: a curva dos módulos em Global (nil = Middle até alguém escolher Global).
    var globalVelocity: BronzeGlobalVelocityCurve?
    // Optional: sessions saved before Favorites open with none.
    var moduleFavorites: [BronzeModuleFavorite]?
    var presetFavorites: [BronzePresetFavorite]?
    var presetBankNames: [String]?
    var playlistSidebar: BronzePlaylistSidebarSettings?
    var mixer: BronzeMixerSettings?
    var catalogDownloads: [String: String]?
    var catalogInstalls: [String: BronzeCatalogInstall]?
    var midi: BronzeMIDISettings?
    // Keep Android-only controls when a portable backup is opened and exported on Apple.
    var portableAndroidSettings: Data?
    static let factorySynthPresets = (0..<16).map { index in
        BronzeSynthPreset.factory(index) ?? BronzeSynthPreset(color: index % 8)
    }
    var synthPresets = factorySynthPresets
    var activeSynthPreset: Int? = 0

    var playlists: [BronzeUserPlaylist] = []
    // Library files are independent of playlists, as in the Android manager.
    // Optional for old sessions; existing playlist files appear in All too.
    var libraryTracks: [BronzeUserTrack]?
    static let libraryPlaylistID = UUID(uuidString: "00000000-0000-0000-0000-000000000001")!
    // Playlist fixa das gravações do Rec (Mac e iPad). Os arquivos dela não
    // entram na biblioteca All nem nas outras playlists.
    static let myRecordPlaylistID = UUID(uuidString: "00000000-0000-0000-0000-000000000002")!
    static let myRecordName = "My Record"
    // Playlist fixa dos loops do R2 (23-Loops). Aparece para todos; só quem desbloqueou a biblioteca
    // baixa e toca. O repeat fica sempre ligado. Os loops baixados não entram na All.
    static let loopsPlaylistID = UUID(uuidString: "00000000-0000-0000-0000-000000000003")!
    static let loopsName = "Loops"
    /// Playlists que o usuário não edita nem apaga.
    static func isFixed(_ id: UUID?) -> Bool { id == myRecordPlaylistID || id == loopsPlaylistID }
    // Fontes do Rec (bits do motor): 1 Playlist, 2 Pads, 4 Efeitos, 8 Click,
    // 16 Módulos. nil grava todas.
    var recordSources: Int?
    var allLibraryTracks: [BronzeUserTrack] {
        var keys = Set<String>()
        return ((libraryTracks ?? []) + playlists.filter { !Self.isFixed($0.id) }.flatMap(\.tracks))
            .filter { keys.insert($0.key).inserted }
    }
    mutating func ensureMyRecord() {
        guard !playlists.contains(where: { $0.id == Self.myRecordPlaylistID }) else { return }
        playlists.insert(BronzeUserPlaylist(id: Self.myRecordPlaylistID, name: Self.myRecordName), at: 0)
    }
    mutating func ensureLoops() {
        if let index = playlists.firstIndex(where: { $0.id == Self.loopsPlaylistID }) {
            playlists[index].name = Self.loopsName
            playlists[index].isLoop = false
            playlists[index].repeatEnabled = true
            playlists[index].autoAdvance = false
            return
        }
        let after = playlists.firstIndex(where: { $0.id == Self.myRecordPlaylistID }).map { $0 + 1 } ?? 0
        playlists.insert(BronzeUserPlaylist(id: Self.loopsPlaylistID, name: Self.loopsName, repeatEnabled: true), at: after)
    }
    func playlist(_ id: UUID?) -> BronzeUserPlaylist? {
        if id == Self.libraryPlaylistID {
            return BronzeUserPlaylist(id: Self.libraryPlaylistID, name: "All", tracks: allLibraryTracks,
                repeatEnabled: playlistSidebar?.repeatEnabled ?? false, autoAdvance: playlistSidebar?.autoAdvance ?? false)
        }
        return playlists.first { $0.id == id }
    }
    // nil is the immutable bundled playlist. IDs survive reordering/removal.
    var selectedPlaylist: UUID? = BronzePlayerLayout.mobile ? Self.libraryPlaylistID : nil
    var selectedTrack: UUID?
    static let churchNames = ["Kick", "Bump", "SineDrop", "BourineFx", "ClapFx", "ClapVerb", "ClapBourine", "PluckFx", "ClipVerb", "Carillon", "DoupFx", "Reverse"]
    var fxBanks = (0..<8).map { bank in
        BronzeFXBank(name: bank == 0 ? "Church" : "FX \(bank + 1)", pads: (0..<12).map {
            BronzeUserFX(name: bank == 0 ? Self.churchNames[$0] : "FX \($0 + 1)", color: $0 % 8)
        })
    }

    /// O editor do preset só muda nome e cor; o som se grava sozinho (storeActiveSynth).
    mutating func renameSynthPreset(at index: Int, name: String, color: Int) {
        guard synthPresets.indices.contains(index) else { return }
        synthPresets[index].name = Self.name(name, fallback: synthPresets[index].displayName(at: index))
        synthPresets[index].color = min(7, max(0, color))
    }

    /// Cada ajuste do Bronze Synth fica no preset selecionado, sem botão de salvar.
    mutating func storeActiveSynth(_ sound: BronzeSynth) {
        let index = activeSynthPreset ?? 0
        guard synthPresets.indices.contains(index) else { return }
        synthPresets[index].sound = sound
        synthPresets[index].envelope = sound.envelope
    }

    mutating func restoreFactorySynthPreset(at index: Int) -> BronzeSynth? {
        guard synthPresets.indices.contains(index), let preset = BronzeSynthPreset.factory(index) else { return nil }
        synthPresets[index] = preset
        return preset.sound
    }

    mutating func prepareForPlayer() {
        if BronzeRecordingSupport.available { ensureMyRecord() }
        ensureLoops()
        guard BronzePlayerLayout.mobile else { return }
        if fxBank >= BronzePlayerLayout.fxBankCount { fxBank = 0 }
        if selectedPlaylist == nil { selectedPlaylist = Self.libraryPlaylistID }
        if playlistSidebar?.scope == "bundled" { playlistSidebar?.scope = "all" }
        for index in playlists.indices { playlists[index].isLoop = false }
    }

    mutating func restoreChurchNames() {
        prepareForPlayer()
        guard fxBanks.count == 8, fxBanks[0].pads.count == 12 else { return }
        for index in 0..<12 where fxBanks[0].pads[index].name == "FX \(index + 1)" {
            fxBanks[0].pads[index].name = Self.churchNames[index]
        }
    }
    var fxBank = 0

    func validate() throws {
        for (bank, faders) in bankFaders ?? [:] {
            guard (0..<6).contains(bank), faders.volumes.count == BronzePlayerLayout.moduleCount,
                  faders.volumes.allSatisfy({ $0.isFinite && (0...BronzeModuleGain.maximumValue).contains($0) }) else { throw BronzeSessionError.invalid }
        }
        if let presetBankNames {
            guard presetBankNames.count == 6 else { throw BronzeSessionError.invalid }
            for name in presetBankNames { try Self.validateName(name); guard name.count <= 12 else { throw BronzeSessionError.invalid } }
        }
        try playlistSidebar?.validate()
        try mixer?.validate()
        try globalVelocity?.validate()
        if let moduleFavorites {
            guard moduleFavorites.count <= 512, Set(moduleFavorites.map(\.id)).count == moduleFavorites.count else { throw BronzeSessionError.invalid }
            for favorite in moduleFavorites {
                try Self.validateName(favorite.name)
                guard favorite.name.count <= 40 else { throw BronzeSessionError.invalid }
                if let key = favorite.module.soundFontKey { try BronzeSessionStore.validateSoundFontKey(key) }
                else if favorite.module.vocoder == nil { throw BronzeSessionError.invalid }
            }
        }
        if let presetFavorites {
            guard presetFavorites.count <= 512, Set(presetFavorites.map(\.id)).count == presetFavorites.count else { throw BronzeSessionError.invalid }
            for favorite in presetFavorites {
                try Self.validateName(favorite.name)
                guard favorite.name.count <= 40, favorite.preset.modules?.isEmpty == false else { throw BronzeSessionError.invalid }
                for key in favorite.preset.modules?.compactMap(\.soundFontKey) ?? [] { try BronzeSessionStore.validateSoundFontKey(key) }
            }
        }
        for (id, install) in catalogInstalls ?? [:] {
            guard catalogDownloads?[id] != nil, install.version > 0,
                  !install.objectKey.isEmpty, install.objectKey.count <= 2048,
                  !install.objectKey.contains("\0") else { throw BronzeSessionError.invalid }
        }
        for (id, key) in catalogDownloads ?? [:] {
            guard !id.isEmpty, id.count <= 120 else { throw BronzeSessionError.invalid }
            try BronzeSessionStore.validateSoundFontKey(key)
        }
        try midi?.validate()
        guard recordSources.map({ (1...31).contains($0) }) ?? true,
              playlists.first(where: { $0.id == Self.myRecordPlaylistID })?.isLoop != true,
              playlists.first(where: { $0.id == Self.loopsPlaylistID })?.isLoop != true else { throw BronzeSessionError.invalid }
        guard synthPresets.count == 16, activeSynthPreset.map({ (0..<16).contains($0) }) ?? true,
              fxBanks.count == 8, fxBanks[0].name == "Church", (0..<8).contains(fxBank),
              playlists.count <= 256, Set(playlists.map(\.id)).count == playlists.count,
              !playlists.contains(where: { $0.id == Self.libraryPlaylistID }),
              selectedPlaylist.map({ playlist($0) != nil }) ?? true else { throw BronzeSessionError.invalid }
        if let libraryTracks {
            guard libraryTracks.count <= 10000, Set(libraryTracks.map(\.id)).count == libraryTracks.count,
                  Set(libraryTracks.map(\.key)).count == libraryTracks.count else { throw BronzeSessionError.invalid }
            for track in libraryTracks { try Self.validateName(track.name); try BronzeUserMediaStore.validateKey(track.key) }
        }
        for preset in synthPresets {
            try Self.validateName(preset.name); try preset.sound?.validate(); try preset.envelope.validate()
            guard (0..<8).contains(preset.color) else { throw BronzeSessionError.invalid }
        }
        var trackIDs = Set<UUID>()
        for list in playlists {
            try Self.validateName(list.name)
            guard list.tracks.count <= 2000, (1...16).contains(list.numerator), (1...16).contains(list.denominator),
                  !list.isLoop || (!list.repeatEnabled && !list.autoAdvance) else { throw BronzeSessionError.invalid }
            for track in list.tracks {
                try Self.validateName(track.name); try BronzeUserMediaStore.validateKey(track.key)
                guard trackIDs.insert(track.id).inserted else { throw BronzeSessionError.invalid }
            }
        }
        if let selectedTrack {
            guard let list = playlist(selectedPlaylist),
                  list.tracks.contains(where: { $0.id == selectedTrack }) else { throw BronzeSessionError.invalid }
        }
        for (bankIndex, bank) in fxBanks.enumerated() {
            try Self.validateName(bank.name)
            guard bank.pads.count == 12 else { throw BronzeSessionError.invalid }
            for pad in bank.pads {
                try Self.validateName(pad.name)
                guard pad.triggerMode.map({ ["toggle", "gate"].contains($0) }) ?? true,
                      pad.gateRelease.map({ ["infinite", "continue-press"].contains($0) }) ?? true else { throw BronzeSessionError.invalid }
                guard pad.gainDb.isFinite, (-36...0).contains(pad.gainDb), (0..<8).contains(pad.color) else { throw BronzeSessionError.invalid }
                if let key = pad.key {
                    guard bankIndex != 0 else { throw BronzeSessionError.invalid }
                    try BronzeUserMediaStore.validateKey(key)
                }
            }
        }
    }
    static func validateName(_ name: String) throws {
        guard !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty, name.count <= 120,
              !name.contains("\0") else { throw BronzeSessionError.invalid }
    }
    static func name(_ value: String, fallback: String) -> String {
        let clean = String(value.replacingOccurrences(of: "\0", with: "").trimmingCharacters(in: .whitespacesAndNewlines).prefix(120))
        return clean.isEmpty ? fallback : clean
    }
}

// Optional in older backups; opening those sessions keeps the original defaults.
struct BronzeMixerSettings: Codable, Equatable, Sendable {
    var levels = Array(repeating: 1.0, count: 5)
    var enabled = Array(repeating: true, count: 5)
    var octave = 0
    var transpose = 0
    var mono = false
    var channelStarts: [Int]?
    var channelCounts: [Int]?
    func channelStart(_ index: Int) -> Int { channelStarts?[index] ?? 0 }
    func channelCount(_ index: Int) -> Int { channelCounts?[index] ?? 2 }
    func validate() throws {
        guard levels.count == 5, levels.allSatisfy({ $0.isFinite && (0...1).contains($0) }),
              enabled.count == 5, (-3...3).contains(octave), (-12...12).contains(transpose)
        else { throw BronzeSessionError.invalid }
        if let starts = channelStarts { guard starts.count == 5, starts.allSatisfy({ (0...31).contains($0) }) else { throw BronzeSessionError.invalid } }
        if let counts = channelCounts { guard counts.count == 5, counts.allSatisfy({ (1...2).contains($0) }) else { throw BronzeSessionError.invalid } }
        for index in 0..<5 { guard channelStart(index) + channelCount(index) <= 32 else { throw BronzeSessionError.invalid } }
    }
}

struct BronzeCCMapping: Codable, Equatable, Sendable {
    var device: String
    var channel: Int
    var controller: Int
    var minimum = 0.0
    var maximum = 1.0
    var inverted = false
    /// Learned from a Program Change (presets and banks): `controller` then holds the program number.
    var program: Bool? = nil
    /// Modo 2 · MX61: o banco (Bank Select MSB/LSB) que veio antes do Program Change aprendido.
    var bankMSB: Int? = nil
    var bankLSB: Int? = nil
    /// Modo Learn Note: aprendido por Note On (presets); `controller` guarda a nota.
    var note: Bool? = nil
    func matches(device inputDevice: String, channel inputChannel: Int, controller inputCC: Int) -> Bool {
        program != true && note != true && controller == inputCC && (channel == 0 || channel == inputChannel) && (device.isEmpty || device == inputDevice)
    }
    func matchesProgram(device inputDevice: String, channel inputChannel: Int, program inputProgram: Int,
                        bank: MX61PerformanceBank = MX61PerformanceBank()) -> Bool {
        program == true && controller == inputProgram && (channel == 0 || channel == inputChannel) && (device.isEmpty || device == inputDevice)
            && (bankMSB == nil || (bankMSB == bank.msb && (bankLSB ?? 0) == (bank.lsb ?? 0)))
    }
    func matchesNote(device inputDevice: String, channel inputChannel: Int, note inputNote: Int) -> Bool {
        note == true && controller == inputNote && (channel == 0 || channel == inputChannel) && (device.isEmpty || device == inputDevice)
    }
    /// "CC 21" or "PC 5" (Program Change numbers are shown from 1, like the keyboards); with the MX61 bank, "PC 17 · Banco 63/80".
    var label: String {
        if note == true {
            // Mesmo nome de nota do resto do app (60 = C3).
            let names = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
            return "Nota \(names[(controller % 12 + 12) % 12])\(controller / 12 - 2)"
        }
        guard program == true else { return "CC \(controller)" }
        guard let bankMSB else { return "PC \(controller + 1)" }
        return "PC \(controller + 1) · Banco \(bankMSB)/\(bankLSB ?? 0)"
    }
    /// Targets that may be learned from a Program Change.
    static func acceptsProgram(_ target: String) -> Bool { target.hasPrefix("preset-slot:") || target.hasPrefix("bank:") }
    func normalized(_ value: Int) -> Double {
        let n = Double(min(127, max(0, value))) / 127
        return minimum + (inverted ? 1 - n : n) * (maximum - minimum)
    }
}

struct BronzeMIDINoteMapping: Codable, Equatable, Sendable {
    var note: Int
    var kind: Int // 1 continuous pad; 2 FX (channel 10, all connected inputs).
    var bank: Int
    var item: Int
}

enum BronzeCompatibilityMode: Int, Codable, CaseIterable, Sendable {
    case off, cc91, mx61, note

    var title: String {
        switch self {
        case .off: return "Desligado"
        case .cc91: return "Modo 1 · CC 91"
        case .mx61: return "Modo PC Sy"
        case .note: return "Modo Learn Note"
        }
    }
    /// Modos 1 e PC Sy: o motor não recebe o Program Change nem os CCs que os teclados usam nos presets.
    var filtersEngineMessages: Bool { self == .cc91 || self == .mx61 }
}

/// Último Bank Select (CC 0 / CC 32) de cada entrada e canal: o Modo 2 · MX61 aprende e confere
/// o Program Change junto com ele, como o MX61 manda nas Performances.
struct MX61PerformanceBank: Sendable {
    private(set) var msb: Int?
    private(set) var lsb: Int?

    mutating func receive(controller: Int, value: Int) {
        if controller == 0 { msb = value }
        if controller == 32 { lsb = value }
    }
}

struct BronzeMIDISettings: Codable, Equatable, Sendable {
    var mode: BronzeCompatibilityMode = .off
    var compatibility: Bool { mode != .off }
    var controls: [String: BronzeCCMapping] = [:]
    var notes: [BronzeMIDINoteMapping] = []
    func validate() throws {
        let allowed = Set(BronzeMIDITarget.all.map(\.id)).union((0..<96).map { "preset:\($0)" })
        guard controls.count <= allowed.count, notes.count <= 128,
              Set(notes.map(\.note)).count == notes.count else { throw BronzeSessionError.invalid }
        for (target, map) in controls {
            guard allowed.contains(target), map.device.count <= 256, (1...16).contains(map.channel) || (map.channel == 0 && map.device.isEmpty), (0...127).contains(map.controller),
                  map.minimum.isFinite, map.maximum.isFinite, (0...1).contains(map.minimum), (map.minimum...1).contains(map.maximum) else { throw BronzeSessionError.invalid }
        }
        for note in notes {
            guard (0...127).contains(note.note), (1...2).contains(note.kind), (0..<12).contains(note.item),
                  (0..<(note.kind == 1 ? 2 : 8)).contains(note.bank) else { throw BronzeSessionError.invalid }
        }
    }
}

extension BronzeMIDISettings {
    private enum CodingKeys: String, CodingKey { case compatibility, presetCompatibilityMode, controls, notes }

    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        if let saved = try values.decodeIfPresent(BronzeCompatibilityMode.self, forKey: .presetCompatibilityMode) {
            mode = saved
        } else {
            mode = try values.decodeIfPresent(Bool.self, forKey: .compatibility) == true ? .cc91 : .off
        }
        controls = try values.decode([String: BronzeCCMapping].self, forKey: .controls)
        notes = try values.decode([BronzeMIDINoteMapping].self, forKey: .notes)
    }

    func encode(to encoder: Encoder) throws {
        var values = encoder.container(keyedBy: CodingKeys.self)
        try values.encode(mode, forKey: .presetCompatibilityMode)
        try values.encode(mode == .cc91, forKey: .compatibility)
        try values.encode(controls, forKey: .controls)
        try values.encode(notes, forKey: .notes)
    }
}

struct BronzeMIDITarget: Identifiable, Equatable {
    let id: String
    let name: String
    var continuous = false
    static let all = makeTargets(mobile: false)
    static let available = BronzePlayerLayout.mobile ? makeTargets(mobile: true) : all

    /// Comandos gerais que valem para todos os presets mesmo no modo Remap: BPM,
    /// Tap, Click, Play/Stop, volumes principais, filtro dos Pads, troca de preset
    /// e banco. Todo o resto (volume, ON/OFF, SOLO e o que fica em Settings de cada
    /// módulo) ganha mapeamento próprio por preset no Remap.
    static let globalPrefixes: Set<String> = ["tempo", "tap", "click", "transport", "rec", "output",
        "padLow", "padHigh", "preset-slot", "bank", "bank-step", "note"]
    static func isPresetScoped(_ target: String) -> Bool {
        let prefix = target.split(separator: ":", maxSplits: 1).first.map(String.init) ?? target
        return !target.isEmpty && !globalPrefixes.contains(prefix)
    }

    private static func makeTargets(mobile: Bool) -> [Self] {
        var result: [Self] = [Self(id: "tempo:-", name: "BPM −0,5"), Self(id: "tempo:+", name: "BPM +0,5"),
            Self(id: "tap", name: "Tap Tempo"), Self(id: "click", name: "Metrônomo ON/OFF"), Self(id: "transport", name: "Play / Stop"), Self(id: "rec", name: "REC"),
            Self(id: "padLow", name: "Pads · Low", continuous: true), Self(id: "padHigh", name: "Pads · High", continuous: true)]
        for bus in 0..<5 { result.append(Self(id: "output:\(bus)", name: "Volume · \(["Playlist", "Pads", "Effects", "Metrônomo", "Módulos"][bus])", continuous: true)) }
        for module in mobile ? BronzePlayerLayout.moduleIDs : Array(0..<BronzePlayerLayout.moduleCount) {
            let prefix = "Módulo \(mobile ? BronzePlayerLayout.moduleNumber(module) : module + 1) · "
            for (key, title, continuous) in [("fader", "Volume", true), ("on", "ON/OFF", false), ("solo", "Solo", false)] {
                result.append(Self(id: "\(key):\(module)", name: prefix + title, continuous: continuous))
            }
            for key in ["velocity", "modRate", "modDepth", "glide"] {
                result.append(Self(id: "performance:\(module):\(key)", name: prefix + ["velocity": "Limite Velocity", "modRate": "Mod · Rate", "modDepth": "Mod · Intensity", "glide": "Glide"][key]!, continuous: true))
            }
            for key in ["rate", "gate", "swing", "depth"] where module != 6 {
                result.append(Self(id: "arp:\(module):\(key)", name: prefix + "Arpeggiator · " + key, continuous: true))
            }
            for key in ["rate"] + BronzePulseParameter.allCases.map(\.rawValue) {
                result.append(Self(id: "pulse:\(module):\(key)", name: prefix + "Pulse · " + key, continuous: true))
            }
            for (index, title) in ["Attack", "Release", "Hold", "Decay", "Sustain"].enumerated() {
                result.append(Self(id: "env:\(module):\(index)", name: prefix + title, continuous: true))
            }
            for band in 0..<5 { for parameter in 0..<3 {
                result.append(Self(id: "eq:\(module):\(band):\(parameter)", name: prefix + "EQ \(band + 1) · \(["Freq", "Gain", "Q"][parameter])", continuous: true))
            } }
            for parameter in 0..<2 {
                result.append(Self(id: "reverb:\(module):\(parameter)", name: prefix + "Reverb · \(parameter == 0 ? "Mix" : "Time")", continuous: true))
            }
            result.append(Self(id: "reverb:\(module):2", name: prefix + "Reverb · Low Cut", continuous: true))
            result.append(Self(id: "reverb:\(module):3", name: prefix + "Reverb · Mod (Shimmer)", continuous: true))
            for parameter in 0..<3 {
                result.append(Self(id: "delay:\(module):\(parameter)", name: prefix + "Delay · \(["Tempo", "Feedback", "Mix"][parameter])", continuous: true))
            }
            for kind in BronzeProcessorKind.allCases where module != 6 || kind.allowedOnOrgan {
                for (parameter, spec) in kind.parameters.enumerated() {
                    result.append(Self(id: "fx:\(module):\(kind.rawValue):\(parameter)", name: prefix + kind.rawValue + " · " + spec.name, continuous: true))
                }
            }
            for parameter in BronzeToneParameter.allCases where parameter == .gain
                ? BronzeToneParameter.moduleHasGain(module) : BronzePlayerLayout.isSampleModule(module) {
                result.append(Self(id: "tone:\(module):\(parameter.index)", name: prefix + "Filter · " + parameter.rawValue, continuous: true))
            }
            if BronzePlayerLayout.isNormal(module) {
                for parameter in BronzeVocoderParameter.allCases {
                    result.append(Self(id: "vocoder:\(module):\(parameter.index)", name: prefix + "Vocoder · " + parameter.name, continuous: true))
                }
            }
            for effect in ["eqOn", "reverbOn", "delayOn", "chorusOn", "wahOn", "phaserOn", "ampOn", "pulseOn"] + (module == 6 ? [] : ["compressorOn", "vibesOn", "arpOn"]) {
                result.append(Self(id: "\(effect):\(module)", name: prefix + effect))
            }
        }
        for index in 0..<(mobile ? BronzePlayerLayout.slotsPerBank : 16) { result.append(Self(id: "preset-slot:\(index)", name: "Preset \(index + 1) · Banco selecionado")) }
        result.append(Self(id: "bank-step:-1", name: "Banco anterior"))
        result.append(Self(id: "bank-step:1", name: "Próximo banco"))
        for index in 0..<(mobile ? BronzePlayerLayout.bankCount : 6) { result.append(Self(id: "bank:\(index)", name: "Banco \(["A", "B", "C", "D", "E", "F"][index])")) }
        for index in 0..<9 { result.append(Self(id: "drawbar:\(index)", name: "B3 · Drawbar \(index + 1)", continuous: true)) }
        for key in ["Slow", "Fast", "Acceleration", "Depth"] { result.append(Self(id: "rotaryParam:0:\(key)", name: "Rotary · " + key, continuous: true)) }
        result.append(Self(id: "rotary", name: "B3 · Slow/Fast")); result.append(Self(id: "cabinet", name: "B3 · Gabinet"))
        for section in BronzeCatSynthCatalog.shared.sections {
            for index in section.indices {
                let name = BronzeCatSynthCatalog.shared.controls[index].name
                result.append(Self(id: "catsynth:\(index)", name: "\(section.name) · \(name)", continuous: true))
            }
        }
        return result
    }
}

enum BronzeRecordingSupport {
    // Rec no Mac, iPad e iPhone; nunca dentro do AU. Só para quem desbloqueou a
    // biblioteca (veja `BronzeNativeAppModel.recordingAvailable`).
    static let available = !BronzeHost.isAudioUnit
    static let sources: [(bit: Int, name: String)] = [
        (1, "Playlist"), (2, "Pads"), (4, "Efects"), (8, "Click"), (16, "Módulos"),
    ]
}

struct BronzeUserMediaStore: Sendable {
    let session: BronzeSessionStore
    static let extensions = ["mp3", "wav", "wave", "m4a", "aif", "aiff", "caf", "flac", "aac", "ogg", "opus"]
    var directory: URL { session.directory.appendingPathComponent("UserMedia", isDirectory: true) }
    static func validateKey(_ key: String) throws {
        let parts = key.split(separator: "/", omittingEmptySubsequences: false)
        guard parts.count == 2, UUID(uuidString: String(parts[0])) != nil,
              !parts[1].isEmpty, !key.contains("\\"), !key.contains(":"), !key.contains("\0"),
              extensions.contains(URL(fileURLWithPath: String(parts[1])).pathExtension.lowercased()) else { throw BronzeSessionError.invalid }
    }
    func url(_ key: String) throws -> URL {
        try Self.validateKey(key)
        let root = directory.resolvingSymlinksInPath().standardizedFileURL
        let file = directory.appendingPathComponent(key).resolvingSymlinksInPath().standardizedFileURL
        guard file.path.hasPrefix(root.path + "/") else { throw BronzeSessionError.invalid }
        return file
    }
    func importFile(_ source: URL) throws -> String {
        let key = UUID().uuidString + "/" + source.lastPathComponent
        let destination = try url(key)
        let info = try source.resourceValues(forKeys: [.isRegularFileKey, .fileSizeKey])
        guard info.isRegularFile == true, (info.fileSize ?? 0) > 0 else { throw BronzeSessionError.invalid }
        try FileManager.default.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
        do { try FileManager.default.copyItem(at: source, to: destination) }
        catch { try? FileManager.default.removeItem(at: destination.deletingLastPathComponent()); throw error }
        return key
    }
    // Only for a just-imported file rejected by the decoder, never a source document.
    func discardImport(_ key: String) { if let file = try? url(key) { try? FileManager.default.removeItem(at: file.deletingLastPathComponent()) } }
}

/// Loops do R2 (pasta 23-Loops) listados em BronzeLoops/r2-loops.json. Cada um vira uma música da playlist
/// Loops depois de baixado (o nome da música é o nome do arquivo).
struct BronzeLoopCatalog: Decodable, Sendable {
    struct Item: Decodable, Hashable, Sendable, Identifiable {
        let key: String
        let name: String
        let size: Int64
        var id: String { key }
        var fileName: String { (key as NSString).lastPathComponent }
    }
    let host: String
    let files: [Item]

    static let shared: BronzeLoopCatalog? = {
        guard let url = Bundle.main.url(forResource: "r2-loops", withExtension: "json", subdirectory: "BronzeLoops"),
              let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONDecoder().decode(Self.self, from: data)
    }()
    static var items: [Item] { shared?.files ?? [] }

    static func url(_ item: Item) -> URL? {
        guard let host = shared?.host else { return nil }
        var parts = URLComponents()
        parts.scheme = "https"; parts.host = host; parts.path = "/" + item.key
        return parts.url
    }
}
