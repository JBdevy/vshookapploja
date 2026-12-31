import Foundation

func expect(_ condition: Bool, _ message: String) {
    precondition(condition, message)
}
func rejects(_ body: () throws -> Void) {
    do { try body() } catch { return }
    preconditionFailure("Invalid data was accepted")
}

for (legacy, mode) in [(true, BronzeCompatibilityMode.cc91), (false, .off)] {
    let old = try JSONSerialization.data(withJSONObject: ["compatibility": legacy, "controls": [:], "notes": []] as [String: Any])
    expect(try JSONDecoder().decode(BronzeMIDISettings.self, from: old).mode == mode, "existing compatibility preference")
}
for mode in BronzeCompatibilityMode.allCases {
    var midi = BronzeMIDISettings()
    midi.mode = mode
    let encoded = try JSONEncoder().encode(midi)
    expect(try JSONDecoder().decode(BronzeMIDISettings.self, from: encoded) == midi, "mode survives restart")
}
var mxBank = MX61PerformanceBank()
mxBank.receive(controller: 0, value: 63)
mxBank.receive(controller: 32, value: 80)
let mxLearned = BronzeCCMapping(device: "MX61", channel: 1, controller: 16, program: true, bankMSB: mxBank.msb, bankLSB: mxBank.lsb)
expect(mxLearned.label == "PC 17 · Banco 63/80", "the learned MX61 code shows bank and program")
expect(mxLearned.matchesProgram(device: "MX61", channel: 1, program: 16, bank: mxBank), "the learned MX61 code opens the preset")
expect(!mxLearned.matchesProgram(device: "MX61", channel: 1, program: 16), "no bank, no preset")
expect(!mxLearned.matchesProgram(device: "MX61", channel: 2, program: 16, bank: mxBank), "other MIDI channel")
expect(!mxLearned.matchesProgram(device: "MX61", channel: 1, program: 17, bank: mxBank), "other Performance")
expect(!mxLearned.matchesProgram(device: "Other", channel: 1, program: 16, bank: mxBank), "other input")
expect(!mxLearned.matches(device: "MX61", channel: 1, controller: 16), "a CC never opens a Program Change mapping")
expect(try JSONDecoder().decode(BronzeCCMapping.self, from: JSONEncoder().encode(mxLearned)) == mxLearned, "the bank survives restart")
for slot in 0..<16 {
    for bank in 0..<BronzePlayerLayout.bankCount {
        expect(BronzePlayerLayout.containsPreset(bank * 16 + slot), "sixteen available presets in every bank")
    }
}
expect(BronzePlayerLayout.columns == 8, "two rows of eight")
let padNote = BronzeCCMapping(device: "Pads", channel: 2, controller: 48, note: true)
expect(padNote.label == "Nota C2", "Learn Note shows the note name")
expect(padNote.matchesNote(device: "Pads", channel: 2, note: 48), "the learned note opens the preset")
expect(!padNote.matchesNote(device: "Pads", channel: 1, note: 48) && !padNote.matchesNote(device: "Other", channel: 2, note: 48)
       && !padNote.matchesNote(device: "Pads", channel: 2, note: 49), "other channel, input or note")
expect(!padNote.matches(device: "Pads", channel: 2, controller: 48), "a CC never opens a note mapping")
expect(BronzeCompatibilityMode(rawValue: 3) == .note && BronzeCompatibilityMode.note.title == "Modo Learn Note"
       && !BronzeCompatibilityMode.note.filtersEngineMessages && BronzeCompatibilityMode.mx61.filtersEngineMessages,
       "Modo Learn Note keeps Program Change and CC reaching the engine")
mxBank.receive(controller: 32, value: 81)
expect(!mxLearned.matchesProgram(device: "MX61", channel: 1, program: 16, bank: mxBank), "other bank")

for (index, voices) in [(0, 70), (1, 70), (2, 70), (3, 70), (6, 256), (7, 128)] {
    expect(BronzeModuleSnapshot.defaults[index].performance?.polyphony == voices, "factory polyphony at module index \(index)")
    expect(BronzeModulePerformance.initial(index).routingValues[4] == voices, "the engine gets the default polyphony at module index \(index)")
    var stored = BronzeModulePerformance.initial(index); stored.polyphony = 5
    expect(stored.routingValues[4] == 5, "the user can change the polyphony at module index \(index)")
    expect(BronzeModulePerformance.maximumPolyphony(index) == (index == 6 ? 256 : 128), "polyphony limit at module index \(index)")
}
let factorySynth = BronzeModuleSettings.factory(7)
expect(!factorySynth.reverb.enabled && factorySynth.pulse?.enabled != true
       && !BronzeModuleSnapshot.defaults[7].reverb.enabled && BronzeModuleSnapshot.defaults[7].pulse?.enabled != true,
       "the Bronze Synth factory settings and new presets start with Reverb and Pulse off")
expect(BronzeModulePerformance.initial(0).pedalNoiseDb == nil && BronzeModulePerformance.pedalNoiseDefaultDb == -26
       && BronzeModulePerformance.initial(0).engineVelocityValues(pedalNoise: true)[13] == -26 + 60,
       "Pedal Noise starts at -26 dB")
expect(BronzeModulePerformance.initial(0).noSensDepth == nil && BronzeModulePerformance.initial(0).engineVelocityValues(pedalNoise: true).count == 33
       && BronzeModulePerformance.initial(0).engineVelocityValues(pedalNoise: true)[14] == 50
       && BronzeModulePerformance.initial(6).velocityDepth == 0
       && Array(BronzeModulePerformance.initial(0).engineVelocityValues(pedalNoise: true)[15..<25]) == BronzeVelocityInputs.grid + BronzeVelocityInputs.grid,
       "Amp starts at 50% with the Middle curve; the Organ (old No Sens) at 0%")
var noBend = BronzeModulePerformance.initial(0)
noBend.pitchBend = false
expect(BronzeModulePerformance.initial(0).pitchBendOn && BronzeModulePerformance.initial(0).engineVelocityValues(pedalNoise: true)[32] == 1
       && !noBend.pitchBendOn && noBend.engineVelocityValues(pedalNoise: true)[32] == 0,
       "BEND starts on; turned off, the module ignores the pitch wheel")
expect((try? JSONDecoder().decode(BronzeModulePerformance.self, from: JSONEncoder().encode(noBend)))?.pitchBend == false,
       "BEND off survives the session, presets and backup")
var releaseNoiseModule = BronzeModulePerformance.initial(0)
expect(Array(releaseNoiseModule.engineVelocityValues(pedalNoise: true, releaseNoise: true)[25..<27]) == [1, -33 + 60]
       && releaseNoiseModule.engineVelocityValues(pedalNoise: true)[12] == 1 && releaseNoiseModule.releaseNoise == nil,
       "Pedal Noise and Release Noise start on (nil = padrão ligado) at -12 dB")
releaseNoiseModule.releaseNoise = false
expect(releaseNoiseModule.engineVelocityValues(pedalNoise: true, releaseNoise: true)[25] == 0,
       "only the switched-off state is saved")
releaseNoiseModule.releaseNoise = true; releaseNoiseModule.releaseNoiseDb = -10
expect(Array(releaseNoiseModule.engineVelocityValues(pedalNoise: false, releaseNoise: true)[25..<27]) == [1, 50]
       && releaseNoiseModule.engineVelocityValues(pedalNoise: false, releaseNoise: false)[25] == 0
       && (try? releaseNoiseModule.validate()) != nil,
       "Release Noise is sent only where the timbre allows it, with its own volume")
releaseNoiseModule.releaseNoiseDb = 30
expect((try? releaseNoiseModule.validate()) == nil, "a Release Noise volume out of range is rejected")
// Felt: liga/desliga e volume próprios, no fim do contrato do motor (29 valores).
var feltModule = BronzeModulePerformance.initial(0)
expect(Array(feltModule.engineVelocityValues(pedalNoise: true, releaseNoise: true, felt: true)[27..<29]) == [1, -14 + 60],
       "Felt starts on at -14 dB")
feltModule.felt = true; feltModule.feltDb = -6
expect(Array(feltModule.engineVelocityValues(pedalNoise: false, felt: true)[27..<29]) == [1, 54]
       && feltModule.engineVelocityValues(pedalNoise: false, felt: false)[27] == 0
       && (try? feltModule.validate()) != nil,
       "Felt is sent only where the timbre allows it, with its own volume")
feltModule.feltDb = 30
expect((try? feltModule.validate()) == nil, "a Felt volume out of range is rejected")
expect(BronzeFelt.accepts(categoryID: "category-01", categoryName: "grand piano", section: nil)
       && BronzeFelt.accepts(categoryID: "category-02", categoryName: "upright", section: nil)
       && BronzeFelt.accepts(categoryID: "category-20", categoryName: "premium", section: "Grand Pianos")
       && BronzeFelt.accepts(categoryID: "category-20", categoryName: "premium", section: "Upright")
       && BronzeFelt.accepts(categoryID: "category-20", categoryName: "premium", section: "Especiales")
       && !BronzeFelt.accepts(categoryID: "category-20", categoryName: "premium", section: "Eletric")
       && !BronzeFelt.accepts(categoryID: "category-03", categoryName: "eletric piano", section: nil)
       && !BronzeFelt.accepts(categoryID: "category-19", categoryName: "lite", section: nil),
       "Felt covers Grand Piano and Upright (Pro and Premium) plus the Premium Especiales sounds")
expect(BronzePedalNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Grand Pianos")
       && BronzePedalNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Upright")
       && !BronzePedalNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Eletric")
       && BronzePedalNoise.accepts(categoryID: "category-01", categoryName: "grand piano", section: nil),
       "Pedal Noise also covers the Premium Grand Pianos and Upright sections")
expect(BronzeReleaseNoise.accepts(categoryID: "category-01", categoryName: "grand piano", section: nil)
       && BronzeReleaseNoise.accepts(categoryID: "category-02", categoryName: "upright", section: nil)
       && BronzeReleaseNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Grand Pianos")
       && BronzeReleaseNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Upright")
       && !BronzeReleaseNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Eletric")
       && !BronzeReleaseNoise.accepts(categoryID: "category-20", categoryName: "premium", section: "Especiales")
       && !BronzeReleaseNoise.accepts(categoryID: "category-03", categoryName: "eletric piano", section: nil),
       "Release Noise only for Grand Piano, Upright and the Grand Pianos and Upright bands of Premium")
var customVoices = BronzeModulePerformance.initial(0)
customVoices.polyphony = 91
expect(try JSONDecoder().decode(BronzeModulePerformance.self, from: JSONEncoder().encode(customVoices)).polyphony == 91,
       "saved custom voice counts round-trip")
var wheelOrgan = BronzeModulePerformance.initial(6)
wheelOrgan.input = 1
expect(wheelOrgan.rotarySpeed(forModulation: 63, from: 1) == 1, "CC1 below midpoint selects Slow")
expect(wheelOrgan.rotarySpeed(forModulation: 64, from: 1) == 2, "CC1 at midpoint selects Fast")
expect(wheelOrgan.rotarySpeed(forModulation: 127, from: 0) == nil, "another physical input is ignored")
expect(wheelOrgan.rotarySpeed(forModulation: 127, from: 3) == 2, "virtual broadcast reaches the assigned Organ")
wheelOrgan.input = -1
expect(wheelOrgan.rotarySpeed(forModulation: 0, from: 0) == 1, "all inputs accepts any controller")
wheelOrgan.modulation = false
expect(wheelOrgan.rotarySpeed(forModulation: 127, from: 1) == nil, "modulation input disabled")
wheelOrgan.modulation = true
wheelOrgan.modulationMode = 2
expect(wheelOrgan.rotarySpeed(forModulation: 127, from: 1) == nil, "Tremolo leaves the rotary selection alone")

