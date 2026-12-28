import Foundation
import ZIPFoundation

// Both players use stable catalog IDs and the same bank/slot coordinates in manifest.json.
// Paths in a ZIP are logical entry names, never destinations in the user's library.
struct BronzePortableBackup {
    typealias Object = [String: Any]
    static let filename = "Bronze Keys.zip"
    static let bankIDs = ["A", "B", "C", "D", "E", "F"]
    private static let androidViewKeys: Set<String> = ["bottomView", "keyboardMidiSlot", "keyboardStyle", "padBankSelections"]
    static let midiKeys: [String: String] = {
        var keys = ["tempo:-": "metronome:decrease", "tempo:+": "metronome:increase", "tap": "metronome:tap",
                    "click": "metronome:toggle", "padLow": "pads:low-cutoff", "padHigh": "pads:high-cutoff",
                    "transport": "track:play", "rec": "track:rec",
                    "rotary": "module-control:7:rotary:toggle", "bank-step:-1": "bank-step:-1", "bank-step:1": "bank-step:1"]
        for (index, name) in ["output:music", "output:pads", "output:effects", "metronome:volume", "output:master"].enumerated() {
            keys["output:\(index)"] = name
        }
        for module in 0..<BronzePlayerLayout.moduleCount {
            let n = module + 1, prefix = "module-control:\(n):"
            keys["fader:\(module)"] = "module:\(n)"
            keys["on:\(module)"] = "power:\(n)"
            keys["solo:\(module)"] = "solo:\(n)"
            for (group, names) in [("env", ["attackMs","releaseMs","holdMs","decayMs"]),
                                    ("reverb", ["reverb:mix","reverb:decay","reverb:lowCutHz","reverb:mod"]),
                                    ("delay", ["delay:milliseconds","delay:feedback","delay:mix"])] {
                for (i, key) in names.enumerated() { keys["\(group):\(module):\(i)"] = prefix + key }
            }
            for kind in BronzeProcessorKind.allCases {
                let effect = kind.webKey
                for (i, key) in kind.webParameters.enumerated() { keys["fx:\(module):\(kind.rawValue):\(i)"] = prefix + effect + ":" + key }
            }
            for parameter in BronzeVocoderParameter.allCases { keys["vocoder:\(module):\(parameter.index)"] = prefix + "vocoder:" + parameter.rawValue }
            for key in ["gate", "swing"] { keys["arp:\(module):\(key)"] = prefix + "arpeggiator:" + key }
            keys["arp:\(module):rate"] = prefix + "arpeggiator:rateMs"
            keys["arp:\(module):depth"] = prefix + "arpeggiator:autoFaderDepthDb"
            keys["pulse:\(module):rate"] = prefix + "tranceGate:rateMs"
            for (name, key) in [("Gate","gate"),("Depth","depth"),("Attack","attackMs"),("Release","releaseMs"),("Swing","swing")] {
                keys["pulse:\(module):\(name)"] = prefix + "tranceGate:" + key
            }
            for (index, key) in ["cutoff", "", "cutoffEnvelope:attackMs", "cutoffEnvelope:decayMs", "cutoffEnvelope:sustain", "cutoffEnvelope:releaseMs", "cutoffEnvelope:depthOctaves"].enumerated() where !key.isEmpty {
                keys["tone:\(module):\(index)"] = prefix + key
            }
        }
        for (i, id) in bankIDs.enumerated() { keys["bank:\(i)"] = "bank:\(id)" }
        for i in 0..<16 { keys["preset-slot:\(i)"] = "preset:\(i + 1)" }
        for i in 0..<9 { keys["drawbar:\(i)"] = "module-control:7:organ:drawbar:\(i)" }
        for (name, key) in [("Slow","slowHz"),("Fast","fastHz"),("Acceleration","rampSeconds"),("Depth","depth")] {
            keys["rotaryParam:0:\(name)"] = "module-control:7:rotary:" + key
        }
        for i in BronzeCatSynthCatalog.shared.controls.indices { keys["catsynth:\(i)"] = "module-control:8:synth:cat\(i)" }
        let supported = Set(BronzeMIDITarget.all.map(\.id))
        return keys.filter { supported.contains($0.key) }
    }()
    /// Controles do Remap guardados por preset (fora o volume, que usa module-bank:).
    static let remapKeys = midiKeys.filter { BronzeMIDITarget.isPresetScoped($0.key) && !$0.key.hasPrefix("fader:") }
    /// "remap:A:3:module-control:1:attackMs" → "module-control:1:attackMs".
    static func remapBase(_ key: String) -> String? {
        let parts = key.split(separator: ":", maxSplits: 3, omittingEmptySubsequences: false)
        return parts.count == 4 && parts[0] == "remap" ? String(parts[3]) : nil
    }
    let archive: Archive
    let state: Object
    let banks: [String: Object]
    let assets: [String: [String: String]]
    let entries: [String: Entry]
    let playlistLibrary: PlaylistLibrary?
    /// "preset" or "bank" for an Export preset/banco file; nil for a full backup.
    let transferKind: String?
    /// Módulos que esta plataforma lê: no iPad os módulos 5-8 do Mac (posições
    /// 4, 5, 8 e 9) são ignorados, inclusive os timbres deles.
    static func readableModules(_ row: Object) -> [Object] {
        (row["modules"] as? [Object] ?? []).enumerated()
            .filter { BronzePlayerLayout.moduleIDs.contains($0.offset) }.map(\.element)
    }
    /// Algum preset usa os módulos que o celular não lê (5 a 8 da tela de 10 módulos).
    var usesExtraModules: Bool {
        banks.values.contains { bank in
            (bank["presets"] as? [Object] ?? []).contains { slot in
                let modules = slot["modules"] as? [Object] ?? []
                return BronzePlayerLayout.macOnlyModuleIDs.contains { $0 < modules.count && modules[$0]["timbreId"] is String }
            }
        }
    }
    /// Aviso do celular ao ler um arquivo vindo de Mac, iPad ou tablet.
    static let extraModulesNotice = " Este arquivo veio de um aparelho com 10 módulos: neste celular os módulos 5, 6, 7 e 8 serão ignorados (ficam só os módulos 1 a 4, o Organ e o Synth)."
    /// Aviso de Mac, iPad e tablet ao exportar.
    static let exportNotice = "O arquivo salva os 10 módulos. Nos celulares (iPhone e Android), os módulos 5, 6, 7 e 8 não serão lidos: eles usam só os módulos 1 a 4, o Organ e o Synth."

    var soundIDs: Set<String> {
        let presets = banks.values.flatMap { bank in
            (bank["presets"] as? [Object] ?? []).flatMap { slot in
                Self.readableModules(slot).compactMap { $0["timbreId"] as? String }
            }
        }
        // Os timbres dos favoritos também voltam com o backup.
        let favorites = (state["moduleFavorites"] as? [Object] ?? []).compactMap { ($0["module"] as? Object)?["timbreId"] as? String }
        let presetFavorites = (state["presetFavorites"] as? [Object] ?? []).flatMap { Self.readableModules($0).compactMap { $0["timbreId"] as? String } }
        return Set((presets + favorites + presetFavorites).filter { $0.hasPrefix("fixed:") || $0.hasPrefix("user:") })
    }

    /// Dados do Bronze Drummer (kits de cada módulo, kits salvos e presets de parâmetros), só entre Apple.
    static let drummerDefaultsKeys = ["kits": "bronze.drummerKits", "savedKits": "bronze.drummerSavedKits",
                                      "parameterPresets": "bronze.drummerParameterPresets"]

    /// Grava de volta os dados do Bronze Drummer que vieram no backup. Sem a chave, o aparelho fica como está.
    func restoreDrummer(into defaults: UserDefaults = .standard) -> Bool {
        guard let drummer = state["appleDrummer"] as? [String: String] else { return false }
        for (name, key) in Self.drummerDefaultsKeys {
            if let text = drummer[name], let data = Data(base64Encoded: text) { defaults.set(data, forKey: key) }
            else { defaults.removeObject(forKey: key) }
        }
        return true
    }

    /// Botão View da biblioteca ("split" = coluna de categorias, "bands" = faixas). Sem a chave, fica como está.
    func restoreLibraryLayout(into defaults: UserDefaults = .standard) {
        guard let layout = state["libraryLayout"] as? String,
              [BronzeLibraryLayout.split, BronzeLibraryLayout.bands].contains(layout) else { return }
        defaults.set(layout, forKey: BronzeLibraryLayout.defaultsKey)
    }

