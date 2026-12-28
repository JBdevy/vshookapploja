import Foundation
#if canImport(UIKit)
import UIKit
#endif

// Pure Foundation data: shared by the Apple hosts, with no UI/audio dependency.
struct BronzeEnvelope: Codable, Equatable, Sendable {
    var attackMs = 0.0
    static let maximumReleaseMs = 25_000.0
    var releaseMs = 300.0
    var releaseBeforeDrumMs: Double?
    var holdMs = 15_000.0
    var decayMs = 25_000.0
    var sustainDb = 0.0
    /// Bronze B3: envelope fixo. Os controles aparecem apagados e o motor ignora outros valores.
    static let organ = BronzeEnvelope(attackMs: 0, releaseMs: 35, holdMs: 15_000, decayMs: 25_000, sustainDb: 0)

    mutating func selectSound(drum: Bool) {
        if drum {
            if releaseBeforeDrumMs == nil { releaseBeforeDrumMs = releaseMs }
            releaseMs = Self.maximumReleaseMs
        } else if let previous = releaseBeforeDrumMs {
            releaseMs = previous
            releaseBeforeDrumMs = nil
        }
    }

    func validate() throws {
        if let previous = releaseBeforeDrumMs, !(0...Self.maximumReleaseMs).contains(previous) {
            throw BronzeSessionError.invalid
        }
        for (value, range) in [(attackMs, 0.0...15_000), (holdMs, 0.0...15_000),
                               (decayMs, 0.0...25_000), (releaseMs, 0.0...25_000),
                               (sustainDb, -60.0...0)] {
            guard value.isFinite, range.contains(value) else { throw BronzeSessionError.invalid }
        }
    }
}

// Nome do acorde a partir das notas presas. A nota mais grave vira o baixo:
// se ela não for a fundamental, o nome ganha "/baixo" (C/E).
enum BronzeChordName {
    static let notes = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
    // Leitura de acorde avançada: testa cada nota como fundamental, monta terça,
    // quinta, sétima e tensões (b9, 9, #9, 11, #11, b13, 13) e fica com a leitura
    // de maior pontuação; a nota do baixo pesa a favor e vira "/baixo" se não for a fundamental.
    static func name(_ held: [Int]) -> String {
        guard let bass = held.min() else { return "" }
        let classes = Set(held.map { $0 % 12 })
        let bassClass = bass % 12
        if classes.count == 1 { return notes[bassClass] }
        var best: (score: Int, text: String)?
        for root in classes.sorted(by: { ($0 == bassClass ? -1 : $0) < ($1 == bassClass ? -1 : $1) }) {
            let reading = read(Set(classes.map { ($0 - root + 12) % 12 }))
            // Baixo na fundamental pesa a favor; baixo numa tensão (C/D lido como Cadd9/D) pesa contra.
            let bassTone = reading.tones.contains((bassClass - root + 12) % 12)
            let score = reading.score + (root == bassClass ? 3 : bassTone ? 0 : -2)
            if best == nil || score > best!.score {
                best = (score, notes[root] + reading.suffix + (root == bassClass ? "" : "/" + notes[bassClass]))
            }
        }
        return best?.text ?? notes[bassClass]
    }

    static func read(_ iv: Set<Int>) -> (score: Int, suffix: String, tones: Set<Int>) {
        func has(_ n: Int) -> Bool { iv.contains(n) }
        let major = has(4), minor = has(3) && !has(4), third = major || minor
        let sus4 = !third && has(5), sus2 = !third && !has(5) && has(2)
        let perfect = has(7)
        let dim = minor && has(6) && !perfect, aug = major && has(8) && !perfect
        let dim7 = dim && has(9) && !has(10)
        let flat7 = has(10), major7 = !flat7 && has(11)
        let six = !flat7 && !major7 && !dim7 && has(9)
        var used: Set<Int> = [0]
        if major { used.insert(4) }
        if minor { used.insert(3) }
        if sus4 { used.insert(5) }
        if sus2 { used.insert(2) }
        if perfect { used.insert(7) }
        if dim { used.insert(6) }
        if aug { used.insert(8) }
        if dim7 || six { used.insert(9) }
        if flat7 { used.insert(10) }
        if major7 { used.insert(11) }
        let tones = used
        var tensions: [String] = []
        if major && !perfect && !aug && has(6) { tensions.append("b5"); used.insert(6) }
        if has(1) { tensions.append("b9"); used.insert(1) }
        if has(2) && !sus2 { tensions.append("9"); used.insert(2) }
        if major && has(3) { tensions.append("#9"); used.insert(3) }
        if has(5) && !sus4 { tensions.append("11"); used.insert(5) }
        if has(6) && !used.contains(6) { tensions.append("#11"); used.insert(6) }
        if has(8) && !aug { tensions.append(perfect || minor ? "b13" : "#5"); used.insert(8) }
        if has(9) && !used.contains(9) { tensions.append("13"); used.insert(9) }
        if has(11) && !used.contains(11) { tensions.append("7M"); used.insert(11) }
        var score = (third ? 4 : sus4 || sus2 ? 2 : 0) + (perfect || dim || aug ? 3 : 0) + (flat7 || major7 || dim7 ? 1 : 0)
        score -= tensions.count + 3 * iv.subtracting(used).count
        let seventh = flat7 ? "7" : major7 ? "7M" : ""
        var quality: String
        if dim7 { quality = "dim7" }
        else if dim { quality = flat7 ? "m7(b5)" : major7 ? "dim(7M)" : "dim" }
        else if aug { quality = flat7 ? "7(#5)" : major7 ? "7M(#5)" : "aug" }
        else if minor { quality = "m" + (six ? "6" : seventh) }
        else if major { quality = six ? "6" : seventh }
        else if sus4 || sus2 { quality = seventh + (sus4 ? "sus4" : "sus2") }
        else if perfect && tensions.isEmpty && !six && seventh.isEmpty { quality = "5" }
        else { quality = (six ? "6" : seventh) + "(no3)" }
        if tensions.isEmpty { return (score, quality, tones) }
        if tensions == ["9"] && seventh.isEmpty && !six && !dim7 {
            return (score, quality.isEmpty ? "add9" : quality + "(add9)", tones)
        }
        return (score, quality + "(" + tensions.joined(separator: "/") + ")", tones)
    }
}

enum BronzeEQParameter: String, CaseIterable, Identifiable {
    case frequency = "Frequência", gain = "Gain", quality = "Q"
    var id: String { rawValue }
}

struct BronzeEQBand: Codable, Equatable, Sendable {
    // Same codes as EqBandType in the C++ engine.
    var type = 2
    var frequency = 1000.0
    var gain = 0.0
    var quality = 0.7071
    var cutStages = 1
    var isCut: Bool { type == 0 || type == 4 }

    func normalized(_ parameter: BronzeEQParameter) -> Double {
        switch parameter {
        case .frequency: return log(frequency / 20) / log(1000)
        case .gain: return (gain + 24) / 48
        case .quality: return log(quality / 0.1) / log(120)
        }
    }

    mutating func setNormalized(_ parameter: BronzeEQParameter, _ value: Double) {
        guard value.isFinite else { return }
        let value = min(1, max(0, value))
        switch parameter {
        case .frequency: frequency = 20 * pow(1000, value)
        case .gain: gain = -24 + value * 48
        case .quality: quality = 0.1 * pow(120, value)
        }
    }

    mutating func step(_ parameter: BronzeEQParameter, direction: Int) {
        let direction = direction < 0 ? -1.0 : 1.0
        switch parameter {
        case .frequency:
            // Crossing 1 kHz remains reversible: 990, 1000, 1100…
            let increment = (direction > 0 ? frequency >= 1000 : frequency > 1000) ? 100.0 : 10.0
            frequency = min(20000, max(20, (frequency + direction * increment).rounded()))
        case .gain: gain = min(24, max(-24, (gain * 10 + direction).rounded() / 10))
        case .quality: quality = min(12, max(0.1, (quality * 10 + direction).rounded() / 10))
        }
    }

    func text(_ parameter: BronzeEQParameter) -> String {
        switch parameter {
        case .frequency: return frequency >= 1000 ? String(format: "%.1f kHz", frequency / 1000) : String(format: "%.0f Hz", frequency)
        case .gain: return String(format: "%.1f dB", gain)
        case .quality: return String(format: "%.2f", quality)
        }
    }
}

struct BronzeEqualizer: Codable, Equatable, Sendable {
    var enabled = false
    var bands = [BronzeEQBand(type: 1, frequency: 80), BronzeEQBand(frequency: 250),
                 BronzeEQBand(frequency: 1000), BronzeEQBand(frequency: 4000),
                 BronzeEQBand(type: 3, frequency: 12000)]

    func validate() throws {
        guard bands.count == 5 else { throw BronzeSessionError.invalid }
        for band in bands {
            guard (0...4).contains(band.type), (1...8).contains(band.cutStages),
                  band.frequency.isFinite, (20...20000).contains(band.frequency),
                  band.gain.isFinite, (-24...24).contains(band.gain),
                  band.quality.isFinite, (0.1...12).contains(band.quality) else { throw BronzeSessionError.invalid }
        }
    }
}

struct BronzeReverb: Codable, Equatable, Sendable {
    static let names = ["Room 1", "Room 2", "Hall 1", "Hall 2", "Shimmer"]
    static let keys = ["room1", "room2", "hall1", "hall2", "shimmer"]
    var enabled = false
    var impulse = 0
    var mixes = Array(repeating: 0.2, count: Self.names.count)
    var decays = Array(repeating: 1.0, count: Self.names.count)
    // Low Cut do sinal do reverb em Hz; nil = 20 Hz (desligado). Opcional
    // para sessões antigas continuarem sem corte.
    var lowCutHz: Double?
    static let lowCutRange = 20.0...1000.0
    static let lowCutDefinition = BronzeProcessorParameter("Low Cut", lowCutRange.lowerBound, lowCutRange.upperBound, lowCutRange.lowerBound, .frequency)
    static func lowCutText(_ hz: Double) -> String { hz <= lowCutRange.lowerBound + 0.5 ? "Off" : lowCutDefinition.text(hz) }
    var lowCut: Double { lowCutHz ?? Self.lowCutRange.lowerBound }
    // Mod do Shimmer (0...1); nil = desligado. Os outros ambientes não usam.
    var modulation: Double?
    static let shimmer = 4
    var mod: Double { modulation ?? 0 }
    var mix: Double { mixes[impulse] }
    // Time do reverb: quanto da cauda do IR fica (10-100%), por ambiente.
    var decay: Double { decays[impulse] }

    mutating func select(_ index: Int) {
        guard mixes.indices.contains(index), mixes.indices.contains(impulse) else { return }
        mixes[index] = mix
        impulse = index
    }

    mutating func setMix(_ value: Double) {
        guard value.isFinite, mixes.indices.contains(impulse) else { return }
        mixes[impulse] = min(1, max(0, value))
    }

    mutating func setLowCut(_ value: Double) {
        guard value.isFinite else { return }
        let hz = min(Self.lowCutRange.upperBound, max(Self.lowCutRange.lowerBound, value))
        lowCutHz = hz <= Self.lowCutRange.lowerBound + 0.5 ? nil : hz
    }