let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
defer { try? FileManager.default.removeItem(at: directory) }
let store = BronzeSessionStore(directory: directory)
expect(try store.load() == nil, "first launch is empty")
var session = BronzeNativeSession()
do {
    var local = BronzeModuleSnapshot.defaults
    local[0].fader = 0.65
    let shared = Array(repeating: 0.32, count: local.count)
    for mode in BronzeBankFaderMode.allCases {
        let settings = BronzeBankFaders(mode: mode, volumes: shared)
        let expectsShared = mode == .master
        expect(settings.playbackModules(local).map(\.fader) == (expectsShared ? shared : local.map(\.fader)),
               "independent volume policy for \(mode)")
        expect(mode.usesPresetMappings == (mode == .remap), "Learn scope for \(mode)")
    }
    expect(BronzeBankFaderMode.allCases.map(\.label) == ["Default", "Master", "Remap"], "one Remap mode")
    expect(BronzeBankFaderMode(rawValue: "bank2")?.label == "Remap", "existing Bank sessions")
    expect(BronzeBankFaderMode(stored: "remap2") == .remap, "retired Remap 2 opens as Remap")
    expect(try JSONDecoder().decode(BronzeBankFaders.self, from: Data(#"{"mode":"remap2","volumes":[1,1,1,1,1,1,1,1]}"#.utf8)).mode == .remap,
           "saved Remap 2 banks still open")
    var state = BronzeNativeSession()
    var workspace = BronzeUserWorkspace()
    workspace.bankFaders = [0: BronzeBankFaders(mode: .master, volumes: shared)]
    state.workspace = workspace
    for slot in 0...1 {
        state.presets[slot].modules = local
        state.presets[slot].faderMappings = ["fader:0": BronzeCCMapping(device: "Keys", channel: 1, controller: 80 + slot)]
    }
    try store.save(state)
    let loaded = try store.load()!
    let restored = loaded.workspace!.bankFaders![0]!
    for slot in 0...1 {
        expect(restored.mode == .master && restored.playbackModules(loaded.presets[slot].modules!).map(\.fader) == shared,
               "bank levels survive reopening")
        expect(loaded.presets[slot].faderMappings?["fader:0"]?.controller == 80 + slot, "preset MIDI survives reopening")
    }
}
do {
    var workspace = BronzeUserWorkspace()
    var module = BronzeModuleSnapshot.defaults[0]
    module.soundFontKey = "\(UUID().uuidString)/Piano.sf2"
    module.envelope.releaseMs = 1900
    workspace.moduleFavorites = [BronzeModuleFavorite(name: "Piano do culto", module: module)]
    try workspace.validate()
    let reopened = try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(workspace))
    expect(reopened.moduleFavorites == workspace.moduleFavorites, "favorites keep timbre and settings after reopening")
    var empty = workspace
    empty.moduleFavorites?[0].module.soundFontKey = nil
    expect((try? empty.validate()) == nil, "a favorite needs a timbre")
    let legacy = try JSONEncoder().encode(BronzeUserWorkspace())
    expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: legacy).moduleFavorites == nil, "old sessions open without favorites")
}
var metronomeSession = BronzeNativeSession()
metronomeSession.metronomeAccent = true
metronomeSession.metronomeDoubleTime = true
metronomeSession.loopClickEnabled = false
let metronomeData = try JSONEncoder().encode(metronomeSession)
expect(try JSONDecoder().decode(BronzeNativeSession.self, from: metronomeData) == metronomeSession, "metronome options survive session restore")
var legacyMetronome = try JSONSerialization.jsonObject(with: metronomeData) as! [String: Any]
legacyMetronome.removeValue(forKey: "metronomeAccent")
legacyMetronome.removeValue(forKey: "metronomeDoubleTime")
legacyMetronome.removeValue(forKey: "loopClickEnabled")
let restoredLegacyMetronome = try JSONDecoder().decode(BronzeNativeSession.self, from: JSONSerialization.data(withJSONObject: legacyMetronome))
expect(restoredLegacyMetronome.metronomeAccent == nil && restoredLegacyMetronome.metronomeDoubleTime == nil && restoredLegacyMetronome.loopClickEnabled == nil, "older sessions retain optional metronome settings")
let key = UUID().uuidString + "/Grand Piano.sf2"
session.modules[0].soundFontKey = key
session.modules[0].enabled = true
session.modules[0].fader = 0.7
session.modules[0].envelope.releaseMs = 1234
session.modules[0].equalizer.enabled = true
session.modules[0].equalizer.bands[0].type = 0
session.modules[0].equalizer.bands[0].cutStages = 4
session.modules[0].equalizer.bands[2].gain = -9.5
session.modules[6].equalizer.enabled = true
session.modules[6].equalizer.bands[4].frequency = 8500
session.modules[0].reverb.enabled = true
session.modules[0].reverb.mixes = [0.12, 0.34, 0.56, 0.78, 0.5]
session.modules[0].reverb.decays = [0.25, 0.5, 0.75, 1, 1]
session.modules[0].delay.enabled = true
session.modules[0].delay.sync = true
session.modules[0].delay.division = 6
session.modules[0].delay.milliseconds = 1234
session.modules[6].delay.mix = 0.8
session.modules[0].reverb.select(2)
session.modules[6].reverb.mixes = [0.9, 0.8, 0.7, 0.6, 0.5]
session.modules[6].reverb.setMod(0.35)
session.organDrawbars = [8, 7, 6, 5, 4, 3, 2, 1, 0]
session.organRotaryFast = true
session.organCabinetEnabled = false
session.soloModule = 0
session.tempo = 132.5
session.bank = 5
session.activePreset = 95
session.loopID = 3
session.padLow = 0.25
session.padHigh = 0.8
for index in 0..<96 {
    session.presets[index] = BronzePresetSlot(name: "Preset \(index)", color: index % 8, modules: session.modules)
}
try store.save(session)
let restored = try store.load()
// The mobile player keeps legacy slot data while selecting an available bank.
session.bank = 0
session.activePreset = nil
session.loopID = nil
expect(restored == session, "all 96 legacy slots survive with a playable bank and no legacy loop")
let before = try Data(contentsOf: store.sessionURL)
var arp = BronzeArpeggiator()
arp.enabled = true
arp.mode = 4
arp.octaves = 4
arp.autoFaderEnabled = true
expect(arp.autoFaderBeats(numerator: 4, denominator: 4) == 4, "Auto Fader 1/1 follows whole measure")
arp.autoFaderHalf = true
expect(arp.autoFaderBeats(numerator: 4, denominator: 4) == 2, "Auto Fader 1/2 follows half measure")
expect(arp.autoFaderBeats(numerator: 6, denominator: 8) == 1.5, "Auto Fader follows 6/8 from metronome")
arp.sync = false; arp.rateMs = 1000
expect(arp.beatMultiplier(bpm: 132.5) == 132.5 / 60, "free arp rate preserves fractional BPM")
var arpSession = session
arpSession.modules[0].arpeggiator = arp
try arpSession.validate()
expect(try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(arpSession)) == arpSession,
       "arp parameters round-trip")
rejects { try arp.validate(moduleIndex: 6) }
arp.gate = .nan
rejects { try arp.validate(moduleIndex: 0) }
var performance = BronzeModulePerformance.initial(6)
expect(performance.modulationMode == 4, "B3 starts with Wheel Rotary")
performance = BronzeModulePerformance.initial(0)
performance.input = -1; performance.octave = -3; performance.lowNote = 25; performance.highNote = 110
performance.outputStart = 30; performance.outputCount = 2; performance.glideSync = true
performance.velocityCurve = [1, 20, 40, 90, 126]
expect(performance.glideTime(bpm: 120) == 500, "Glide Sync is one beat")
try performance.validate()
var tone = BronzeTone()
tone.enabled = true; tone.type = 3; tone[.cutoff] = 1200; tone[.gain] = -36
tone.envelopeEnabled = true; tone[.depth] = 8
try tone.validate(moduleIndex: 0)
rejects { try tone.validate(moduleIndex: 6) }
var toneSession = session
toneSession.modules[0].performance = performance
toneSession.modules[0].tone = tone
expect(try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(toneSession)) == toneSession,
       "routing, velocity, glide and filter parameters round-trip")