    /// CAM: qualidade da gravação e filtro escolhidos (as mesmas chaves no Android e no Windows). Sem a chave, fica como está.
    static let cameraQualities = ["720p", "1080p", "4K"]
    static let cameraFilters = ["Normal", "P&B", "Noir", "Sépia", "Vívido", "Quente", "Frio", "Fade", "Neon"]
    func restoreCamera(into defaults: UserDefaults = .standard) {
        if let quality = state["cameraQuality"] as? String, Self.cameraQualities.contains(quality) { defaults.set(quality, forKey: "bronze.cam.quality") }
        if let filter = state["cameraFilter"] as? String, Self.cameraFilters.contains(filter) { defaults.set(filter, forKey: "bronze.cam.filter") }
        if let mic = state["cameraMic"] as? Bool { defaults.set(mic, forKey: "bronze.cam.mic") }
        if let input = state["cameraMicInput"] as? String, input == "device" || input == "external" {
            defaults.set(input, forKey: "bronze.cam.micInput")
        }
        if let layout = state["cameraLayout"] as? [String: Any] { defaults.set(Self.cameraLayout(layout), forKey: "bronze.cam.layout") }
    }

    init(url: URL) throws {
        archive = try Archive(url: url, accessMode: .read)
        var index: [String: Entry] = [:]
        var total: UInt64 = 0
        for entry in archive {
            guard index.count < 4096, entry.type == .file, index[entry.path] == nil,
                  entry.uncompressedSize <= 32 * 1024 * 1024 * 1024 - total else { throw BronzeSessionError.invalid }
            total += entry.uncompressedSize
            index[entry.path] = entry
        }
        guard let meta = index["manifest.json"], meta.uncompressedSize <= 32 * 1024 * 1024 else { throw BronzeSessionError.invalid }
        var data = Data()
        let crc = try archive.extract(meta) { chunk in
            guard data.count + chunk.count <= Int(meta.uncompressedSize) else { throw BronzeSessionError.invalid }
            data.append(chunk)
        }
        guard crc == meta.checksum, data.count == meta.uncompressedSize,
              let manifest = try JSONSerialization.jsonObject(with: data) as? Object, manifest["version"] as? Int == 1,
              let assets = manifest["assets"] as? [String: [String: String]] else { throw BronzeSessionError.invalid }
        let state: Object, banks: [String: Object]
        if manifest["format"] as? String == Self.transferFormat {
            // One preset or one bank. It reads as bank "A" so the asset and timbre code is shared.
            guard let kind = manifest["kind"] as? String, let rows = manifest["presets"] as? [Object],
                  (kind == "preset" && rows.count == 1) || (kind == "bank" && rows.count == 16),
                  rows.allSatisfy({ ($0["modules"] as? [Object]).map { $0.isEmpty || $0.count == 8 || $0.count == BronzePlayerLayout.moduleCount } == true }),
                  assets.keys.allSatisfy({ $0.hasPrefix("user:") }) else { throw BronzeSessionError.invalid }
            var bank = manifest["bank"] as? Object ?? [:]
            bank["presets"] = rows
            state = [:]; banks = ["A": bank]; transferKind = kind
        } else {
            guard manifest["format"] as? String == "bronze-keys",
                  let backupState = manifest["state"] as? Object, let backupBanks = backupState["banks"] as? [String: Object],
                  !backupBanks.isEmpty, Set(backupBanks.keys).isSubset(of: Self.bankIDs) else { throw BronzeSessionError.invalid }
            for bank in backupBanks.values {
                guard let slots = bank["presets"] as? [Object], slots.count == 16,
                      slots.allSatisfy({ ($0["modules"] as? [Object]).map { $0.isEmpty || $0.count == 8 || $0.count == BronzePlayerLayout.moduleCount } == true }) else { throw BronzeSessionError.invalid }
            }
            state = backupState; banks = backupBanks; transferKind = nil
        }
        for (id, asset) in assets {
            guard let path = asset["path"], path.hasPrefix("assets/"), index[path] != nil,
                  let name = asset["name"], Self.isFileName(name),
                  Self.validAssetName(name, font: id.hasPrefix("user:")),
                  id.hasPrefix("user:") || id.hasPrefix("fx:") || id.hasPrefix("track:") else { throw BronzeSessionError.invalid }
        }
        playlistLibrary = try state["playlistLibrary"].map { try Self.decode(PlaylistLibrary.self, $0) }
        try playlistLibrary?.validate(assets: assets)
        let songs = Set((playlistLibrary?.tracks ?? []).map { "track:" + $0.id })
        guard Set(assets.keys.filter { $0.hasPrefix("track:") }) == songs,
              songs.allSatisfy({ id in assets[id]?["path"].flatMap { index[$0]?.uncompressedSize } ?? 0 > 0 }) else { throw BronzeSessionError.invalid }
        self.entries = index; self.state = state; self.banks = banks; self.assets = assets
    }

    private static func isFileName(_ name: String) -> Bool {
        !name.isEmpty && name.utf8.count <= 240 && name != "." && name != ".."
            && name.rangeOfCharacter(from: CharacterSet(charactersIn: "/\\:").union(.controlCharacters)) == nil
    }

    private static func validAssetName(_ name: String, font: Bool) -> Bool {
        let ext = URL(fileURLWithPath: name).pathExtension.lowercased()
        return font ? ext == "sf2" : BronzeUserMediaStore.extensions.contains(ext)
    }