    mutating func setMod(_ value: Double) {
        guard value.isFinite else { return }
        modulation = value <= 0 ? nil : min(1, value)
    }

    mutating func setDecay(_ value: Double) {
        guard value.isFinite, decays.indices.contains(impulse) else { return }
        decays[impulse] = min(1, max(0.1, value))
    }

    func validate() throws {
        guard Self.names.indices.contains(impulse), mixes.count == Self.names.count, decays.count == Self.names.count,
              mixes.allSatisfy({ $0.isFinite && (0...1).contains($0) }),
              decays.allSatisfy({ $0.isFinite && (0.1...1).contains($0) }),
              lowCutHz.map({ $0.isFinite && Self.lowCutRange.contains($0) }) ?? true,
              modulation.map({ $0.isFinite && (0...1).contains($0) }) ?? true else { throw BronzeSessionError.invalid }
    }
}

extension BronzeReverb {
    // Sessões, presets e backups salvos antes do Shimmer têm quatro ambientes.
    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        self.init()
        enabled = try values.decode(Bool.self, forKey: .enabled)
        impulse = try values.decode(Int.self, forKey: .impulse)
        mixes = Self.withShimmer(try values.decode([Double].self, forKey: .mixes), initial: 0.5)
        decays = Self.withShimmer(try values.decode([Double].self, forKey: .decays), initial: 1)
        lowCutHz = try values.decodeIfPresent(Double.self, forKey: .lowCutHz)
        modulation = try values.decodeIfPresent(Double.self, forKey: .modulation)
    }
    private static func withShimmer(_ saved: [Double], initial: Double) -> [Double] {
        saved.count == names.count - 1 ? saved + [initial] : saved
    }
}

enum BronzeDelayParameter: String, CaseIterable, Identifiable {
    case milliseconds = "Tempo", feedback = "Feedback", mix = "Mix"
    var id: String { rawValue }
}

struct BronzeDelay: Codable, Equatable, Sendable {
    static let divisions = ["1/1", "1/2", "1/4", "1/8", "1/16", "1/8 D", "1/8 T"]
    static let multipliers = [4.0, 2, 1, 0.5, 0.25, 0.75, 1.0 / 3]
    var enabled = false
    var sync = false
    var division = 2
    var milliseconds = 500.0
    var feedback = 0.35
    var mix = 0.25
    var beatMultiplier: Double { Self.multipliers[division] }

    func effectiveMilliseconds(bpm: Double) -> Double {
        let beat = sync ? 60000 / min(300, max(60, bpm)) : milliseconds
        // Match the C++ delay-line capacity, including long manual divisions.
        return min(4000, beat * beatMultiplier)
    }

    func normalized(_ parameter: BronzeDelayParameter) -> Double {
        switch parameter {
        case .milliseconds: return log(milliseconds) / log(2000)
        case .feedback: return feedback / 0.95
        case .mix: return mix
        }
    }

    mutating func setNormalized(_ parameter: BronzeDelayParameter, _ value: Double) {
        guard value.isFinite else { return }
        let value = min(1, max(0, value))
        switch parameter {
        case .milliseconds: if !sync { milliseconds = pow(2000, value) }
        case .feedback: feedback = value * 0.95
        case .mix: mix = value
        }
    }

    mutating func step(_ parameter: BronzeDelayParameter, direction: Int) {
        let sign = direction < 0 ? -1.0 : 1.0
        switch parameter {
        case .milliseconds:
            guard !sync else { return }
            let increment = (sign > 0 ? milliseconds >= 1000 : milliseconds > 1000) ? 100.0 : 10.0
            milliseconds = min(2000, max(1, (milliseconds + sign * increment).rounded()))
        case .feedback: feedback = min(0.95, max(0, (feedback * 100 + sign).rounded() / 100))
        case .mix: mix = min(1, max(0, (mix * 100 + sign).rounded() / 100))
        }
    }

    func text(_ parameter: BronzeDelayParameter, bpm: Double) -> String {
        switch parameter {
        case .milliseconds:
            if sync { return String(format: "%.1f BPM", bpm) }
            return milliseconds >= 1000 ? String(format: "%.1f s", milliseconds / 1000) : String(format: "%.0f ms", milliseconds)
        case .feedback: return String(format: "%.0f%%", feedback * 100)
        case .mix: return String(format: "%.0f%%", mix * 100)
        }
    }

    func validate() throws {
        guard Self.divisions.indices.contains(division), milliseconds.isFinite, (1...2000).contains(milliseconds),
              feedback.isFinite, (0...0.95).contains(feedback), mix.isFinite, (0...1).contains(mix)
        else { throw BronzeSessionError.invalid }
    }
}

// Transient gesture state, never saved in a preset/session. Timestamps are monotonic.
struct BronzeDelayTap {
    private var previous: Double?
    mutating func reset() { previous = nil }
    mutating func tap(at timestamp: Double) -> Double? {
        guard timestamp.isFinite else { return nil }
        defer { previous = timestamp }
        guard let previous else { return nil }
        let interval = (timestamp - previous) * 1000
        guard (1...2000).contains(interval) else { return nil }
        return interval.rounded()
    }
}

enum BronzeProcessorKind: String, CaseIterable, Identifiable, Sendable {
    case compressor = "Compressor", chorus = "Chorus", vibes = "Vibes", wah = "Wah", phaser = "Phaser", amp = "Amp"
    var id: String { rawValue }
    /// Compressor e Vibes não existem no Organ; os demais valem em todos os módulos.
    var allowedOnOrgan: Bool { self != .compressor && self != .vibes }
    /// Chave e nomes dos parâmetros no formato do Android/backup (percentuais em 0...100).
    var webKey: String {
        switch self {
        case .compressor: return "compressor"
        case .chorus: return "chorus"
        case .vibes: return "lofi"
        case .wah: return "wah"
        case .phaser: return "phaser"
        case .amp: return "amp"
        }
    }
    var webParameters: [String] {
        switch self {
        case .compressor: return ["thresholdDb", "ratio", "attackMs", "releaseMs", "gainDb", "mix"]
        case .chorus: return ["rateHz", "depth", "mix"]
        case .vibes: return ["rateHz", "amountSemitones", "noiseDb"]
        case .wah: return ["rateHz", "depth", "resonance", "envelope", "mix"]
        case .phaser: return ["rateHz", "depth", "feedback", "mix"]
        case .amp: return ["drive", "tone", "levelDb", "mix"]
        }
    }
    var parameters: [BronzeProcessorParameter] {
        switch self {
        case .compressor: return [
            .init("Threshold", -60, 0, -18, .decibels), .init("Ratio", 1, 20, 4, .ratio),
            .init("Attack", 1, 250, 10, .milliseconds), .init("Release", 5, 3000, 160, .milliseconds),
            .init("Gain", -24, 24, 0, .decibels), .init("Mix", 0, 1, 1, .percent)]
        case .chorus: return [
            .init("Rate", 0.05, 8, 0.6, .hertz), .init("Depth", 0, 1, 0.5, .percent),
            .init("Mix", 0, 1, 0.35, .percent)]
        case .vibes: return [
            .init("Rate", 0.05, 8, 1, .hertz), .init("Amount", 0, 1, 0.25, .cents),
            .init("Vinyl", -36, 0, -24, .decibels)]
        case .wah: return [
            .init("Rate", 0.05, 8, 1.5, .hertz), .init("Depth", 0, 1, 0.7, .percent),
            .init("Reso", 0, 1, 0.6, .percent), .init("Env", 0, 1, 0, .percent),
            .init("Mix", 0, 1, 1, .percent)]
        case .phaser: return [
            .init("Rate", 0.05, 8, 0.4, .hertz), .init("Depth", 0, 1, 0.7, .percent),
            .init("Feedback", 0, 0.9, 0.5, .percent), .init("Mix", 0, 1, 0.5, .percent)]
        case .amp: return [
            .init("Drive", 0, 1, 0.35, .percent), .init("Tone", 0, 1, 0.5, .percent),
            .init("Level", -24, 12, 0, .decibels), .init("Mix", 0, 1, 1, .percent)]
        }
    }
}

struct BronzeProcessorParameter: Sendable {
    enum Unit: Equatable, Sendable { case decibels, ratio, milliseconds, hertz, frequency, percent, cents, rawCents, amplitude, octaves, semitones }
    let name: String
    let minimum: Double
    let maximum: Double
    let initial: Double
    let unit: Unit
    init(_ name: String, _ minimum: Double, _ maximum: Double, _ initial: Double, _ unit: Unit) {
        self.name = name; self.minimum = minimum; self.maximum = maximum; self.initial = initial; self.unit = unit
    }
    func normalized(_ value: Double) -> Double {
        if minimum > 0 && (unit == .hertz || unit == .frequency || unit == .milliseconds) { return log(value / minimum) / log(maximum / minimum) }
        return (value - minimum) / (maximum - minimum)
    }
    func value(_ normalized: Double) -> Double {
        guard normalized.isFinite else { return initial }
        let n = min(1, max(0, normalized))
        if minimum > 0 && (unit == .hertz || unit == .frequency || unit == .milliseconds) { return minimum * pow(maximum / minimum, n) }
        return minimum + n * (maximum - minimum)
    }
    func stepped(_ value: Double, direction: Int) -> Double {
        let sign = direction < 0 ? -1.0 : 1.0
        let increment: Double
        switch unit {
        case .milliseconds, .frequency: increment = (sign > 0 ? value >= 1000 : value > 1000) ? 100 : 10
        case .percent, .cents, .hertz, .amplitude: increment = 0.01
        case .semitones: increment = maximum <= 2 ? 0.01 : 1
        case .rawCents: increment = 1
        case .decibels, .ratio, .octaves: increment = 0.1
        }
        return min(maximum, max(minimum, ((value + increment * sign) * 100).rounded() / 100))
    }
    func text(_ value: Double) -> String {
        switch unit {
        case .decibels: return String(format: "%.1f dB", value)
        case .ratio: return String(format: "%.1f:1", value)
        case .semitones: return String(format: "%g st", value)
        case .octaves: return String(format: "%.1f oct", value)
        case .milliseconds: return value >= 1000 ? String(format: "%.1f s", value / 1000) : String(format: "%.0f ms", value)
        case .hertz: return String(format: "%.2f Hz", value)
        case .frequency: return value >= 1000 ? String(format: "%.1f kHz", value / 1000) : String(format: "%.0f Hz", value)
        case .percent: return String(format: "%.0f%%", value * 100)
        case .cents: return String(format: "%.1f cents", value * 100)
        case .rawCents: return String(format: "%.0f cents", value)
        case .amplitude: return value <= 0 ? "−∞ dB" : String(format: "%.1f dB", 20 * log10(value))
        }
    }
}

struct BronzeProcessor: Codable, Equatable, Sendable {
    var enabled = false
    var values: [Double]
    var vinylEnabled = true
    init(_ kind: BronzeProcessorKind) { values = kind.parameters.map(\.initial) }
    func validate(_ kind: BronzeProcessorKind) throws {
        let parameters = kind.parameters
        guard values.count == parameters.count else { throw BronzeSessionError.invalid }
        for (value, parameter) in zip(values, parameters) {
            guard value.isFinite, (parameter.minimum...parameter.maximum).contains(value) else { throw BronzeSessionError.invalid }
        }
    }
}