tone[.gain] = .infinity
rejects { try tone.validate(moduleIndex: 0) }
performance.outputStart = 31
rejects { try performance.validate() }
performance.outputStart = 30; performance.lowNote = 111
rejects { try performance.validate() }
arp.gate = 0.72; arp.mode = 5
rejects { try arp.validate(moduleIndex: 0) }
var invalid = session
invalid.modules.removeLast()
rejects { try store.save(invalid) }
expect(try Data(contentsOf: store.sessionURL) == before, "invalid write preserves previous file")
invalid = session
invalid.modules[0].fader = .nan
rejects { try store.save(invalid) }
invalid = session
invalid.presets[0].modules?[0].envelope.releaseMs = -1
rejects { try store.save(invalid) }
invalid = session
invalid.activePreset = 96
rejects { try store.save(invalid) }
invalid = session
invalid.presets[0].color = 16
rejects { try store.save(invalid) }
invalid = session
invalid.modules[0].equalizer.bands.removeLast()
rejects { try store.save(invalid) }
invalid = session
invalid.modules[0].equalizer.bands[0].quality = .infinity
rejects { try store.save(invalid) }
invalid = session
invalid.presets[95].modules?[6].equalizer.bands[0].type = 5
rejects { try store.save(invalid) }
invalid = session
invalid.modules[0].equalizer.bands[0].cutStages = 9
rejects { try store.save(invalid) }
var band = BronzeEQBand(frequency: 990)
var reverb = session.modules[0].reverb
reverb.select(2)
reverb.setDecay(0.65)
expect(reverb.decays == [0.25, 0.5, 0.65, 1, 1], "each IR has its own Decay")
expect(reverb.mixes == session.modules[0].reverb.mixes, "Decay does not alter Mix")
reverb.setDecay(.infinity)
expect(reverb.decays[2] == 0.65, "non-finite legacy Decay is ignored")
reverb.setDecay(0)
expect(reverb.decays[2] == 0.1 && reverb.decay == 0.1, "Time clamps to 10% and the player uses the selected tail")
reverb.setDecay(2)
expect(reverb.decay == 1, "longest tail preserves the original IR")
invalid = session
invalid.modules[0].reverb.decays.removeLast()
rejects { try store.save(invalid) }
invalid = session
invalid.presets[95].modules?[6].reverb.decays[3] = .nan
rejects { try store.save(invalid) }
reverb.select(1)
expect(reverb.mix == 0.12, "Room and Hall changes preserve the currently audible mix")
reverb.setMix(0.45)
expect(reverb.mixes == [0.12, 0.45, 0.12, 0.78, 0.5], "editing Mix changes only the selected IR")
reverb.enabled = false
reverb.enabled = true
expect(reverb.mix == 0.45, "bypass retains all mixes")
reverb.select(99)
expect(reverb.impulse == 1, "invalid IR selection is ignored")
reverb.setMix(.nan)
expect(reverb.mix == 0.45, "non-finite reverb mix is ignored")
reverb.setMix(2)
expect(reverb.mix == 1, "reverb mix clamps at 100 percent")
reverb.setMix(-1)
expect(reverb.mix == 0, "reverb mix clamps at zero")
invalid = session
invalid.modules[0].reverb.mixes.removeLast()
rejects { try store.save(invalid) }
invalid = session
invalid.modules[6].reverb.impulse = 5
rejects { try store.save(invalid) }
invalid = session
invalid.presets[95].modules?[7].reverb.mixes[0] = .infinity
rejects { try store.save(invalid) }
invalid = session
invalid.modules[0].reverb.mixes[1] = -0.1
rejects { try store.save(invalid) }
expect(try Data(contentsOf: store.sessionURL) == before, "invalid reverb cannot overwrite the valid session")
do {
    var shimmer = BronzeReverb()
    shimmer.select(BronzeReverb.shimmer)
    expect(BronzeReverb.names[shimmer.impulse] == "Shimmer" && shimmer.mod == 0, "the Shimmer starts with Mod off")
    shimmer.setMod(2)
    expect(shimmer.mod == 1, "Mod clamps at 100 percent")
    shimmer.setMod(0.4); shimmer.setMod(.nan)
    expect(shimmer.mod == 0.4, "non-finite Mod is ignored")
    expect(try JSONDecoder().decode(BronzeReverb.self, from: JSONEncoder().encode(shimmer)) == shimmer, "Shimmer and Mod survive saving")
    shimmer.modulation = 1.5
    expect((try? shimmer.validate()) == nil, "Mod out of range is refused")
    let old = try JSONDecoder().decode(BronzeReverb.self, from: Data(#"{"enabled":true,"impulse":3,"mixes":[0.1,0.2,0.3,0.4],"decays":[1,1,1,0.5]}"#.utf8))
    try old.validate()
    expect(old.mixes == [0.1, 0.2, 0.3, 0.4, 0.5] && old.decays == [1, 1, 1, 0.5, 1] && old.mix == 0.4 && old.mod == 0,
           "sessions saved before the Shimmer keep their four reverbs")
    var loud = try JSONSerialization.jsonObject(with: JSONEncoder().encode(BronzeModuleSnapshot.defaults[0])) as! [String: Any]
    loud["fader"] = 1.1
    let lowered = try JSONDecoder().decode(BronzeModuleSnapshot.self, from: JSONSerialization.data(withJSONObject: loud))
    expect(lowered.fader == 1 && BronzeModuleGain.decibels(lowered.fader) == 0, "faders saved above 0 dB open at 0 dB")
    let bank = try JSONDecoder().decode(BronzeBankFaders.self, from: Data(#"{"mode":"master","volumes":[1.1,1,0.5,1,1,1,1,1]}"#.utf8))
    expect(bank.volumes[0] == 1 && bank.volumes[2] == 0.5, "bank faders saved above 0 dB open at 0 dB")
}
band.step(.frequency, direction: 1)
expect(band.frequency == 1000, "below 1k, frequency step is 10 Hz")
band.step(.frequency, direction: 1)
expect(band.frequency == 1100, "above 1k, frequency step is 100 Hz")
band.step(.frequency, direction: -1)
band.step(.frequency, direction: -1)
expect(band.frequency == 990, "frequency steps cross 1k reversibly")
for parameter in BronzeEQParameter.allCases {
    for value in [0.0, 0.2, 0.5, 0.9, 1.0] {
        band.setNormalized(parameter, value)
        expect(abs(band.normalized(parameter) - value) < 0.000001, "EQ knob round-trips normalized values")
    }
}
band.setNormalized(.gain, 2)
expect(band.gain == 24, "EQ gain clamps to upper limit")
band.setNormalized(.gain, .nan)
expect(band.gain == 24, "non-finite knob input is ignored")
for key in ["../../outside.sf2", "/tmp/file.sf2", "x/file.sf2", UUID().uuidString + "/../file.sf2", UUID().uuidString + "\\file.sf2"] {
    rejects { _ = try store.soundFontURL(for: key) }
}
var delay = BronzeDelay()
delay.milliseconds = 990
delay.step(.milliseconds, direction: 1)
expect(delay.milliseconds == 1000, "Delay steps by 10 ms below 1k")
delay.step(.milliseconds, direction: 1)
expect(delay.milliseconds == 1100, "Delay steps by 100 ms above 1k")
delay.step(.milliseconds, direction: -1)
delay.step(.milliseconds, direction: -1)
expect(delay.milliseconds == 990, "Delay crosses 1k reversibly")
delay.sync = true
delay.step(.milliseconds, direction: 1)
delay.setNormalized(.milliseconds, 0)
expect(delay.milliseconds == 990, "Sync retains manual time and disables manual edits")
for (index, multiplier) in BronzeDelay.multipliers.enumerated() {
    delay.division = index
    expect(abs(delay.effectiveMilliseconds(bpm: 132.5) - 60000 / 132.5 * multiplier) < 0.000001,
        "Sync preserves fractional BPM in every division")
}
delay.sync = false
expect(delay.milliseconds == 990, "leaving Sync restores manual time")
delay.milliseconds = 2000
delay.division = 0
expect(delay.effectiveMilliseconds(bpm: 120) == 4000, "display matches the delay-line limit")
for parameter in BronzeDelayParameter.allCases {
    for value in [0.0, 0.2, 0.5, 0.9, 1.0] {
        delay.setNormalized(parameter, value)
        expect(abs(delay.normalized(parameter) - value) < 0.000001, "Delay knob round-trips")
    }
}
var tap = BronzeDelayTap()
expect(tap.tap(at: 10) == nil, "first tap only sets the origin")
expect(tap.tap(at: 10.5) == 500, "tap measures elapsed milliseconds")
expect(tap.tap(at: 20) == nil, "long pause resets the tap origin")
expect(tap.tap(at: 20.25) == 250, "tap resumes after a pause")
tap.reset()
expect(tap.tap(at: 21) == nil, "leaving Delay or switching Sync resets tap")
invalid = session
invalid.modules[0].delay.division = 7
rejects { try store.save(invalid) }
invalid = session
invalid.modules[6].delay.feedback = 1
rejects { try store.save(invalid) }
invalid = session
invalid.presets[95].modules?[0].delay.milliseconds = .nan
rejects { try store.save(invalid) }
expect(try Data(contentsOf: store.sessionURL) == before, "invalid Delay leaves the original session intact")
let relocated = BronzeSessionStore(directory: directory.appendingPathComponent("new-container"))
var pulse = BronzePulse()
try pulse.validate()
expect(pulse.measureBeats(numerator: 6, denominator: 8) == 3, "Pulse sync follows 6/8")
expect(pulse.measureBeats(numerator: 4, denominator: 4) == 4, "Pulse sync follows 4/4")
for (division, multiplier) in BronzePulse.multipliers.enumerated() {
    pulse.division = division
    expect(pulse.beatMultiplier(bpm: 132.5) == multiplier, "Pulse has all eight sync divisions")
}
pulse.sync = false
for bpm in [60.0, 132.5, 300.0] {
    for rate in [20.0, 125.0, 2000.0] {
        pulse.rateMs = rate
        expect(abs(pulse.beatMultiplier(bpm: bpm) * 60000 / bpm - rate) < 0.000001,
            "free Pulse retains milliseconds at every BPM")
    }
}
expect(pulse.measureBeats(numerator: 6, denominator: 8) == 0, "free Pulse does not reset at bar boundaries")
invalid = session
invalid.modules[6].pulse = pulse
let pulseRoundTrip = try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(invalid))
expect(pulseRoundTrip.modules[6].pulse == pulse, "Pulse works on B3 and survives session encoding")
invalid.modules[6].pulse?.steps = -1
rejects { try store.save(invalid) }
pulse.division = 8
rejects { try pulse.validate() }
var synth = BronzeSynth()
try synth.validate()
synth.catPatch[0] = 3
synth.catPatch[5] = 0
synth.catPatch[10] = -24
synth.catPatch[11] = -99
synth.catPatch[26] = 2
synth.catPatch[30] = 0.6
invalid = session
invalid.modules[7].synth = synth
let synthRoundTrip = try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(invalid))
expect(synthRoundTrip.modules[7].synth == synth, "synth oscillators and modulation survive session encoding")
invalid.modules[0].synth = synth
rejects { try store.save(invalid) }
for (i, control) in BronzeCatSynthCatalog.shared.controls.enumerated() where control.choices == nil {
    let spec = control.definition(default: synth.catPatch[i] * control.scale)
    for n in [0.0, 0.2, 0.5, 0.9, 1.0] {
        expect(abs(spec.normalized(spec.value(n)) - n) < 0.000001, "synth knob round-trips")
    }
}
synth.catPatch.removeLast()
rejects { try synth.validate() }
synth = BronzeSynth()
synth.catPatch[13] = .infinity
rejects { try synth.validate() }
synth = BronzeSynth()
synth.catPatch[10] = 25
rejects { try synth.validate() }
for kind in BronzeProcessorKind.allCases {
    let processor = BronzeProcessor(kind)
    try processor.validate(kind)
    for parameter in kind.parameters {
        for n in [0.0, 0.2, 0.5, 0.9, 1.0] {
            expect(abs(parameter.normalized(parameter.value(n)) - n) < 0.000001, "processor knob round-trips")
        }
        expect(parameter.value(-1) == parameter.minimum, "processor clamp minimum")
        expect(abs(parameter.value(2) - parameter.maximum) < 0.000001, "processor clamp maximum")
    }
}
var processors = BronzeSoundEffects()
processors.vibes.enabled = true
processors.vibes.vinylEnabled = false
processors.vibes.values = [2, 1, -36]
try processors.validate(moduleIndex: 7)
rejects { try processors.validate(moduleIndex: 6) }
invalid = session
invalid.modules[0].soundEffects = processors
let processorRoundTrip = try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(invalid))
expect(processorRoundTrip.modules[0].soundEffects == processors, "processor values survive session encoding")
invalid.modules[0].soundEffects?.vibes.values[0] = .nan
rejects { try store.save(invalid) }
invalid = session
invalid.modules[6].soundEffects = processors
rejects { try store.save(invalid) }
processors.vibes.enabled = false
processors.compressor.enabled = true
rejects { try processors.validate(moduleIndex: 6) }
processors = BronzeSoundEffects()
processors.chorus.values.removeLast()
rejects { try processors.validate(moduleIndex: 0) }
expect(try Data(contentsOf: store.sessionURL) == before, "invalid processor leaves saved session intact")
let url = try relocated.soundFontURL(for: key)
expect(url.path.hasPrefix(relocated.soundFontDirectory.path + "/"), "relative SF2 keys follow the new sandbox")
let encoded = try JSONSerialization.jsonObject(with: JSONEncoder().encode(session)) as! [String: Any]
let presets = encoded["presets"] as! [[String: Any]]
expect(presets[0]["organDrawbars"] == nil && presets[0]["organRotaryFast"] == nil,
    "organ performance state must not be saved per preset")
expect(encoded["loopPlaying"] == nil && encoded["activePad"] == nil && encoded["metronomeEnabled"] == nil,
    "restoring a session must not trigger playback")
try Data("invalid-json".utf8).write(to: store.sessionURL)
rejects { _ = try store.load() }
expect(try String(contentsOf: store.sessionURL, encoding: .utf8) == "invalid-json", "corrupt original is not overwritten")
let catalogPayload: [String: Any] = ["revision": 9, "categories": [
    ["id": "later", "name": "Later", "order": 2, "visibleModule": 8, "sounds": []],
    ["id": "piano", "name": "Pianos", "color": "#8338ec", "order": 1, "visibleModule": NSNull(), "sounds": [
        ["id": "grand", "name": "Grand", "sf2ObjectKey": "sounds/grand.sf2", "order": 2, "byteSize": 700000],
        ["id": "bright", "name": "Bright", "sf2ObjectKey": "", "sf2Url": "https://example.com/bright.sf2", "order": 1,
         "assetVersion": 3, "sha256": String(repeating: "AB", count: 32)],
        ["id": "soft", "name": "Soft", "color": "#564301", "sf2ObjectKey": "sounds/soft.sf2", "order": 1]
    ]]
]]
func parseCatalogFixture(_ object: [String: Any]) throws -> [BronzeCatalogCategory] {
    try BronzeNativeCatalog.parse(JSONSerialization.data(withJSONObject: object))
}
let instrumentFile = URL(fileURLWithPath: CommandLine.arguments[0]).deletingLastPathComponent().appendingPathComponent("InstrumentCatalog.json")
let instrumentLibrary = try BronzeNativeCatalog.parse(Data(contentsOf: instrumentFile))
// A categoria Drum saiu da biblioteca: o Bronze Drummer substitui os kits.
expect(!instrumentLibrary.contains { $0.name == "Drum" }, "the Drum category left the library")
expect(instrumentLibrary.allSatisfy { $0.sounds.allSatisfy { !$0.isDrum } }, "no library instrument is a drum kit")
let bundledData = try JSONSerialization.jsonObject(with: Data(contentsOf: instrumentFile)) as! [String: Any]
let bundledCategories = bundledData["categories"] as! [[String: Any]]
for category in bundledCategories {
    let expectedIDs = Set((category["sounds"] as! [[String: Any]]).compactMap { $0["id"] as? String })
    let actual = instrumentLibrary.first { $0.id == category["id"] as? String }
    expect(actual != nil && Set(actual!.sounds.map(\.id)) == expectedIDs, "every bundled sound is available offline")
}
let libraryFolders = BronzeLibraryFolder.folders(instrumentLibrary)
expect(libraryFolders.map(\.name) == ["Pro", "Premium", "Lite", "Especiales"], "library shows Pro, Premium, Lite and Especiales")
expect(libraryFolders.map(\.color) == [0x484848, 0x484848, 0x484848, 0xcd7f32], "folders are dark gray and Especiales is bronze")
expect(libraryFolders[1].sections.map(\.name) == ["Grand Pianos", "Upright", "Eletric", "Keyboard", "Bass", "Mallet"], "Premium follows its R2 folders")
expect(libraryFolders[3].sections.map(\.name) == [nil] && libraryFolders[3].sections[0].sounds.allSatisfy { $0.section == "Especiales" },
       "Especiales has no bands")
let normalCategories = instrumentLibrary.filter { !["Premium", "Lite"].contains($0.name) }
expect(libraryFolders[0].sections.map(\.name) == normalCategories.map(\.name), "Pro separates the normal categories")
expect(libraryFolders[0].sections.map(\.color) == normalCategories.map(\.color), "each band keeps its category color")
expect(zip(libraryFolders[1].sections, ["Grand Piano", "Upright", "Eletric", "Keyboard"]).allSatisfy { section, name in
    let color = instrumentLibrary.first { $0.name == name }!.color
    return section.color == color && section.sounds.allSatisfy { $0.color == color }
}, "Premium sounds use the color of the normal category")
expect(libraryFolders[2].sections.map(\.name) == [nil], "Lite has no bands")
expect(libraryFolders.flatMap { $0.sections.flatMap(\.sounds) }.count == instrumentLibrary.flatMap(\.sounds).count, "no sound is lost in the folders")
let favoriteSounds: [BronzeCatalogSound?] = [nil, libraryFolders[0].sections[2].sounds[0], libraryFolders[1].sections[0].sounds[0],
    libraryFolders[0].sections[0].sounds[0], libraryFolders[3].sections[0].sounds[0]]
let favoriteGroups = BronzeLibraryFolder.favorites(Array(favoriteSounds.indices), categories: instrumentLibrary) { favoriteSounds[$0] }
expect(favoriteGroups.map(\.name) == ["Grand Piano", "Eletric", "Especiales", "User"], "favorites use the category bands")
expect(favoriteGroups.map(\.items) == [[2, 3], [1], [4], [0]], "Premium and Pro favorites of one category stay together")
expect(favoriteSounds.compactMap { $0 }.map { BronzeLibraryFolder.folderName(of: $0, in: instrumentLibrary) } == ["Pro", "Premium", "Pro", "Especiales"],
       "favorites show the folder badge")
var kitEnvelope = BronzeEnvelope(attackMs: 123, releaseMs: 810)
kitEnvelope.selectSound(drum: true)
expect(kitEnvelope.releaseMs == 25_000 && kitEnvelope.attackMs == 123, "selecting a kit changes only release")
kitEnvelope.releaseMs = 456
var savedKit = try JSONDecoder().decode(BronzeEnvelope.self, from: JSONEncoder().encode(kitEnvelope))
expect(savedKit.releaseMs == 456, "reopening a saved kit preserves edited release")
savedKit.selectSound(drum: true)
expect(savedKit.releaseMs == 25_000, "the next kit starts at maximum")
savedKit.selectSound(drum: false)
expect(savedKit.releaseMs == 810 && savedKit.releaseBeforeDrumMs == nil, "leaving drums restores the module release")
let catalog = try parseCatalogFixture(catalogPayload)
expect(catalog.map(\.id) == ["piano", "later"], "category order follows backend")
expect(catalog[0].color == 0x8338ec && catalog[0].sounds.allSatisfy { $0.color == catalog[0].color }, "category color overrides missing or stale sound colors")
expect(catalog[0].sounds.map(\.id) == ["bright", "soft", "grand"], "sound order is stable for ties")
expect(catalog[0].visibleModule == nil && catalog[1].visibleModule == 8, "module visibility follows backend schema")
expect(catalog[0].sounds[0].objectKey == "https://example.com/bright.sf2", "empty object key falls back to URL")
expect(catalog[0].sounds[0].sha256 == String(repeating: "ab", count: 32), "hash normalized for verification")
expect(catalog[0].sounds[2].version == 9, "asset version falls back to catalog revision")
expect(catalog[0].sounds[0].version == 3, "explicit asset version retained")
let installedCatalogSound = catalog[0].sounds[2]
let catalogInstall = BronzeCatalogInstall(version: 9, objectKey: installedCatalogSound.objectKey)
expect(catalogInstall.matches(installedCatalogSound), "matching installed asset does not need download")
expect(!BronzeCatalogInstall(version: 8, objectKey: installedCatalogSound.objectKey).matches(installedCatalogSound), "updated version needs download")
expect(!BronzeCatalogInstall(version: 9, objectKey: "other.sf2").matches(installedCatalogSound), "replaced object needs download")
var movedSound = installedCatalogSound
movedSound.legacyObjectKey = "library/17-Others/Synth Hit.sf2"
let previousInstall = BronzeCatalogInstall(version: movedSound.version, objectKey: "library/17-Others/Synth Hit.sf2")
expect(previousInstall.matches(movedSound), "a previously downloaded timbre survives its move to Synth")
expect(!BronzeCatalogInstall(version: movedSound.version - 1, objectKey: previousInstall.objectKey).matches(movedSound),
       "a moved timbre still checks the installed asset version")
let oneSound: [String: Any] = ["id": "one", "name": "One", "sf2ObjectKey": "one.sf2"]
func catalogWithSounds(_ sounds: [[String: Any]]) -> [String: Any] {
    ["categories": [["id": "piano", "name": "Piano", "sounds": sounds]]]
}
rejects { _ = try parseCatalogFixture(catalogWithSounds([oneSound, oneSound])) }
rejects { _ = try parseCatalogFixture(["categories": [
    ["id": "repeat", "name": "One", "sounds": []], ["id": "repeat", "name": "Two", "sounds": []]]]) }
let invalidCatalogFields: [[String: Any]] = [["assetVersion": true], ["assetVersion": 2.5], ["byteSize": -1], ["sha256": "invalid"], ["name": ""], ["order": 0]]
for change in invalidCatalogFields {
    var badSound = oneSound
    for (key, value) in change { badSound[key] = value }
    rejects { _ = try parseCatalogFixture(catalogWithSounds([badSound])) }
}
rejects { _ = try parseCatalogFixture(["categories": [["id": "one", "name": "One", "visibleModule": 9, "sounds": []]]]) }
expect(try parseCatalogFixture(["categories": [["id": "empty", "name": "Empty"]]])[0].sounds.isEmpty, "empty category without sounds is accepted")

var workspace = BronzeUserWorkspace()
workspace.catalogDownloads = [installedCatalogSound.id: key]
workspace.catalogInstalls = [installedCatalogSound.id: catalogInstall]
workspace.synthPresets[3] = BronzeSynthPreset(name: "Lead", sound: BronzeSynth(), envelope: BronzeEnvelope(), color: 4)
workspace.activeSynthPreset = 3
let mediaDirectory = directory.appendingPathComponent("MediaFixture", isDirectory: true)
try FileManager.default.createDirectory(at: mediaDirectory, withIntermediateDirectories: true)
let originalAudio = mediaDirectory.appendingPathComponent("Beat.wav")
try Data(repeating: 37, count: 700_000).write(to: originalAudio)
let mediaStore = BronzeUserMediaStore(session: store)
let mediaKey = try mediaStore.importFile(originalAudio)
expect(try Data(contentsOf: mediaStore.url(mediaKey)) == Data(contentsOf: originalAudio), "audio copied without editing original")
let track = BronzeUserTrack(name: "Beat", key: mediaKey)
let list = BronzeUserPlaylist(name: "My loops", isLoop: true, tracks: [track])
workspace.playlists = [list]; workspace.selectedPlaylist = list.id; workspace.selectedTrack = track.id
workspace.fxBanks[1].pads[0] = BronzeUserFX(name: "FX test", key: mediaKey, gainDb: -18, color: 5)
try workspace.validate()
var invalidWorkspace = workspace
invalidWorkspace.catalogDownloads = [:]
rejects { try invalidWorkspace.validate() }
invalidWorkspace = workspace
invalidWorkspace.fxBanks[0].name = "Renamed Church"
rejects { try invalidWorkspace.validate() }
invalidWorkspace = workspace; invalidWorkspace.playlists[0].repeatEnabled = true
rejects { try invalidWorkspace.validate() }
invalidWorkspace = workspace; invalidWorkspace.playlists[0].tracks.append(track)
rejects { try invalidWorkspace.validate() }
invalidWorkspace = workspace; invalidWorkspace.selectedTrack = UUID()
rejects { try invalidWorkspace.validate() }
for badKey in ["../escape.wav", UUID().uuidString + "/../../escape.wav", UUID().uuidString + "/evil.exe", "/abs.wav"] {
    rejects { _ = try mediaStore.url(badKey) }
}
var workspaceSession = session
workspaceSession.workspace = workspace
try store.save(workspaceSession)
workspace.playlists[0].isLoop = false
// Toda sessão aberta ganha a playlist fixa Loops (repeat sempre ligado).
workspace.ensureMyRecord()
workspace.ensureLoops()
expect(workspace.playlist(BronzeUserWorkspace.loopsPlaylistID)?.repeatEnabled == true, "fixed Loops playlist keeps repeat on")
workspaceSession.workspace = workspace
expect(try store.load() == workspaceSession, "loading legacy loop playlists preserves tracks, selection and effects")
print("NATIVE_SESSION_OK: presets, playlists, FX, relative assets and invalid session rejection")

// CryptoKit is provided by the Apple SDK. The Android/Linux job still executes
// all Foundation checks above; macOS CI must compile and run the backup below.
#if os(macOS)
var backedUp = session
backedUp.workspace = workspace
let font = try store.soundFontURL(for: key)
try FileManager.default.createDirectory(at: font.deletingLastPathComponent(), withIntermediateDirectories: true)
try Data("RIFFsf2fixture".utf8).write(to: font)
try store.save(backedUp)
let backup = directory.appendingPathComponent("UserBK_Test.bkbackup")
expect(BronzeNativeBackup.fileName(user: "João / Test:*") == "UserBK_João  Test.bkbackup", "backup sanitizes user name")
try BronzeNativeBackup.export(session: backedUp, store: store, destination: backup)
let staged = try BronzeNativeBackup.stage(backup)
defer { try? FileManager.default.removeItem(at: staged.directory) }
expect(try staged.load() == backedUp, "complete native session round-trips through backup")
expect(try Data(contentsOf: staged.soundFontURL(for: key)) == Data(contentsOf: font), "backup contains actual SF2 bytes")
expect(try Data(contentsOf: BronzeUserMediaStore(session: staged).url(mediaKey)) == Data(contentsOf: originalAudio), "backup contains actual media bytes")
let destination = BronzeSessionStore(directory: directory.appendingPathComponent("Restored"))
try BronzeNativeBackup.installAssets(from: staged, into: destination)
try BronzeNativeBackup.installAssets(from: staged, into: destination)
expect(try Data(contentsOf: destination.soundFontURL(for: key)) == Data(contentsOf: font), "matching immutable assets can be restored twice")
try Data("existing different SF2".utf8).write(to: destination.soundFontURL(for: key))
rejects { try BronzeNativeBackup.installAssets(from: staged, into: destination) }
expect(try String(contentsOf: destination.soundFontURL(for: key), encoding: .utf8) == "existing different SF2", "restore never overwrites conflicting user files")
let archiveBytes = try Data(contentsOf: backup)
let broken = directory.appendingPathComponent("broken.bkbackup")
var corruptArchive = archiveBytes
corruptArchive[corruptArchive.count - 1] ^= 1
try corruptArchive.write(to: broken)
rejects { _ = try BronzeNativeBackup.stage(broken) }
try archiveBytes.prefix(20).write(to: broken)
rejects { _ = try BronzeNativeBackup.stage(broken) }
var trailing = archiveBytes; trailing.append(0)
try trailing.write(to: broken)
rejects { _ = try BronzeNativeBackup.stage(broken) }
expect(try store.load() == backedUp, "corrupt and truncated backups leave live session intact")
print("NATIVE_BACKUP_OK: streaming backup, asset restoration and corruption rejection")
#endif

// New native mixer settings survive backup/session encoding; older sessions omit them.
var mixerWorkspace = BronzeUserWorkspace()
var mixer = BronzeMixerSettings()
mixer.levels = [0, 0.25, 0.5, 0.75, 1]
mixer.enabled = [false, true, false, true, true]
mixer.octave = -2; mixer.transpose = 7; mixer.mono = true
mixerWorkspace.mixer = mixer
try mixerWorkspace.validate()
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(mixerWorkspace)) == mixerWorkspace,
       "mixer gains, mute, octave, transpose and mono round-trip")