    static func export(_ session: BronzeNativeSession, store: BronzeSessionStore, to url: URL,
                       seamless: Bool? = nil, liteMode: Bool? = nil) throws {
        try session.validate()
        let workspace = session.workspace ?? BronzeUserWorkspace()
        var catalog: [String: String] = [:]
        for (id, key) in workspace.catalogDownloads ?? [:] { catalog[key] = "fixed:" + id }
        var assets: [String: [String: String]] = [:], sources: [String: URL] = [:]
        func addAsset(_ id: String, _ file: URL) throws {
            if assets[id] != nil { return }
            guard Self.isFileName(file.lastPathComponent),
                  try file.resourceValues(forKeys: [.isRegularFileKey]).isRegularFile == true else { throw BronzeSessionError.invalid }
            let path = "assets/\(sources.count)." + file.pathExtension.lowercased()
            sources[path] = file
            assets[id] = ["path": path, "name": file.lastPathComponent]
        }
        let android = try workspace.portableAndroidSettings.map { try JSONSerialization.jsonObject(with: $0) as? Object ?? [:] } ?? [:]
        var mappingNumbers = android["ccMappings"] as? [String: Int] ?? [:]
        var mappingSources = android["ccMappingSources"] as? [String: Object] ?? [:]
        var mappingOptions = android["ccMappingOptions"] as? [String: Object] ?? [:]
        func addMapping(_ mapping: BronzeCCMapping, at key: String) {
            mappingNumbers[key] = mapping.controller
            if mapping.channel > 0 {
                mappingSources[key] = ["channel": mapping.channel, "device": mapping.device.isEmpty ? NSNull() as Any : mapping.device]
                if let msb = mapping.bankMSB {
                    mappingSources[key]?["bankMSB"] = msb
                    mappingSources[key]?["bankLSB"] = mapping.bankLSB ?? 0
                }
            }
            mappingOptions[key] = ["minimumPercent": mapping.minimum * 100, "maximumPercent": mapping.maximum * 100, "inverted": mapping.inverted]
            if mapping.program == true { mappingOptions[key]?["program"] = true }
            if mapping.note == true { mappingOptions[key]?["note"] = true }
        }
        let midi = workspace.midi ?? BronzeMIDISettings()
        for (target, mapping) in midi.controls {
            if let key = Self.midiKeys[target] { addMapping(mapping, at: key) }
        }
        for note in midi.notes {
            let notes = ["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"]
            let key = note.kind == 1 ? "pad:\(note.bank == 0 ? "A" : "B"):\(notes[note.item])" : "effect:\(note.bank + 1):\(note.item + 1)"
            mappingNumbers[key] = note.note
        }
        // Módulo no formato portátil, com o timbre (da biblioteca ou SF2 do User, que vai junto no ZIP).
        func moduleRow(_ module: BronzeModuleSnapshot, index: Int) throws -> Object {
            var row = portableModule(module, index: index)
            if let key = module.soundFontKey {
                let file = try store.soundFontURL(for: key)
                let ref = catalog[key] ?? "user:" + file.deletingLastPathComponent().lastPathComponent
                row["timbreId"] = ref
                row["timbreName"] = file.deletingPathExtension().lastPathComponent
                if catalog[key] == nil { try addAsset(ref, file) }
            }
            return row
        }
        var banks: [String: Object] = [:]
        for (i, id) in bankIDs.enumerated() {
            let faders = workspace.bankFaders?[i] ?? BronzeBankFaders()
            var presets: [Object] = []
            for (s, slot) in session.presets[i * 16..<(i + 1) * 16].enumerated() {
                let modules = try (slot.modules ?? []).enumerated().map { try moduleRow($1, index: $0) }
                var row: Object = ["name": slot.name, "colorIndex": slot.color, "modules": modules]
                if let mappings = slot.faderMappings {
                    row["appleFaders"] = try json(mappings)
                    for number in 0..<BronzePlayerLayout.moduleCount {
                        if let mapping = mappings["fader:\(number)"] { addMapping(mapping, at: "module-bank:\(id):\(s + 1):\(number + 1)") }
                    }
                    for (target, mapping) in mappings {
                        if let key = Self.remapKeys[target] { addMapping(mapping, at: "remap:\(id):\(s + 1):\(key)") }
                    }
                }
                presets.append(row)
            }
            var bank: Object = ["name": workspace.presetBankNames?[i] ?? id, "faderMode": faders.mode.rawValue,
                                "masterVolumes": faders.volumes.map(db), "presets": presets]
            if let selected = session.activePreset, selected / 16 == i { bank["selectedPreset"] = selected % 16 + 1 }
            banks[id] = bank
        }
        var fxNames: [String: String] = [:], fxPads: [String: [Object]] = [:]
        for (bank, entry) in workspace.fxBanks.enumerated() {
            let id = String(bank + 1)
            fxNames[id] = entry.name
            fxPads[id] = try entry.pads.enumerated().map { index, pad in
                if let key = pad.key { try addAsset("fx:\(id):\(index + 1)", BronzeUserMediaStore(session: store).url(key)) }
                return ["name": pad.name, "triggerMode": pad.triggerMode ?? "toggle", "gateRelease": pad.gateRelease ?? "infinite",
                        "volumeDb": pad.gainDb, "colorIndex": pad.color]
            }
        }
        var organ = portableModule(session.modules[6], index: 6)["settings"] as? Object ?? [:]
        let rotary = session.organRotary ?? BronzeOrganRotary(speed: session.organRotaryFast ? 2 : 1)
        organ["organ"] = ["drawbars": session.organDrawbars, "cabinetEnabled": session.organCabinetEnabled,
                          "lowerDrawbars": session.organLowerDrawbars ?? Array(repeating: 0, count: 9),
                          "upperInput": session.organUpperInput ?? -2, "lowerInput": session.organLowerInput ?? -2]
        organ["rotary"] = ["speed": ["brake","slow","fast"][rotary.speed], "slowHz": rotary.slowHz, "fastHz": rotary.fastHz,
                           "rampSeconds": rotary.rampSeconds, "depth": rotary.depth * 100, "cabinetEnabled": session.organCabinetEnabled]
        var state: Object = ["version": 1, "activeBank": bankIDs[session.bank], "banks": banks, "organModuleSettings": organ,
                             "effectBankNames": fxNames, "effectPads": fxPads, "activeEffectBank": String(workspace.fxBank + 1)]
        for key in androidViewKeys { state[key] = android[key] }
        state["ccMappings"] = mappingNumbers
        state["ccMappingSources"] = mappingSources
        state["ccMappingOptions"] = mappingOptions
        state["presetCompatibilityMode"] = midi.mode.rawValue
        state["appleMidi"] = try json(midi)
        // View do Config (botões que aparecem nos módulos).
        state["moduleView"] = BronzeModuleView.stored.backup
        let media = BronzeUserMediaStore(session: store)
        let library = PlaylistLibrary(workspace)
        for track in workspace.allLibraryTracks { try addAsset("track:" + track.id.uuidString, media.url(track.key)) }
        try library.validate(assets: assets)
        state["playlistLibrary"] = try json(library)
        if let selected = workspace.playlist(workspace.selectedPlaylist) {
            state["tracksActivePlaylistId"] = selected.id == BronzeUserWorkspace.libraryPlaylistID ? "all" : selected.id.uuidString
            state["tracksAutoEnabled"] = selected.autoAdvance
            state["tracksLoopEnabled"] = selected.repeatEnabled
            if let song = selected.tracks.first(where: { $0.id == workspace.selectedTrack }) {
                state["tracksSelectedId"] = workspace.allLibraryTracks.first(where: { $0.key == song.key })?.id.uuidString
            }
        }
        try exportPerformance(session, workspace: workspace, state: &state)
        // Favorites: os timbres (módulo salvo) e os presets inteiros. Um SF2 que sumiu do aparelho fica de fora.
        state["moduleFavorites"] = (workspace.moduleFavorites ?? []).compactMap { favorite -> Object? in
            guard let module = try? moduleRow(favorite.module, index: 0) else { return nil }
            return ["id": favorite.id.uuidString, "name": favorite.name, "module": module]
        }
        state["presetFavorites"] = (workspace.presetFavorites ?? []).compactMap { favorite -> Object? in
            guard let modules = try? (favorite.preset.modules ?? []).enumerated().map({ try moduleRow($1, index: $0) }) else { return nil }
            return ["id": favorite.id.uuidString, "name": favorite.name, "colorIndex": favorite.preset.color, "modules": modules]
        }
        var drummer: [String: String] = [:]
        for (name, key) in drummerDefaultsKeys {
            if let data = UserDefaults.standard.data(forKey: key) { drummer[name] = data.base64EncodedString() }
        }
        state["appleDrummer"] = drummer
        state["libraryLayout"] = UserDefaults.standard.string(forKey: BronzeLibraryLayout.defaultsKey) ?? BronzeLibraryLayout.split
        state["cameraQuality"] = UserDefaults.standard.string(forKey: "bronze.cam.quality") ?? "1080p"
        state["cameraFilter"] = UserDefaults.standard.string(forKey: "bronze.cam.filter") ?? "Normal"
        state["cameraMic"] = UserDefaults.standard.bool(forKey: "bronze.cam.mic")
        state["cameraMicInput"] = UserDefaults.standard.string(forKey: "bronze.cam.micInput") ?? "device"
        state["cameraLayout"] = UserDefaults.standard.dictionary(forKey: "bronze.cam.layout") ?? [String: Any]()
        state["seamlessPresetSwitching"] = seamless
        state["liteMode"] = liteMode
        let meta = try JSONSerialization.data(withJSONObject: ["format": "bronze-keys", "version": 1, "state": state, "assets": assets])
        guard meta.count <= 32 * 1024 * 1024 else { throw BronzeSessionError.invalid }
        let zip = try Archive(url: url, accessMode: .create)
        try zip.addEntry(with: "manifest.json", type: .file, uncompressedSize: Int64(meta.count), compressionMethod: .deflate) { offset, size in
            meta.subdata(in: Int(offset)..<min(meta.count, Int(offset) + size))
        }
        for (path, source) in sources { try zip.addEntry(with: path, fileURL: source) }
    }

    /// CAM: posição, visibilidade e zoom do teclado e do display — só campos conhecidos e dentro dos limites
    /// (zoom do teclado 0.4–2, do display 0.5–3). O mesmo formato da versão web.
    static func cameraLayout(_ source: [String: Any]) -> [String: Any] {
        var value: [String: Any] = [:]
        for box in ["keyboard", "chord"] {
            for side in ["Landscape", "Portrait"] {
                guard let point = source[box + side] as? [String: Any],
                      let x = (point["x"] as? NSNumber)?.doubleValue, let y = (point["y"] as? NSNumber)?.doubleValue,
                      x.isFinite, y.isFinite else { continue }
                value[box + side] = ["x": min(1, max(0, x)), "y": min(1, max(0, y))]
            }
        }
        if let show = source["showKeyboard"] as? Bool { value["showKeyboard"] = show }
        if let show = source["showChords"] as? Bool { value["showChords"] = show }
        if let scale = (source["keyboardScale"] as? NSNumber)?.doubleValue, scale.isFinite {
            value["keyboardScale"] = min(Double(2), max(Double(0.4), scale))
        }
        if let scale = (source["chordScale"] as? NSNumber)?.doubleValue, scale.isFinite {
            value["chordScale"] = min(Double(3), max(Double(0.5), scale))
        }
        return value
    }