struct BronzeSoundEffects: Codable, Equatable, Sendable {
    var compressor = BronzeProcessor(.compressor)
    var chorus = BronzeProcessor(.chorus)
    var vibes = BronzeProcessor(.vibes)
    var wah = BronzeProcessor(.wah)
    var phaser = BronzeProcessor(.phaser)
    var amp = BronzeProcessor(.amp)
    subscript(_ kind: BronzeProcessorKind) -> BronzeProcessor {
        get {
            switch kind {
            case .compressor: return compressor; case .chorus: return chorus; case .vibes: return vibes
            case .wah: return wah; case .phaser: return phaser; case .amp: return amp
            }
        }
        set {
            switch kind {
            case .compressor: compressor = newValue; case .chorus: chorus = newValue; case .vibes: vibes = newValue
            case .wah: wah = newValue; case .phaser: phaser = newValue; case .amp: amp = newValue
            }
        }
    }
    init() {}
    private enum CodingKeys: String, CodingKey { case compressor, chorus, vibes, wah, phaser, amp }
    /// Sessões e presets salvos antes do Wah/Phaser/Amp continuam abrindo.
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        compressor = try c.decode(BronzeProcessor.self, forKey: .compressor)
        chorus = try c.decode(BronzeProcessor.self, forKey: .chorus)
        vibes = try c.decode(BronzeProcessor.self, forKey: .vibes)
        wah = try c.decodeIfPresent(BronzeProcessor.self, forKey: .wah) ?? BronzeProcessor(.wah)
        phaser = try c.decodeIfPresent(BronzeProcessor.self, forKey: .phaser) ?? BronzeProcessor(.phaser)
        amp = try c.decodeIfPresent(BronzeProcessor.self, forKey: .amp) ?? BronzeProcessor(.amp)
    }
    func validate(moduleIndex: Int) throws {
        for kind in BronzeProcessorKind.allCases { try self[kind].validate(kind) }
        guard moduleIndex != 6 || (!compressor.enabled && !vibes.enabled) else { throw BronzeSessionError.invalid }
    }
}

struct BronzeCatSynthCatalog: Decodable, Sendable {
    struct PresetColor: Decodable, Sendable { let name: String; let hex: String }
    struct Preset: Decodable, Sendable {
        let name: String
        let color: Int
        let holdMs: Double
        let values: [Double]
    }
    struct Section: Decodable, Sendable {
        let name: String
        let tab: String?
        let indices: [Int]
    }
    struct Control: Decodable, Sendable {
        let name: String
        let min, max, scale: Double
        let unit: String
        let choices: [String]?
        func definition(default initial: Double) -> BronzeProcessorParameter {
            let displayUnit: BronzeProcessorParameter.Unit
            switch unit {
            case "frequency": displayUnit = .frequency
            case "hertz": displayUnit = .hertz
            case "milliseconds": displayUnit = .milliseconds
            case "rawCents": displayUnit = .rawCents
            case "amplitude": displayUnit = .amplitude
            case "semitones", "bend": displayUnit = .semitones
            default: displayUnit = .percent
            }
            return .init(name, min * scale, max * scale, initial * scale, displayUnit)
        }
        func quantize(_ v: Double) -> Double {
            let value = Swift.min(max, Swift.max(min, v))
            return choices != nil || unit == "semitones" || unit == "rawCents" ? value.rounded() : value
        }
    }
    let bankRevision: Int
    let presets: [Preset]
    let presetColors: [PresetColor]
    let controls: [Control]
    let sections: [Section]
    static let shared: Self = {
        let url = Bundle.main.url(forResource: "CatSynth", withExtension: "json")
        if let url, let data = try? Data(contentsOf: url), let catalog = try? JSONDecoder().decode(Self.self, from: data),
           catalog.controls.count == 34, catalog.presets.count == 8, catalog.presetColors.count == 8,
           catalog.presets.allSatisfy({ $0.values.count == 34 && catalog.presetColors.indices.contains($0.color) && (0...15000).contains($0.holdMs) }) { return catalog }
        let fallback = Preset(name: "Sine moog", color: 3, holdMs: 15000, values: [
            0, 1, -12, 0, 0, 1, 0, 0, 0, 1, 12, 0, 0, 18000, 0.22, 0, 0, 0.4,
            0.008, 25, 0.72, 0.03, 0.011, 0.28, 0.4, 0.24, 0, 6.38, 0.05, 0, 0.035, 0, 1, 1,
        ])
        return Self(bankRevision: 1, presets: [fallback],
                    presetColors: [PresetColor(name: "Verde", hex: "#66d88c")], controls: [], sections: [])
    }()
    func presetColor(_ index: Int) -> PresetColor { presetColors[presetColors.indices.contains(index) ? index : 0] }
}

struct BronzeSynth: Codable, Equatable, Sendable {
    static let displayName = "Bronze Synth"
    static var factoryValues: [Double] { BronzeCatSynthCatalog.shared.presets[0].values }
    var catPatch: [Double]
    var holdMs: Double
    // Fora do patch de 34 valores: arquivos antigos abrem com tudo ligado.
    var oscillatorsOff: [Bool]?
    var glideAuto: Bool?
    init() {
        let preset = BronzeCatSynthCatalog.shared.presets[0]
        self.init(catPatch: preset.values, holdMs: preset.holdMs)
    }
    init(catPatch: [Double], holdMs: Double = 0) {
        self.catPatch = catPatch
        self.holdMs = holdMs
    }
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        let saved = try c.decodeIfPresent([Double].self, forKey: .catPatch)
        catPatch = saved ?? Self.factoryValues
        holdMs = try c.decodeIfPresent(Double.self, forKey: .holdMs) ?? (saved == nil ? BronzeCatSynthCatalog.shared.presets[0].holdMs : 0)
        oscillatorsOff = try c.decodeIfPresent([Bool].self, forKey: .oscillatorsOff)
        glideAuto = try c.decodeIfPresent(Bool.self, forKey: .glideAuto)
        try validate()
    }
    func validate() throws {
        guard catPatch.count == 34, catPatch.allSatisfy(\.isFinite), holdMs.isFinite,
              (0...15000).contains(holdMs) else { throw BronzeSessionError.invalid }
        for (i, c) in BronzeCatSynthCatalog.shared.controls.enumerated() {
            guard (c.min...c.max).contains(catPatch[i]) else { throw BronzeSessionError.invalid }
        }
    }
    func oscillatorOn(_ index: Int) -> Bool { !(oscillatorsOff?.indices.contains(index) == true && oscillatorsOff![index]) }
    mutating func setOscillator(_ index: Int, on: Bool) {
        guard (0..<3).contains(index) else { return }
        var off = (0..<3).map { !oscillatorOn($0) }
        off[index] = !on
        oscillatorsOff = off.contains(true) ? off : nil
    }
    // CatSynth: bits 0..2 desligam OSC 1..3, bit 3 é o Glide Auto.
    var engineOptions: Int {
        (0..<3).reduce(glideAuto == true ? 8 : 0) { $0 | (oscillatorOn($1) ? 0 : 1 << $1) }
    }
    var envelope: BronzeEnvelope {
        BronzeEnvelope(attackMs: catPatch[18] * 1000, releaseMs: catPatch[21] * 1000, holdMs: holdMs,
                       decayMs: catPatch[19] * 1000, sustainDb: max(-60, 20 * log10(max(catPatch[20], 0.001))))
    }
    mutating func apply(_ e: BronzeEnvelope) {
        catPatch[18] = e.attackMs / 1000
        catPatch[19] = e.decayMs / 1000
        catPatch[20] = e.sustainDb <= -60 ? 0 : pow(10, e.sustainDb / 20)
        catPatch[21] = e.releaseMs / 1000
        holdMs = e.holdMs
    }
}

enum BronzePulseParameter: String, CaseIterable, Identifiable {
    case gate = "Gate", depth = "Depth", attack = "Attack", release = "Release", swing = "Swing"
    var id: String { rawValue }
    var definition: BronzeProcessorParameter {
        switch self {
        case .gate: return .init(rawValue, 0.05, 1, 0.5, .percent)
        case .depth: return .init(rawValue, 0, 1, 1, .percent)
        case .attack, .release: return .init(rawValue, 0.1, 100, 3, .milliseconds)
        case .swing: return .init(rawValue, 0, 0.75, 0, .percent)
        }
    }
}

struct BronzePulse: Codable, Equatable, Sendable {
    static let divisions = ["1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/32 T"]
    static let multipliers = [1.0, 0.5, 0.25, 0.125, 2.0 / 3, 1.0 / 3, 1.0 / 6, 1.0 / 12]
    var enabled = false
    var sync = true
    var division = 2
    var rateMs = 125.0
    var steps = 65535
    var length = 16
    var gate = 0.5
    var depth = 1.0
    var attack = 3.0
    var release = 3.0
    var swing = 0.0
    subscript(_ parameter: BronzePulseParameter) -> Double {
        get { switch parameter { case .gate: return gate; case .depth: return depth; case .attack: return attack; case .release: return release; case .swing: return swing } }
        set { switch parameter { case .gate: gate = newValue; case .depth: depth = newValue; case .attack: attack = newValue; case .release: release = newValue; case .swing: swing = newValue } }
    }
    func beatMultiplier(bpm: Double) -> Double { sync ? Self.multipliers[division] : rateMs * bpm / 60000 }
    func measureBeats(numerator: Int, denominator: Int) -> Double { sync ? Double(numerator) * 4 / Double(denominator) : 0 }
    func validate() throws {
        guard Self.divisions.indices.contains(division), (0...65535).contains(steps), (1...16).contains(length),
              rateMs.isFinite, (20...2000).contains(rateMs) else { throw BronzeSessionError.invalid }
        for parameter in BronzePulseParameter.allCases {
            let p = parameter.definition
            guard self[parameter].isFinite, (p.minimum...p.maximum).contains(self[parameter]) else { throw BronzeSessionError.invalid }
        }
    }
}

struct BronzeArpeggiator: Codable, Equatable, Sendable {
    static let modes = ["Up", "Down", "Up / Down", "Played", "Random"]
    var enabled = false
    var sync = true
    var mode = 0
    var division = 2
    var rateMs = 125.0
    var octaves = 1
    var gate = 0.72
    var swing = 0.0
    var autoFaderEnabled = false
    var autoFaderHalf = false
    var autoFaderDepthDb = 5.0
    func beatMultiplier(bpm: Double) -> Double { sync ? BronzePulse.multipliers[division] : rateMs * bpm / 60000 }
    func measureBeats(numerator: Int, denominator: Int) -> Double { Double(numerator) * 4 / Double(denominator) }
    func autoFaderBeats(numerator: Int, denominator: Int) -> Double {
        measureBeats(numerator: numerator, denominator: denominator) * (autoFaderHalf ? 0.5 : 1)
    }
    func validate(moduleIndex: Int) throws {
        guard moduleIndex != 6 || !enabled, Self.modes.indices.contains(mode),
              BronzePulse.divisions.indices.contains(division), (1...4).contains(octaves),
              rateMs.isFinite, (20...2000).contains(rateMs), gate.isFinite, (0.1...1).contains(gate),
              swing.isFinite, (0...0.75).contains(swing), autoFaderDepthDb.isFinite,
              (0...40).contains(autoFaderDepthDb) else { throw BronzeSessionError.invalid }
    }
}