var badMixer = mixer
badMixer.levels[0] = .nan
rejects { try badMixer.validate() }
badMixer = mixer; badMixer.transpose = 13
rejects { try badMixer.validate() }
badMixer = mixer; badMixer.enabled.removeLast()
rejects { try badMixer.validate() }
let oldWorkspaceData = try JSONEncoder().encode(BronzeUserWorkspace())
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: oldWorkspaceData).mixer == nil,
       "legacy workspace retains default mixer")

var rotarySession = session
rotarySession.organRotary = BronzeOrganRotary(speed: 0, slowHz: 0.8, fastHz: 6.4, rampSeconds: 2.5, depth: 0.7)
try rotarySession.validate()
expect(try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(rotarySession)) == rotarySession,
       "Organ Brake, speeds, acceleration and depth survive session encoding")
var invalidRotary = BronzeOrganRotary(); invalidRotary.depth = .nan
rejects { try invalidRotary.validate() }
invalidRotary = BronzeOrganRotary(); invalidRotary.speed = 3
rejects { try invalidRotary.validate() }
var legacyRotarySession = session
legacyRotarySession.organRotary = nil
expect(try JSONDecoder().decode(BronzeNativeSession.self, from: JSONEncoder().encode(legacyRotarySession)).organRotary == nil,
       "older sessions keep their original Rotary defaults")