    static func db(_ fader: Double) -> Double { BronzeModuleGain.decibels(fader) }
    static func fader(_ db: Double) -> Double { BronzeModuleGain.value(decibels: db) }
    static func json<T: Encodable>(_ value: T) throws -> Any {
        try JSONSerialization.jsonObject(with: JSONEncoder().encode(value))
    }
    static func decode<T: Decodable>(_ type: T.Type, _ object: Any) throws -> T {
        try JSONDecoder().decode(type, from: JSONSerialization.data(withJSONObject: object))
    }

    func extractAsset(_ id: String, store: BronzeSessionStore) throws -> String {
        guard let asset = assets[id], let path = asset["path"], let entry = entries[path],
              let name = asset["name"] else { throw BronzeSessionError.invalid }
        let original = String(id.dropFirst(5)) + "/" + name
        let reuse = id.hasPrefix("user:") && UUID(uuidString: String(id.dropFirst(5))) != nil
        let key = reuse && !(FileManager.default.fileExists(atPath: store.soundFontDirectory.appendingPathComponent(String(id.dropFirst(5))).path))
            ? original : UUID().uuidString + "/" + name
        let url = try id.hasPrefix("user:") ? store.soundFontURL(for: key) : BronzeUserMediaStore(session: store).url(key)
        let dir = url.deletingLastPathComponent()
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        do {
            try Self.checkSpace(for: Int64(entry.uncompressedSize), at: dir)
            let crc = try archive.extract(entry, to: url)
            guard crc == entry.checksum else { throw BronzeSessionError.invalid }
            return key
        } catch { try? FileManager.default.removeItem(at: dir); throw error }
    }
}

extension BronzePortableBackup {
    private static let outputBuses = [(0, "music"), (1, "pads"), (2, "effects"), (4, "master")]

    private static func exportPerformance(_ session: BronzeNativeSession, workspace: BronzeUserWorkspace, state: inout Object) throws {
        let mixer = workspace.mixer ?? BronzeMixerSettings()
        func busDb(_ index: Int) -> Double { mixer.levels[index] * 90 - 90 }
        state["outputLevels"] = Dictionary(uniqueKeysWithValues: outputBuses.map { ($0.1, busDb($0.0)) })
        state["outputEnabled"] = Dictionary(uniqueKeysWithValues: outputBuses.map { ($0.1, mixer.enabled[$0.0]) })
        state["globalOctaveShift"] = mixer.octave
        state["globalTransposeSemitones"] = mixer.transpose
        state["moduleOutputMono"] = mixer.mono
        state["activePadBank"] = session.padBank == 0 ? "A" : "B"
        state["padLowCutHz"] = 20 * pow(1000, session.padLow)
        state["padHighCutHz"] = 20 * pow(1000, session.padHigh)
        state["loopClickEnabled"] = session.loopClickEnabled ?? true
        state["metronome"] = ["bpm": session.tempo, "clickSound": session.clickSound, "accentEnabled": session.metronomeAccent ?? false,
            "doubleTimeEnabled": session.metronomeDoubleTime ?? false, "timeSignatureNumerator": session.numerator,
            "timeSignatureDenominator": session.denominator, "volume": mixer.levels[3] == 0 ? 0 : pow(10, busDb(3)/20)] as Object
        var apple: Object = ["selectedModule": session.selectedModule, "synthPresets": try json(workspace.synthPresets),
                            "mixer": try json(mixer), "allAuto": workspace.playlistSidebar?.autoAdvance ?? false,
                            "allRepeat": workspace.playlistSidebar?.repeatEnabled ?? false]
        apple["activeSynthPreset"] = workspace.activeSynthPreset
        state["appleSettings"] = apple
        // Velocity Global: a curva dos módulos em Global.
        if let global = workspace.globalVelocity {
            state["globalVelocityCurve"] = ["points": global.curve, "inputs": global.inputs ?? BronzeVelocityInputs.grid] as Object
        }
        for (key, value) in ["velocityCurveDefault":"soft-v2", "fixedModuleVelocityDefault":"v2", "filterVelocityDefault":"fixed-v1",
                             "moduleGlideDefault":"ms-v1", "modulationRateDefault":"6.85", "organTranceGateDefault":"off-v1",
                             "organModulationDefault":"rotary-r-tg-v1", "moduleReverbDefault":"room-v1"] { state[key] = value }
    }

    private func restorePerformance(session: inout BronzeNativeSession, workspace: inout BronzeUserWorkspace) throws {
        let apple = state["appleSettings"] as? Object ?? [:]
        if let value = apple["synthPresets"] {
            workspace.synthPresets = try Self.decode([BronzeSynthPreset].self, value)
            workspace.activeSynthPreset = apple["activeSynthPreset"] as? Int
        }
        if let value = apple["selectedModule"] as? Int { session.selectedModule = value }
        var mixer = try apple["mixer"].map { try Self.decode(BronzeMixerSettings.self, $0) } ?? workspace.mixer ?? BronzeMixerSettings()
        try mixer.validate()
        let levels = state["outputLevels"] as? [String: Double] ?? [:], enabled = state["outputEnabled"] as? [String: Bool] ?? [:]
        for (i, name) in Self.outputBuses {
            if let db = levels[name] { mixer.levels[i] = min(1, max(0, (db + 90)/90)) }
            if let on = enabled[name] { mixer.enabled[i] = on }
        }
        if let oct = state["globalOctaveShift"] as? Int { mixer.octave = min(3, max(-3, oct)) }
        if let trs = state["globalTransposeSemitones"] as? Int { mixer.transpose = min(12, max(-12, trs)) }
        if let mono = state["moduleOutputMono"] as? Bool { mixer.mono = mono }
        if let bank = state["activePadBank"] as? String { session.padBank = bank == "B" ? 1 : 0 }
        if let low = state["padLowCutHz"] as? Double { session.padLow = min(1, max(0, log10(max(20, low)/20)/3)) }
        if let high = state["padHighCutHz"] as? Double { session.padHigh = min(1, max(0, log10(max(20, high)/20)/3)) }
        if let click = state["loopClickEnabled"] as? Bool { session.loopClickEnabled = click }
        if let met = state["metronome"] as? Object {
            if let bpm = met["bpm"] as? Double { session.tempo = min(300, max(60, bpm)) }
            if let sound = met["clickSound"] as? Int { session.clickSound = sound }
            if let num = met["timeSignatureNumerator"] as? Int { session.numerator = num }
            if let den = met["timeSignatureDenominator"] as? Int { session.denominator = den }
            if let accent = met["accentEnabled"] as? Bool { session.metronomeAccent = accent }
            if let twice = met["doubleTimeEnabled"] as? Bool { session.metronomeDoubleTime = twice }
            if let vol = met["volume"] as? Double { mixer.levels[3] = vol <= 0 ? 0 : min(1, max(0, (90 + 20*log10(vol))/90)) }
        }
        workspace.mixer = mixer
        if let value = apple["allAuto"] as? Bool { workspace.playlistSidebar?.autoAdvance = value }
        if let value = apple["allRepeat"] as? Bool { workspace.playlistSidebar?.repeatEnabled = value }
        if let global = state["globalVelocityCurve"] as? Object, let points = global["points"] as? [Double], points.count == 5,
           points.allSatisfy({ $0.isFinite }) {
            let inputs = (global["inputs"] as? [Double]).flatMap { values in
                values.count == 5 && values.allSatisfy({ $0.isFinite }) ? values.map { Int(min(127, max(0, $0)).rounded()) } : nil
            }
            let curve = BronzeGlobalVelocityCurve(curve: points.map { Int(min(127, max(0, $0)).rounded()) },
                                                  inputs: BronzeVelocityInputs.valid(inputs) ? inputs : nil)
            if (try? curve.validate()) != nil { workspace.globalVelocity = curve }
        }
    }

    struct PlaylistLibrary: Codable {
        struct Track: Codable { let id, name, fileName: String }
        struct List: Codable {
            let id, name, kind: String
            let trackIds: [String]
            let autoAdvance, repeatEnabled: Bool?
            let numerator, denominator: Int?
        }
        struct Block: Codable { let id, name, scopeId: String; let sequence: Int }
        var tracks: [Track]
        var playlists: [List]
        var blocks: [Block]
        var layouts: [String: [String]]