// Posições (velocity de entrada) dos cinco pontos da curva. Fora do modo User
// a grade é fixa; no User cada ponto anda também na horizontal.
enum BronzeVelocityInputs {
    static let grid = [0, 32, 64, 96, 127]
    static func valid(_ inputs: [Int]?) -> Bool {
        guard let inputs else { return true }
        return inputs.count == 5 && inputs.allSatisfy({ (0...127).contains($0) }) && zip(inputs, inputs.dropFirst()).allSatisfy { $0 <= $1 }
    }
    // Arrasto de um ponto: fica entre os vizinhos, sem cruzar.
    static func moving(_ inputs: [Int]?, point: Int, to value: Int) -> [Int] {
        var next = inputs ?? grid
        let low = point == 0 ? 0 : next[point - 1], high = point == 4 ? 127 : next[point + 1]
        next[point] = min(high, max(low, value))
        return next
    }
}

/// Velocity Global: uma curva só (alturas e posições dos cinco pontos) para todos os módulos que
/// escolhem Global. Fica no workspace, fora dos presets: trocar de preset não muda a curva.
struct BronzeGlobalVelocityCurve: Codable, Equatable, Sendable {
    var curve = [0, 32, 64, 96, 127]
    var inputs: [Int]?
    func validate() throws {
        guard curve.count == 5, curve.allSatisfy({ (0...127).contains($0) }), BronzeVelocityInputs.valid(inputs) else {
            throw BronzeSessionError.invalid
        }
    }
}

/// Cópia da curva Global que o motor lê, de qualquer thread. Os módulos em Global tocam sempre com
/// ela, até os de presets salvos antes de a curva mudar.
final class BronzeGlobalVelocity: @unchecked Sendable {
    static let shared = BronzeGlobalVelocity()
    private let lock = NSLock()
    private var stored = BronzeGlobalVelocityCurve()
    var value: BronzeGlobalVelocityCurve {
        get { lock.lock(); defer { lock.unlock() }; return stored }
        set { lock.lock(); stored = newValue; lock.unlock() }
    }
}

// Release Noise: nos quatro primeiros módulos, só com pianos acústicos: Grand
// Piano e Upright, e na Premium só as faixas Grand Pianos e Upright.
enum BronzeReleaseNoise {
    /// Release Noise, Tuner e Low Cut: módulos normais (Mac 1-8, iPad 1-4).
    static func module(_ index: Int) -> Bool { BronzePlayerLayout.isNormal(index) }
    static let premiumCategoryID = "category-20"
    static let premiumSections: Set<String> = ["grand pianos", "grand piano", "upright"]
    static func accepts(categoryID: String, categoryName: String, section: String?) -> Bool {
        BronzePedalNoise.accepts(categoryID: categoryID, categoryName: categoryName, section: section)
    }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var fontKeys = Set<String>()
    static func setFontKeys(_ keys: Set<String>) { lock.lock(); fontKeys = keys; lock.unlock() }
    static func allows(fontKey: String?) -> Bool {
        guard let fontKey else { return false }
        lock.lock(); defer { lock.unlock() }
        return fontKeys.contains(fontKey)
    }
}

// Pedal Noise e Release Noise só existem em pianos acústicos: categorias
// Grand Piano e Upright e as seções Grand Pianos e Upright da Premium.
enum BronzePedalNoise {
    static let categoryIDs: Set<String> = ["category-01", "category-02"]
    static let categoryNames: Set<String> = ["grand piano", "grand pianos", "upright", "upright piano", "upright pianos"]
    static func accepts(categoryID: String, categoryName: String, section: String?) -> Bool {
        if categoryIDs.contains(categoryID) || categoryNames.contains(categoryName) { return true }
        guard categoryID == BronzeReleaseNoise.premiumCategoryID || categoryName == "premium" else { return false }
        return BronzeReleaseNoise.premiumSections.contains(section?.lowercased() ?? "")
    }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var fontKeys = Set<String>()
    static func setFontKeys(_ keys: Set<String>) { lock.lock(); fontKeys = keys; lock.unlock() }
    static func allows(fontKey: String?) -> Bool {
        guard let fontKey else { return false }
        lock.lock(); defer { lock.unlock() }
        return fontKeys.contains(fontKey)
    }
}

// Felt: o feltro do martelo, uma amostra fixa do app tocada junto com cada tecla.
// Vale onde há Pedal/Release Noise (Grand Piano e Upright, Pro e Premium) e também
// nos timbres da Premium > Especiales.
enum BronzeFelt {
    static func accepts(categoryID: String, categoryName: String, section: String?) -> Bool {
        if BronzePedalNoise.accepts(categoryID: categoryID, categoryName: categoryName, section: section) { return true }
        guard categoryID == BronzeReleaseNoise.premiumCategoryID || categoryName == "premium" else { return false }
        return section?.lowercased() == "especiales"
    }
    private static let lock = NSLock()
    nonisolated(unsafe) private static var fontKeys = Set<String>()
    static func setFontKeys(_ keys: Set<String>) { lock.lock(); fontKeys = keys; lock.unlock() }
    static func allows(fontKey: String?) -> Bool {
        guard let fontKey else { return false }
        lock.lock(); defer { lock.unlock() }
        return fontKeys.contains(fontKey)
    }
}

/// O que acontece ao tocar de novo a mesma tecla: só o módulo Organ usa o modo 1 (não soa nada enquanto o pedal
/// de sustain ainda segura a nota). Todos os timbres, inclusive os da categoria Organ da biblioteca, usam o
/// modo 2: polifonia de 4 por tecla; as batidas anteriores soam junto com a nova e, na quinta, a mais antiga desce em 300 ms.
enum BronzeSameKey {
    static let organModule = 1
    static let monoOnItself = 2
}