let flatBand = BronzeEQBand()
expect(abs(flatBand.responseDb(at: 1000)) < 0.0001, "flat EQ graph remains at zero dB")
let peakBand = BronzeEQBand(frequency: 1000, gain: 9)
expect(abs(peakBand.responseDb(at: 1000) - 9) < 0.0001, "EQ graph matches peaking gain at its center")
let cutBand = BronzeEQBand(type: 0, frequency: 1000, cutStages: 8)
expect(cutBand.responseDb(at: 500) == -240 && cutBand.responseDb(at: 2000) == 0, "brickwall graph follows cutoff direction")

// The optional sidebar data must preserve older sessions and block ordering.
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: oldWorkspaceData).playlistSidebar == nil, "legacy sidebar remains optional")
var sidebarWorkspace = BronzeUserWorkspace()
let sidebarBlock = BronzePlaylistBlock(scope: "all", name: "Bloco 1")
sidebarWorkspace.playlistSidebar = BronzePlaylistSidebarSettings(scope: "all", repeatEnabled: true, autoAdvance: true, blocks: [sidebarBlock], order: ["all": [sidebarBlock.id.uuidString]])
try sidebarWorkspace.validate()
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(sidebarWorkspace)) == sidebarWorkspace, "sidebar blocks, order and playback options round trip")
sidebarWorkspace.playlistSidebar?.blocks.append(sidebarBlock)
rejects { try sidebarWorkspace.validate() }
print("NATIVE_PLAYLIST_SIDEBAR_OK")

var currentWorkspace = BronzeUserWorkspace()
expect(currentWorkspace.fxBanks[0].pads.map(\.name) == BronzeUserWorkspace.churchNames, "Church factory names")
currentWorkspace.fxBanks[0].pads[1].name = "FX 2"
currentWorkspace.fxBanks[0].pads[2].name = "Personalizado"
currentWorkspace.restoreChurchNames()
expect(currentWorkspace.fxBanks[0].pads[1].name == "Bump", "migrate legacy FX names")
expect(currentWorkspace.fxBanks[0].pads[2].name == "Personalizado", "keep user FX names")
expect(currentWorkspace.fxBanks[0].pads[0].mode(bank: 0) == 0, "Church infinite gate")
expect(currentWorkspace.fxBanks[1].pads[0].mode(bank: 1) == 1, "custom banks toggle")
currentWorkspace.fxBanks[1].pads[0].triggerMode = "gate"
currentWorkspace.fxBanks[1].pads[0].gateRelease = "continue-press"
expect(currentWorkspace.fxBanks[1].pads[0].mode(bank: 1) == 2, "custom gate release")
try currentWorkspace.validate()
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(currentWorkspace)) == currentWorkspace, "FX mode persistence")
var moduleWithUser = BronzeModuleSnapshot()
moduleWithUser.envelope.attackMs = 456
moduleWithUser.performance = BronzeModulePerformance(input: 2)
let userParameters = BronzeModuleSettings(moduleWithUser)
var defaultParameters = BronzeModuleSettings(BronzeModuleSnapshot())
defaultParameters.performance = BronzeModulePerformance(input: 0)
let resetModule = defaultParameters.applying(to: moduleWithUser)
expect(resetModule.envelope.attackMs == 0 && resetModule.performance?.input == 2, "Default preserves MIDI routing")
expect(userParameters.applying(to: resetModule).envelope.attackMs == 456, "User restores configured envelope")
try userParameters.validate(index: 0)
print("NATIVE_FX_AND_SETTINGS_OK")