        init(_ workspace: BronzeUserWorkspace) {
            let library = workspace.allLibraryTracks
            let fileIDs = Dictionary(uniqueKeysWithValues: library.map { ($0.key, $0.id.uuidString) })
            tracks = library.map { Track(id: $0.id.uuidString, name: $0.name, fileName: URL(fileURLWithPath: $0.key).lastPathComponent) }
            // My Record e Loops ficam só no aparelho (gravações e loops baixados), como no Windows/Android.
            playlists = workspace.playlists.filter { !BronzeUserWorkspace.isFixed($0.id) }.map { list in
                List(id: list.id.uuidString, name: list.name, kind: list.isLoop ? "loop" : "normal",
                     trackIds: list.tracks.compactMap { fileIDs[$0.key] }, autoAdvance: list.autoAdvance,
                     repeatEnabled: list.repeatEnabled, numerator: list.numerator, denominator: list.denominator)
            }
            let sidebar = workspace.playlistSidebar ?? BronzePlaylistSidebarSettings()
            var rowsByScope = ["all": library]
            for list in workspace.playlists where !BronzeUserWorkspace.isFixed(list.id) { rowsByScope[list.id.uuidString] = list.tracks }
            blocks = sidebar.blocks.enumerated().compactMap { i, block in
                guard rowsByScope[block.scope] != nil else { return nil }
                return Block(id: block.id.uuidString, name: block.name, scopeId: block.scope, sequence: i)
            }
            layouts = [:]
            for (scope, order) in sidebar.order {
                guard let members = rowsByScope[scope] else { continue }
                var ids = Dictionary(uniqueKeysWithValues: blocks.filter { $0.scopeId == scope }.map { ($0.id, $0.id) })
                for row in members { ids[row.id.uuidString] = fileIDs[row.key] }
                var seen = Set<String>()
                layouts[scope] = order.compactMap { ids[$0] }.filter { seen.insert($0).inserted }
            }
        }

        func validate(assets: [String: [String: String]]) throws {
            var allIDs: Set<String> = ["all"]
            func check(_ id: String, _ name: String) throws {
                guard !id.isEmpty, id.utf8.count <= 120, id.utf8.allSatisfy({ byte in
                    (65...90).contains(byte) || (97...122).contains(byte) || (48...57).contains(byte) || byte == 45 || byte == 95
                }), allIDs.insert(id).inserted, !name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty,
                      name.count <= 240 else { throw BronzeSessionError.invalid }
            }
            guard tracks.count <= 10000, playlists.count <= 256, blocks.count <= 2000 else { throw BronzeSessionError.invalid }
            for row in tracks {
                try check(row.id, row.name)
                guard assets["track:" + row.id]?["name"] == row.fileName else { throw BronzeSessionError.invalid }
            }
            let files = Set(tracks.map(\.id))
            var members = ["all": files]
            for list in playlists {
                try check(list.id, list.name)
                guard ["normal","loop"].contains(list.kind), list.trackIds.count <= 2000,
                      list.trackIds.allSatisfy(files.contains) else { throw BronzeSessionError.invalid }
                members[list.id] = Set(list.trackIds)
            }
            for block in blocks {
                try check(block.id, block.name)
                guard members[block.scopeId] != nil else { throw BronzeSessionError.invalid }
                members[block.scopeId]?.insert(block.id)
            }
            for (scope, order) in layouts {
                guard let valid = members[scope], order.count <= 10000, Set(order).count == order.count,
                      order.allSatisfy(valid.contains) else { throw BronzeSessionError.invalid }
            }
        }

        func restore(into ws: inout BronzeUserWorkspace, keys: [String: String], state: Object) throws {
            var files: [String: BronzeUserTrack] = [:]
            ws.libraryTracks = try tracks.map { row in
                guard let key = keys["track:" + row.id] else { throw BronzeSessionError.invalid }
                let track = BronzeUserTrack(name: BronzeUserWorkspace.name(row.name, fallback: "Audio"), key: key)
                files[row.id] = track
                return track
            }
            var scopeIDs = ["all": "all"]
            var entries = ["all": files.mapValues { $0.id.uuidString }]
            // As playlists fixas do aparelho (My Record, Loops) continuam como estão. Backups antigos
            // traziam as duas como playlists comuns e criavam cópias vazias: essas linhas são ignoradas.
            let fixed = ws.playlists.filter { BronzeUserWorkspace.isFixed($0.id) }
            for list in fixed { scopeIDs[list.id.uuidString] = list.id.uuidString }
            let rows = playlists.filter { row in
                UUID(uuidString: row.id).map(BronzeUserWorkspace.isFixed) != true && row.id != "playlist-my-record" && row.id != "playlist-loops"
            }
            ws.playlists = fixed + rows.map { row in
                var list = BronzeUserPlaylist(name: BronzeUserWorkspace.name(row.name, fallback: "Playlist"), isLoop: row.kind == "loop")
                list.autoAdvance = !list.isLoop && row.autoAdvance == true
                list.repeatEnabled = !list.isLoop && row.repeatEnabled == true
                list.numerator = row.numerator ?? 4; list.denominator = row.denominator ?? 4
                scopeIDs[row.id] = list.id.uuidString
                var members: [String: String] = [:]
                list.tracks = row.trackIds.compactMap { id in
                    guard var track = files[id] else { return nil }
                    track.id = UUID()
                    if members[id] == nil { members[id] = track.id.uuidString }
                    return track
                }
                entries[row.id] = members
                return list
            }
            var sidebar = BronzePlaylistSidebarSettings()
            for list in fixed { sidebar.order[list.id.uuidString] = ws.playlistSidebar?.order[list.id.uuidString] }
            sidebar.blocks = blocks.sorted { $0.sequence < $1.sequence }.compactMap { row in
                guard let scope = scopeIDs[row.scopeId] else { return nil }
                let block = BronzePlaylistBlock(scope: scope, name: BronzeUserWorkspace.name(row.name, fallback: "Bloco"))
                entries[row.scopeId]?[row.id] = block.id.uuidString
                return block
            }
            for (scope, order) in layouts where !fixed.contains(where: { $0.id.uuidString == scope }) {
                if let key = scopeIDs[scope] { sidebar.order[key] = order.compactMap { entries[scope]?[$0] } }
            }
            let raw = state["tracksActivePlaylistId"] as? String ?? "all"
            sidebar.scope = scopeIDs[raw] ?? "all"
            ws.selectedPlaylist = UUID(uuidString: sidebar.scope) ?? BronzeUserWorkspace.libraryPlaylistID
            ws.selectedTrack = (state["tracksSelectedId"] as? String).flatMap { entries[raw]?[$0] }.flatMap(UUID.init(uuidString:))
            if let i = ws.playlists.firstIndex(where: { $0.id == ws.selectedPlaylist }) {
                if !ws.playlists[i].isLoop {
                    if let auto = state["tracksAutoEnabled"] as? Bool { ws.playlists[i].autoAdvance = auto }
                    if let loop = state["tracksLoopEnabled"] as? Bool { ws.playlists[i].repeatEnabled = loop }
                }
            } else {
                sidebar.autoAdvance = state["tracksAutoEnabled"] as? Bool ?? false
                sidebar.repeatEnabled = state["tracksLoopEnabled"] as? Bool ?? false
            }
            ws.playlistSidebar = sidebar
        }
    }