struct BronzeModulePerformance: Codable, Equatable, Sendable {
    var input = -1
    var lowNote = 0
    var highNote = 127
    var octave = 0
    var polyphony = 128
    var outputStart = 0
    var outputCount = 2
    var outputUsesDefault: Bool?
    var usesDefaultOutput: Bool { outputUsesDefault ?? (outputStart == 0 && outputCount == 2) }
    var mode = 0
    var sustain = true
    var modulation = true
    var noSens = false
    var dualMono = false
    var velocityCurve = [0, 32, 64, 96, 127]
    // Optional so older sessions retain their existing curve unchanged.
    var velocityMode: Int?
    var velocityUserCurve: [Int]?
    var velocityFixedValue: Int?
    // Pontos livres do modo User (nil = grade fixa) e a cópia guardada do User.
    var velocityInputs: [Int]?
    var velocityUserInputs: [Int]?
    // Ruído do pedal de sustain; só soa com Grand Piano ou Upright no módulo.
    var pedalNoise: Bool?
    // Volume do Pedal Noise em dB (nil = 0 dB, a gravação como está).
    var pedalNoiseDb: Double?
    static let pedalNoiseRange = -40.0...12.0
    /// Volume padrão enquanto o módulo não guarda um próprio (nil): Pedal Noise -21 dB,
    /// Release Noise -33 dB e Felt -14 dB.
    static let pedalNoiseDefaultDb = -21.0
    static let releaseNoiseDefaultDb = -33.0
    static let feltDefaultDb = -14.0
    // Release Noise: o barulho do abafador a cada note off, no volume que o
    // amplificador do timbre deu à nota. Mesma faixa e padrão do Pedal Noise.
    var releaseNoise: Bool?
    var releaseNoiseDb: Double?
    // Felt: ligado/desligado e volume (mesma faixa e padrão dos ruídos).
    var felt: Bool?
    var feltDb: Double?
    /// Re-pedaling: o pedal pisado prende a nota que ainda cai no release. Vem ligado (nil); só desligado fica salvo.
    var rePedaling: Bool?
    var rePedalingOn: Bool { rePedaling != false }
    /// PITCH do módulo (segurar o MOD): vem ligado (nil); só o desligado fica salvo.
    var pitchBend: Bool?
    var pitchBendOn: Bool { pitchBend != false }
    /// Pedal Noise, Release Noise e Felt seguem a mesma regra do Re-Pedaling: vêm ligados (nil) e só o
    /// desligado fica salvo. O timbre novo e o Reset voltam ao padrão (ligado).
    var pedalNoiseOn: Bool { pedalNoise != false }
    var releaseNoiseOn: Bool { releaseNoise != false }
    var feltOn: Bool { felt != false }
    // Amp: % do amplificador que segue o velocity. 0% = toda nota no mesmo
    // volume (o antigo No Sens), 50% = linear (padrão), 100% = curva SF2.
    // nil = padrão: 0% para quem tinha No Sens ligado, 50% para os outros.
    var noSensDepth: Int?
    static let ampDefaultDepth = 50
    var velocityDepth: Int { noSensDepth ?? (noSens ? 0 : Self.ampDefaultDepth) }
    mutating func setVelocityDepth(_ percent: Int) {
        let value = min(100, max(0, percent))
        noSens = value == 0
        noSensDepth = value == 0 || value == Self.ampDefaultDepth ? nil : value
    }
    // Curva do amplificador (tela do No Sens), nos mesmos modos do Velocity:
    // 0 Soft, 1 Middle, 2 Hard, 3 Fixed, 4 User. nil = Middle (linear).
    var ampCurve: [Int]?
    var ampMode: Int?
    var ampUserCurve: [Int]?
    var ampFixedValue: Int?
    var ampInputs: [Int]?
    var ampUserInputs: [Int]?
    var ampCurveValues: [Int] {
        get { ampCurve ?? BronzeVelocityInputs.grid }
        set { ampCurve = newValue == BronzeVelocityInputs.grid ? nil : newValue }
    }
    var velocityIgnoreAbove = 127
    /// Piso do Limite Velocity: a tecla mais fraca que isto não toca. nil = 0 (sem piso).
    var velocityIgnoreBelow: Int?
    var velocityFloor: Int { min(velocityIgnoreAbove, max(0, velocityIgnoreBelow ?? 0)) }
    mutating func setVelocityRange(low: Int, high: Int) {
        let top = min(127, max(0, high)), bottom = min(top, max(0, low))
        velocityIgnoreAbove = top
        velocityIgnoreBelow = bottom == 0 ? nil : bottom
    }
    var velocityCeiling = 127
    // Trs (Oct+/Oct- segurados): transposição em semitons, -12...12. nil = 0.
    var transpose: Int?
    // Tuner: afinação do timbre em semitons, -12...12, sem mudar a nota. nil = 0.
    var tuning: Double?
    // Low Cut do módulo em Hz (passa-altas 12 dB/oitava); nil = 20 Hz, desligado.
    var lowCutHz: Double?
    static let transposeRange = -12...12
    static let tuningDefinition = BronzeProcessorParameter("Tuner", -12, 12, 0, .semitones)
    static let lowCutDefinition = BronzeProcessorParameter("Low Cut", 20, 1000, 20, .frequency)
    static func lowCutText(_ hz: Double) -> String { hz <= 20.5 ? "Off" : lowCutDefinition.text(hz) }
    static func tuningText(_ semitones: Double) -> String { abs(semitones) < 0.005 ? "0 st" : String(format: "%+.2f st", semitones) }
    var transposeValue: Int { transpose ?? 0 }
    var tuningValue: Double { tuning ?? 0 }
    var lowCut: Double { lowCutHz ?? 20 }
    mutating func setTranspose(_ semitones: Int) {
        let value = min(Self.transposeRange.upperBound, max(Self.transposeRange.lowerBound, semitones))
        transpose = value == 0 ? nil : value
    }
    mutating func setTuning(_ semitones: Double) {
        guard semitones.isFinite else { return }
        let value = (min(12, max(-12, semitones)) * 100).rounded() / 100
        tuning = value == 0 ? nil : value
    }
    mutating func setLowCut(_ hz: Double) {
        guard hz.isFinite else { return }
        let value = min(1000, max(20, hz))
        lowCutHz = value <= 20.5 ? nil : value.rounded()
    }
    var modulationMode = 1
    var modulationRate = 6.85
    var modulationIntensity = 1.0
    var glideMs = 0.0
    var glideSync = false
    var portamento = false
    var glideVelocityGate = false
    var glideVelocityInverted = false
    var glideVelocityThreshold = 64
    func glideTime(bpm: Double) -> Double { glideSync ? (60000 / min(600, max(60, bpm.isFinite ? bpm : 120)).rounded()).rounded() : glideMs }
    /// Polifonia padrão: módulos de timbre 70 notas, Synth 128 e Organ 256. O usuário pode mudar na tela Config.
    static func defaultPolyphony(_ moduleIndex: Int) -> Int { moduleIndex == 6 ? 256 : moduleIndex == 7 ? 128 : 70 }
    /// Maior polifonia que a tela Config aceita: Organ 256, os demais 128.
    static func maximumPolyphony(_ moduleIndex: Int) -> Int { moduleIndex == 6 ? 256 : 128 }
    var routingValues: [Int] { [input, lowNote, highNote, octave, polyphony, outputStart, outputCount, mode] }
    static func initial(_ moduleIndex: Int) -> Self {
        var value = Self()
        // Key Range de fábrica de todos os módulos (Organ e Bronze Synth inclusos): A-1 a C7.
        value.lowNote = 21; value.highNote = 108
        value.polyphony = defaultPolyphony(moduleIndex)
        if moduleIndex == 6 { value.modulationMode = 4; value.noSens = true }
        return value
    }
    func rotarySpeed(forModulation value: Int, from slot: Int) -> Int? {
        guard modulation, modulationMode == 4, input == -1 || input == slot || slot == 3 else { return nil }
        return value >= 64 ? 2 : 1
    }
    /// Velocity Global (modo 5): a mesma curva em todos os módulos que escolhem Global.
    static let globalVelocityMode = 5
    /// Cópia do módulo em Global com a curva Global (para a tela e para salvar).
    func resolvingGlobalVelocity(_ global: BronzeGlobalVelocityCurve) -> Self {
        guard velocityMode == Self.globalVelocityMode else { return self }
        var next = self
        next.velocityCurve = global.curve
        next.velocityInputs = global.inputs
        return next
    }
    // No Fixed toda nota toca no mesmo valor, mesmo que a curva salva não esteja plana.
    // No Global vale a curva Global, não a cópia guardada no módulo.
    var engineVelocityCurve: [Int] {
        if velocityMode == Self.globalVelocityMode { return BronzeGlobalVelocity.shared.value.curve }
        return velocityMode == 3 ? Array(repeating: min(127, max(0, velocityFixedValue ?? velocityCurve.max() ?? 100)), count: 5) : velocityCurve
    }
    private var engineVelocityInputs: [Int] {
        if velocityMode == Self.globalVelocityMode { return BronzeGlobalVelocity.shared.value.inputs ?? BronzeVelocityInputs.grid }
        return velocityMode == 3 ? BronzeVelocityInputs.grid : velocityInputs ?? BronzeVelocityInputs.grid
    }
    var engineAmpCurve: [Int] {
        ampMode == 3 ? Array(repeating: min(127, max(0, ampFixedValue ?? ampCurveValues.max() ?? 100)), count: 5) : ampCurveValues
    }
    var velocityValues: [Int] { engineVelocityCurve + [velocityIgnoreAbove, velocityCeiling] }
    // Contrato do motor: alturas, Limite, Teto, posições, Pedal Noise, Amp, Release Noise, Felt, Same Key,
    // Re-Pedaling e o piso do Limite Velocity (posição 31).
    func engineVelocityValues(pedalNoise allowed: Bool, releaseNoise releaseAllowed: Bool = false,
                              felt feltAllowed: Bool = false, sameKeyMode: Int = 0) -> [Int] {
        velocityValues + engineVelocityInputs + [allowed && pedalNoiseOn ? 1 : 0,
            Int((pedalNoiseDb ?? Self.pedalNoiseDefaultDb).rounded()) + 60, min(100, max(0, velocityDepth))]
            + engineAmpCurve + (ampMode == 3 ? BronzeVelocityInputs.grid : ampInputs ?? BronzeVelocityInputs.grid)
            + [releaseAllowed && releaseNoiseOn ? 1 : 0, Int((releaseNoiseDb ?? Self.releaseNoiseDefaultDb).rounded()) + 60]
            + [feltAllowed && feltOn ? 1 : 0, Int((feltDb ?? Self.feltDefaultDb).rounded()) + 60]
            + [min(2, max(0, sameKeyMode)), rePedalingOn ? 1 : 0, velocityFloor, pitchBendOn ? 1 : 0]
    }
    func validate() throws {
        guard (-1...2).contains(input), (0...127).contains(lowNote), (lowNote...127).contains(highNote),
              (-3...3).contains(octave), (1...256).contains(polyphony), (0...31).contains(outputStart),
              (1...2).contains(outputCount), outputStart + outputCount <= 32, (0...2).contains(mode),
              velocityCurve.count == 5, velocityCurve.allSatisfy({ (0...127).contains($0) }),
              velocityMode.map({ (0...Self.globalVelocityMode).contains($0) }) ?? true,
              velocityUserCurve.map({ $0.count == 5 && $0.allSatisfy { (0...127).contains($0) } }) ?? true,
              velocityFixedValue.map({ (0...127).contains($0) }) ?? true,
              BronzeVelocityInputs.valid(velocityInputs), BronzeVelocityInputs.valid(velocityUserInputs),
              pedalNoiseDb.map { $0.isFinite && Self.pedalNoiseRange.contains($0) } ?? true,
              releaseNoiseDb.map { $0.isFinite && Self.pedalNoiseRange.contains($0) } ?? true,
              feltDb.map { $0.isFinite && Self.pedalNoiseRange.contains($0) } ?? true,
              noSensDepth.map { (0...100).contains($0) } ?? true,
              ampCurve.map({ $0.count == 5 && $0.allSatisfy { (0...127).contains($0) } }) ?? true,
              ampUserCurve.map({ $0.count == 5 && $0.allSatisfy { (0...127).contains($0) } }) ?? true,
              ampMode.map({ (0...4).contains($0) }) ?? true, ampFixedValue.map({ (0...127).contains($0) }) ?? true,
              BronzeVelocityInputs.valid(ampInputs), BronzeVelocityInputs.valid(ampUserInputs),
              (0...127).contains(velocityIgnoreAbove), (1...127).contains(velocityCeiling),
              velocityIgnoreBelow.map { (0...127).contains($0) } ?? true,
              transpose.map { Self.transposeRange.contains($0) } ?? true,
              tuning.map { $0.isFinite && (-12...12).contains($0) } ?? true,
              lowCutHz.map { $0.isFinite && (20...1000).contains($0) } ?? true,
              (0...4).contains(modulationMode), modulationRate.isFinite, (0.1...20).contains(modulationRate),
              modulationIntensity.isFinite, (0...1).contains(modulationIntensity),
              glideMs.isFinite, (0...5000).contains(glideMs), (0...127).contains(glideVelocityThreshold)
        else { throw BronzeSessionError.invalid }
    }
}

enum BronzeToneParameter: String, CaseIterable, Identifiable {
    case cutoff = "Cutoff", gain = "Gain", attack = "Attack", decay = "Decay", sustain = "Sustain", release = "Release", depth = "Depth"
    var id: String { rawValue }
    var index: Int { Self.allCases.firstIndex(of: self)! }
    /// Bronze B3 (6) não tem o Gain interno: o volume dele é só o do fader.
    static func moduleHasGain(_ module: Int) -> Bool { module != 6 }
    var definition: BronzeProcessorParameter {
        switch self {
        case .cutoff: return .init(rawValue, 20, 20000, 20000, .frequency)
        case .gain: return .init(rawValue, -36, 12, 0, .decibels)
        case .attack: return .init(rawValue, 0, 15000, 5, .milliseconds)
        case .decay, .release: return .init(rawValue, 0, 25000, 200, .milliseconds)
        case .sustain: return .init(rawValue, 0, 1, 1, .percent)
        case .depth: return .init(rawValue, 0, 8, 4, .octaves)
        }
    }
}

struct BronzeTone: Codable, Equatable, Sendable {
    var enabled = false
    var type = 0
    var values = BronzeToneParameter.allCases.map { $0.definition.initial }
    var velocity = [127, 127, 127, 127, 127]
    var envelopeEnabled = false
    // Optional fields preserve existing sessions and their original filter curve.
    var velocityEnabled: Bool?
    var velocityCutoffHz: Double?
    var velocityMode: Int?
    var velocityUserCurve: [Int]?
    var velocityFixedValue: Int?
    var velocityInputs: [Int]?
    var velocityUserInputs: [Int]?
    // Limiter/Clipper logo depois do Gain, teto fixo em -0.1 dBFS.
    var gainLimiterEnabled: Bool?
    var engineVelocity: [Int] {
        guard let velocityEnabled else { return velocity }
        guard velocityEnabled else { return Array(repeating: 127, count: 5) }
        let top = self[.cutoff], floor = min(top, velocityCutoffHz ?? 100)
        let span = log(top / 20)
        return velocity.map { point in
            guard span > 0 else { return 127 }
            let frequency = floor * pow(top / floor, Double(point) / 127)
            return min(127, max(0, Int((127 * log(frequency / 20) / span).rounded())))
        }
    }
    subscript(_ parameter: BronzeToneParameter) -> Double {
        get { values[parameter.index] }
        set { values[parameter.index] = newValue }
    }
    func validate(moduleIndex: Int) throws {
        guard moduleIndex != 6 || !enabled, (0...3).contains(type), values.count == 7,
              velocity.count == 5, velocity.allSatisfy({ (0...127).contains($0) }) else { throw BronzeSessionError.invalid }
        if let hz = velocityCutoffHz, !hz.isFinite || !(20...20000).contains(hz) { throw BronzeSessionError.invalid }
        if let mode = velocityMode, !(0...4).contains(mode) { throw BronzeSessionError.invalid }
        if let fixed = velocityFixedValue, !(0...127).contains(fixed) { throw BronzeSessionError.invalid }
        if let points = velocityUserCurve, points.count != 5 || !points.allSatisfy({ (0...127).contains($0) }) { throw BronzeSessionError.invalid }
        guard BronzeVelocityInputs.valid(velocityInputs), BronzeVelocityInputs.valid(velocityUserInputs) else { throw BronzeSessionError.invalid }
        for parameter in BronzeToneParameter.allCases {
            let p = parameter.definition
            guard self[parameter].isFinite, (p.minimum...p.maximum).contains(self[parameter]) else { throw BronzeSessionError.invalid }
        }
    }
}