let defaultsCatalog = Data(#"{"categories":[{"id":"pianos","name":"Pianos","defaultSettings":{"modules1To6":{"attackMs":12,"reverb":{"mix":35}}},"sounds":[{"id":"grand","name":"Grand","sf2ObjectKey":"test/grand.sf2","moduleSettings":{"modules1To6":{"releaseMs":900,"reverb":{"enabled":false}}}}]}],"defaultSettings":{"modules1To6":{"attackMs":5,"reverb":{"enabled":true,"mix":50}}}}"#.utf8)
let defaultSound = try BronzeNativeCatalog.parse(defaultsCatalog)[0].sounds[0]
let catalogParameters = defaultSound.nativeDefaults(moduleIndex: 0)
expect(catalogParameters.envelope.attackMs == 12 && catalogParameters.envelope.releaseMs == 900, "catalog/category/sound defaults merge")
expect(!catalogParameters.reverb.enabled && catalogParameters.reverb.mix == 0.35, "nested defaults merge without discarding siblings")
try catalogParameters.validate(index: 0)

func librarySounds(_ name: String) -> [BronzeCatalogSound] {
    instrumentLibrary.first { $0.name == name }!.sounds
}
func expectLibraryDefaults(_ category: String, _ expected: BronzeModuleSettings) throws {
    let sounds = librarySounds(category)
    expect(!sounds.isEmpty && sounds.allSatisfy { $0.moduleDefaults(moduleIndex: 0) == expected },
           "\(category) gives each instrument the requested factory settings")
    try expected.validate(index: 0)
}
let grandPianoDefaults = librarySounds("Grand Piano").first!.moduleDefaults(moduleIndex: 0)!
expect(grandPianoDefaults.envelope.releaseMs == 300 && grandPianoDefaults.tone?[.gain] == 0
       && grandPianoDefaults.tone?.velocityEnabled == true, "Grand Piano retains its captured settings")
// Grand Piano, Upright, Eletric e Keyboard: Amp em 65%; as outras ficam no padrão (50%).
expect(grandPianoDefaults.performance?.velocityDepth == 65 && grandPianoDefaults.performance?.noSens == false,
       "Grand Piano comes with Amp at 65%")
for category in ["Grand Piano", "Upright"] {
    try expectLibraryDefaults(category, grandPianoDefaults)
}
// Timbres User herdam a configuração da categoria Grand Piano.
let grandCategoryDefaults = instrumentLibrary.first { $0.name == "Grand Piano" }!.moduleDefaults(moduleIndex: 0)
expect(grandCategoryDefaults == grandPianoDefaults, "Grand Piano category defaults match its sounds")
let userSelected = BronzeModuleSnapshot().selectingLibrarySound(key: "user-sf2", sound: nil,
    previousSound: librarySounds("Synth").first, moduleIndex: 0, userDefaults: grandCategoryDefaults)
expect(userSelected.tone?[.gain] == 0 && userSelected.performance?.velocityDepth == 65,
       "a User timbre opens with the Grand Piano settings")
var limitedTone = BronzeTone(); limitedTone.gainLimiterEnabled = true
let limitedRoundTrip = try JSONDecoder().decode(BronzeTone.self, from: JSONEncoder().encode(limitedTone))
expect(limitedRoundTrip.gainLimiterEnabled == true && (try? JSONDecoder().decode(BronzeTone.self,
       from: JSONEncoder().encode(BronzeTone())))?.gainLimiterEnabled == nil, "Gain limiter persists and old sessions stay off")
var plainAmpDefaults = grandPianoDefaults
plainAmpDefaults.performance?.setVelocityDepth(BronzeModulePerformance.ampDefaultDepth)
for category in ["GM", "Lite"] {
    try expectLibraryDefaults(category, plainAmpDefaults)
}
var electricDefaults = grandPianoDefaults
electricDefaults.envelope.releaseMs = 190
electricDefaults.tone?.velocityMode = 1
electricDefaults.tone?.velocityCutoffHz = 1_100
electricDefaults.tone?.velocity = [0, 32, 64, 96, 127]
try expectLibraryDefaults("Eletric", electricDefaults)
var keyboardDefaults = grandPianoDefaults
keyboardDefaults.envelope.releaseMs = 140
try expectLibraryDefaults("Keyboard", keyboardDefaults)
var stringsDefaults = keyboardDefaults
stringsDefaults.tone?.velocityEnabled = false
stringsDefaults.performance?.setVelocityDepth(BronzeModulePerformance.ampDefaultDepth)
for category in ["Strings", "Guitar", "Bass"] {
    try expectLibraryDefaults(category, stringsDefaults)
}
// Synth: Release 1,9 s.
var synthDefaults = stringsDefaults
synthDefaults.envelope.releaseMs = 1900
try expectLibraryDefaults("Synth", synthDefaults)
// Synth Pad: Release 3 s, Cutoff 475 Hz, Gain 0 dB e No Sens ligado.
var synthPadDefaults = stringsDefaults
synthPadDefaults.envelope.releaseMs = 3000
synthPadDefaults.tone?[.cutoff] = 475
synthPadDefaults.tone?[.gain] = 0
synthPadDefaults.performance?.noSens = true
try expectLibraryDefaults("Synth Pad", synthPadDefaults)
let organDefaults = librarySounds("Organ").first!.moduleDefaults(moduleIndex: 0)!
expect(organDefaults.envelope.releaseMs == 140 && organDefaults.performance?.noSens == true,
       "organ SoundFonts use 140 ms and No Sens")
try expectLibraryDefaults("Organ", organDefaults)

var leadDefaults = stringsDefaults
leadDefaults.envelope.releaseMs = 50
leadDefaults.performance?.modulationMode = 1
leadDefaults.performance?.modulationRate = 7.05
leadDefaults.performance?.noSens = true
leadDefaults.performance?.glideMs = 8
try expectLibraryDefaults("Lead", leadDefaults)
var accordeonDefaults = leadDefaults
accordeonDefaults.performance?.modulationMode = 2
accordeonDefaults.performance?.noSens = false
accordeonDefaults.performance?.glideMs = 0
try expectLibraryDefaults("Acordeon", accordeonDefaults)
var brassDefaults = accordeonDefaults
brassDefaults.envelope.releaseMs = 100
brassDefaults.performance?.modulationMode = 0
brassDefaults.performance?.noSens = true
brassDefaults.reverb.enabled = true
brassDefaults.reverb.impulse = 1
brassDefaults.reverb.setMix(0.09)
// O Shimmer não está no catálogo e herda o Mix da categoria.
brassDefaults.reverb.mixes[BronzeReverb.shimmer] = 0.09
try expectLibraryDefaults("Brass", brassDefaults)
var malletsDefaults = brassDefaults
malletsDefaults.performance?.noSens = false
try expectLibraryDefaults("Mallets", malletsDefaults)
try expectLibraryDefaults("Arpeggiator", malletsDefaults)
var brassHall = brassDefaults.reverb
brassHall.select(2)
expect(brassHall.mix == 0.09, "changing Brass to another room retains 9% Mix")

// (Sem categoria Drum na biblioteca: os kits saíram, o Bronze Drummer substitui.)

var emptyLibraryModule = BronzeModuleSnapshot.defaults[0]
emptyLibraryModule.fader = BronzeModuleGain.value(decibels: -9)
emptyLibraryModule.performance?.input = 1
emptyLibraryModule.performance?.outputStart = 4
emptyLibraryModule.performance?.outputUsesDefault = false
emptyLibraryModule.performance?.sustain = false
let leadSound = librarySounds("Lead").first!
let selectedLead = emptyLibraryModule.selectingLibrarySound(key: "lead.sf2", sound: leadSound, previousSound: nil, moduleIndex: 0)
expect(selectedLead.envelope == leadDefaults.envelope && selectedLead.tone == leadDefaults.tone
       && selectedLead.performance?.modulationRate == 7.05 && selectedLead.performance?.glideMs == 8,
       "the first library assignment uses Lead settings")
expect(selectedLead.fader == emptyLibraryModule.fader && selectedLead.performance?.input == 1
       && selectedLead.performance?.outputStart == 4 && selectedLead.performance?.outputUsesDefault == false
       && selectedLead.performance?.sustain == false, "the factory tone preserves the strip setup")
var editedLibraryModule = selectedLead
editedLibraryModule.envelope.releaseMs = 780
editedLibraryModule.performance?.glideMs = 24
let sameCategory = editedLibraryModule.selectingLibrarySound(
    key: "another-lead.sf2", sound: librarySounds("Lead")[1], previousSound: leadSound, moduleIndex: 0)
expect(sameCategory.envelope.releaseMs == 780 && sameCategory.performance?.glideMs == 24,
       "loading another SoundFont in the same category preserves the player's editing")
let accordeonSound = librarySounds("Acordeon")[0]
let differentCategory = editedLibraryModule.selectingLibrarySound(
    key: "accordeon.sf2", sound: accordeonSound, previousSound: leadSound, moduleIndex: 0)
expect(differentCategory.envelope.releaseMs == 50 && differentCategory.performance?.glideMs == 0
       && differentCategory.performance?.modulationMode == 2 && differentCategory.performance?.noSens == false
       && differentCategory.fader == editedLibraryModule.fader && differentCategory.performance?.input == 1,
       "changing categories loads factory parameters and keeps the module routing and fader")
let returnedCategory = differentCategory.selectingLibrarySound(
    key: "lead.sf2", sound: leadSound, previousSound: accordeonSound, moduleIndex: 0)
expect(returnedCategory.envelope.releaseMs == 50 && returnedCategory.performance?.glideMs == 8,
       "a category visited earlier gets factory settings again when entered from a different category")
// Felt Grand Bz e os timbres da Especiales têm ajustes próprios. O Felt Grand Bz (e o Felt Upright
// Premium) vêm com o cutoff do velocity ligado; os outros Especiales vêm com ele desligado.
let premiumSounds = librarySounds("Premium")
expect(!premiumSounds.contains { $0.name == "Felt" && $0.section == "Especiales" },
       "the old Felt timbre left the Especiales catalog (it is now the fixed Felt layer)")
let plainPremium = premiumSounds.first { !$0.hasOwnDefaults }!
let feltGrand = premiumSounds.first { $0.name == "Felt Grand Bz" && $0.hasOwnDefaults }!
let onPlainPremium = BronzeModuleSnapshot().selectingLibrarySound(key: "plain.sf2", sound: plainPremium, previousSound: nil, moduleIndex: 0)
expect(onPlainPremium.tone?.velocityEnabled == true, "Premium starts with the velocity cutoff on")
let onFelt = onPlainPremium.selectingLibrarySound(key: "felt.sf2", sound: feltGrand, previousSound: plainPremium, moduleIndex: 0)
expect(onFelt.tone?.velocityEnabled == true, "Felt Grand Bz comes with the velocity cutoff on")
let backToPlain = onFelt.selectingLibrarySound(key: "plain.sf2", sound: plainPremium, previousSound: feltGrand, moduleIndex: 0)
expect(backToPlain.tone?.velocityEnabled == true, "leaving Felt Grand Bz restores the Premium defaults")
// O volume de Pedal Noise, Release Noise e Felt não muda ao trocar de timbre; o ON/OFF dos quatro segue o
// resto do Settings e volta ao padrão do timbre novo (ligado).
var noisy = BronzeModulePerformance.initial(0)
noisy.pedalNoise = false; noisy.pedalNoiseDb = -3; noisy.releaseNoise = false; noisy.releaseNoiseDb = -9; noisy.felt = false; noisy.feltDb = -1; noisy.rePedaling = true
let noisyOnPlain = BronzeModuleSnapshot(performance: noisy).selectingLibrarySound(key: "plain.sf2", sound: plainPremium, previousSound: nil, moduleIndex: 0)
let noisyOnFelt = noisyOnPlain.selectingLibrarySound(key: "felt.sf2", sound: feltGrand, previousSound: plainPremium, moduleIndex: 0)
for kept in [noisyOnPlain.performance, noisyOnFelt.performance] {
    expect(kept?.pedalNoiseOn == true && kept?.pedalNoiseDb == -3 && kept?.releaseNoiseOn == true && kept?.releaseNoiseDb == -9
           && kept?.feltOn == true && kept?.feltDb == -1 && kept?.rePedalingOn == false,
           "changing the timbre keeps the noise volumes and turns the four switches back to the default (on)")
}
expect(premiumSounds.filter { $0.section == "Especiales" && $0.name != "Felt Grand Bz" }.allSatisfy { $0.nativeDefaults(moduleIndex: 0).tone?.velocityEnabled == false },
       "the other Especiales sounds come with the velocity cutoff off")
expect(premiumSounds.filter { $0.name.hasPrefix("Felt") }.allSatisfy { $0.nativeDefaults(moduleIndex: 0).tone?.velocityEnabled == true },
       "every Felt timbre comes with the velocity cutoff on")
// Mesma tecla de novo: só o módulo Organ = 1; todos os timbres (inclusive Organ da biblioteca) = 2.
expect(BronzeSameKey.organModule == 1 && BronzeSameKey.monoOnItself == 2, "the same-key modes: Organ module 1, every sound 2")
let overlapModule = BronzeModulePerformance.initial(0)
expect(overlapModule.engineVelocityValues(pedalNoise: false, sameKeyMode: 2)[29] == 2
       && overlapModule.engineVelocityValues(pedalNoise: false, sameKeyMode: 1)[29] == 1
       && overlapModule.engineVelocityValues(pedalNoise: false)[29] == 0, "the engine gets the same-key mode as the 30th value")
// Limite Velocity com piso: o 32º valor do motor; o piso nunca passa do topo e 0 não fica salvo.
var rangeModule = BronzeModulePerformance.initial(0)
expect(rangeModule.velocityFloor == 0 && rangeModule.engineVelocityValues(pedalNoise: false)[31] == 0, "the Limite Velocity floor starts at 0")
rangeModule.setVelocityRange(low: 30, high: 100)
expect(rangeModule.velocityIgnoreBelow == 30 && rangeModule.velocityIgnoreAbove == 100
       && rangeModule.engineVelocityValues(pedalNoise: false)[31] == 30, "the engine gets the floor as the 32nd value")
rangeModule.setVelocityRange(low: 120, high: 90)
expect(rangeModule.velocityFloor == 90 && rangeModule.velocityIgnoreAbove == 90, "the floor never goes above the top")
rangeModule.setVelocityRange(low: 0, high: 127)
expect(rangeModule.velocityIgnoreBelow == nil, "no floor is not saved")
// Re-pedaling: ligado por padrão (31º valor), desligado só quando o usuário desliga, e trocar de timbre não mexe.
var rePedalModule = BronzeModulePerformance.initial(0)
expect(!rePedalModule.rePedalingOn && rePedalModule.engineVelocityValues(pedalNoise: false)[30] == 0, "re-pedaling comes off by default")
rePedalModule.rePedaling = true
expect(rePedalModule.rePedalingOn && rePedalModule.engineVelocityValues(pedalNoise: false)[30] == 1, "re-pedaling on is the 31st value")
var tunedModule = BronzeModulePerformance.initial(0)
tunedModule.setTuning(-2.6)
expect(tunedModule.tuningValue == -3 && BronzeModulePerformance.tuningText(tunedModule.tuningValue) == "-3 st", "Tuner only stops on whole semitones")
tunedModule.tuning = 1.37
expect(tunedModule.tuningValue == 1, "a saved fractional Tuner opens on the nearest semitone")
print("NATIVE_CATALOG_DEFAULTS_OK")

// Velocity editor memories remain optional for older sessions and validate independently.
var curveSettings = BronzeModulePerformance()
curveSettings.velocityMode = 4
curveSettings.velocityUserCurve = [0, 20, 70, 100, 127]
curveSettings.velocityFixedValue = 93
try curveSettings.validate()
expect(try JSONDecoder().decode(BronzeModulePerformance.self, from: JSONEncoder().encode(curveSettings)) == curveSettings, "velocity editor memories round trip")
curveSettings.velocityUserCurve = [0, 1]
rejects { try curveSettings.validate() }
curveSettings.velocityUserCurve = nil
// Modo 5 = Velocity Global; depois dele não há modo.
curveSettings.velocityMode = 5
try curveSettings.validate()
curveSettings.velocityMode = 6
rejects { try curveSettings.validate() }
// Velocity Global: o motor usa a curva Global (não a cópia guardada no módulo) em quem está em Global.
var globalModule = BronzeModulePerformance.initial(0)
globalModule.velocityMode = BronzeModulePerformance.globalVelocityMode
globalModule.velocityCurve = [0, 1, 2, 3, 4]
BronzeGlobalVelocity.shared.value = BronzeGlobalVelocityCurve(curve: [0, 10, 40, 90, 127], inputs: [0, 20, 64, 100, 127])
let globalValues = globalModule.engineVelocityValues(pedalNoise: false)
expect(Array(globalValues[0..<5]) == [0, 10, 40, 90, 127] && Array(globalValues[7..<12]) == [0, 20, 64, 100, 127], "global velocity feeds the engine")
expect(globalModule.resolvingGlobalVelocity(BronzeGlobalVelocity.shared.value).velocityCurve == [0, 10, 40, 90, 127], "global modules show the global curve")
var userModule = BronzeModulePerformance.initial(0)
userModule.velocityMode = 4
userModule.velocityCurve = [0, 5, 50, 100, 127]
expect(Array(userModule.engineVelocityValues(pedalNoise: false)[0..<5]) == [0, 5, 50, 100, 127], "other modes keep their own curve")
rejects { try BronzeGlobalVelocityCurve(curve: [0, 1], inputs: nil).validate() }
var globalWorkspace = BronzeUserWorkspace()
globalWorkspace.globalVelocity = BronzeGlobalVelocityCurve(curve: [0, 10, 40, 90, 127], inputs: nil)
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(globalWorkspace)).globalVelocity == globalWorkspace.globalVelocity, "global velocity is saved with the workspace")
BronzeGlobalVelocity.shared.value = BronzeGlobalVelocityCurve()
for channels in [1, 2, 3, 8, 32] {
    let routes = BronzeAudioRouteOption.available(channels: channels)
    expect(routes.filter { $0.count == 1 }.count == channels, "every connected mono channel is selectable")
    expect(routes.filter { $0.count == 2 }.count == channels / 2, "only connected stereo pairs are selectable")
    expect(routes.allSatisfy { $0.start >= 0 && $0.start + $0.count <= channels }, "no route exceeds connected channels")
}
let catLibrary = BronzeCatSynthCatalog.shared
expect(catLibrary.presets.count == 8 && catLibrary.controls.count == 34, "bundled CatSynth factory bank and parameter definitions are available")
for (index, preset) in catLibrary.presets.enumerated() {
    let factory = BronzeSynthPreset.factory(index)!
    try factory.sound!.validate(); try factory.envelope.validate()
    expect(factory.name == preset.name && factory.sound?.catPatch == preset.values, "factory values and names match the catalog")
}
expect(BronzeSynthPreset.factory(8) == nil, "factory bank has eight patches")
let firstSynth = BronzeSynth()
expect(firstSynth == BronzeSynthPreset.factory(0)?.sound && firstSynth.holdMs == 15000 && firstSynth.catPatch[33] == 1, "first launch uses the saved mono preset, including Hold")
let stockSlots = BronzeUserWorkspace().synthPresets
expect(stockSlots[0].color == 3 && stockSlots[0].displayName(at: 0) == "Sine moog", "factory button recalls the chosen identity")
let namedPatch = BronzeSynthPreset(name: "Minha corda", sound: firstSynth, color: 5)
expect(namedPatch.displayName(at: 2) == "Minha corda", "saved names and sounds take precedence over the factory bank")
do {
    let store = BronzeSessionStore(directory: directory.appendingPathComponent("single-synth-preset"))
    var session = BronzeNativeSession()
    var workspace = BronzeUserWorkspace()
    var sound = stockSlots[1].sound!
    sound.catPatch[13] = 2840
    sound.catPatch[21] = 0.71
    sound.holdMs = 1234
    workspace.activeSynthPreset = 1
    workspace.storeActiveSynth(sound)
    workspace.renameSynthPreset(at: 1, name: "Meu baixo", color: 7)
    workspace.renameSynthPreset(at: 2, name: "Minha corda", color: 2)
    expect(workspace.synthPresets[2].sound == stockSlots[2].sound && workspace.activeSynthPreset == 1,
           "renaming an inactive slot preserves its sound and the current selection")
    expect(workspace.synthPresets[2].name == "Minha corda" && workspace.synthPresets[2].color == 2,
           "the preset editor changes only the name and the color")
    session.workspace = workspace
    try store.save(session)
    workspace = try store.load()!.workspace!
    expect(workspace.synthPresets[1] == BronzeSynthPreset(name: "Meu baixo", sound: sound, envelope: sound.envelope, color: 7),
           "every synth edit is kept in the selected slot, with Hold, name and color, without a Save button")
    var untouched = workspace.synthPresets
    untouched[1] = stockSlots[1]
    workspace.activeSynthPreset = 2
    expect(workspace.restoreFactorySynthPreset(at: 1) == stockSlots[1].sound && workspace.activeSynthPreset == 2,
           "a reset confirmation stays attached to its original slot after a selection change")
    expect(workspace.synthPresets == untouched, "reset restores sound, envelope, name and color only on the confirmed slot")
    workspace.activeSynthPreset = 4
    workspace.storeActiveSynth(sound)
    expect(workspace.synthPresets[4].sound == sound && workspace.synthPresets[1] == untouched[1],
           "an edit goes only into the slot selected at that moment")
    expect(workspace.restoreFactorySynthPreset(at: 4) == stockSlots[4].sound, "reset on the active slot returns its own factory patch")
    expect(workspace.restoreFactorySynthPreset(at: 8) == nil && workspace.synthPresets == untouched, "slots without a factory sound are untouched")
    session.workspace = workspace
    try store.save(session)
    expect(try store.load()!.workspace!.synthPresets == untouched, "single-slot reset survives reopening the session")
}
let migrationStore = BronzeSessionStore(directory: directory.appendingPathComponent("older-synth"))
var olderSession = BronzeNativeSession()
olderSession.synthBankRevision = nil
var olderWorkspace = BronzeUserWorkspace()
olderWorkspace.synthPresets[2] = namedPatch
olderWorkspace.activeSynthPreset = 2
olderSession.workspace = olderWorkspace
olderSession.modules[7].synth = stockSlots[6].sound
olderSession.modules[7].envelope = stockSlots[6].envelope
olderSession.modules[7].fader = 0.5
olderSession.modules[7].enabled = true
olderSession.presets[42] = BronzePresetSlot(name: "Palco", modules: olderSession.modules)
try migrationStore.save(olderSession)
var updatedSession = try migrationStore.load()!
expect(updatedSession.workspace?.synthPresets == stockSlots && updatedSession.workspace?.activeSynthPreset == 0, "the upgrade installs all new patches and selects the first one")
expect(updatedSession.modules[7].synth == firstSynth && updatedSession.modules[7].envelope == firstSynth.envelope, "previously active patch is replaced")
expect(updatedSession.presets[42].modules == updatedSession.modules && updatedSession.presets[42].name == "Palco", "saved performances cannot recall obsolete patches")
expect(updatedSession.modules[7].enabled && updatedSession.modules[7].fader == 0.5 && updatedSession.modules[0...6] == olderSession.modules[0...6], "upgrade only updates synth patches and their envelopes")
expect(try migrationStore.load() == updatedSession, "the upgraded bank is atomically persisted on first load")
updatedSession.workspace?.synthPresets[2] = namedPatch
updatedSession.workspace?.activeSynthPreset = 2
updatedSession.modules[7].synth = stockSlots[6].sound
try migrationStore.save(updatedSession)
expect(try migrationStore.load() == updatedSession, "edits made after the update survive restart")