    static func portableModule(_ module: BronzeModuleSnapshot, index: Int) -> Object {
        let p = module.performance ?? .initial(index)
        let env = module.envelope, reverb = module.reverb, delay = module.delay
        let spaces = BronzeReverb.keys, curves = ["soft","middle","hard","fixed","user","global"]
        var settings: Object = [
            "attackMs": env.attackMs, "holdMs": env.holdMs, "decayMs": env.decayMs, "sustainDb": env.sustainDb, "releaseMs": env.releaseMs,
            "eqEnabled": module.equalizer.enabled, "eqBands": module.equalizer.bands.map { band -> Object in
                ["type": ["low-cut","low-shelf","band","high-shelf","high-cut"][band.type], "frequency": band.frequency,
                 "q": band.quality, "gain": band.gain, "cutStages": band.cutStages]
            },
            "reverbSpace": spaces[reverb.impulse], "reverb": ["enabled": reverb.enabled, "mix": reverb.mixes[reverb.impulse] * 100, "lowCutHz": reverb.lowCut, "mod": reverb.mod * 100],
            "reverbSpaces": Dictionary(uniqueKeysWithValues: spaces.enumerated().map { ($1, ["mix": reverb.mixes[$0]*100, "decay": reverb.decays[$0]*100]) }),
            "delay": ["enabled": delay.enabled, "sync": delay.sync, "division": BronzeDelay.divisions[delay.division],
                      "milliseconds": delay.milliseconds, "feedback": delay.feedback * 100, "mix": delay.mix * 100],
            "polyphony": p.polyphony, "voiceMode": p.mode == 0 ? "poly" : "mono",
            "glideMs": p.glideMs, "glideSync": p.glideSync, "glideMode": p.portamento ? "portamento" : "auto",
            "glideVelocityEnabled": p.glideVelocityGate, "glideVelocityInverted": p.glideVelocityInverted,
            "glideVelocityThreshold": p.glideVelocityThreshold, "noVelocitySensitivity": p.velocityDepth == 0,
            "velocityAmpDepth": p.velocityDepth,
            "velocityCeiling": p.velocityCeiling, "velocityLimit": p.velocityIgnoreAbove, "velocityFloor": p.velocityFloor, "modulationRateHz": p.modulationRate,
            "modulationMode": ["user","lfo","tremolo","pan","rotary"][p.modulationMode],
            "panIntensity": p.modulationIntensity*100, "tremoloIntensity": p.modulationIntensity*100,
            "velocityCurve": ["points": p.velocityCurve, "mode": curves[p.velocityMode ?? 4], "userPoints": p.velocityUserCurve ?? p.velocityCurve, "fixedValue": p.velocityFixedValue ?? 100],
            "ampVelocityCurve": ["points": p.ampCurveValues, "mode": curves[p.ampMode ?? 1], "userPoints": p.ampUserCurve ?? p.ampCurveValues, "fixedValue": p.ampFixedValue ?? 100]]
        if let previousRelease = env.releaseBeforeDrumMs { settings["releaseBeforeDrumMs"] = previousRelease }
        if let tone = module.tone {
            settings["gainDb"] = tone[.gain]; settings["cutoffHz"] = tone[.cutoff]
            settings["gainLimiterEnabled"] = tone.gainLimiterEnabled == true
            settings["cutoffFilterType"] = ["lowpass2","lowpass4","highpass2","highpass4"][tone.type]
            settings["filterVelocityEnabled"] = tone.velocityEnabled
            settings["filterVelocityCutoffHz"] = tone.velocityCutoffHz
            settings["filterVelocityCurve"] = ["mode": curves[tone.velocityMode ?? 4], "points": tone.velocity,
                "userPoints": tone.velocityUserCurve ?? tone.velocity, "fixedValue": tone.velocityFixedValue ?? 100] as Object
            settings["cutoffEnvelope"] = ["enabled": tone.envelopeEnabled, "attackMs": tone[.attack], "decayMs": tone[.decay], "releaseMs": tone[.release],
                                          "sustain": tone[.sustain] * 100, "depthOctaves": tone[.depth]]
        }
        if let pulse = module.pulse {
            settings["tranceGate"] = ["enabled": pulse.enabled, "sync": pulse.sync, "division": BronzePulse.divisions[pulse.division],
                "rateMs": pulse.rateMs, "steps": (0..<16).map { pulse.steps & (1 << $0) != 0 }, "length": pulse.length,
                "gate": pulse.gate * 100, "depth": pulse.depth * 100, "attackMs": pulse.attack, "releaseMs": pulse.release,
                "swing": pulse.swing * 100] as Object
        }
        if let arp = module.arpeggiator {
            settings["arpeggiator"] = ["enabled": arp.enabled, "sync": arp.sync, "division": BronzePulse.divisions[arp.division],
                "mode": ["up","down","up-down","played","random"][arp.mode], "rateMs": arp.rateMs, "octaves": arp.octaves,
                "gate": arp.gate * 100, "swing": arp.swing * 100, "autoFaderEnabled": arp.autoFaderEnabled,
                "autoFaderDivision": arp.autoFaderHalf ? "1/2" : "1/4", "autoFaderDepthDb": arp.autoFaderDepthDb] as Object
        }
        if let fx = module.soundEffects {
            for kind in BronzeProcessorKind.allCases {
                let processor = fx[kind]
                var dict: Object = ["enabled": processor.enabled, "vinylEnabled": processor.vinylEnabled]
                for (i, key) in kind.webParameters.enumerated() { dict[key] = processor.values[i] * (kind.parameters[i].unit == .percent ? 100 : 1) }
                settings[kind.webKey] = dict
            }
        }
        if index == 7 {
            let s = module.synth ?? BronzeSynth()
            settings["synthBankRevision"] = BronzeCatSynthCatalog.shared.bankRevision
            var synth: Object = ["catPatch": s.catPatch, "holdMs": s.holdMs, "noVelocitySensitivity": p.velocityDepth == 0]
            // OSC desligados e Glide Auto também vão para o web (mesmas chaves do BronzeSynth).
            if let off = s.oscillatorsOff { synth["oscillatorsOff"] = off }
            if s.glideAuto == true { synth["glideAuto"] = true }
            settings["synth"] = synth as Object
        }
        if let vocoder = module.vocoder { settings["vocoder"] = try? json(vocoder) }
        var row: Object = ["enabled": module.enabled, "volumeDb": db(module.fader), "lowNote": p.lowNote,
            "highNote": p.highNote, "octaveShift": p.octave, "modulationInputEnabled": p.modulation,
            "sustainInputEnabled": p.sustain, "settings": settings]
        var exact = module
        exact.soundFontKey = nil
        row["appleModule"] = try? json(exact)
        return row
    }

    func module(_ row: Object, index: Int, keys: [String: String]) throws -> BronzeModuleSnapshot {
        let settings = row["settings"] as? Object ?? [:]
        var m: BronzeModuleSnapshot
        let oldSynth = index == 7 && (settings["synthBankRevision"] as? Int ?? 0) < BronzeCatSynthCatalog.shared.bankRevision
        if let exact = row["appleModule"] {
            m = try Self.decode(BronzeModuleSnapshot.self, exact)
        } else {
            let source = index == 6 ? state["organModuleSettings"] as? Object ?? settings : settings
            m = BronzeModuleSettings.fromPortable(source, moduleIndex: index).applying(to: BronzeModuleSnapshot())
            if index == 7, !oldSynth, let raw = settings["synth"] as? Object {
                let sound = try Self.decode(BronzeSynth.self, raw)
                try sound.validate()
                m.synth = sound
                m.envelope = sound.envelope
            }
        }
        if m.vocoder == nil, BronzePlayerLayout.isNormal(index), let raw = settings["vocoder"] as? Object {
            m.vocoder = try? Self.decode(BronzeVocoder.self, raw)
        }
        if oldSynth { m.useFactorySynth() }
        m.enabled = row["enabled"] as? Bool ?? false
        m.fader = Self.fader(row["volumeDb"] as? Double ?? 0)
        var p = m.performance ?? .initial(index)
        p.lowNote = row["lowNote"] as? Int ?? 0; p.highNote = row["highNote"] as? Int ?? 127
        p.octave = row["octaveShift"] as? Int ?? 0; p.sustain = row["sustainInputEnabled"] as? Bool ?? true
        p.modulation = row["modulationInputEnabled"] as? Bool ?? true
        m.performance = p
        m.soundFontKey = BronzePlayerLayout.moduleIDs.contains(index) ? (row["timbreId"] as? String).flatMap { keys[$0] } : nil
        return m
    }