// Independent parameter snapshots keep Default and User reversible without
// copying SF2 paths, preset selection, module power or faders.
struct BronzeModuleSettings: Codable, Equatable, Sendable {
    var envelope: BronzeEnvelope
    var equalizer: BronzeEqualizer
    var reverb: BronzeReverb
    var delay: BronzeDelay
    var soundEffects: BronzeSoundEffects?
    var pulse: BronzePulse?
    var arpeggiator: BronzeArpeggiator?
    var performance: BronzeModulePerformance?
    var tone: BronzeTone?
    init(_ module: BronzeModuleSnapshot) {
        envelope = module.envelope
        equalizer = module.equalizer
        reverb = module.reverb
        delay = module.delay
        soundEffects = module.soundEffects
        pulse = module.pulse
        arpeggiator = module.arpeggiator
        performance = module.performance
        tone = module.tone
    }
    func applying(to module: BronzeModuleSnapshot) -> BronzeModuleSnapshot {
        var result = module
        result.envelope = envelope
        result.equalizer = equalizer
        result.reverb = reverb
        result.delay = delay
        result.soundEffects = soundEffects
        result.pulse = pulse
        result.arpeggiator = arpeggiator
        result.performance = performance
        result.tone = tone
        // Routing and the playable range belong to the module strip.
        if let original = module.performance {
            result.performance?.input = original.input
            result.performance?.outputStart = original.outputStart
            result.performance?.outputCount = original.outputCount
            result.performance?.outputUsesDefault = original.outputUsesDefault
            result.performance?.dualMono = original.dualMono
            result.performance?.sustain = original.sustain
            result.performance?.modulation = original.modulation
            result.performance?.lowNote = original.lowNote
            result.performance?.highNote = original.highNote
            result.performance?.octave = original.octave
            // O volume de Pedal Noise, Release Noise e Felt é do módulo: trocar de timbre, ou restaurar
            // uma página, não mexe nele. O ON/OFF dos quatro (Re-Pedaling incluso) segue o resto do
            // Settings e volta ao padrão do timbre (ligado).
            result.performance?.pedalNoiseDb = original.pedalNoiseDb
            result.performance?.releaseNoiseDb = original.releaseNoiseDb
            result.performance?.feltDb = original.feltDb
        }
        return result
    }
    private struct FactoryEntry: Decodable {
        let apple: BronzeModuleSettings
        let organ: FactoryOrgan?
    }
    struct FactoryOrgan: Decodable {
        let drawbars: [Int]
        let rotary: BronzeOrganRotary
        let cabinet: Bool
    }
    static var factoryOrgan: FactoryOrgan {
        factoryBank["organ"]?.organ ?? FactoryOrgan(drawbars: [8, 8, 8, 0, 0, 0, 0, 0, 0], rotary: .init(), cabinet: true)
    }
    private static let factoryBank: [String: FactoryEntry] = {
        guard let url = Bundle.main.url(forResource: "ModuleFactory", withExtension: "json"),
              let data = try? Data(contentsOf: url),
              let bank = try? JSONDecoder().decode([String: FactoryEntry].self, from: data) else { return [:] }
        return bank
    }()
    static func factory(_ index: Int) -> Self {
        // O Bronze Synth (7) tem entrada própria: a configuração de fábrica e
        // do Reset é a que foi ajustada no Mac (efeitos desligados, 64 vozes).
        if let settings = factoryBank[index == 7 ? "synth" : index == 6 ? "organ" : "instrument"]?.apple { return settings }
        var module = BronzeModuleSnapshot()
        module.performance = BronzeModulePerformance.initial(index)
        module.performance?.modulationMode = index == 6 ? 4 : 0
        module.equalizer.enabled = index != 6
        module.reverb.enabled = index != 6
        module.reverb.mixes = Array(repeating: 0.5, count: BronzeReverb.names.count)
        module.pulse = BronzePulse()
        module.pulse?.enabled = index != 6
        return Self(module)
    }
    func validate(index: Int) throws {
        try envelope.validate(); try equalizer.validate(); try reverb.validate(); try delay.validate()
        try soundEffects?.validate(moduleIndex: index); try pulse?.validate()
        try arpeggiator?.validate(moduleIndex: index); try performance?.validate(); try tone?.validate(moduleIndex: index)
    }
}

// Session and bank files store unity (0 dB) as 1, the top of the travel.
enum BronzeModuleGain {
    static let maximumDB = 0.0
    static let maximumValue = (36 + maximumDB) / 36
    static func decibels(_ value: Double) -> Double { value <= 0 ? -90 : 36 * value - 36 }
    static func value(decibels: Double) -> Double { min(maximumValue, max(0, (decibels + 36) / 36)) }
}

// O fader já foi até +6 dB: o que foi salvo acima de 0 dB abre em 0 dB.
@propertyWrapper
struct BronzeSavedFader: Codable, Equatable, Sendable {
    var wrappedValue: Double
    init(wrappedValue: Double) { self.wrappedValue = wrappedValue }
    init(from decoder: Decoder) throws {
        wrappedValue = min(BronzeModuleGain.maximumValue, try decoder.singleValueContainer().decode(Double.self))
    }
    func encode(to encoder: Encoder) throws {
        var container = encoder.singleValueContainer()
        try container.encode(wrappedValue)
    }
}

struct BronzeModuleSnapshot: Codable, Equatable, Sendable {
    // Older snapshots also stored a mode and alternate settings. The active values
    // were always serialized below, so both old modes restore the sound as played.
    // Relative UUID/file.sf2; absolute sandbox paths change after reinstall/update.
    var soundFontKey: String?
    var enabled = false
    @BronzeSavedFader var fader = 1.0
    var envelope = BronzeEnvelope()
    var equalizer = BronzeEqualizer()
    var reverb = BronzeReverb()
    var delay = BronzeDelay()
    // Optional extension: sessions created before this editor retain neutral defaults.
    var soundEffects: BronzeSoundEffects?
    var synth: BronzeSynth?
    var pulse: BronzePulse?
    var arpeggiator: BronzeArpeggiator?
    var performance: BronzeModulePerformance?
    var tone: BronzeTone?
    /// Vocoder no módulo; com um timbre da biblioteca junto, a voz molda o som dele.
    var vocoder: BronzeVocoder?

    mutating func useFactorySynth() {
        let sound = BronzeSynth()
        synth = sound
        envelope = sound.envelope
    }

    static var defaults: [Self] {
        (0..<BronzePlayerLayout.moduleCount).map { index in
            var module = BronzeModuleSettings.factory(index).applying(to: Self())
            if index == 7 { module.useFactorySynth() }
            // Todos os módulos nascem na faixa A-1 a C7.
            module.performance?.lowNote = 21; module.performance?.highNote = 108
            module.enabled = index == 6
            return module
        }
    }
}

struct BronzePresetSlot: Codable, Equatable, Sendable {
    var name = "Empty"
    var color = 0
    var modules: [BronzeModuleSnapshot]?
    var faderMappings: [String: BronzeCCMapping]?
}

extension BronzePresetSlot {
    // Presets de antes do Mac com 10 módulos tinham 8 posições: as que faltam
    // nascem vazias.
    init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        name = try values.decodeIfPresent(String.self, forKey: .name) ?? "Empty"
        color = try values.decodeIfPresent(Int.self, forKey: .color) ?? 0
        modules = try values.decodeIfPresent([BronzeModuleSnapshot].self, forKey: .modules).map(BronzeModuleSnapshot.filled)
        faderMappings = try values.decodeIfPresent([String: BronzeCCMapping].self, forKey: .faderMappings)
    }
}

extension BronzeModuleSnapshot {
    /// Completa listas antigas de 8 módulos até as 10 posições, com os
    /// módulos novos desligados e na configuração de fábrica.
    static func filled(_ modules: [Self]) -> [Self] {
        guard modules.count < BronzePlayerLayout.moduleCount else { return rangedMacModules(modules) }
        return rangedMacModules(modules) + defaults[modules.count...].map { module in
            var empty = module; empty.enabled = false
            // Mesma faixa dos outros módulos: A-1 a C7.
            empty.performance?.lowNote = 21; empty.performance?.highNote = 108
            return empty
        }
    }

    /// Módulos ainda com a faixa cheia de fábrica antiga (C-2 a G8) passam para a
    /// faixa padrão A-1 a C7, que é a de todos os módulos.
    static func rangedMacModules(_ modules: [Self]) -> [Self] {
        var result = modules
        for index in result.indices {
            let performance = result[index].performance ?? BronzeModulePerformance.initial(index)
            guard performance.lowNote == 0, performance.highNote == 127 else { continue }
            result[index].performance = performance
            result[index].performance?.lowNote = 21; result[index].performance?.highNote = 108
        }
        return result
    }
}

struct BronzeBankClipboard {
    let source: Int
    let name: String
    let faders: BronzeBankFaders
    let slots: [BronzePresetSlot]
}

struct BronzeOrganRotary: Codable, Equatable, Sendable {
    var speed = 1
    var slowHz = 1.12
    var fastHz = 7.75
    var rampSeconds = 1.2
    var depth = 1.0
    func validate() throws {
        guard (0...2).contains(speed), slowHz.isFinite, (0.2...2).contains(slowHz),
              fastHz.isFinite, (2...10).contains(fastHz), rampSeconds.isFinite,
              (0.1...10).contains(rampSeconds), depth.isFinite, (0...1).contains(depth) else { throw BronzeSessionError.invalid }
    }
}