for index in [0, 1, 2, 3, 6] {
    let module = BronzeModuleSettings.factory(index)
    try module.validate(index: index)
    expect(module.envelope.releaseMs == (index == 6 ? 35 : 270), "instrument and B3 use the configured factory envelope")
    expect(module.tone?.velocityEnabled == false, "filter velocity is disabled on reset")
}
print("NATIVE_CONTROL_LAYOUT_DATA_OK")

// All is a library, not another copy of each playlist's audio files.
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: oldWorkspaceData).libraryTracks == nil, "legacy music library remains optional")
let libraryTrack = BronzeUserTrack(name: "Música original", key: "\(UUID().uuidString)/song.wav")
var libraryWorkspace = BronzeUserWorkspace()
libraryWorkspace.playlists = [BronzeUserPlaylist(name: "Antiga", tracks: [libraryTrack])]
expect(libraryWorkspace.allLibraryTracks == [libraryTrack], "old playlist songs appear in All")
libraryWorkspace.libraryTracks = libraryWorkspace.allLibraryTracks
libraryWorkspace.playlists.append(BronzeUserPlaylist(name: "Novo set", tracks: [BronzeUserTrack(name: libraryTrack.name, key: libraryTrack.key)]))
expect(libraryWorkspace.allLibraryTracks.count == 1, "shared files appear only once in All")
libraryWorkspace.selectedPlaylist = BronzeUserWorkspace.libraryPlaylistID
libraryWorkspace.selectedTrack = libraryTrack.id
try libraryWorkspace.validate()
libraryWorkspace.playlists.removeAll()
expect(libraryWorkspace.playlist(BronzeUserWorkspace.libraryPlaylistID)?.tracks == [libraryTrack], "deleting playlists keeps library songs")
try libraryWorkspace.validate()
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(libraryWorkspace)) == libraryWorkspace, "All selection survives session round trip")
var invalidLibrary = libraryWorkspace
invalidLibrary.libraryTracks?.append(libraryTrack)
rejects { try invalidLibrary.validate() }
invalidLibrary = libraryWorkspace
invalidLibrary.libraryTracks?[0].key = "../outside.wav"
rejects { try invalidLibrary.validate() }
print("NATIVE_MUSIC_LIBRARY_OK")

expect(abs(BronzeMeterDisplay.position(peak: pow(10, -9.0 / 20)) - 0.65) < 0.000001, "meter uses Android's dB curve")
expect(BronzeMeterDisplay.position(peak: 0) == 0 && BronzeMeterDisplay.position(peak: 2) == 1, "silence and clipping remain bounded")
expect(BronzeMeterDisplay.position(peak: .nan) == 0, "invalid meter samples are silent")
expect(BronzeMeterDisplay.smooth(peak: 1, previous: 0, elapsed: 1.0 / 30) == 1, "meter attack is immediate")
let release30 = (0..<3).reduce(1.0) { value, _ in BronzeMeterDisplay.smooth(peak: 0, previous: value, elapsed: 1.0 / 30) }
let release60 = (0..<6).reduce(1.0) { value, _ in BronzeMeterDisplay.smooth(peak: 0, previous: value, elapsed: 1.0 / 60) }
expect(abs(release30 - release60) < 0.000001 && abs(20 * log10(release30) + 10.0 / 3) < 0.000001, "meter decay is frame-rate independent and matches mobile web")
expect(BronzeMeterDisplay.position(peak: release30) > 0.85, "short gaps between notes do not collapse the meter")
expect(BronzeMeterDisplay.smooth(peak: 0, previous: 0.00001, elapsed: 1) == 0, "meter eventually reaches exact silence")
print("NATIVE_METER_BALLISTICS_OK")

var midiKeyboard = BronzeMIDIKeyboardState()
midiKeyboard.receive(device: "A", channel: 1, note: 60, velocity: 100)
midiKeyboard.receive(device: "A", channel: 1, note: 64, velocity: 80)
midiKeyboard.receive(device: "B", channel: 2, note: 60, velocity: 127)
expect(midiKeyboard.notes == [60, 64], "external MIDI lights chords")
expect(midiKeyboard.notes(forDevice: "A") == [60, 64], "selected MIDI input lights its chord")
expect(midiKeyboard.notes(forDevice: "B") == [60], "another MIDI input does not leak into the selected keyboard")
expect(midiKeyboard.notes(forDevice: "missing").isEmpty, "unconnected selected input has no held keys")
midiKeyboard.receive(device: "A", channel: 1, note: 60, velocity: 0)
expect(midiKeyboard.notes == [60, 64], "one controller cannot release another controller's held key")
midiKeyboard.clear(device: "B", channel: 2)
expect(midiKeyboard.notes == [64], "all-notes-off clears only its source/channel")
midiKeyboard.receive(device: "A", channel: 10, note: 70, velocity: 127)
expect(midiKeyboard.notes == [64], "pads and FX do not light the piano")
midiKeyboard.receive(device: "A", channel: 1, note: 64, velocity: 0)
expect(midiKeyboard.notes.isEmpty, "zero velocity clears note highlight")
midiKeyboard.receive(device: "A", channel: 1, note: 60, velocity: 100)
midiKeyboard.clear()
expect(midiKeyboard.notes.isEmpty, "panic/disconnect clears external key highlights")
print("NATIVE_MIDI_KEYBOARD_OK")

var transfer = BronzeDownloadProgress(expected: 1000)
expect(transfer.fraction == 0, "download starts at zero bytes")
transfer.record(received: 250, expected: -1)
expect(transfer.fraction == 0.25, "catalog size provides progress when server size is unknown")
transfer.record(received: 200, expected: -1)
expect(transfer.received == 250, "late progress callbacks cannot move received bytes backwards")
transfer.record(received: 500, expected: 2000)
expect(transfer.fraction == 0.25, "server byte count overrides catalog estimate")
transfer.record(received: 2500, expected: 2000)
expect(transfer.fraction == 1, "progress stays bounded")
var unknownTransfer = BronzeDownloadProgress()
unknownTransfer.record(received: 150, expected: -1)
expect(unknownTransfer.fraction == nil && unknownTransfer.received == 150, "unknown size shows bytes, not invented percent")
unknownTransfer.record(received: 150, expected: 150)
expect(unknownTransfer.fraction == 1, "completed file resolves unknown total")
print("NATIVE_DOWNLOAD_PROGRESS_OK")

let installedFontKey = "\(UUID().uuidString)/Piano Grand.sf2"
let sandboxFont = URL(fileURLWithPath: "/var/mobile/Containers/Data/Application/OLD/Library/Application Support/BronzeKeys/UserSoundFonts/").appendingPathComponent(installedFontKey)
let resolvedFont = URL(fileURLWithPath: "/private/var/mobile/Containers/Data/Application/NEW/Library/Application Support/BronzeKeys/UserSoundFonts/").appendingPathComponent(installedFontKey)
expect(BronzeSessionStore.soundFontIdentity(sandboxFont) == installedFontKey, "catalog identity uses stored file key")
expect(BronzeSessionStore.soundFontIdentity(resolvedFont) == installedFontKey, "installed status survives sandbox aliases and app updates")
let anotherFont = resolvedFont.deletingLastPathComponent().deletingLastPathComponent().appendingPathComponent(UUID().uuidString).appendingPathComponent("Piano Grand.sf2")
expect(BronzeSessionStore.soundFontIdentity(anotherFont) != installedFontKey, "same sound name in a different directory is not the installed asset")
print("NATIVE_CATALOG_INSTALLED_IDENTITY_OK")

// Native config mappings must survive persistence, with bounded/inverted ranges.
var mappedConfigWorkspace = BronzeUserWorkspace()
var mappedConfigMIDI = BronzeMIDISettings()
for target in ["env:0:0", "reverb:0:1", "delay:0:2", "performance:0:modRate", "performance:0:velocity", "arp:0:gate", "pulse:0:Depth", "rotaryParam:0:Slow", "catsynth:13"] {
    expect(BronzeMIDITarget.all.contains(where: { $0.id == target }), "configuration MIDI target is registered: \(target)")
    var mapping = BronzeCCMapping(device: "test-input", channel: 1, controller: 74)
    mapping.minimum = 0.2; mapping.maximum = 0.8; mapping.inverted = true
    expect(abs(mapping.normalized(0) - 0.8) < 0.001 && abs(mapping.normalized(127) - 0.2) < 0.001, "CC inversion preserves both range endpoints")
    mappedConfigMIDI.controls[target] = mapping
}
mappedConfigWorkspace.midi = mappedConfigMIDI
try mappedConfigWorkspace.validate()
expect(try JSONDecoder().decode(BronzeUserWorkspace.self, from: JSONEncoder().encode(mappedConfigWorkspace)) == mappedConfigWorkspace, "config MIDI mappings and CC limits persist")
print("NATIVE_CONFIG_MIDI_MAPPING_OK")

var glideTiming = BronzeModulePerformance()
glideTiming.glideSync = true
expect(glideTiming.glideTime(bpm: 120) == 500, "glide sync uses beat duration")
expect(glideTiming.glideTime(bpm: 30) == 1000, "glide sync clamps minimum BPM like web")
expect(glideTiming.glideTime(bpm: 700) == 100, "glide sync clamps maximum BPM like web")
expect(glideTiming.glideTime(bpm: .nan) == 500, "glide sync rejects nonfinite tempo")
glideTiming.glideSync = false
glideTiming.glideMs = 237
expect(glideTiming.glideTime(bpm: 120) == 237, "manual glide remains independent of tempo")
var outputFollow = BronzeModulePerformance()
expect(outputFollow.usesDefaultOutput, "legacy stereo output follows default")
outputFollow.outputUsesDefault = false
expect(!outputFollow.usesDefaultOutput, "explicit stereo routing is distinct from default")
let outputRoundTrip = try JSONDecoder().decode(BronzeModulePerformance.self, from: JSONEncoder().encode(outputFollow))
expect(!outputRoundTrip.usesDefaultOutput, "explicit output persists")
print("NATIVE_GLIDE_AND_OUTPUT_DEFAULT_OK")