    func restored(into original: BronzeNativeSession, soundKeys: [String: String], effectKeys: [String: String], trackKeys: [String: String] = [:],
                  skippedEffects: Set<String> = []) throws -> (BronzeNativeSession, [String]) {
        var result = original, ws = original.workspace ?? BronzeUserWorkspace()
        let numbers = state["ccMappings"] as? [String: Int]
        let sources = state["ccMappingSources"] as? [String: Object] ?? [:], options = state["ccMappingOptions"] as? [String: Object] ?? [:]
        var android = state.filter { Self.androidViewKeys.contains($0.key) }
        if let numbers {
            let supported = Set(Self.midiKeys.values)
            let other = numbers.filter { key, _ in
                !supported.contains(key) && !key.hasPrefix("module-bank:") && !key.hasPrefix("pad:") && !key.hasPrefix("effect:")
                    && !(Self.remapBase(key).map(supported.contains) ?? false)
            }
            if !other.isEmpty {
                android["ccMappings"] = other
                android["ccMappingSources"] = sources.filter { other[$0.key] != nil }
                android["ccMappingOptions"] = options.filter { other[$0.key] != nil }
            }
        }
        if numbers != nil || !android.isEmpty {
            ws.portableAndroidSettings = android.isEmpty ? nil : try JSONSerialization.data(withJSONObject: android)
        }
        func mapping(_ key: String) -> BronzeCCMapping? {
            guard let cc = numbers?[key] else { return nil }
            let option = options[key], source = sources[key]
            func midiByte(_ name: String) -> Int? { (source?[name] as? Int).flatMap { (0...127).contains($0) ? $0 : nil } }
            let bankMSB = midiByte("bankMSB"), bankLSB: Int? = bankMSB == nil ? nil : (midiByte("bankLSB") ?? 0)
            return BronzeCCMapping(device: source?["device"] as? String ?? "", channel: source?["channel"] as? Int ?? 0,
                controller: cc, minimum: (option?["minimumPercent"] as? Double ?? 0)/100,
                maximum: (option?["maximumPercent"] as? Double ?? 100)/100, inverted: option?["inverted"] as? Bool ?? false,
                program: option?["program"] as? Bool == true ? true : nil,
                bankMSB: bankMSB, bankLSB: bankLSB,
                note: option?["note"] as? Bool == true ? true : nil)
        }
        if let view = state["moduleView"] as? [String: Any] {
            let restored = BronzeModuleView(backup: view)
            Task { @MainActor in BronzeAppearance.shared.moduleView = restored }
        }
        var midi = try state["appleMidi"].map { try Self.decode(BronzeMIDISettings.self, $0) } ?? ws.midi ?? BronzeMIDISettings()
        if let mode = state["presetCompatibilityMode"] as? Int { midi.mode = BronzeCompatibilityMode(rawValue: mode) ?? .off }
        if let numbers {
            for (target, key) in Self.midiKeys { midi.controls[target] = mapping(key) }
            midi.notes = []
            let notes = ["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"]
            for (key, value) in numbers {
                let parts = key.components(separatedBy: ":")
                guard parts.count == 3 else { continue }
                if parts[0] == "pad", let bank = ["A","B"].firstIndex(of: parts[1]), let item = notes.firstIndex(of: parts[2]) {
                    midi.notes.append(.init(note: value, kind: 1, bank: bank, item: item))
                } else if parts[0] == "effect", let bank = Int(parts[1]), (1...8).contains(bank),
                          let item = Int(parts[2]), (1...12).contains(item) {
                    midi.notes.append(.init(note: value, kind: 2, bank: bank - 1, item: item - 1))
                }
            }
        }
        ws.midi = midi
        var names = ws.presetBankNames ?? Self.bankIDs, faders = ws.bankFaders ?? [:], skipped: [String] = []
        var skippedSlots = Set<Int>()
        for (b, id) in Self.bankIDs.enumerated() {
            guard let bank = banks[id], let rows = bank["presets"] as? [Object] else { continue }
            names[b] = String((bank["name"] as? String ?? id).prefix(12))
            if names[b].isEmpty { names[b] = id }
            let mode = BronzeBankFaderMode(stored: bank["faderMode"] as? String ?? "") ?? .standard
            let volumes = bank["masterVolumes"] as? [Double] ?? []
            faders[b] = BronzeBankFaders(mode: mode, volumes: volumes.count == 8 || volumes.count == BronzePlayerLayout.moduleCount
                ? volumes.map(Self.fader) : Array(repeating: 1, count: BronzePlayerLayout.moduleCount))
            for (s, row) in rows.enumerated() {
                let position = b * 16 + s
                let modules = row["modules"] as? [Object] ?? []
                let name = String((row["name"] as? String ?? "Empty").prefix(40))
                let missing = Self.readableModules(row).compactMap { $0["timbreId"] as? String }.contains {
                    ($0.hasPrefix("user:") || $0.hasPrefix("fixed:")) && soundKeys[$0] == nil
                }
                if missing {
                    skipped.append("\(names[b]) · \(s + 1) · \(name)"); skippedSlots.insert(position)
                    continue
                }
                var slotMappings = try row["appleFaders"].map { try Self.decode([String: BronzeCCMapping].self, $0) } ?? [:]
                if numbers != nil {
                    for n in 0..<BronzePlayerLayout.moduleCount { slotMappings["fader:\(n)"] = mapping("module-bank:\(id):\(s + 1):\(n + 1)") }
                    for (target, key) in Self.remapKeys { slotMappings[target] = mapping("remap:\(id):\(s + 1):\(key)") }
                }
                result.presets[position] = try BronzePresetSlot(name: name.isEmpty ? "Empty" : name,
                    color: min(15, max(0, row["colorIndex"] as? Int ?? 0)),
                    modules: modules.isEmpty ? nil : BronzeModuleSnapshot.filled(modules.enumerated().map { try module($1, index: $0, keys: soundKeys) }),
                    faderMappings: slotMappings.isEmpty ? nil : slotMappings)
            }
        }
        ws.presetBankNames = names; ws.bankFaders = faders
        let labels = state["effectBankNames"] as? [String: String] ?? [:]
        for (id, pads) in state["effectPads"] as? [String: [Object]] ?? [:] {
            guard let n = Int(id), (1...ws.fxBanks.count).contains(n), pads.count == 12 else { throw BronzeSessionError.invalid }
            ws.fxBanks[n-1].name = n == 1 ? "Church" : BronzeUserWorkspace.name(String((labels[id] ?? "").prefix(12)), fallback: "FX \(id)")
            for (i,pad) in pads.enumerated() {
                let key = "fx:\(id):\(i + 1)"
                if skippedEffects.contains(key) { continue }
                ws.fxBanks[n-1].pads[i] = BronzeUserFX(triggerMode: pad["triggerMode"] as? String, gateRelease: pad["gateRelease"] as? String,
                    name: BronzeUserWorkspace.name(String((pad["name"] as? String ?? "").prefix(40)), fallback: "FX \(i + 1)"),
                    key: n == 1 ? nil : effectKeys[key], gainDb: min(0, max(-36, pad["volumeDb"] as? Double ?? 0)),
                    color: min(7, max(0, pad["colorIndex"] as? Int ?? 0)))
            }
        }
        if let id = state["activeEffectBank"] as? String, let n = Int(id), (1...BronzePlayerLayout.fxBankCount).contains(n) { ws.fxBank = n-1 }
        // Favorites: entra só o favorito cujo timbre voltou; sem a chave no backup, ficam os do aparelho.
        func favoriteID(_ row: Object) -> UUID { (row["id"] as? String).flatMap(UUID.init(uuidString:)) ?? UUID() }
        func hasSounds(_ modules: [Object]) -> Bool {
            !modules.compactMap { $0["timbreId"] as? String }.contains { ($0.hasPrefix("user:") || $0.hasPrefix("fixed:")) && soundKeys[$0] == nil }
        }
        if let rows = state["moduleFavorites"] as? [Object] {
            var seen = Set<UUID>()
            ws.moduleFavorites = try rows.prefix(512).compactMap { row -> BronzeModuleFavorite? in
                guard let source = row["module"] as? Object, hasSounds([source]) else { return nil }
                let module = try module(source, index: 0, keys: soundKeys)
                guard module.soundFontKey != nil || module.vocoder != nil else { return nil }
                var id = favoriteID(row); if !seen.insert(id).inserted { id = UUID(); seen.insert(id) }
                let name = BronzeUserWorkspace.name(String((row["name"] as? String ?? "").prefix(40)), fallback: "Favorito")
                return BronzeModuleFavorite(id: id, name: name, module: module)
            }
        }
        if let rows = state["presetFavorites"] as? [Object] {
            var seen = Set<UUID>()
            ws.presetFavorites = try rows.prefix(512).compactMap { row -> BronzePresetFavorite? in
                let modules = row["modules"] as? [Object] ?? []
                guard !modules.isEmpty, hasSounds(Self.readableModules(row)) else { return nil }
                var id = favoriteID(row); if !seen.insert(id).inserted { id = UUID(); seen.insert(id) }
                let name = BronzeUserWorkspace.name(String((row["name"] as? String ?? "").prefix(40)), fallback: "Preset")
                let slot = BronzePresetSlot(name: name, color: min(15, max(0, row["colorIndex"] as? Int ?? 0)),
                    modules: BronzeModuleSnapshot.filled(try modules.enumerated().map { try module($1, index: $0, keys: soundKeys) }))
                return BronzePresetFavorite(id: id, name: name, preset: slot)
            }
        }
        try playlistLibrary?.restore(into: &ws, keys: trackKeys, state: state)
        try restorePerformance(session: &result, workspace: &ws)
        result.workspace = ws
        if let organ = state["organModuleSettings"] as? Object {
            if let raw = organ["organ"] as? Object, let bars = raw["drawbars"] as? [Int] { result.organDrawbars = bars }
            if let raw = organ["organ"] as? Object {
                if let bars = raw["lowerDrawbars"] as? [Int], bars.count == 9 { result.organLowerDrawbars = bars.map { min(8, max(0, $0)) } }
                if let value = raw["upperInput"] as? Int, (-2...2).contains(value) { result.organUpperInput = value }
                if let value = raw["lowerInput"] as? Int, (-2...2).contains(value) { result.organLowerInput = value }
            }
            if let raw = organ["rotary"] as? Object {
                let speed = ["brake","slow","fast"].firstIndex(of: raw["speed"] as? String ?? "slow") ?? 1
                result.organRotary = BronzeOrganRotary(speed: speed, slowHz: raw["slowHz"] as? Double ?? 1.2,
                    fastHz: raw["fastHz"] as? Double ?? 10, rampSeconds: raw["rampSeconds"] as? Double ?? 1.2, depth: (raw["depth"] as? Double ?? 100)/100)
                result.organRotaryFast = speed == 2; result.organCabinetEnabled = raw["cabinetEnabled"] as? Bool ?? true
            }
        }
        if let id = state["activeBank"] as? String, let b = Self.bankIDs.firstIndex(of: id), b < BronzePlayerLayout.bankCount {
            let slot = (banks[id]?["selectedPreset"] as? Int).flatMap { (1...16).contains($0) ? b * 16 + $0 - 1 : nil }
            if let slot, skippedSlots.contains(slot) {
                // Keep the current selection when the requested instrument could not be restored.
                if let current = original.activePreset, let saved = result.presets[current].modules { result.modules = saved }
            } else {
                result.bank = b
                result.activePreset = slot
                result.modules = slot.flatMap { result.presets[$0].modules } ?? BronzeModuleSnapshot.defaults
            }
        }
        if let active = result.activePreset, let levels = faders[active / 16] {
            result.modules = levels.playbackModules(result.modules)
        }
        result.prepareForPlayer()
        try result.validate()
        return (result, skipped)
    }
}