enum BronzePlayerLayout {
    static let mobile = true
    // Posições do motor: 0-5, 8 e 9 são timbres (SF2), 6 é o Organ e 7 o Synth.
    // Mac e iPad mostram 8 módulos normais + Organ (9) + Synth (10); o iPhone e
    // o celular Android mostram 4 + Organ + Synth. Sessão, presets e backup
    // guardam as 10 posições em todos.
    static let moduleCount = 10
    static let tenModules: Bool = {
        #if targetEnvironment(macCatalyst)
        return true
        #elseif canImport(UIKit)
        return UIDevice.current.userInterfaceIdiom != .phone
        #else
        return false
        #endif
    }()
    static let moduleIDs = tenModules ? [0, 1, 2, 3, 4, 5, 8, 9, 6, 7] : [0, 1, 2, 3, 6, 7]
    static let normalModuleIDs = moduleIDs.filter { $0 != 6 && $0 != 7 }
    /// Módulo normal visível neste aparelho (Mac e iPad: 8, iPhone: 4).
    static func isNormal(_ index: Int) -> Bool { normalModuleIDs.contains(index) }
    /// Posição de timbre SF2, visível ou não.
    static func isSampleModule(_ index: Int) -> Bool { (0..<moduleCount).contains(index) && index != 6 && index != 7 }
    /// Módulos que o celular não lê (5 a 8 na tela de 10 módulos).
    static let macOnlyModuleIDs = [4, 5, 8, 9]
    static let bankCount = 4
    static let slotsPerBank = 16
    static let columns = slotsPerBank / 2
    static let fxBankCount = 8
    // Saved presets use sixteen positions per bank in existing projects.
    static func containsPreset(_ id: Int) -> Bool {
        id >= 0 && id / 16 < bankCount && id % 16 < slotsPerBank
    }
    static func moduleNumber(_ id: Int) -> Int { (moduleIDs.firstIndex(of: id) ?? id) + 1 }
}

struct BronzeNativeSession: Codable, Equatable, Sendable {
    var synthBankRevision: Int? = BronzeCatSynthCatalog.shared.bankRevision
    var workspace: BronzeUserWorkspace?
    var modules = BronzeModuleSnapshot.defaults
    var presets = (0..<96).map { BronzePresetSlot(color: $0 % 8) }
    var bank = 0
    var activePreset: Int?
    var selectedModule = 0
    var soloModule: Int?
    // Organ performance state is global, deliberately outside preset slots.
    var organDrawbars = BronzeModuleSettings.factoryOrgan.drawbars
    // Bronze B3 de dois manuais (opcionais: sessões antigas não têm). Lower fechado e os dois no dispositivo do módulo.
    var organLowerDrawbars: [Int]?
    var organUpperInput: Int?
    var organLowerInput: Int?
    var organRotaryFast = BronzeModuleSettings.factoryOrgan.rotary.speed == 2
    var organRotary: BronzeOrganRotary? = BronzeModuleSettings.factoryOrgan.rotary
    var organCabinetEnabled = BronzeModuleSettings.factoryOrgan.cabinet
    var tempo = 120.0
    var clickSound = 1
    var metronomeAccent: Bool?
    var metronomeDoubleTime: Bool?
    var loopClickEnabled: Bool?
    var numerator = 4
    var denominator = 4
    var padBank = 0
    var padLow = 0.0
    var padHigh = 1.0
    var loopID: Int?

    mutating func updateSynthBankIfNeeded() -> Bool {
        let revision = BronzeCatSynthCatalog.shared.bankRevision
        guard (synthBankRevision ?? 0) < revision else { return false }
        workspace?.synthPresets = BronzeUserWorkspace.factorySynthPresets
        workspace?.activeSynthPreset = 0
        if modules.indices.contains(7) { modules[7].useFactorySynth() }
        for index in presets.indices where presets[index].modules?.indices.contains(7) == true {
            presets[index].modules?[7].useFactorySynth()
        }
        synthBankRevision = revision
        return true
    }

    mutating func prepareForPlayer() {
        guard BronzePlayerLayout.mobile else { return }
        if bank >= BronzePlayerLayout.bankCount { bank = 0 }
        if let slot = activePreset, !BronzePlayerLayout.containsPreset(slot) { activePreset = nil }
        if !BronzePlayerLayout.moduleIDs.contains(selectedModule) { selectedModule = 0 }
        if let id = soloModule, !BronzePlayerLayout.moduleIDs.contains(id) { soloModule = nil }
        loopID = nil
        workspace?.prepareForPlayer()
    }

    func validate() throws {
        try workspace?.validate()
        try organRotary?.validate()
        guard presets.count == 96, (0..<6).contains(bank),
              (0..<BronzePlayerLayout.moduleCount).contains(selectedModule),
              soloModule.map({ (0..<BronzePlayerLayout.moduleCount).contains($0) }) ?? true,
              activePreset.map({ (0..<96).contains($0) }) ?? true,
              organDrawbars.count == 9, organDrawbars.allSatisfy({ (0...8).contains($0) }),
              organLowerDrawbars.map({ $0.count == 9 && $0.allSatisfy({ (0...8).contains($0) }) }) ?? true,
              organUpperInput.map({ (-2...2).contains($0) }) ?? true, organLowerInput.map({ (-2...2).contains($0) }) ?? true,
              tempo.isFinite, (60...300).contains(tempo), (1...5).contains(clickSound),
              (1...16).contains(numerator), (1...16).contains(denominator),
              (0..<2).contains(padBank), padLow.isFinite, (0...1).contains(padLow),
              padHigh.isFinite, (0...1).contains(padHigh),
              loopID.map({ (1...3).contains($0) }) ?? true else { throw BronzeSessionError.invalid }
        try Self.validateModules(modules)
        for preset in presets {
            guard !preset.name.isEmpty, preset.name.count <= 40, (0..<16).contains(preset.color) else {
                throw BronzeSessionError.invalid
            }
            if let modules = preset.modules { try Self.validateModules(modules) }
            if let mappings = preset.faderMappings, !mappings.isEmpty {
                guard mappings.keys.allSatisfy(BronzeMIDITarget.isPresetScoped) else { throw BronzeSessionError.invalid }
                try BronzeMIDISettings(controls: mappings).validate()
            }
        }
    }

    static func validateModules(_ modules: [BronzeModuleSnapshot]) throws {
        guard modules.count == BronzePlayerLayout.moduleCount else { throw BronzeSessionError.invalid }
        for (index, module) in modules.enumerated() {
            guard module.fader.isFinite, (0...BronzeModuleGain.maximumValue).contains(module.fader) else { throw BronzeSessionError.invalid }
            try module.envelope.validate()
            try module.equalizer.validate()
            try module.reverb.validate()
            try module.delay.validate()
            try module.soundEffects?.validate(moduleIndex: index)
            try module.pulse?.validate()
            try module.arpeggiator?.validate(moduleIndex: index)
            try module.performance?.validate()
            try module.tone?.validate(moduleIndex: index)
            if let synth = module.synth {
                guard index == 7 else { throw BronzeSessionError.invalid }
                try synth.validate()
            }
            if let vocoder = module.vocoder {
                guard BronzePlayerLayout.isNormal(index) else { throw BronzeSessionError.invalid }
                try vocoder.synth?.validate()
            }
            if let key = module.soundFontKey {
                guard BronzePlayerLayout.isSampleModule(index) else { throw BronzeSessionError.invalid }
                try BronzeSessionStore.validateSoundFontKey(key)
            }
        }
    }
}

enum BronzeSessionError: LocalizedError {
    case invalid
    var errorDescription: String? { "A sessão nativa contém dados inválidos. O arquivo original foi preservado." }
}

struct BronzeSessionStore: Sendable {
    let directory: URL
    var sessionURL: URL { directory.appendingPathComponent("native-session.json") }
    var soundFontDirectory: URL { directory.appendingPathComponent("UserSoundFonts", isDirectory: true) }

    static func applicationStore() throws -> Self {
        let root = try BronzeSharedStorage.applicationSupportDirectory()
        #if DEBUG && (targetEnvironment(simulator) || targetEnvironment(macCatalyst))
        if ProcessInfo.processInfo.environment["BRONZE_UI_TEST"] == "1" {
            return Self(directory: root.appendingPathComponent("BronzeKeysUITests", isDirectory: true))
        }
        #endif
        return Self(directory: root.appendingPathComponent("BronzeKeys", isDirectory: true))
    }

    static func soundFontIdentity(_ url: URL) -> String {
        url.deletingLastPathComponent().lastPathComponent + "/" + url.lastPathComponent
    }

    static func validateSoundFontKey(_ key: String) throws {
        let parts = key.split(separator: "/", omittingEmptySubsequences: false)
        guard parts.count == 2, UUID(uuidString: String(parts[0])) != nil,
              !parts[1].isEmpty, !key.contains("\\"), !key.contains(":"), !key.contains("\0"),
              String(parts[1]).lowercased().hasSuffix(".sf2") else { throw BronzeSessionError.invalid }
    }

    func soundFontURL(for key: String) throws -> URL {
        try Self.validateSoundFontKey(key)
        let root = soundFontDirectory.resolvingSymlinksInPath().standardizedFileURL
        let url = soundFontDirectory.appendingPathComponent(key).resolvingSymlinksInPath().standardizedFileURL
        guard url.path.hasPrefix(root.path + "/") else { throw BronzeSessionError.invalid }
        return url
    }

    func load() throws -> BronzeNativeSession? {
        let data: Data
        do { data = try Data(contentsOf: sessionURL) }
        catch let error as CocoaError where error.code == .fileReadNoSuchFile { return nil }
        var session = try JSONDecoder().decode(BronzeNativeSession.self, from: data)
        session.modules = BronzeModuleSnapshot.filled(session.modules)
        let updatedSynth = session.updateSynthBankIfNeeded()
        try session.validate()
        session.prepareForPlayer()
        if updatedSynth { try save(session) }
        return session
    }

    func save(_ session: BronzeNativeSession) throws {
        try session.validate()
        let data = try JSONEncoder().encode(session)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        try data.write(to: sessionURL, options: .atomic)
    }
}

// Same response calculation as the original EQ graph; display follows the DSP settings.
extension BronzeEQBand {
    func responseDb(at frequency: Double, sampleRate: Double = 48000) -> Double {
        if isCut {
            let stages = min(8, max(1, cutStages))
            let center = min(sampleRate * 0.45, self.frequency)
            let x = tan(.pi * frequency / sampleRate) / tan(.pi * center / sampleRate)
            let ratio = type == 0 ? 1 / x : x
            if stages == 8 && ratio > 1 { return -240 }
            let base = stages == 8 ? 0 : -10 * log10(1 + pow(ratio, Double(4 * stages)))
            let neutral = 1 / (2 * cos(.pi / Double(4 * stages)))
            let q = min(12, max(0.1, neutral * quality / 0.7071))
            let real = 1 - x * x
            return base + 20 * log10(hypot(real, x / neutral) / hypot(real, x / q))
        }
        let w = 2 * Double.pi * frequency / sampleRate
        let center = 2 * Double.pi * min(sampleRate * 0.49, self.frequency) / sampleRate
        let a = pow(10, gain / 40), c = cos(center), alpha = sin(center) / (2 * quality)
        var b0 = 1 + alpha * a, b1 = -2 * c, b2 = 1 - alpha * a
        var a0 = 1 + alpha / a, a1 = -2 * c, a2 = 1 - alpha / a
        if type == 1 || type == 3 {
            let slope = min(1, max(0.1, quality))
            let t = sqrt(a) * sin(center) * sqrt((a + 1 / a) * (1 / slope - 1) + 2) / max(1, quality)
            if type == 1 {
                b0 = a * ((a + 1) - (a - 1) * c + t); b1 = 2 * a * ((a - 1) - (a + 1) * c); b2 = a * ((a + 1) - (a - 1) * c - t)
                a0 = (a + 1) + (a - 1) * c + t; a1 = -2 * ((a - 1) + (a + 1) * c); a2 = (a + 1) + (a - 1) * c - t
            } else {
                b0 = a * ((a + 1) + (a - 1) * c + t); b1 = -2 * a * ((a - 1) + (a + 1) * c); b2 = a * ((a + 1) + (a - 1) * c - t)
                a0 = (a + 1) - (a - 1) * c + t; a1 = 2 * ((a - 1) - (a + 1) * c); a2 = (a + 1) - (a - 1) * c - t
            }
        }
        let numerator = hypot(b0 + b1 * cos(w) + b2 * cos(2 * w), -b1 * sin(w) - b2 * sin(2 * w))
        let denominator = hypot(a0 + a1 * cos(w) + a2 * cos(2 * w), -a1 * sin(w) - a2 * sin(2 * w))
        return 20 * log10(max(1e-8, numerator / max(1e-8, denominator)))
    }
}