// Backend defaults must reach the same parameter state used by native controls.
var detailedSound = defaultSound
detailedSound.defaultsData = Data(#"{"cutoffHz":4000,"filterVelocityEnabled":true,"filterVelocityCutoffHz":100,"filterVelocityCurve":{"mode":"user","points":[0,20,60,100,127],"userPoints":[0,20,60,100,127]},"cutoffEnvelope":{"enabled":true,"attackMs":120,"decayMs":900,"sustain":60,"releaseMs":400,"depthOctaves":2},"delay":{"enabled":true,"sync":true,"division":"1/8 D","feedback":42,"mix":31},"reverbSpace":"hall2","reverbSpaces":{"hall2":{"mix":27,"decay":45}},"arpeggiator":{"enabled":true,"mode":"random","octaves":3},"tranceGate":{"enabled":true,"length":8,"steps":[true,false,true,false,true,false,true,false,true,false,true,false,true,false,true,false]},"glideMode":"portamento"}"#.utf8)
let detailed = detailedSound.nativeDefaults(moduleIndex: 0)
try detailed.validate(index: 0)
expect(detailed.tone?[.cutoff] == 4000 && detailed.tone?[.attack] == 120 && detailed.tone?[.sustain] == 0.6, "cutoff and its envelope share backend defaults")
expect(detailed.tone?.velocityMode == 4 && detailed.tone?.engineVelocity.last == 127, "filter velocity curve maps to principal cutoff")
expect((detailed.tone?.engineVelocity.first ?? 0) > 0, "velocity floor maps logarithmically above 20 Hz")
expect(detailed.delay.division == 5 && detailed.delay.feedback == 0.42, "delay dotted division and feedback imported")
expect(detailed.reverb.decays[detailed.reverb.impulse] == 0.45 && detailed.reverb.decay == 0.45 && detailed.reverb.mix == 0.27, "reverb imports Time and Mix from the backend")
expect(detailed.arpeggiator?.mode == 4 && detailed.arpeggiator?.octaves == 3, "arpeggiator defaults imported")
expect(detailed.pulse?.steps == 21845 && detailed.pulse?.length == 8, "pulse mask imported")
expect(detailed.performance?.portamento == true && detailed.performance?.mode == 1, "portamento defaults select mono")
var filterTone = detailed.tone!
filterTone.velocityEnabled = false
expect(filterTone.engineVelocity == [127,127,127,127,127], "disabled filter velocity leaves the main cutoff unchanged")
expect(try JSONDecoder().decode(BronzeTone.self, from: JSONEncoder().encode(filterTone)) == filterTone, "filter curve settings round trip")
filterTone.velocityCutoffHz = 0
rejects { try filterTone.validate(moduleIndex: 0) }
print("NATIVE_CATALOG_PARAMETER_PARITY_OK")

let sharedPresetTargets = BronzeMIDITarget.all.filter { $0.id.hasPrefix("preset-slot:") }
expect(sharedPresetTargets.count == 16, "exactly sixteen shared preset CC destinations")
var sharedPresetMIDI = BronzeMIDISettings()
sharedPresetMIDI.controls["preset-slot:0"] = BronzeCCMapping(device: "keyboard", channel: 1, controller: 22)
sharedPresetMIDI.controls["bank:5"] = BronzeCCMapping(device: "keyboard", channel: 1, controller: 23)
sharedPresetMIDI.controls["bank-step:-1"] = BronzeCCMapping(device: "keyboard", channel: 1, controller: 24)
sharedPresetMIDI.controls["bank-step:1"] = BronzeCCMapping(device: "keyboard", channel: 1, controller: 25)
try sharedPresetMIDI.validate()
expect(try JSONDecoder().decode(BronzeMIDISettings.self, from: JSONEncoder().encode(sharedPresetMIDI)) == sharedPresetMIDI, "shared presets, banks and arrows survive backup")
sharedPresetMIDI.controls["preset-slot:16"] = BronzeCCMapping(device: "keyboard", channel: 1, controller: 26)
rejects { try sharedPresetMIDI.validate() }
print("NATIVE_SHARED_PRESET_MIDI_OK")

#if canImport(ZIPFoundation)
do {
    var source = BronzeNativeSession()
    var workspace = BronzeUserWorkspace()
    var mixer = BronzeMixerSettings()
    mixer.octave = -1
    mixer.transpose = 3
    mixer.levels = [0.83, 0.6, 0.75, 0.9, 0.95]
    workspace.mixer = mixer
    source.tempo = 115.5
    source.numerator = 6
    source.denominator = 8
    source.clickSound = 3
    source.metronomeDoubleTime = true
    source.padBank = 1
    source.padLow = 0.25
    source.padHigh = 0.85
    workspace.bankFaders = [0: BronzeBankFaders(mode: .master, volumes: Array(repeating: 0.77, count: 8)),
                            1: BronzeBankFaders(mode: .remap)]
    workspace.portableAndroidSettings = try JSONSerialization.data(withJSONObject: [
        "keyboardStyle": "black", "ccMappings": ["octave:1:up": 90],
        "ccMappingSources": ["octave:1:up": ["device": "Keys", "channel": 3]]
    ])
    for i in 0..<2 {
        var modules = BronzeModuleSnapshot.defaults
        modules[0].fader = 0.2 + 0.1 * Double(i)
        source.presets[i] = BronzePresetSlot(name: "Piano \(i)", color: i, modules: modules,
            faderMappings: ["fader:0": BronzeCCMapping(device: "Keys", channel: 3, controller: 71 + i)])
    }
    source.activePreset = 1
    let media = BronzeUserMediaStore(session: store)
    let key = UUID().uuidString + "/Guia.wav"
    let url = try media.url(key)
    try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
    let audio = Data([82, 73, 70, 70, 4, 0, 0, 0, 87, 65, 86, 69])
    try audio.write(to: url)
    let song = BronzeUserTrack(name: "Guia", key: key)
    let occurrence = BronzeUserTrack(name: "Guia", key: key)
    let list = BronzeUserPlaylist(name: "Show", tracks: [occurrence], repeatEnabled: true, autoAdvance: true)
    workspace.libraryTracks = [song]
    workspace.playlists = [BronzeUserPlaylist(name: "Ensaio", tracks: [song]), list]
    workspace.selectedPlaylist = list.id
    workspace.selectedTrack = occurrence.id
    let block = BronzePlaylistBlock(scope: list.id.uuidString, name: "Parte")
    workspace.playlistSidebar = BronzePlaylistSidebarSettings(scope: list.id.uuidString, blocks: [block],
        order: [list.id.uuidString: [block.id.uuidString, occurrence.id.uuidString]])
    source.workspace = workspace
    let destination = directory.appendingPathComponent(BronzePortableBackup.filename)
    try BronzePortableBackup.export(source, store: store, to: destination)
    let archive = try BronzePortableBackup(url: destination)
    let trackID = "track:" + song.id.uuidString
    expect(Set(archive.assets.keys) == [trackID], "shared playlist audio appears once in portable ZIP")
    let storedKey = try archive.extractAsset(trackID, store: store)
    expect(try Data(contentsOf: media.url(storedKey)) == audio, "audio is restored byte for byte")
    let (loaded, skipped) = try archive.restored(into: BronzeNativeSession(), soundKeys: [:], effectKeys: [:], trackKeys: [trackID: storedKey])
    let ws = loaded.workspace!
    let extras = try JSONSerialization.jsonObject(with: ws.portableAndroidSettings!) as! [String: Any]
    expect(extras["keyboardStyle"] as? String == "black" && (extras["ccMappings"] as? [String: Int])?["octave:1:up"] == 90,
           "Android-only mappings and settings survive a restore on Apple")
    expect(skipped.isEmpty && loaded.activePreset == 1 && ws.bankFaders?[1]?.mode == .remap, "bank and active preset restored")
    expect(ws.bankFaders?[0]?.mode == .master && abs(loaded.modules[0].fader - 0.77) < 0.000001, "Master uses shared playback level after ZIP import")
    for i in 0..<2 {
        expect(loaded.presets[i].faderMappings == source.presets[i].faderMappings, "MIDI source, channel and CC belong to each preset")
        expect(abs(loaded.presets[i].modules![0].fader - source.presets[i].modules![0].fader) < 0.000001, "individual preset level remains available")
    }
    let restoredList = ws.playlists[1]
    expect(ws.playlists.map(\.name) == ["Ensaio", "Show"] && ws.allLibraryTracks.count == 1, "both playlists refer to one restored file")
    expect(ws.selectedTrack == restoredList.tracks[0].id && ws.selectedPlaylist == restoredList.id, "restored selection uses new local IDs")
    expect(restoredList.autoAdvance && restoredList.repeatEnabled && ws.playlistSidebar?.blocks.first?.name == "Parte", "playlist playback and block restored")
    expect(ws.playlistSidebar?.order[restoredList.id.uuidString]?.last == ws.selectedTrack?.uuidString, "playlist order restored")
    expect(ws.mixer!.octave == -1 && ws.mixer!.transpose == 3 && abs(ws.mixer!.levels[1] - 0.6) < 0.000001, "mixer and tuning restored")
    expect(loaded.tempo == 115.5 && loaded.numerator == 6 && loaded.denominator == 8 && loaded.clickSound == 3 && loaded.metronomeDoubleTime == true, "tempo, meter and chosen click restored")
    expect(loaded.padBank == 1 && abs(loaded.padLow - 0.25) < 0.000001 && abs(loaded.padHigh - 0.85) < 0.000001, "pad bank and filters restored")
}
print("NATIVE_PORTABLE_REMAP_PLAYLIST_OK")

// Export preset / Exportar banco: user SF2 inside, no MIDI mappings, no MIDI input.
do {
    let fontKey = UUID().uuidString + "/Meu Piano.sf2"
    let fontURL = try store.soundFontURL(for: fontKey)
    try FileManager.default.createDirectory(at: fontURL.deletingLastPathComponent(), withIntermediateDirectories: true)
    let fontBytes = Data("RIFFsf2preset".utf8)
    try fontBytes.write(to: fontURL)
    var modules = BronzeModuleSnapshot.defaults
    modules[0].soundFontKey = fontKey
    modules[0].envelope.releaseMs = 777
    modules[0].performance?.input = 2
    let slot = BronzePresetSlot(name: "Culto", color: 5, modules: modules,
        faderMappings: ["fader:0": BronzeCCMapping(device: "Keys", channel: 1, controller: 20)])
    let presetFile = directory.appendingPathComponent(BronzePortableBackup.transferFileName(kind: "preset", name: "Culto/1"))
    expect(presetFile.lastPathComponent == "Preset Culto 1.zip", "preset file name is clean")
    try BronzePortableBackup.exportTransfer(kind: "preset", slots: [slot], bankName: nil, faders: nil,
        catalogDownloads: [:], store: store, to: presetFile)
    let read = try BronzePortableBackup(url: presetFile)
    expect(read.transferKind == "preset" && read.transferRows.count == 1, "a preset file holds one preset")
    let ref = "user:" + fontURL.deletingLastPathComponent().lastPathComponent
    expect(Array(read.assets.keys) == [ref], "the user SF2 travels inside the preset file")
    let other = BronzeSessionStore(directory: directory.appendingPathComponent("TransferTarget"))
    let extracted = try read.extractAsset(ref, store: other)
    expect(try Data(contentsOf: other.soundFontURL(for: extracted)) == fontBytes, "SF2 bytes are the same")
    let imported = try read.transferSlot(read.transferRows[0], soundKeys: [ref: extracted])
    expect(imported.name == "Culto" && imported.color == 5 && imported.faderMappings == nil, "name and color come, mappings do not")
    expect(imported.modules?[0].soundFontKey == extracted && imported.modules?[0].envelope.releaseMs == 777, "timbre and settings come")
    expect(imported.modules?[0].performance?.input == -1, "the MIDI input does not travel")
    let bankFile = directory.appendingPathComponent("Banco.zip")
    try BronzePortableBackup.exportTransfer(kind: "bank", slots: Array(repeating: slot, count: 16), bankName: "Domingo",
        faders: BronzeBankFaders(mode: .remap), catalogDownloads: [:], store: store, to: bankFile)
    let bank = try BronzePortableBackup(url: bankFile)
    expect(bank.transferKind == "bank" && bank.transferRows.count == 16 && bank.assets.count == 1, "a bank file holds 16 presets and one copy of the SF2")
    expect(bank.transferBank?["name"] as? String == "Domingo" && bank.transferBank?["faderMode"] as? String == "bank2", "bank name and fader mode travel")
    rejects { try BronzePortableBackup.exportTransfer(kind: "bank", slots: [slot], bankName: nil, faders: nil,
        catalogDownloads: [:], store: store, to: directory.appendingPathComponent("Errado.zip")) }
    expect(try BronzePortableBackup(url: directory.appendingPathComponent(BronzePortableBackup.filename)).transferKind == nil,
           "a full backup is not taken as a preset file")
}
print("NATIVE_PRESET_TRANSFER_OK")
#endif