extension BronzePortableBackup {
    func installedKeys(in session: BronzeNativeSession, store: BronzeSessionStore) -> [String: String] {
        var keys: [String: String] = [:]
        for (id, key) in session.workspace?.catalogDownloads ?? [:] {
            if let url = try? store.soundFontURL(for: key), FileManager.default.isReadableFile(atPath: url.path) {
                keys["fixed:" + id] = key
            }
        }
        for id in soundIDs where id.hasPrefix("user:") {
            guard let name = assets[id]?["name"] else { continue }
            let key = String(id.dropFirst(5)) + "/" + name
            if let url = try? store.soundFontURL(for: key), FileManager.default.isReadableFile(atPath: url.path) { keys[id] = key }
        }
        return keys
    }

    static func checkSpace(for size: Int64, at directory: URL) throws {
        let free = try directory.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]).volumeAvailableCapacityForImportantUsage
        // Leave room for the atomic session write even if an instrument barely fits.
        if let free, free < size + 4 * 1024 * 1024 { throw CocoaError(.fileWriteOutOfSpace) }
    }

    static func isOutOfSpace(_ error: Error) -> Bool {
        let ns = error as NSError
        if ns.domain == NSCocoaErrorDomain && ns.code == NSFileWriteOutOfSpaceError { return true }
        if ns.domain == NSPOSIXErrorDomain && ns.code == Int(ENOSPC) { return true }
        return (ns.userInfo[NSUnderlyingErrorKey] as? NSError).map { isOutOfSpace($0) } ?? false
    }
}


// Export preset / Exportar banco: the presets with every setting and the user SF2s they
// use, in the portable backup's layout. MIDI mappings and the MIDI input stay out.
extension BronzePortableBackup {
    static let transferFormat = "bronze-keys-presets"

    static func transferFileName(kind: String, name: String) -> String {
        let clean = name.components(separatedBy: CharacterSet(charactersIn: "\\/:*?\"<>|").union(.controlCharacters))
            .joined(separator: " ").split(separator: " ").joined(separator: " ")
        return (kind == "bank" ? "Banco " : "Preset ") + (clean.isEmpty ? "Bronze Keys" : String(clean.prefix(60))) + ".zip"
    }

    static func exportTransfer(kind: String, slots: [BronzePresetSlot], bankName: String?, faders: BronzeBankFaders?,
                               catalogDownloads: [String: String], store: BronzeSessionStore, to url: URL) throws {
        guard (kind == "preset" && slots.count == 1) || (kind == "bank" && slots.count == 16) else { throw BronzeSessionError.invalid }
        var catalog: [String: String] = [:]
        for (id, key) in catalogDownloads { catalog[key] = "fixed:" + id }
        var assets: [String: [String: String]] = [:], sources: [(String, URL)] = []
        var rows: [Object] = []
        for slot in slots {
            var modules: [Object] = []
            for (index, module) in (slot.modules ?? []).enumerated() {
                var clean = module
                if var performance = clean.performance { performance.input = -1; clean.performance = performance }
                var row = portableModule(clean, index: index)
                if let key = module.soundFontKey {
                    let file = try store.soundFontURL(for: key)
                    let ref = catalog[key] ?? "user:" + file.deletingLastPathComponent().lastPathComponent
                    row["timbreId"] = ref
                    row["timbreName"] = file.deletingPathExtension().lastPathComponent
                    if catalog[key] == nil && assets[ref] == nil {
                        guard isFileName(file.lastPathComponent), validAssetName(file.lastPathComponent, font: true),
                              FileManager.default.isReadableFile(atPath: file.path) else { throw BronzeSessionError.invalid }
                        let path = "assets/\(sources.count).sf2"
                        sources.append((path, file))
                        assets[ref] = ["path": path, "name": file.lastPathComponent]
                    }
                }
                modules.append(row)
            }
            rows.append(["name": slot.name, "colorIndex": slot.color, "modules": modules])
        }
        var manifest: Object = ["format": transferFormat, "version": 1, "kind": kind, "presets": rows, "assets": assets]
        if let faders {
            manifest["bank"] = ["name": bankName ?? "", "faderMode": faders.mode.rawValue, "masterVolumes": faders.volumes.map(db)] as Object
        }
        let meta = try JSONSerialization.data(withJSONObject: manifest)
        guard meta.count <= 8 * 1024 * 1024 else { throw BronzeSessionError.invalid }
        let zip = try Archive(url: url, accessMode: .create)
        try zip.addEntry(with: "manifest.json", type: .file, uncompressedSize: Int64(meta.count), compressionMethod: .deflate) { offset, size in
            meta.subdata(in: Int(offset)..<min(meta.count, Int(offset) + size))
        }
        for (path, source) in sources { try zip.addEntry(with: path, fileURL: source) }
    }

    /// The presets of an Export preset/banco file, in order.
    var transferRows: [Object] { banks["A"]?["presets"] as? [Object] ?? [] }
    var transferBank: Object? { transferKind == "bank" ? banks["A"] : nil }

    static func rowSounds(_ row: Object) -> [String] {
        var seen = Set<String>()
        return readableModules(row).compactMap { $0["timbreId"] as? String }
            .filter { ($0.hasPrefix("fixed:") || $0.hasPrefix("user:")) && seen.insert($0).inserted }
    }

    /// One preset of the file, with its timbres mapped to this device. No MIDI mappings.
    func transferSlot(_ row: Object, soundKeys: [String: String]) throws -> BronzePresetSlot {
        let modules = row["modules"] as? [Object] ?? []
        let name = String((row["name"] as? String ?? "").prefix(20))
        var slot = BronzePresetSlot()
        slot.name = name.isEmpty ? "Preset" : name
        slot.color = min(15, max(0, row["colorIndex"] as? Int ?? 0))
        slot.modules = modules.isEmpty ? nil : BronzeModuleSnapshot.filled(try modules.enumerated().map { try module($1, index: $0, keys: soundKeys) })
        return slot
    }
}