struct BronzeAudioRouteOption: Equatable {
    let start: Int
    let count: Int
    var title: String { count == 2 ? "\(start + 1) + \(start + 2)" : "\(start + 1) · Mono" }
    static func available(channels: Int) -> [Self] {
        let count = max(1, min(32, channels))
        return stride(from: 0, to: count - 1, by: 2).map { Self(start: $0, count: 2) }
            + (0..<count).map { Self(start: $0, count: 1) }
    }
}

// Display-only ballistics shared by the small bus meters and module faders.
// Matches Android's fast attack / 3 dB release per 30 Hz frame, independent of
// delayed UI frames. It never changes audio gain or MIDI velocity.
/// Visual state only: never sends a second note to the audio engine.
struct BronzeMIDIKeyboardState {
    private struct Source: Hashable { let device: String; let channel: Int }
    private var held: [Source: Set<Int>] = [:]
    var notes: Set<Int> { held.values.reduce(into: Set<Int>()) { $0.formUnion($1) } }
    func notes(forDevice device: String) -> Set<Int> {
        held.filter { $0.key.device == device }.values.reduce(into: Set<Int>()) { $0.formUnion($1) }
    }

    mutating func receive(device: String, channel: Int, note: Int, velocity: Int) {
        // Channel 10 belongs to Pads/FX, as in the web keyboard.
        guard (1...16).contains(channel), channel != 10, (0...127).contains(note) else { return }
        let source = Source(device: device, channel: channel)
        if velocity > 0 { held[source, default: []].insert(note) }
        else {
            held[source]?.remove(note)
            if held[source]?.isEmpty == true { held.removeValue(forKey: source) }
        }
    }
    mutating func clear(device: String, channel: Int) {
        held.removeValue(forKey: Source(device: device, channel: channel))
    }
    mutating func clear() { held.removeAll() }
}

enum BronzeMeterDisplay {
    static func smooth(peak: Double, previous: Double, elapsed: Double) -> Double {
        let input = peak.isFinite ? max(0, peak) : 0
        let old = previous.isFinite ? max(0, previous) : 0
        let dt = elapsed.isFinite ? min(1, max(0, elapsed)) : 1.0 / 30
        // Web mobile: 3 dB per 90 ms. Keep that release speed at any UI frame rate.
        let releaseDbPerSecond = 3.0 / 0.09
        let value = max(input, old * pow(10, -releaseDbPerSecond * dt / 20))
        return value < pow(10, -90.0 / 20) ? 0 : value
    }
    static func position(peak: Double) -> Double {
        guard peak.isFinite, peak > 0 else { return 0 }
        let db = min(0, max(-90, 20 * log10(peak)))
        let points: [(db: Double, position: Double)] = [(-90, 0), (-60, 0.06), (-36, 0.18), (-18, 0.37), (-9, 0.65), (0, 1)]
        for i in 1..<points.count where db <= points[i].db {
            let a = points[i - 1], b = points[i]
            return a.position + (db - a.db) / (b.db - a.db) * (b.position - a.position)
        }
        return 1
    }
}

/// Ajustes do Vocoder de um módulo. Vão no preset, nos favoritos e no backup.
struct BronzeVocoder: Codable, Equatable, Sendable {
    var bands = 32
    /// 0 Saw, 1 Pulse, 2 um preset do Bronze Synth, 3 o timbre da biblioteca que está no módulo,
    /// 4 em diante os timbres prontos (mesma ordem do motor).
    var carrier = BronzeVocoderTimbre.classic.carrier
    /// Preset escolhido (só para mostrar o nome) e o som dele, guardado junto.
    var synthPreset = 0
    var synth: BronzeSynth?
    var voice = BronzeVocoderParameter.voice.definition.initial
    var formant = BronzeVocoderParameter.formant.definition.initial
    var attack = BronzeVocoderParameter.attack.definition.initial
    var release = BronzeVocoderParameter.release.definition.initial
    var consonants = BronzeVocoderParameter.consonants.definition.initial
    var mix = BronzeVocoderParameter.mix.definition.initial
    var gate = BronzeVocoderParameter.gate.definition.initial
    var ensemble = BronzeVocoderParameter.ensemble.definition.initial
    var isolate = false

    static let displayName = "Vocoder"
    static let color: UInt32 = 0xd62f2f
    static let gateOff = -80.0
    static let synthCarrier = 2, libraryCarrier = 3

    init() {}
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        bands = (try c.decodeIfPresent(Int.self, forKey: .bands) ?? 32) <= 16 ? 16 : 32
        let classic = BronzeVocoderTimbre.classic.carrier
        let saved = try c.decodeIfPresent(Int.self, forKey: .carrier) ?? classic
        carrier = (0...13).contains(saved) ? saved : classic
        isolate = try c.decodeIfPresent(Bool.self, forKey: .isolate) ?? false
        synthPreset = max(0, try c.decodeIfPresent(Int.self, forKey: .synthPreset) ?? 0)
        synth = try c.decodeIfPresent(BronzeSynth.self, forKey: .synth)
        if carrier == Self.synthCarrier && synth == nil { carrier = classic }
        let keys: [(BronzeVocoderParameter, CodingKeys)] = [(.voice, .voice), (.formant, .formant), (.attack, .attack),
            (.release, .release), (.consonants, .consonants), (.mix, .mix), (.gate, .gate), (.ensemble, .ensemble)]
        for (parameter, key) in keys {
            if let value = try c.decodeIfPresent(Double.self, forKey: key), value.isFinite { self[parameter] = value }
        }
    }
    subscript(parameter: BronzeVocoderParameter) -> Double {
        get {
            switch parameter {
            case .voice: return voice
            case .formant: return formant
            case .attack: return attack
            case .release: return release
            case .consonants: return consonants
            case .mix: return mix
            case .gate: return gate
            case .ensemble: return ensemble
            }
        }
        set {
            let value = min(parameter.definition.maximum, max(parameter.definition.minimum, newValue))
            switch parameter {
            case .voice: voice = value
            case .formant: formant = value
            case .attack: attack = value
            case .release: release = value
            case .consonants: consonants = value
            case .mix: mix = value
            case .gate: gate = value
            case .ensemble: ensemble = value
            }
        }
    }
    func text(_ parameter: BronzeVocoderParameter) -> String { parameter.text(self[parameter]) }

    /// Timbre pronto: troca a onda e os knobs que fazem o som dele. Voz, Gate, Mix e Isolador ficam como estão.
    mutating func apply(_ timbre: BronzeVocoderTimbre) {
        carrier = timbre.carrier; bands = timbre.bands
        self[.formant] = timbre.formant; self[.attack] = timbre.attack; self[.release] = timbre.release
        self[.consonants] = timbre.consonants; self[.ensemble] = timbre.ensemble
    }
}

struct BronzeVocoderTimbre: Sendable {
    let name: String
    let carrier: Int
    let bands: Int
    let formant, attack, release, consonants, ensemble: Double

    static let classic = Self(name: "Clássico", carrier: 4, bands: 32, formant: 0, attack: 4, release: 28, consonants: 0.5, ensemble: 0.6)
    static let all: [Self] = [
        classic,
        .init(name: "Coral", carrier: 5, bands: 32, formant: 0, attack: 12, release: 70, consonants: 0.3, ensemble: 0.9),
        .init(name: "Cordas", carrier: 6, bands: 32, formant: 0, attack: 8, release: 90, consonants: 0.35, ensemble: 1),
        .init(name: "Eletro", carrier: 7, bands: 16, formant: 0, attack: 2, release: 22, consonants: 0.6, ensemble: 0.15),
        .init(name: "Talk Box", carrier: 8, bands: 32, formant: 0, attack: 2, release: 18, consonants: 0.4, ensemble: 0),
        .init(name: "Robô", carrier: 9, bands: 16, formant: 0, attack: 1, release: 12, consonants: 0.5, ensemble: 0),
        .init(name: "Grave", carrier: 10, bands: 32, formant: -4, attack: 4, release: 35, consonants: 0.5, ensemble: 0.4),
        .init(name: "Cristal", carrier: 11, bands: 32, formant: 3, attack: 4, release: 60, consonants: 0.6, ensemble: 0.7),
        .init(name: "Sussurro", carrier: 12, bands: 32, formant: 0, attack: 3, release: 30, consonants: 0.8, ensemble: 0.5),
        .init(name: "Vintage", carrier: 13, bands: 16, formant: 0, attack: 6, release: 40, consonants: 0.5, ensemble: 0.5),
        .init(name: "Saw", carrier: 0, bands: 32, formant: 0, attack: 4, release: 28, consonants: 0.5, ensemble: 0),
        .init(name: "Pulse", carrier: 1, bands: 32, formant: 0, attack: 4, release: 28, consonants: 0.5, ensemble: 0)
    ]
}

enum BronzeVocoderParameter: String, CaseIterable, Sendable {
    // A ordem é a do MIDI Learn salvo: um knob novo entra no fim.
    case voice, gate, formant, attack, release, consonants, mix, ensemble
    var name: String {
        switch self {
        case .voice: return "Voz"
        case .gate: return "Gate"
        case .formant: return "Formant"
        case .attack: return "Attack"
        case .release: return "Release"
        case .consonants: return "Consoantes"
        case .mix: return "Mix"
        case .ensemble: return "Ensemble"
        }
    }
    var index: Int { Self.allCases.firstIndex(of: self) ?? 0 }
    var definition: BronzeProcessorParameter {
        switch self {
        case .voice: return .init("Voz", -24, 24, 0, .decibels)
        case .gate: return .init("Gate", BronzeVocoder.gateOff, 0, -52, .decibels)
        case .formant: return .init("Formant", -12, 12, 0, .semitones)
        case .attack: return .init("Attack", 1, 100, 4, .milliseconds)
        case .release: return .init("Release", 5, 1000, 28, .milliseconds)
        case .consonants: return .init("Consoantes", 0, 1, 0.5, .percent)
        case .mix: return .init("Mix", 0, 1, 1, .percent)
        case .ensemble: return .init("Ensemble", 0, 1, 0.6, .percent)
        }
    }
    func text(_ value: Double) -> String {
        if self == .gate && value <= BronzeVocoder.gateOff { return "OFF" }
        if self == .formant { return String(format: "%+.1f st", value) }
        return definition.text(value)
    }
}
