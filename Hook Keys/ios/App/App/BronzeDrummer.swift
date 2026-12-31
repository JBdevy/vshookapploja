import SwiftUI
import UIKit

// Bronze Drummer: bateria própria (não é SF2) que entra na faixa Drum da biblioteca.
// Só existe no iPad e no Mac. Por enquanto é a interface: as peças ainda não têm áudio
// (os WAV vêm depois) e os nomes abaixo são provisórios, só para ver a tela.

/// Tipo da peça. As peças de cada tipo são os SF2/WAV do pacote adicional (BronzeDrummerCatalog).
enum BronzeDrummerFamily: String, CaseIterable, Codable, Identifiable, Sendable {
    case kick, snare, hihat, tom, floortom, cymbal, percussion
    var id: String { rawValue }
    var title: String {
        switch self {
        case .kick: return "Kick"
        case .snare: return "Snare"
        case .hihat: return "Hihat"
        case .tom: return "Tom"
        case .floortom: return "Surdo"
        case .cymbal: return "Cymbals"
        case .percussion: return "FX Percussion"
        }
    }
    /// Fotos acústicas no app: BronzeDrummer/<tipo>-01…15.png (repetem quando há mais peças que fotos).
    static let imageCount = 15
}

/// Uma peça do catálogo: um SF2 (ou WAV, na FX Percussion) da pasta "22-Bronze Drummer/" do R2.
struct BronzeDrummerPiece: Hashable, Sendable {
    /// Chave no R2 (também é o caminho local dentro do pacote).
    let key: String
    /// Nome do arquivo sem a extensão, como está no R2.
    let name: String
    /// SF2 eletrônicos (808, LD, SDV): começam com "Bronze " ou, nos Toms, são o 808/LD/SDV.
    let electronic: Bool
    let wave: Bool
    /// Posição entre as peças acústicas da pasta (escolhe a foto).
    let acousticIndex: Int
    /// SideStick (pasta Snare): toca a tecla C#1 e tem foto própria.
    var sideStick: Bool { name.lowercased().replacingOccurrences(of: " ", with: "").contains("sidestick") }
}

/// Catálogo das peças, montado da lista do pacote (BronzeDrummer/pack.json): uma lista por pasta do R2.
/// Kick, Snare, Hihat, Toms (os Surdos usam os mesmos SF2 dos Toms), Crash, Ride, China-Splash e FX- Percussion.
enum BronzeDrummerCatalog {
    struct File: Decodable, Sendable { let key: String; let size: Int64 }
    struct Manifest: Decodable, Sendable { let version: Int; let files: [File] }
    static let prefix = "22-Bronze Drummer/"
    /// Arquivos renomeados no R2: o kit salvo com o nome antigo acha a peça pelo nome novo.
    /// (A "Bronze Snare LD 14x5" é acústica; o prefixo Bronze marcava eletrônica por engano.)
    static let renamedKeys = ["22-Bronze Drummer/Snare/Bronze Snare LD 14x5.sf2": "22-Bronze Drummer/Snare/Snare LD 14x5.sf2"]

    static let manifest: Manifest? = {
        guard let url = Bundle.main.url(forResource: "pack", withExtension: "json", subdirectory: "BronzeDrummer"),
              let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONDecoder().decode(Manifest.self, from: data)
    }()

    private static let folders: [String: [BronzeDrummerPiece]] = {
        var grouped: [String: [String]] = [:]
        for file in manifest?.files ?? [] where file.key.hasPrefix(prefix) {
            let parts = file.key.dropFirst(prefix.count).split(separator: "/", maxSplits: 1)
            guard parts.count == 2 else { continue }
            grouped[String(parts[0]), default: []].append(file.key)
        }
        return grouped.mapValues { keys in
            var acoustic = 0
            // acousticIndex segue a ordem do R2 (escolhe a foto); a lista da tela vem ordenada depois.
            let pieces = keys.map { key in
                let file = (key as NSString).lastPathComponent
                let name = (file as NSString).deletingPathExtension
                let folder = key.dropFirst(prefix.count).split(separator: "/").first.map(String.init) ?? ""
                // Eletrônicas: prefixo Bronze, os toms 808/LD/SDV e a caixa "Snare LD" (sem medida; a "Snare LD 14x5" é acústica).
                let electronic = name.hasPrefix("Bronze ") || (folder == "Toms" && ["808", "LD", "SDV"].contains(name))
                    || (folder == "Snare" && name == "Snare LD")
                // O SideStick tem foto própria: não conta, e as fotos das outras caixas não mudam.
                let sideStick = name.lowercased().replacingOccurrences(of: " ", with: "").contains("sidestick")
                defer { if !electronic && !sideStick { acoustic += 1 } }
                return BronzeDrummerPiece(key: key, name: name, electronic: electronic,
                                          wave: file.lowercased().hasSuffix(".wav"), acousticIndex: acoustic)
            }
            return sorted(pieces)
        }
    }()

    /// Ordem da lista: acústicas primeiro, da menor para a maior polegada (Kick/Snare 22x14 = 22 e depois 14;
    /// pratos pelo número do fim); sem medida ficam depois das medidas, em ordem de nome; eletrônicas sempre no fim.
    static func sorted(_ pieces: [BronzeDrummerPiece]) -> [BronzeDrummerPiece] {
        pieces.enumerated().sorted { a, b in
            let left = a.element, right = b.element
            if left.electronic != right.electronic { return !left.electronic }
            if left.electronic { return a.offset < b.offset }
            let leftSize = inches(left.name), rightSize = inches(right.name)
            if leftSize != rightSize {
                guard let leftSize else { return false }
                guard let rightSize else { return true }
                return leftSize.lexicographicallyPrecedes(rightSize)
            }
            let byName = left.name.localizedStandardCompare(right.name)
            return byName == .orderedSame ? a.offset < b.offset : byName == .orderedAscending
        }.map(\.element)
    }

    /// Polegadas no nome: "22x14" → [22, 14]; "Crash Zildjian K 19" ou "Ride Meinl MA 21_2" → [19] / [21].
    /// Número grande não é medida (Tom "YM 9000").
    static func inches(_ name: String) -> [Double]? {
        let tokens = name.split(separator: " ").map(String.init)
        for token in tokens.reversed() {
            let parts = token.split(separator: "x")
            if parts.count == 2, let width = Double(parts[0]), let depth = Double(parts[1]) { return [width, depth] }
        }
        if let last = tokens.last, tokens.count > 1,
           let number = Double(last.split(separator: "_").first.map(String.init) ?? ""), number <= 40 { return [number] }
        return nil
    }

    static func folder(_ family: BronzeDrummerFamily, size: BronzeDrummerDrumSize?) -> String {
        switch family {
        case .kick: return "Kick"
        case .snare: return "Snare"
        case .hihat: return "Hihat"
        case .tom, .floortom: return "Toms"
        case .percussion: return "FX- Percussion"
        case .cymbal:
            switch size {
            case .ride: return "Ride"
            case .chinaSplash: return "China-Splash"
            default: return "Crash"
            }
        }
    }

    static func pieces(_ family: BronzeDrummerFamily, size: BronzeDrummerDrumSize?) -> [BronzeDrummerPiece] {
        folders[folder(family, size: size)] ?? []
    }

    /// Foto da peça. Eletrônicos: kick, caixa, tom (também o surdo) e prato (também o hihat) eletrônicos.
    /// FX Percussion: a foto do instrumento; sem foto própria (Sine, Zap...), o pad Bronze FX.
    static func image(_ piece: BronzeDrummerPiece, family: BronzeDrummerFamily) -> String {
        if family == .percussion {
            let name = piece.name.lowercased()
            let own: [(String, String)] = [("claves", "fx-claves"), ("cowbell", "fx-cowbell"), ("djemb", "fx-djembe"),
                                           ("jamblock", "fx-jamblock"), ("tamb", "fx-tamb"), ("bongo", "fx-bongo"),
                                           ("conga", "fx-conga"), ("carilh", "fx-carrilhao"), ("carrilh", "fx-carrilhao"),
                                           ("timbale", "fx-timbale"), ("timbal", "fx-timbau"), ("timbau", "fx-timbau"),
                                           ("clap", "fx-clap"), ("bacurinha", "fx-bacurinha")]
            return own.first { name.hasPrefix($0.0) }?.1 ?? "fx-pad"
        }
        if family == .snare && piece.sideStick { return "snare-sidestick" }
        if piece.electronic {
            switch family {
            case .kick: return "kick-electronic"
            case .snare: return "snare-electronic"
            case .tom, .floortom: return "tom-electronic"
            default: return "cymbal-electronic"
            }
        }
        return family.rawValue + "-" + String(format: "%02d", piece.acousticIndex % BronzeDrummerFamily.imageCount + 1)
    }
}

/// Tipos do seletor dentro de um tipo de peça (nomes de nota do app: 60 = C3):
/// - Medidas de tom e surdo. Todo SF2 de tom tem as 5 juntas, cada uma numa tecla:
///   Tom 8 D2, Tom 10 C2, Tom 12 B1, Surdo 14 A1, Surdo 16 G1. (O Tom 13 saiu.)
/// - Pratos: Ride, Crash e China-Splash, cada um com os seus SF2 separados (ride-NN, crash-NN, china-splash-NN), todos em C#2.
enum BronzeDrummerDrumSize: String, CaseIterable, Codable, Identifiable, Sendable {
    case tom8 = "Tom 8", tom10 = "Tom 10", tom12 = "Tom 12", surdo14 = "Surdo 14", surdo16 = "Surdo 16"
    case ride = "Ride", crash = "Crash", chinaSplash = "China-Splash"
    var id: String { rawValue }
    /// Kits salvos com o Tom 13 (que saiu) abrem com o Tom 12.
    init(from decoder: Decoder) throws {
        let raw = try decoder.singleValueContainer().decode(String.self)
        // China e Splash (separados antes) viraram China-Splash.
        self = Self(rawValue: raw) ?? (raw == "China" || raw == "Splash" ? .chinaSplash : raw.hasPrefix("Surdo") ? .surdo14 : .tom12)
    }
    var family: BronzeDrummerFamily {
        switch self {
        case .surdo14, .surdo16: return .floortom
        case .ride, .crash, .chinaSplash: return .cymbal
        default: return .tom
        }
    }
    var key: Int {
        switch self {
        case .tom8: return 50
        case .tom10: return 48
        case .tom12: return 47
        case .surdo14: return 45
        case .surdo16: return 43
        case .ride, .crash, .chinaSplash: return 49
        }
    }
    /// Nome na tela: os cinco tons são Tom 1 a Tom 5 (o nome salvo continua "Tom 8" ... "Surdo 16").
    var title: String {
        switch self {
        case .tom8: return "Tom 1"
        case .tom10: return "Tom 2"
        case .tom12: return "Tom 3"
        case .surdo14: return "Tom 4"
        case .surdo16: return "Tom 5"
        default: return rawValue
        }
    }
    /// Medida em polegadas (só tom e surdo).
    var inches: Int? {
        switch self {
        case .tom8: return 8
        case .tom10: return 10
        case .tom12: return 12
        case .surdo14: return 14
        case .surdo16: return 16
        default: return nil
        }
    }
    static func sizes(of family: BronzeDrummerFamily) -> [Self] { allCases.filter { $0.family == family } }
    /// Medida com que um canal começa quando escolhe Tom ou Surdo.
    static func standard(_ family: BronzeDrummerFamily) -> Self? {
        switch family {
        case .tom: return .tom8
        case .floortom: return .surdo14
        case .cymbal: return .crash
        default: return nil
        }
    }
}

/// Um item do seletor de tipo: o tipo da peça e, em Tom e Surdo, qual dos cinco tons (Tom 1 ... Tom 5).
struct BronzeDrummerPieceType: Hashable, Identifiable {
    let family: BronzeDrummerFamily
    let size: BronzeDrummerDrumSize?
    var id: String { size?.rawValue ?? family.rawValue }
    var title: String { size?.title ?? family.title }
}

/// Os 13 canais, na ordem do mixer. Cada um só escolhe peças do seu tipo (Tom 1-3 escolhem a medida do tom,
/// Surdo 1 e 2 a do surdo); Extra 1, 2 e 3 e FX 1 e 2 escolhem qualquer tipo.
enum BronzeDrummerCategory: String, CaseIterable, Codable, Identifiable, Sendable {
    case kick = "Kick", snare1 = "Snare 1", hihat = "Hihat"
    case tom1 = "Tom 1", tom2 = "Tom 2", tom3 = "Tom 3", surdo1 = "Surdo 1", surdo2 = "Surdo 2"
    case extra1 = "Extra 1", extra2 = "Extra 2", extra3 = "Extra 3", fx2 = "FX 2", fx3 = "FX 3"
    /// Só aparece no Edit Map: o pedal abre/fecha o hihat.
    case hihatPedal = "HiHat Pedal"
    var id: String { rawValue }
    /// Nome na tela. Os canais fx2/fx3 aparecem como FX 1 e FX 2; o nome salvo continua "FX 2"/"FX 3"
    /// porque nos kits antigos "FX 1" quer dizer o Extra 3.
    var title: String {
        switch self {
        case .fx2: return "FX 1"
        case .fx3: return "FX 2"
        // Os surdos são o Tom 4 e o Tom 5 na tela (o nome salvo continua "Surdo 1"/"Surdo 2").
        case .surdo1: return "Tom 4"
        case .surdo2: return "Tom 5"
        default: return rawValue
        }
    }
    /// Os 13 canais do mixer (sem o HiHat Pedal).
    static let allCases: [BronzeDrummerCategory] = [.kick, .snare1, .hihat, .tom1, .tom2, .tom3, .surdo1, .surdo2, .extra1, .extra2, .extra3, .fx2, .fx3]

    /// Nomes antigos: Tom 4 / Surdo → Surdo 1, Snare 2 → Extra → FX 2, Cymbal 3 → FX → FX 3.
    /// (O canal certo de cada kit salvo é acertado pela posição em migrated().)
    static let renamed: [String: BronzeDrummerCategory] = [
        "Tom 4": .surdo1, "Surdo": .surdo1, "Extra": .fx2, "FX": .fx3,
        "Snare 2": .fx2, "Cymbal 3": .fx3,
        // Cymbal 1 e 2 viraram Extra 1 e 2 (livres); o FX 1 virou Extra 3.
        "Cymbal 1": .extra1, "Cymbal 2": .extra2, "FX 1": .extra3
    ]
    init(from decoder: Decoder) throws {
        let raw = try decoder.singleValueContainer().decode(String.self)
        guard let value = Self.renamed[raw] ?? Self(rawValue: raw) else {
            throw DecodingError.dataCorrupted(.init(codingPath: decoder.codingPath, debugDescription: "Canal desconhecido: \(raw)"))
        }
        self = value
    }

    /// Canais FX: escolhem qualquer tipo de peça.
    /// Canais livres: Extra 1, 2 e 3 e FX 1 e 2 escolhem qualquer tipo de peça.
    var isExtra: Bool { [.extra1, .extra2, .extra3, .fx2, .fx3].contains(self) }
    /// Tipos de peça do canal (um só = seletor travado).
    var allowedFamilies: [BronzeDrummerFamily] {
        if isExtra { return BronzeDrummerFamily.allCases }
        return family.map { [$0] } ?? []
    }
    /// Itens do seletor: Tom e Surdo aparecem pelas medidas (Tom 8, Tom 10 ... Surdo 16).
    var pieceTypes: [BronzeDrummerPieceType] {
        allowedFamilies.flatMap { family -> [BronzeDrummerPieceType] in
            let sizes = BronzeDrummerDrumSize.sizes(of: family)
            return sizes.isEmpty ? [.init(family: family, size: nil)] : sizes.map { .init(family: family, size: $0) }
        }
    }
    /// Tipo com que cada canal livre começa: Extra 1-3 prato (Crash, Ride, China-Splash), FX 1 e 2 FX Percussion.
    var extraDefaultFamily: BronzeDrummerFamily { self == .fx2 || self == .fx3 ? .percussion : .cymbal }
    /// Medida com que cada tom e surdo começa.
    var defaultSize: BronzeDrummerDrumSize? {
        switch self {
        case .tom1: return .tom8
        case .tom2: return .tom10
        case .tom3: return .tom12
        case .surdo1: return .surdo14
        case .surdo2: return .surdo16
        case .extra1: return .crash
        case .extra2: return .ride
        case .extra3: return .chinaSplash
        default: return nil
        }
    }

    /// Tipo fixo do canal; os FX não têm (vem do canal).
    var family: BronzeDrummerFamily? {
        switch self {
        case .kick: return .kick
        case .snare1: return .snare
        case .hihat, .hihatPedal: return .hihat
        case .tom1, .tom2, .tom3: return .tom
        case .surdo1, .surdo2: return .floortom
        case .extra1, .extra2, .extra3, .fx2, .fx3: return nil
        }
    }

    /// Peça com que cada canal começa (as duas caixas e os pratos começam diferentes).
    var defaultPiece: Int {
        switch self {
        case .fx3: return 1
        default: return 0
        }
    }
}

/// Qual gravação da peça toca: o hihat depende do pedal.
/// O hihat aberto e o fechado ficam no mesmo SF2, em teclas diferentes: a articulação escolhe a tecla.
enum BronzeDrummerArticulation: String, Codable, Sendable {
    case normal, hihatOpen, hihatSemiOpen, hihatClosed

    /// Tecla do SF2 do hihat: F#1 (42) fechado, G#1 (44) semi-open, A#1 (46) aberto.
    static let hihatClosedKey = 42
    static let hihatSemiOpenKey = 44
    static let hihatOpenKey = 46
    var hihatKey: Int? {
        switch self {
        case .hihatClosed: return Self.hihatClosedKey
        case .hihatSemiOpen: return Self.hihatSemiOpenKey
        case .hihatOpen: return Self.hihatOpenKey
        default: return nil
        }
    }
    static let chokeFadeMs = 40.0
    /// Nome curto no slot do Edit Map (mapeamento do hihat que fixa a abertura, como no padrão GM).
    var title: String? {
        switch self {
        case .hihatClosed: return "Close"
        case .hihatSemiOpen: return "Semi-open"
        case .hihatOpen: return "Open"
        case .normal: return nil
        }
    }
}

/// O que o motor toca em cada toque: qual SF2 (a peça) e em qual tecla. (Nomes de nota do app: 60 = C3.)
/// - Tom e Surdo: todo SF2 de tom tem as 5 medidas juntas e a medida escolhida dá a tecla (Tom 8 D2 ... Surdo 16 G1).
///   As peças de Surdo usam o mesmo SF2 da peça de Tom de mesmo número (tom-NN).
/// - Kick em C1 (36), Snare em E1 (40).
/// - Pratos: Ride, Crash ou China-Splash (SF2 separados), todos em C#2 (49). Hihat: a tecla vem do pedal.
/// - Extra 1, 2 e 3 (livres): a tecla segue o tipo da peça escolhida.
/// - FX Percussion (cada um é um SF2 separado): todos em F#2 (54); os WAV tocam inteiros.
/// A mesma peça em vários canais usa um SF2 só; peça diferente carrega outro SF2.
struct BronzeDrummerSample: Equatable, Sendable {
    /// SF2 (ou WAV) da peça: a chave no R2, que também é o caminho dentro do pacote baixado.
    let soundFont: String
    /// Tecla dentro do SF2; nil = WAV (toca inteiro).
    let key: Int?

    static let cymbalKey = 49
    static let percussionKey = 54
    static let kickKey = 36
    static let snareKey = 40
    /// SideStick: o som fica no C#1.
    static let sideStickKey = 37

    init(soundFont: String, key: Int?) { self.soundFont = soundFont; self.key = key }

    init?(channel: BronzeDrummerChannel, articulation: BronzeDrummerArticulation = .normal) {
        guard let family = channel.family, let piece = channel.catalogPiece else { return nil }
        soundFont = piece.key
        if piece.wave { key = nil }
        else if let size = channel.drumSize { key = size.key }
        else {
            switch family {
            case .hihat: key = articulation.hihatKey ?? BronzeDrummerArticulation.hihatClosedKey
            case .cymbal: key = Self.cymbalKey
            case .kick: key = Self.kickKey
            case .snare: key = piece.sideStick ? Self.sideStickKey : Self.snareKey
            case .percussion: key = Self.percussionKey
            case .tom, .floortom: key = nil
            }
        }
    }
}

struct BronzeDrummerHit: Equatable {
    let moduleIndex: Int
    let channel: Int
    let velocity: Int
    var articulation = BronzeDrummerArticulation.normal
    /// SF2 e tecla que o motor vai tocar.
    var sample: BronzeDrummerSample?
    let serial: UInt64
}

/// Pedal do hihat de cada módulo: decide a tecla do próximo toque do hihat.
/// Pedal de botão (nota, ou CC que só manda 0 e 127): fechado ou aberto.
/// Pedal de expressão (CC contínuo): 3 estágios, fechado, semi-open e aberto.
final class BronzeDrummerPedalState: ObservableObject {
    enum Stage: Sendable { case closed, semiOpen, open }
    /// Módulos sem entrada aqui estão com o pedal solto (aberto).
    @Published private(set) var stages: [Int: Stage] = [:]
    func stage(_ module: Int) -> Stage { stages[module] ?? .open }
    func set(_ module: Int, _ stage: Stage) {
        if self.stage(module) != stage { stages[module] = stage }
    }
    /// Valor do CC (já passado pela curva do slot): 85-127 fechado, 43-84 semi-open, 0-42 aberto.
    static func stage(controlValue value: Int) -> Stage { value >= 85 ? .closed : value >= 43 ? .semiOpen : .open }
}

/// Caminho rápido do MIDI: a nota toca o motor direto na thread do MIDI, sem esperar a tela (a fila da
/// tela atrasava a batida de vez em quando). A tela recebe depois só o que acender e o estado do pedal.
/// O retrato dos kits (mapas, teclas, ON/Solo) é montado na tela a cada mudança.
final class BronzeDrummerRealtime: @unchecked Sendable {
    struct Piece {
        let channel: Int
        let map: BronzeDrummerMapping
        let hihat: Bool
        /// Tecla de cada abertura do hihat; nas outras peças só a .normal (WAV = 60, toca inteiro).
        let keys: [BronzeDrummerArticulation: Int]
    }
    struct Module {
        var receives: Bool
        var pieces: [Piece]
        var pedal: [BronzeDrummerMapping]
        var hihatChannels: [Int]
    }
    struct Hit { let module: Int; let channel: Int; let velocity: Int; let articulation: BronzeDrummerArticulation }
    struct Result {
        var hits: [Hit] = []
        var stages: [Int: BronzeDrummerPedalState.Stage] = [:]
        var isEmpty: Bool { hits.isEmpty && stages.isEmpty }
    }

    private let lock = NSLock()
    private var modules: [Int: Module] = [:]
    private var stages: [Int: BronzeDrummerPedalState.Stage] = [:]
    private var controlValues: [Int: Int] = [:]
    private var engine: HookKeysNativeEngine?

    func update(_ modules: [Int: Module], engine: HookKeysNativeEngine?) {
        lock.lock(); defer { lock.unlock() }
        self.modules = modules
        self.engine = engine
        stages = stages.filter { modules[$0.key] != nil }
    }

    /// Nota do controlador (velocity 0 = solta): pedal por nota e peças mapeadas.
    func note(channel: Int, note: Int, velocity: Int) -> Result {
        lock.lock(); defer { lock.unlock() }
        var result = Result()
        guard !modules.isEmpty else { return result }
        pedal(.note, number: note, channel: channel, value: velocity, into: &result)
        if velocity > 0 { trigger(.note, number: note, channel: channel, velocity: velocity, into: &result) }
        return result
    }

    /// CC: pedal de expressão e peças mapeadas (toca quando o valor sai do zero, com o valor como velocity).
    func control(channel: Int, cc: Int, value: Int) -> Result {
        lock.lock(); defer { lock.unlock() }
        var result = Result()
        guard !modules.isEmpty else { return result }
        let key = channel * 128 + cc
        let previous = controlValues[key] ?? 0
        controlValues[key] = value
        pedal(.cc, number: cc, channel: channel, value: value, into: &result)
        if value > 0, previous == 0 { trigger(.cc, number: cc, channel: channel, velocity: value, into: &result) }
        return result
    }

    private func pedal(_ kind: BronzeDrummerMapping.Kind, number: Int, channel: Int, value: Int, into result: inout Result) {
        for (module, info) in modules {
            guard let map = info.pedal.first(where: { $0.matches(kind, number: number, channel: channel) }) else { continue }
            // Inverter: nota apertada abre e solta fecha; no CC o valor (depois da curva) vira 127 − valor.
            let inverted = map.velocity.inverted == true
            let curved = value > 0 ? map.velocity.apply(value) : 0
            let stage: BronzeDrummerPedalState.Stage = kind == .note ? ((value > 0) != inverted ? .closed : .open)
                : BronzeDrummerPedalState.stage(controlValue: inverted ? 127 - curved : curved)
            let previous = stages[module] ?? .open
            stages[module] = stage
            result.stages[module] = stage
            // Pedal fechando corta o hihat aberto (e o semiaberto) que ainda soa.
            if stage != previous, stage != .open {
                for index in info.hihatChannels { choke(module, index, keepSemiOpen: stage == .semiOpen) }
            }
        }
    }

    private func trigger(_ kind: BronzeDrummerMapping.Kind, number: Int, channel: Int, velocity: Int, into result: inout Result) {
        for (module, info) in modules where info.receives {
            for piece in info.pieces where piece.map.matches(kind, number: number, channel: channel) {
                let level = min(127, max(1, piece.map.velocity.apply(velocity)))
                var articulation = BronzeDrummerArticulation.normal
                if piece.hihat {
                    // Sem pedal mapeado o hihat toca fechado.
                    let byPedal: BronzeDrummerArticulation
                    if info.pedal.isEmpty { byPedal = .hihatClosed } else {
                        switch stages[module] ?? .open {
                        case .closed: byPedal = .hihatClosed
                        case .semiOpen: byPedal = .hihatSemiOpen
                        case .open: byPedal = .hihatOpen
                        }
                    }
                    articulation = piece.map.articulation ?? byPedal
                    // Hihat fechado corta o aberto e o semiaberto; o semiaberto corta o aberto.
                    if articulation == .hihatClosed { choke(module, piece.channel, keepSemiOpen: false) }
                    else if articulation == .hihatSemiOpen { choke(module, piece.channel, keepSemiOpen: true) }
                }
                result.hits.append(Hit(module: module, channel: piece.channel, velocity: level, articulation: articulation))
                // Sem peça carregada no canal: só acende na tela.
                guard let key = piece.keys[articulation] else { continue }
                _ = engine?.triggerDrummer(module, channel: piece.channel, key: key, velocity: level)
            }
        }
    }

    private func choke(_ module: Int, _ channel: Int, keepSemiOpen: Bool) {
        _ = engine?.chokeDrummer(module, channel: channel, key: BronzeDrummerArticulation.hihatOpen.hihatKey ?? 46)
        if !keepSemiOpen { _ = engine?.chokeDrummer(module, channel: channel, key: BronzeDrummerArticulation.hihatSemiOpen.hihatKey ?? 44) }
    }
}

/// Avisa só as peças da tela Kit quando alguma é tocada.
final class BronzeDrummerHitCenter: ObservableObject {
    @Published private(set) var last: BronzeDrummerHit?
    func post(moduleIndex: Int, channel: Int, velocity: Int, articulation: BronzeDrummerArticulation = .normal, sample: BronzeDrummerSample? = nil) {
        last = BronzeDrummerHit(moduleIndex: moduleIndex, channel: channel, velocity: velocity, articulation: articulation, sample: sample, serial: (last?.serial ?? 0) &+ 1)
    }
}

/// Envelope de volume da peça (como o Volume Envelope do Addictive Drums). Cada canal tem o seu.
/// Desligado (enabled = false), o motor não aplica envelope nenhum: a wave toca inteira.
struct BronzeDrummerEnvelope: Codable, Equatable, Sendable {
    enum Parameter: String, CaseIterable, Identifiable {
        case attack = "Attack", decay = "Decay", sustainLevel = "Sus.Lev", sustainTime = "Sus.Time", release = "Release"
        var id: String { rawValue }
    }
    static let attackRange = 0.0...1000.0
    static let decayRange = 1.0...5000.0
    static let sustainRange = -60.0...0.0
    static let sustainTimeRange = 0.0...5000.0
    static let releaseRange = 1.0...10000.0
    var enabled = true
    var attackMs = 0.0
    var decayMs = 320.0
    var sustainDb = -5.0
    var sustainTimeMs = 30.0
    var releaseMs = 2000.0
    /// Tuner: afinação da peça em semitons (-12 a +12). Não depende do envelope ligado. nil = 0 (kits antigos).
    var pitch: Double?
    static let pitchRange = -12.0...12.0
    /// Preset de fábrica "Default": Attack 0, Decay 34 ms, Sus.Lev 0 dB, Sus.Time 52 ms, Release 645 ms, Tuner 0.
    static let factoryDefault: BronzeDrummerEnvelope = {
        var envelope = BronzeDrummerEnvelope()
        envelope.attackMs = 0
        envelope.decayMs = 34
        envelope.sustainDb = 0
        envelope.sustainTimeMs = 52
        envelope.releaseMs = 645
        envelope.pitch = 0
        return envelope
    }()
    static func pitchText(_ value: Double) -> String {
        abs(value) < 0.05 ? "0.0 st" : String(format: "%+.1f st", value)
    }

    func text(_ parameter: Parameter) -> String {
        func time(_ ms: Double) -> String { ms >= 1000 ? String(format: "%.2f s", ms / 1000) : String(format: ms < 10 ? "%.1f ms" : "%.0f ms", ms) }
        switch parameter {
        case .attack: return time(attackMs)
        case .decay: return time(decayMs)
        case .sustainLevel: return sustainDb <= -59.5 ? "−∞ dB" : String(format: "%.2f dB", sustainDb)
        case .sustainTime: return time(sustainTimeMs)
        case .release: return time(releaseMs)
        }
    }
}

/// Curva de velocity de um mapeamento: a mesma dos timbres (Soft, Middle, Hard, Fixed e User) e o limitador.
struct BronzeDrummerVelocity: Codable, Equatable, Sendable {
    static let modes = ["Soft", "Middle", "Hard", "Fixed", "User"]
    static let presets = [[0, 16, 44, 84, 127], [0, 32, 64, 96, 127], [0, 52, 84, 108, 127]]
    var mode = 1
    var userCurve = [0, 32, 64, 96, 127]
    var userInputs = BronzeVelocityInputs.grid
    var fixed = 100
    /// Limitador: nenhum toque passa desse velocity.
    var ceiling = 127
    /// Só no HiHat Pedal: inverte o pedal (o que era fechado vira aberto). Opcional: mapas antigos abrem sem.
    var inverted: Bool?

    var points: [Int] { mode < 3 ? Self.presets[mode] : mode == 3 ? Array(repeating: fixed, count: 5) : userCurve }
    var inputs: [Int] { mode == 4 ? userInputs : BronzeVelocityInputs.grid }

    /// Velocity que chega do controlador → velocity que toca a peça.
    func apply(_ velocity: Int) -> Int {
        let value = min(127, max(1, velocity))
        var result = Double(points[4])
        if mode == 3 {
            result = Double(fixed)
        } else {
            let x = inputs, y = points
            for i in 0..<4 where value <= x[i + 1] {
                let span = Double(max(1, x[i + 1] - x[i]))
                result = Double(y[i]) + Double(y[i + 1] - y[i]) * Double(max(0, value - x[i])) / span
                break
            }
        }
        return min(ceiling, max(1, Int(result.rounded())))
    }
}

/// Nota ou CC (de qualquer canal MIDI) que toca uma peça. Cada peça aceita até 3.
struct BronzeDrummerMapping: Codable, Equatable, Identifiable, Sendable {
    enum Kind: String, Codable, Sendable { case note, cc }
    static let limit = 3
    var id = UUID()
    var kind: Kind
    var number: Int
    /// Canal MIDI, de 1 a 16; 0 = qualquer canal (os mapas de fábrica, como o GM).
    var channel: Int
    var velocity = BronzeDrummerVelocity()
    /// Só no Hihat: fixa a abertura desse toque (Close, Semi-open, Open) em vez de seguir o pedal. nil = segue o pedal.
    var articulation: BronzeDrummerArticulation?

    var title: String {
        let base = kind == .note ? "Note \(number) · \(Self.noteName(number))" : "CC \(number)"
        return articulation?.title.map { "\(base) · \($0)" } ?? base
    }
    var channelText: String { channel == 0 ? "Todos os canais" : "Canal \(channel)" }
    /// Responde a esta nota/CC vindo deste canal MIDI.
    func matches(_ kind: Kind, number: Int, channel: Int) -> Bool {
        self.kind == kind && self.number == number && (self.channel == 0 || self.channel == channel)
    }
    func sameSource(_ other: BronzeDrummerMapping) -> Bool { kind == other.kind && number == other.number && channel == other.channel }
    /// Mesmo nome de nota do resto do app (60 = C3).
    static func noteName(_ note: Int) -> String {
        ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"][note % 12] + "\(note / 12 - 2)"
    }
}

/// Captura do Edit Map. Só publica enquanto a tela espera uma nota ou CC: no resto do tempo nada redesenha.
final class BronzeDrummerMIDICapture: ObservableObject {
    private(set) var listening = false
    /// Sempre a última nota ou CC tocado desde que a captura começou.
    @Published private(set) var last: BronzeDrummerMapping?
    /// Último valor de cada CC (canal × 128 + CC): o CC toca a peça quando sai do zero.
    var controlValues: [Int: Int] = [:]

    func start() { last = nil; listening = true }
    func stop() { listening = false; if last != nil { last = nil } }
    func offer(_ kind: BronzeDrummerMapping.Kind, number: Int, channel: Int) {
        guard listening else { return }
        last = BronzeDrummerMapping(kind: kind, number: number, channel: channel)
    }
}

struct BronzeDrummerChannel: Codable, Equatable, Sendable {
    var name: String
    /// nil = Master.
    var category: BronzeDrummerCategory?
    /// Tipo escolhido nos canais Extra (nil = o tipo inicial do Extra). Os outros canais têm o tipo fixo.
    var extraFamily: BronzeDrummerFamily? { didSet { pieceKey = catalogPiece?.key } }
    /// Kick, Snare e Toms (Surdos incluídos) tocam mono; pratos, hihat e FX deixam soar por cima.
    var monophonic: Bool {
        guard let family else { return false }
        return [.kick, .snare, .tom, .floortom].contains(family)
    }
    /// Batidas da mesma peça no motor: 2 mono (Kick, Snare, Toms), 1 quatro vozes por nota
    /// (FX Percussion), 0 livre (pratos e hihat soam todas por cima).
    var strikeMode: Int {
        if monophonic { return 2 }
        return family == .percussion ? 1 : 0
    }
    var family: BronzeDrummerFamily? {
        guard let category else { return nil }
        let allowed = category.allowedFamilies
        guard allowed.count > 1 else { return category.family }
        if let extraFamily, allowed.contains(extraFamily) { return extraFamily }
        return category.extraDefaultFamily
    }
    /// Medida escolhida (Tom 8 ... Surdo 16). nil = a medida inicial do canal.
    var size: BronzeDrummerDrumSize? { didSet { pieceKey = catalogPiece?.key } }
    /// Medida que vale para Tom e Surdo (nil nos outros tipos).
    var drumSize: BronzeDrummerDrumSize? {
        guard let family, !BronzeDrummerDrumSize.sizes(of: family).isEmpty else { return nil }
        let chosen: BronzeDrummerDrumSize
        if let size, size.family == family { chosen = size }
        else if let standard = category?.defaultSize, standard.family == family { chosen = standard }
        else if let standard = BronzeDrummerDrumSize.standard(family) { chosen = standard } else { return nil }
        // Toms eletrônicos (808, LD, SDV) só têm um surdo: o tom 4, que aparece como Surdo 14.
        if chosen == .surdo16, family == .floortom, catalogPieceIsElectronicTom { return .surdo14 }
        return chosen
    }
    private var catalogPieceIsElectronicTom: Bool {
        let list = BronzeDrummerCatalog.pieces(.tom, size: nil)
        return list.indices.contains(piece) && list[piece].electronic
    }
    /// Peças do catálogo para o tipo e a medida escolhidos (pratos: a pasta do Ride, Crash ou China-Splash).
    var catalogPieces: [BronzeDrummerPiece] {
        guard let family else { return [] }
        return BronzeDrummerCatalog.pieces(family, size: family == .cymbal ? drumSize : nil)
    }
    /// Peça escolhida (o número salvo fica dentro da lista: kits antigos não quebram).
    var catalogPiece: BronzeDrummerPiece? {
        let list = catalogPieces
        return list.isEmpty ? nil : list[min(max(0, piece), list.count - 1)]
    }
    /// Item do seletor que está valendo.
    var pieceType: BronzeDrummerPieceType? { family.map { .init(family: $0, size: drumSize) } }
    /// Nome da peça no catálogo: o nome do SF2 no R2. Tom e Surdo: tipo + nome + polegadas (ex.: Tom Classic 10").
    func pieceTitle(_ index: Int) -> String {
        let list = catalogPieces
        guard let family, list.indices.contains(index) else { return name }
        if let size = drumSize, size.inches != nil { return "\(size.title) \(list[index].name)" }
        return list[index].name
    }
    /// Foto de uma peça da lista deste canal.
    func pieceImage(_ index: Int) -> String? {
        let list = catalogPieces
        guard let family, list.indices.contains(index) else { return nil }
        return BronzeDrummerCatalog.image(list[index], family: family)
    }
    var piece = 0 { didSet { pieceKey = catalogPiece?.key } }
    /// Arquivo da peça escolhida (chave no R2). Quando existe, vale mais que o índice: a ordem da lista
    /// pode mudar e o kit continua na mesma peça. nil = kits antigos (vale o índice).
    var pieceKey: String?
    var volume = BronzeModuleGain.value(decibels: -6)
    /// Pan do canal, de -1 (esquerda) a 1 (direita). nil = centro (kits antigos).
    var pan: Double?
    var enabled = true
    var envelope = BronzeDrummerEnvelope()
    /// Último preset aplicado ou salvo em cada efeito (chave: Kind). Opcional: kits antigos abrem sem ele.
    var presetNames: [String: String]?
    /// Notas e CC que tocam a peça (Edit Map). Opcional: kits antigos abrem sem mapa.
    var mappings: [BronzeDrummerMapping]?
    var equalizer = BronzeEqualizer()
    var compressor = BronzeProcessor(.compressor)
    var reverb = BronzeReverb()
    var delay = BronzeDelay()
}

struct BronzeDrummerKit: Codable, Equatable, Sendable {
    static let channelCount = 13
    static let masterIndex = channelCount
    var presetName = "Default Kit"
    /// Amp global do kit: % do volume que segue o velocity, com a curva Middle fixa.
    /// 0% = todo toque no mesmo volume. Opcional para os kits salvos antes abrirem; nil = 100% (padrão).
    var ampDepth: Int?
    var velocityDepth: Int { min(100, max(0, ampDepth ?? 100)) }
    /// Foto da bateria na aba Kit (kit-01 … kit-21). Cada preset tem a sua; nil = a foto padrão (kit).
    var image: String?
    var photo: String { image ?? "kit" }
    static let photos = (1...21).map { String(format: "kit-%02d", $0) }
    /// Sorteia a foto de um preset novo, sem repetir a que está na tela.
    static func randomPhoto(excluding current: String?) -> String {
        photos.filter { $0 != current }.randomElement() ?? photos[0]
    }
    /// Foto fixa pelo nome, para os presets Bronze que não escolheram uma: sempre a mesma em todo aparelho.
    static func photo(forName name: String) -> String {
        var hash: UInt32 = 2_166_136_261
        for byte in name.utf8 { hash = (hash ^ UInt32(byte)) &* 16_777_619 }
        return photos[Int(hash % UInt32(photos.count))]
    }
    var channels: [BronzeDrummerChannel]
    var master = BronzeDrummerChannel(name: "Master", category: nil, volume: BronzeModuleGain.maximumValue)
    /// Canal que só aparece no Edit Map. Opcional: kits antigos abrem com o padrão. (O Rimshot saiu.)
    var hihatPedal: BronzeDrummerChannel?
    /// Último preset do Edit Map aplicado ou salvo.
    var mapPresetName: String?
    static let hihatPedalIndex = 14
    static let snare1Index = 1
    static let hihatIndex = 2
    /// SF2 que o kit precisa carregados: um por peça diferente. Mesma peça em vários canais (ex.: tom-03 no
    /// Tom 1, 2 e 3) carrega uma vez só e cada canal toca a sua tecla.
    var soundFonts: Set<String> {
        Set(channels.filter(\.enabled).compactMap { BronzeDrummerSample(channel: $0)?.soundFont })
    }

    /// Canais que podem ser mapeados: os 13 e o HiHat Pedal.
    static let mappableIndices = Array(0..<channelCount) + [hihatPedalIndex]

    /// O mapa inteiro (Edit Map), por canal (chave = nome do canal): é o que o preset do Edit Map guarda.
    var mappings: [String: [BronzeDrummerMapping]] {
        get {
            var map: [String: [BronzeDrummerMapping]] = [:]
            for index in Self.mappableIndices { if let list = self[index].mappings, !list.isEmpty { map[Self.mapKey(index)] = list } }
            return map
        }
        set {
            // Presets de mapa salvos com os nomes antigos dos canais (Surdo 1, Extra, FX...) caem no canal novo.
            var map = newValue
            for (old, category) in BronzeDrummerCategory.renamed where map[category.rawValue] == nil {
                if let list = map[old] { map[category.rawValue] = list }
            }
            for index in Self.mappableIndices { self[index].mappings = map[Self.mapKey(index)].map { Array($0.prefix(BronzeDrummerMapping.limit)) } }
        }
    }
    /// Chave do canal no preset do Edit Map: o nome do canal (não a posição, que pode mudar).
    static func mapKey(_ index: Int) -> String {
        switch index {
        case hihatPedalIndex: return BronzeDrummerCategory.hihatPedal.rawValue
        default: return BronzeDrummerCategory.allCases.indices.contains(index) ? BronzeDrummerCategory.allCases[index].rawValue : String(index)
        }
    }

    init() {
        // Envelope inicial = preset Default; só o Kick começa com ele ligado, as outras peças tocam a cauda natural.
        channels = BronzeDrummerCategory.allCases.map { category in
            var channel = BronzeDrummerChannel(name: category.title, category: category, piece: category.defaultPiece)
            channel.envelope = .factoryDefault
            channel.envelope.enabled = category == .kick
            channel.presetNames = [BronzeDrummerParameterPreset.Kind.envelope.rawValue: BronzeDrummerPresetStore.defaultEnvelopeName]
            channel.equalizer = Self.defaultEqualizer
            return channel
        }
        master.equalizer = Self.defaultEqualizer
    }

    /// EQ de kit novo: ligado e com Low Cut/High Cut (bandas 1 e 5) já em 24 dB/oitava.
    static var defaultEqualizer: BronzeEqualizer {
        var equalizer = BronzeEqualizer()
        equalizer.enabled = true
        equalizer.bands[0].cutStages = 2
        equalizer.bands[4].cutStages = 2
        return equalizer
    }

    /// Canal e nome de cada posição do mixer: kits salvos com 12 canais (antes do Surdo 2 voltar) abrem certos.
    func migrated() -> BronzeDrummerKit {
        var kit = self
        func fresh(_ category: BronzeDrummerCategory) -> BronzeDrummerChannel { .init(name: category.title, category: category, piece: category.defaultPiece) }
        if kit.channels.count == 12 {
            var old = kit.channels
            // Ordem mais antiga (a segunda caixa era o 3º canal e o Hihat o 4º).
            if old[3].category == .hihat { old = [old[0], old[1]] + Array(old[3...10]) + [old[2], old[11]] }
            if old[7].category == .surdo2 {
                // Surdo 1, Surdo 2, Cymbal 1-2, Extra, FX: entra o FX 1 novo.
                kit.channels = Array(old[0...9]) + [fresh(.extra3), old[10], old[11]]
            } else {
                // Surdo, Cymbal 1-2, FX 1-3: o FX 1 era o Surdo 2; se ainda for surdo, volta a ser o Surdo 2.
                var surdo2 = fresh(.surdo2), fx1 = old[9]
                if old[9].extraFamily == nil || old[9].extraFamily == .floortom {
                    surdo2 = old[9]; surdo2.extraFamily = nil; surdo2.size = nil
                    fx1 = fresh(.extra3)
                }
                kit.channels = Array(old[0...6]) + [surdo2, old[7], old[8], fx1, old[10], old[11]]
            }
        }
        let order = BronzeDrummerCategory.allCases
        for index in kit.channels.indices where order.indices.contains(index) { kit.channels[index].category = order[index] }
        // GM é travado: o kit que usa o GM sempre toca o padrão atual (notas corrigidas valem para kits salvos).
        // A sensibilidade (velocity) que o usuário ajustou em cada nota do GM continua.
        if kit.mapPresetName == BronzeDrummerPresetStore.gmMapName {
            let saved = kit.mappings
            kit.mappings = BronzeDrummerPresetStore.gmMap.mapValues { list in
                list.map { gm in
                    var map = gm
                    if let mine = saved.values.joined().first(where: { $0.sameSource(gm) && $0.articulation == gm.articulation }) {
                        map.velocity = mine.velocity
                    }
                    return map
                }
            }
        }
        // A peça salva pelo arquivo volta para a posição dela na lista atual.
        for index in kit.channels.indices {
            if let key = kit.channels[index].pieceKey, let renamed = BronzeDrummerCatalog.renamedKeys[key] { kit.channels[index].pieceKey = renamed }
            let channel = kit.channels[index]
            if let key = channel.pieceKey, let position = channel.catalogPieces.firstIndex(where: { $0.key == key }) {
                kit.channels[index].piece = position
            }
        }
        for index in kit.channels.indices { if let category = kit.channels[index].category { kit.channels[index].name = category.title } }
        if let category = kit.hihatPedal?.category { kit.hihatPedal?.name = category.title }
        return kit
    }

    subscript(_ index: Int) -> BronzeDrummerChannel {
        get {
            switch index {
            case Self.masterIndex: return master
            case Self.hihatPedalIndex: return hihatPedal ?? BronzeDrummerChannel(name: "HiHat Pedal", category: .hihatPedal)
            default: return channels[index]
            }
        }
        set {
            switch index {
            case Self.masterIndex: master = newValue
            case Self.hihatPedalIndex: hihatPedal = newValue
            default: channels[index] = newValue
            }
        }
    }

    private static func storageKey(_ saved: Bool) -> String { saved ? "bronze.drummerSavedKits" : "bronze.drummerKits" }
    static func loadSaved(saved: Bool = false) -> [Int: BronzeDrummerKit] {
        guard let data = UserDefaults.standard.data(forKey: storageKey(saved)),
              let kits = try? JSONDecoder().decode([Int: BronzeDrummerKit].self, from: data) else { return [:] }
        return kits.filter { BronzePlayerLayout.isNormal($0.key) }.mapValues { $0.migrated() }.filter { $0.value.channels.count == channelCount }
    }
    static func save(_ kits: [Int: BronzeDrummerKit], saved: Bool = false) {
        if kits.isEmpty { UserDefaults.standard.removeObject(forKey: storageKey(saved)); return }
        if let data = try? JSONEncoder().encode(kits) { UserDefaults.standard.set(data, forKey: storageKey(saved)) }
    }
}

extension BronzeNativeAppModel {
    static let drummerName = "Bronze Drummer"
    static let drummerColor: UInt32 = 0xcd7f32
    /// Mac, iPad e iPhone (no iPhone a tela do Drummer é reduzida para caber, veja `BronzeDrummerPhoneFit`).
    static var drummerAvailable: Bool { true }

    /// O Bronze Drummer só funciona com a biblioteca desbloqueada. Bloqueada, o kit fica guardado
    /// mas o módulo não toca nem abre a tela dele.
    func isDrummer(_ index: Int) -> Bool { Self.drummerAvailable && account.libraryUnlocked && drummerKits[index] != nil }

    func selectBronzeDrummer(_ index: Int) {
        guard Self.drummerAvailable, account.libraryUnlocked, BronzePlayerLayout.isNormal(index) else { return }
        if moduleSoundFonts[index] != nil { clearSoundFont(index) }
        // O módulo estava ocupado (carregando timbre): continua como estava.
        guard moduleSoundFonts[index] == nil else { return }
        guard drummerKits[index] == nil else { return }
        moduleVocoders[index] = nil
        // Volta no último kit salvo deste módulo; na primeira vez, abre no kit Bronze de fábrica.
        let kit = drummerSavedKits[index] ?? BronzeDrummerPresetStore.firstOpenKit
        drummerKits[index] = kit
        if drummerSavedKits[index] == nil { drummerSavedKits[index] = kit }
    }

    func drummerHasChanges(_ index: Int) -> Bool { drummerKits[index] != nil && drummerKits[index] != drummerSavedKits[index] }

    func saveDrummer(_ index: Int) {
        guard let kit = drummerKits[index] else { return }
        drummerSavedKits[index] = kit
    }

    @discardableResult
    /// Nota que chegou do controlador: alimenta a captura do Edit Map e toca as peças mapeadas.
    /// O som já saiu pelo caminho rápido (BronzeDrummerRealtime, na thread do MIDI): aqui só a captura do
    /// Edit Map, o pedal na tela e as peças que acendem.
    func receiveDrummerNote(channel: Int, note: Int, velocity: Int, played: BronzeDrummerRealtime.Result) {
        guard !drummerKits.isEmpty else { return }
        applyDrummerRealtime(played)
        guard velocity > 0 else { return }
        drummerCapture.offer(.note, number: note, channel: channel)
    }

    func applyDrummerRealtime(_ played: BronzeDrummerRealtime.Result) {
        for (module, stage) in played.stages { drummerPedal.set(module, stage) }
        for hit in played.hits {
            let sample = drummerKits[hit.module].flatMap { kit in
                kit.channels.indices.contains(hit.channel) ? BronzeDrummerSample(channel: kit[hit.channel], articulation: hit.articulation) : nil
            }
            drummerHits.post(moduleIndex: hit.module, channel: hit.channel, velocity: hit.velocity, articulation: hit.articulation, sample: sample)
        }
    }

    /// Retrato dos kits para o caminho rápido do MIDI: mapas, teclas de cada peça e se o módulo recebe notas.
    func refreshDrummerRealtime() {
        var modules: [Int: BronzeDrummerRealtime.Module] = [:]
        for (module, kit) in drummerKits where isDrummer(module) {
            var pieces: [BronzeDrummerRealtime.Piece] = []
            for index in BronzeDrummerKit.mappableIndices where index != BronzeDrummerKit.hihatPedalIndex {
                let channel = kit[index]
                guard channel.enabled, let maps = channel.mappings, !maps.isEmpty else { continue }
                let hihat = channel.family == .hihat
                var keys: [BronzeDrummerArticulation: Int] = [:]
                for articulation in hihat ? [BronzeDrummerArticulation.hihatClosed, .hihatSemiOpen, .hihatOpen] : [.normal] {
                    if let sample = BronzeDrummerSample(channel: channel, articulation: articulation) { keys[articulation] = sample.key ?? 60 }
                }
                pieces += maps.map { .init(channel: index, map: $0, hihat: hihat, keys: keys) }
            }
            let pedal = kit[BronzeDrummerKit.hihatPedalIndex]
            modules[module] = .init(receives: moduleReceivesNotes(module), pieces: pieces,
                                    pedal: pedal.enabled ? (pedal.mappings ?? []) : [],
                                    hihatChannels: kit.channels.indices.filter { kit[$0].family == .hihat })
        }
        drummerRealtime.update(modules, engine: engineState == .ready ? engine : nil)
    }

    /// CC: captura qualquer um para o Edit Map (o som e o pedal já foram pelo caminho rápido).
    func receiveDrummerControl(channel: Int, cc: Int, value: Int) {
        guard !drummerKits.isEmpty else { return }
        drummerCapture.controlValues[channel * 128 + cc] = value
        guard value > 0 else { return }
        drummerCapture.offer(.cc, number: cc, channel: channel)
    }

    /// Tecla do hihat no próximo toque. Sem pedal mapeado, o hihat toca fechado.
    func drummerHihatArticulation(_ module: Int) -> BronzeDrummerArticulation {
        guard let pedal = drummerKits[module]?[BronzeDrummerKit.hihatPedalIndex], pedal.enabled, !(pedal.mappings ?? []).isEmpty else { return .hihatClosed }
        switch drummerPedal.stage(module) {
        case .closed: return .hihatClosed
        case .semiOpen: return .hihatSemiOpen
        case .open: return .hihatOpen
        }
    }

    /// `articulation`: abertura fixa do hihat vinda do mapeamento (padrão GM: F#1 Close, G#1 Semi-open, A#1 Open); nil = segue o pedal.
    func playDrummerPiece(moduleIndex: Int, channel: Int, velocity: Int = 100, articulation fixed: BronzeDrummerArticulation? = nil) -> Bool {
        guard let kit = drummerKits[moduleIndex], kit.channels.indices.contains(channel), kit[channel].enabled else { return false }
        let piece = kit[channel]
        let articulation: BronzeDrummerArticulation = piece.family == .hihat ? (fixed ?? drummerHihatArticulation(moduleIndex)) : .normal
        let sample = BronzeDrummerSample(channel: piece, articulation: articulation)
        drummerHits.post(moduleIndex: moduleIndex, channel: channel, velocity: velocity, articulation: articulation, sample: sample)
        guard let sample, engineState == .ready, isDrummer(moduleIndex) else { return false }
        // Hihat fechado corta o aberto e o semiaberto; o semiaberto corta o aberto.
        if piece.family == .hihat {
            if articulation == .hihatClosed { chokeDrummerHihat(moduleIndex, keepSemiOpen: false, only: channel) }
            else if articulation == .hihatSemiOpen { chokeDrummerHihat(moduleIndex, keepSemiOpen: true, only: channel) }
        }
        // WAV toca inteiro: a tecla não importa.
        return engine.triggerDrummer(moduleIndex, channel: channel, key: sample.key ?? 60, velocity: min(127, max(1, velocity)))
    }

    /// Corta o hihat aberto (e o semiaberto, se `keepSemiOpen` for falso) nos canais de hihat.
    func chokeDrummerHihat(_ module: Int, keepSemiOpen: Bool, only channel: Int? = nil) {
        guard engineState == .ready, let kit = drummerKits[module] else { return }
        for index in kit.channels.indices where (channel ?? index) == index && kit[index].family == .hihat {
            _ = engine.chokeDrummer(module, channel: index, key: BronzeDrummerArticulation.hihatOpen.hihatKey ?? 46)
            if !keepSemiOpen { _ = engine.chokeDrummer(module, channel: index, key: BronzeDrummerArticulation.hihatSemiOpen.hihatKey ?? 44) }
        }
    }

    /// Grava os kits só quando a mão para (arrastar uma banda do EQ não grava o JSON a cada quadro).
    func scheduleDrummerSave() {
        drummerEngine.saveWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            BronzeDrummerKit.save(self.drummerKits)
        }
        drummerEngine.saveWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4, execute: work)
    }

    /// Manda ao motor o que mudou nos kits: liga/desliga a bateria do módulo, carrega as peças
    /// (SF2 do pacote; WAV na FX Percussion) e ajusta volume, Pan, Tuner, envelope e efeitos.
    func syncDrummerEngine(previous: [Int: BronzeDrummerKit]? = nil) {
        // Arrastando um fader, o EQ ou outro ajuste de som: só os canais mexidos vão para o motor. Os mapas
        // e as peças são os mesmos, e refazer tudo a cada movimento do dedo deixava o controle lento.
        if let previous, engineState == .ready, let changed = soundOnlyChanges(since: previous) {
            for (module, channels) in changed { if let kit = drummerKits[module] { syncDrummer(module, kit: kit, only: channels) } }
            return
        }
        refreshDrummerRealtime()
        guard engineState == .ready else { return }
        let cache = drummerEngine
        let active = Set(drummerKits.keys.filter { isDrummer($0) })
        let engine = self.engine
        for module in cache.enabled.subtracting(active) {
            cache.forget(module)
            audioQueue.async { engine.disableDrummer(module) }
        }
        for module in active.sorted() { if let kit = drummerKits[module] { syncDrummer(module, kit: kit) } }
    }

    /// Canais em que só mudou o som (volume, Pan, envelope e efeitos). nil = mudou mais alguma coisa.
    private func soundOnlyChanges(since previous: [Int: BronzeDrummerKit]) -> [Int: Set<Int>]? {
        guard previous.count == drummerKits.count else { return nil }
        func sameRest(_ old: BronzeDrummerChannel, _ new: BronzeDrummerChannel) -> Bool {
            var old = old
            old.volume = new.volume; old.pan = new.pan; old.envelope = new.envelope
            old.equalizer = new.equalizer; old.compressor = new.compressor
            old.reverb = new.reverb; old.delay = new.delay; old.presetNames = new.presetNames
            return old == new
        }
        var result: [Int: Set<Int>] = [:]
        for (module, kit) in drummerKits {
            guard var old = previous[module], old.channels.count == kit.channels.count else { return nil }
            guard old != kit else { continue }
            guard drummerEngine.enabled.contains(module), isDrummer(module) else { return nil }
            var channels = Set<Int>()
            for index in kit.channels.indices where old.channels[index] != kit.channels[index] {
                guard sameRest(old.channels[index], kit.channels[index]) else { return nil }
                channels.insert(index)
            }
            if old.master != kit.master {
                guard sameRest(old.master, kit.master) else { return nil }
                channels.insert(BronzeDrummerKit.masterIndex)
            }
            old.channels = kit.channels; old.master = kit.master
            guard old == kit else { return nil }
            result[module] = channels
        }
        return result
    }

    private func syncDrummer(_ module: Int, kit: BronzeDrummerKit, only: Set<Int>? = nil) {
        let cache = drummerEngine
        let engine = self.engine
        var work: [@Sendable () -> Void] = []
        if !cache.enabled.contains(module) {
            cache.enabled.insert(module)
            work.append { _ = engine.enableDrummer(module) }
        }
        let depth = Float(kit.velocityDepth) / 100
        if cache.velocityDepth[module] != depth {
            cache.velocityDepth[module] = depth
            work.append { _ = engine.configureDrummerVelocityDepth(module, depth: depth) }
        }
        let count = min(BronzeDrummerKit.channelCount, kit.channels.count)
        for index in 0...count {
            let channel = index == count ? kit.master : kit.channels[index]
            let target = index == count ? BronzeDrummerKit.masterIndex : index
            if let only, !only.contains(target) { continue }
            let id = module * 100 + target
            if index < count {
                // Peça: a chave do R2 e se o arquivo já está no aparelho (o pacote pode chegar depois).
                // O disco só é consultado quando a peça muda ou a tela abre (forgetSources).
                let pieceKey = channel.catalogPiece?.key
                if cache.pieceKeys[id] != .some(pieceKey) || cache.sources[id] == nil {
                    cache.pieceKeys[id] = .some(pieceKey)
                    let url = pieceKey.flatMap { BronzeDrummerPack.localURL($0) }
                    let exists = url.map { FileManager.default.fileExists(atPath: $0.path) } ?? false
                    let source = exists ? url?.path : nil
                    cache.sources[id] = .some(source)
                    let wave = channel.catalogPiece?.wave == true
                    work.append {
                        guard let source else { engine.clearDrummerChannel(target, moduleIndex: module); return }
                        let loaded = wave ? engine.loadDrummerSample(source, moduleIndex: module, channel: target)
                                          : engine.loadDrummerSoundFont(source, moduleIndex: module, channel: target)
                        if !loaded { NSLog("[BronzeDrummer] falha ao carregar %@", source) }
                    }
                }
                let envelope = channel.envelope
                if cache.envelopes[id] != envelope {
                    cache.envelopes[id] = envelope
                    work.append {
                        _ = engine.configureDrummerEnvelope(module, channel: target, enabled: envelope.enabled,
                            attackMs: Float(envelope.attackMs), decayMs: Float(envelope.decayMs), sustainDb: Float(envelope.sustainDb),
                            sustainMs: Float(envelope.sustainTimeMs), releaseMs: Float(envelope.releaseMs))
                    }
                }
                // Kick, Snare e Toms são mono (fade de 30 ms); FX Percussion fica com quatro vozes por
                // nota; pratos e hihat soam livres por cima.
                let mode = channel.strikeMode
                if cache.monos[id] != mode {
                    cache.monos[id] = mode
                    work.append { _ = engine.configureDrummerStrikeMode(module, channel: target, mode: mode) }
                }
            }
            let gain: Float = channel.enabled && channel.volume > 0 ? Float(pow(10, BronzeModuleGain.decibels(channel.volume) / 20)) : 0
            let mix = [gain, Float(channel.pan ?? 0), Float(channel.envelope.pitch ?? 0)]
            if cache.mixes[id] != mix {
                cache.mixes[id] = mix
                // Volume e Pan vão direto (sem fila): o fader responde na hora.
                _ = engine.configureDrummerMix(module, channel: target, gain: mix[0], pan: mix[1], tuning: mix[2])
            }
            let effects = BronzeDrummerEngineCache.Effects(equalizer: channel.equalizer, compressor: channel.compressor,
                                                           reverb: channel.reverb, delay: index == count ? BronzeDelay() : channel.delay)
            if cache.effects[id] != effects {
                cache.effects[id] = effects
                // Arrastando o EQ chegam dezenas de valores por segundo: o motor recebe só o último.
                if cache.effectsMailbox.post(id, effects) {
                    let mailbox = cache.effectsMailbox
                    work.append {
                        for (key, value) in mailbox.take() {
                            Self.sendDrummerEffects(value, module: key / 100, channel: key % 100, engine: engine)
                        }
                    }
                }
            }
        }
        guard !work.isEmpty else { return }
        audioQueue.async { for item in work { item() } }
    }

    nonisolated private static func sendDrummerEffects(_ effects: BronzeDrummerEngineCache.Effects, module: Int, channel: Int,
                                                       engine: HookKeysNativeEngine) {
        let eq = effects.equalizer, reverb = effects.reverb, delay = effects.delay
        _ = engine.configureDrummerEffects(module, channel: channel, eqEnabled: eq.enabled,
            types: eq.bands.map { NSNumber(value: $0.type) },
            frequencies: eq.bands.map { NSNumber(value: $0.frequency) },
            gains: eq.bands.map { NSNumber(value: $0.gain) }, qualities: eq.bands.map { NSNumber(value: $0.quality) },
            cutStages: eq.bands.map { NSNumber(value: $0.cutStages) },
            compressorEnabled: effects.compressor.enabled, compressor: effects.compressor.values.map { NSNumber(value: $0) },
            reverbEnabled: reverb.enabled, impulse: reverb.impulse, reverbMix: Float(reverb.mix), reverbDecay: Float(reverb.decay),
            reverbLowCut: Float(reverb.lowCut), reverbMod: Float(reverb.mod),
            delayEnabled: delay.enabled, delaySync: delay.sync, delayMs: Float(delay.milliseconds),
            beatMultiplier: Float(delay.beatMultiplier), feedback: Float(delay.feedback), delayMix: Float(delay.mix))
    }
}

struct BronzeDrummerEditor: View {
    private enum Tab: String, CaseIterable, Identifiable { case kit = "Kit", mixer = "Mixer", editMap = "Edit Map", amp = "Amp"; var id: String { rawValue } }
    private enum Effect: String, CaseIterable, Identifiable {
        case envelope = "Envelope", eq = "EQ", compressor = "Compressor", reverb = "Reverb", delay = "Delay"
        var id: String { rawValue }
        /// Envelope, EQ e Compressor têm presets próprios dos parâmetros.
        var presetKind: BronzeDrummerParameterPreset.Kind? {
            switch self {
            case .envelope: return .envelope
            case .eq: return .equalizer
            case .compressor: return .compressor
            case .reverb: return .reverb
            case .delay: return .delay
            }
        }
        var palette: BronzeDeckPalette {
            switch self { case .envelope: return .bronze; case .eq: return .cyan; case .compressor: return .yellow; case .reverb: return .green; case .delay: return .purple }
        }
    }
    private static let silentLevel = BronzeLiveValue(SIMD2<Double>(0, 0))

    @ObservedObject var model: BronzeNativeAppModel
    let moduleIndex: Int
    @Environment(\.dismiss) private var dismiss
    // Edit Map ainda não tem tela: o botão fica lá, sem trocar a aba.
    @State private var tab: Tab = .mixer
    @State private var selected = 0
    /// Canal com o modal do Pan aberto (tocar e segurar no nome do canal, no mixer).
    @State private var panChannel: Int?
    @State private var effect: Effect = .envelope
    /// O Master tem só EQ, Compressor e Reverb; os canais têm todos os efeitos.
    private static let masterEffects: [Effect] = [.eq, .compressor, .reverb]
    private var effects: [Effect] { selected == BronzeDrummerKit.masterIndex ? Self.masterEffects : Effect.allCases }
    @State private var showPieceMenu = false
    // Lista e Save valem para o preset geral (.kit) e para os de cada efeito.
    @State private var presetListKind: BronzeDrummerParameterPreset.Kind?
    @State private var saveKind: BronzeDrummerParameterPreset.Kind?
    @State private var newPresetName = ""
    @State private var presetConflict: PresetConflict?
    /// Categoria aberta na lista de kits: User (salvos pelo usuário) ou Bronze (de fábrica).
    @State private var kitCategory = "User"
    private struct PresetConflict { let name: String; let kind: BronzeDrummerParameterPreset.Kind }
    @State private var presetToDelete: BronzeDrummerParameterPreset?
    /// Preset segurado na lista: mostra o botão Deletar em cima dele.
    @State private var presetHeld: UUID?
    @ObservedObject private var parameterPresets = BronzeDrummerPresetStore.shared
    /// Mapeamento com a curva de velocity aberta (toque longo no slot do Edit Map).
    @State private var velocityMapping: UUID?
    /// Categoria aberta na lista de presets do Edit Map (User ou Bronze, onde vai entrar o GM).
    @State private var mapCategory = "User"

    private var kit: Binding<BronzeDrummerKit> {
        Binding(get: { model.drummerKits[moduleIndex] ?? BronzeDrummerKit() },
                set: { model.drummerKits[moduleIndex] = $0 })
    }
    private func channel(_ index: Int) -> Binding<BronzeDrummerChannel> {
        Binding(get: { kit.wrappedValue[index] }, set: { kit.wrappedValue[index] = $0 })
    }

    var body: some View {
        dialogs(screen)
            // O HiHat Pedal só existe no Edit Map: fora dele a seleção volta para o Hihat.
            .onChange(of: tab) { value in leaveEditMap(value) }
            .onChange(of: selected) { value in
                if value == BronzeDrummerKit.masterIndex, !Self.masterEffects.contains(effect) { effect = .eq }
            }
            .environment(\.bronzeConfigurationBorders, true)
            .background(BronzeScreenBackground()).preferredColorScheme(.dark)
    }

    private func leaveEditMap(_ value: Tab) {
        if value != .editMap, selected > BronzeDrummerKit.masterIndex { selected = pieceIndex }
    }

    private var screen: some View {
        GeometryReader { screen in
            VStack(spacing: 8) {
                header.frame(height: 42)
                if tab == .kit {
                    kitView.frame(maxHeight: .infinity)
                } else if tab == .amp {
                    BronzeDrummerAmpEditor(depth: Binding(get: { kit.wrappedValue.velocityDepth },
                                                          set: { kit.wrappedValue.ampDepth = $0 }))
                        .frame(maxHeight: .infinity)
                } else {
                    HStack(spacing: 8) {
                        piecePanel.frame(width: min(360, max(220, screen.size.width * 0.28)))
                        if tab == .editMap {
                            VStack(spacing: 6) {
                                mapPresetStrip
                                BronzeDrummerEditMap(channel: channel(selected), capture: model.drummerCapture,
                                                     pedal: selected == BronzeDrummerKit.hihatPedalIndex,
                                                     locked: kit.wrappedValue.mapPresetName == BronzeDrummerPresetStore.gmMapName) { velocityMapping = $0 }
                                    .id(selected)
                            }
                        } else {
                            effectsPanel
                        }
                    }.frame(maxHeight: .infinity)
                }
                // Os faders ocupam 30% da altura da tela.
                mixer.frame(height: screen.size.height * 0.30)
            }
        }
        .padding(10)
        // Tela aberta: os medidores do mixer seguem este módulo e as peças são conferidas de novo.
        .onAppear {
            model.drummerMeterModule = moduleIndex
            model.drummerEngine.forgetSources()
            model.syncDrummerEngine()
            // Pacote de uma versão anterior: os arquivos novos (até 100 MB) baixam sozinhos e entram no kit.
            let pack = model.drummerPack
            if !pack.installed, !pack.downloading, pack.missingBytes <= 100 * 1_048_576 {
                pack.start { [weak model] in
                    model?.drummerEngine.forgetSources()
                    model?.syncDrummerEngine()
                }
            }
        }
        .onDisappear { if model.drummerMeterModule == moduleIndex { model.drummerMeterModule = nil } }
        .overlay { if showPieceMenu { pieceMenu } }
        .overlay { if let kind = presetListKind { parameterPresetMenu(kind) } }
        .overlay { if let kind = saveKind { savePresetDialog(kind) } }
        .overlay { if let id = velocityMapping { velocityMenu(id) } }
    }

    private func dialogs<Content: View>(_ content: Content) -> some View {
        content
        .alert("Já existe um preset com esse nome", isPresented: Binding(get: { presetConflict != nil }, set: { if !$0 { presetConflict = nil } }),
               presenting: presetConflict) { conflict in
            Button("Salvar por cima") { storePreset(conflict.kind, name: conflict.name) }
            Button("Criar outro") { storePreset(conflict.kind, name: parameterPresets.nextName(after: conflict.name, kind: conflict.kind)) }
            Button("Cancelar", role: .cancel) {}
        } message: { conflict in Text("“\(conflict.name)” já está salvo. Quer salvar por cima ou criar outro com o próximo número?") }
        .alert(presetToDelete?.kind == .kit ? "Deletar kit?" : "Deletar preset?",
               isPresented: Binding(get: { presetToDelete != nil }, set: { if !$0 { presetToDelete = nil } }),
               presenting: presetToDelete) { preset in
            Button("Deletar", role: .destructive) { parameterPresets.remove(preset); presetToDelete = nil }
            Button("Cancelar", role: .cancel) { presetToDelete = nil }
        } message: { preset in Text(preset.kind == .kit ? "O kit \(preset.name) sai da lista. Os módulos que já estão com ele continuam como estão."
                                    : "O preset \(preset.name) sai da lista. Os canais que já usam esses ajustes continuam como estão.") }
    }

    // MARK: Cabeçalho

    private var header: some View {
        let changed = model.drummerHasChanges(moduleIndex)
        let name = kit.wrappedValue.presetName
        // Preset de fábrica (Bronze) não pode ser salvo por cima: o Save fica apagado e só vale o Save As.
        let factory = BronzeDrummerPresetStore.isReservedName(name, kind: .kit)
        // Logo à esquerda e, logo depois dela, o preset + Save + Save As; a folga fica antes do seletor de tela.
        return HStack(spacing: 12) {
            BronzeDrummerLogo()
            HStack(spacing: 8) {
            // Nome do preset geral: amarelo com * enquanto há mudança sem salvar, verde quando salvo.
            // Tocar abre a lista dos kits salvos.
            Button {
                kitCategory = BronzeDrummerPresetStore.factoryKits.contains { $0.name == name } ? "Bronze" : "User"
                presetListKind = .kit
            } label: {
                HStack(spacing: 6) {
                    Text(changed ? "\(name)*" : name)
                        .font(.bronzeUI(16)).lineLimit(1).minimumScaleFactor(0.6)
                        .foregroundStyle(Color(bronzeHex: changed ? 0xffd23f : 0x47e08a))
                    Spacer(minLength: 4)
                    Image(systemName: "chevron.down").font(.system(size: 11, weight: .bold)).foregroundStyle(.white)
                }
                .padding(.horizontal, 12).frame(width: 340, height: 36, alignment: .leading)
                .background(RoundedRectangle(cornerRadius: 7).fill(Color(bronzeHex: 0x060d11)))
                .overlay(RoundedRectangle(cornerRadius: 7).stroke(Color.white.opacity(0.12)))
            }.buttonStyle(.plain)
                .accessibilityLabel("Preset \(name)").accessibilityValue(changed ? "Alterado, sem salvar" : "Salvo")
                .accessibilityHint("Abre a lista de kits salvos")
            // Save: grava por cima do preset selecionado, sem perguntar o nome.
            Button("Save") { storePreset(.kit, name: name) }
                .buttonStyle(BronzeDeckButtonStyle(palette: changed && !factory ? .green : .grey, selected: changed && !factory, size: 13))
                .frame(width: 84, height: 36)
                .opacity(factory ? 0.4 : 1).disabled(factory || name.isEmpty)
                .accessibilityIdentifier("bronze.drummer.save")
                .accessibilityHint(factory ? "Preset de fábrica: use o Save As" : "Salva por cima de \(name)")
            // Save As: um preset novo, com nome.
            Button("Save As") { newPresetName = BronzeDrummerPresetStore.defaultName(.kit); saveKind = .kit }
                .buttonStyle(BronzeDeckButtonStyle(palette: .grey, selected: false, size: 13))
                .frame(width: 96, height: 36)
                .accessibilityIdentifier("bronze.drummer.saveAs")
            }
            .padding(.leading, 12)
            Spacer(minLength: 24)
            screenMenu
            Button("Voltar") { dismiss() }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 110)
        }
    }

    /// Um botão só para trocar de tela: abre a lista flutuante com Kit, Mixer, Edit Map e Amp.
    private var screenMenu: some View {
        Menu {
            ForEach(Tab.allCases) { value in
                Button { tab = value } label: {
                    if tab == value { Label(value.rawValue, systemImage: "checkmark") } else { Text(value.rawValue) }
                }
            }
        } label: {
            HStack(spacing: 8) {
                Text(tab.rawValue).font(.bronzeUI(15))
                Image(systemName: "chevron.down").font(.system(size: 12, weight: .bold))
            }
            .foregroundStyle(.black).frame(width: 150, height: 36)
            .background(LinearGradient(colors: [Color(bronzeHex: 0xe8ad70), Color(bronzeHex: 0xc8874a)], startPoint: .top, endPoint: .bottom))
            .clipShape(BronzeTheme.buttonShape)
        }
        .accessibilityLabel("Tela do Bronze Drummer").accessibilityValue(tab.rawValue)
        .accessibilityIdentifier("bronze.drummer.screen")
    }

    // MARK: Peça (esquerda)

    /// Peça mostrada à esquerda: o HiHat Pedal mostra o Hihat.
    private var pieceIndex: Int {
        switch selected {
        case BronzeDrummerKit.hihatPedalIndex: return BronzeDrummerKit.hihatIndex
        default: return selected
        }
    }

    private var piecePanel: some View {
        let binding = channel(pieceIndex)
        let current = binding.wrappedValue
        let pieces = current.catalogPieces
        // Extra 1-3 e FX 1-2 escolhem qualquer tipo; Tom 1-3 escolhem a medida do tom e Surdo 1-2 a do surdo; os outros ficam travados.
        let types = selected == BronzeDrummerKit.hihatPedalIndex ? [] : current.category?.pieceTypes ?? []
        let free = types.count > 1
        return VStack(spacing: 8) {
            Menu {
                ForEach(types) { type in
                    Button {
                        // Trocou o tipo (ou a pasta do prato: Ride, Crash, China-Splash): volta na primeira peça.
                        if binding.wrappedValue.family != type.family || (type.family == .cymbal && binding.wrappedValue.drumSize != type.size) {
                            binding.wrappedValue.extraFamily = type.family
                            binding.wrappedValue.piece = 0
                        }
                        binding.wrappedValue.size = type.size
                    } label: {
                        if current.pieceType == type { Label(type.title, systemImage: "checkmark") } else { Text(type.title) }
                    }
                }
            } label: {
                HStack(spacing: 8) {
                    Text(selected == BronzeDrummerKit.hihatPedalIndex ? "Pedal · Hihat" : current.pieceType?.title ?? "Master").font(.bronzeUI(15))
                    Image(systemName: free ? "chevron.down" : "lock.fill").font(.system(size: 12, weight: .bold))
                }
                .foregroundStyle(.black).frame(maxWidth: .infinity).frame(height: 38)
                .background(LinearGradient(colors: [Color(bronzeHex: 0xe8ad70), Color(bronzeHex: 0xc8874a)], startPoint: .top, endPoint: .bottom))
                .clipShape(BronzeTheme.buttonShape)
                .opacity(free ? 1 : 0.55)
            }
            .disabled(!free)
            .accessibilityLabel("Tipo da peça").accessibilityValue(current.pieceType?.title ?? "Master")
            // Tocar na peça reproduz o som dela no velocity 100.
            // A altura do toque é o velocity: embaixo fraco, em cima forte (127).
            BronzeDrumPad(label: current.name, press: { velocity in
                model.playDrummerPiece(moduleIndex: moduleIndex, channel: selected == BronzeDrummerKit.hihatPedalIndex ? pieceIndex : selected, velocity: velocity)
            }) { BronzeDrumPieceArt(family: current.family, piece: current.piece, image: current.pieceImage(min(current.piece, max(0, pieces.count - 1)))) }
            HStack(spacing: 6) {
                Button { step(-1) } label: { Image(systemName: "chevron.left").font(.system(size: 16, weight: .bold)) }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 52)
                    .accessibilityLabel("Peça anterior")
                Button { showPieceMenu = true } label: {
                    VStack(spacing: 1) {
                        Text(pieces.indices.contains(current.piece) ? current.pieceTitle(current.piece) : current.name)
                            .font(.bronzeUI(13)).lineLimit(1).minimumScaleFactor(0.6)
                        Text(pieces.isEmpty ? "Saída geral" : "\(current.piece + 1) de \(pieces.count)")
                            .font(.bronzeUI(9)).foregroundStyle(.secondary)
                    }
                    .foregroundStyle(.white)
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Color(bronzeHex: 0x060d11)).cornerRadius(7)
                    .overlay(RoundedRectangle(cornerRadius: 7).stroke(Color.white.opacity(0.12)))
                }.buttonStyle(.plain).accessibilityHint("Abre a lista de peças")
                Button { step(1) } label: { Image(systemName: "chevron.right").font(.system(size: 16, weight: .bold)) }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .grey)).frame(width: 52)
                    .accessibilityLabel("Próxima peça")
            }.frame(height: 44).disabled(pieces.isEmpty)
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color.black.opacity(0.25)))
    }

    // MARK: Edit Map: presets do mapa e curva de velocity do mapeamento

    /// Seletor (lista User/Bronze) e Save do mapa inteiro, igual aos presets dos efeitos.
    private var mapPresetStrip: some View {
        let name = kit.wrappedValue.mapPresetName
        return HStack(spacing: 6) {
            Button {
                // Abre na categoria do mapa em uso: GM e os de fábrica ficam em Bronze.
                mapCategory = BronzeDrummerPresetStore.bronzeMaps.contains { $0.name == kit.wrappedValue.mapPresetName } ? "Bronze" : "User"
                presetListKind = .map
            } label: {
                HStack(spacing: 8) {
                    Image(systemName: "folder").font(.system(size: 13, weight: .semibold))
                    Text(name ?? "Presets do Edit Map").font(.bronzeUI(13)).lineLimit(1).minimumScaleFactor(0.7)
                        .foregroundStyle(name == nil ? Color.secondary : Color.bronzeLight)
                    Spacer(minLength: 4)
                    Image(systemName: "chevron.down").font(.system(size: 11, weight: .bold))
                }
                .foregroundStyle(.white).padding(.horizontal, 10).frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(RoundedRectangle(cornerRadius: 7).fill(Color(bronzeHex: 0x060d11)))
                .overlay(RoundedRectangle(cornerRadius: 7).stroke(Color.white.opacity(0.14)))
            }.buttonStyle(.plain).accessibilityIdentifier("bronze.drummer.mapPresetSelector")
            Button("Save") {
                newPresetName = BronzeDrummerPresetStore.defaultName(.map)
                saveKind = .map
            }
            .buttonStyle(BronzeDeckButtonStyle(palette: .green, size: 12)).frame(width: 90)
            .accessibilityIdentifier("bronze.drummer.mapPresetSave")
        }.frame(height: 32)
    }

    private func applyMap(_ preset: BronzeDrummerParameterPreset) {
        guard let map = preset.map else { return }
        kit.wrappedValue.mappings = map
        kit.wrappedValue.mapPresetName = preset.name
    }

    private func velocityMenu(_ id: UUID) -> some View {
        let binding = channel(selected)
        let title = binding.wrappedValue.mappings?.first { $0.id == id }?.title ?? ""
        let velocity = Binding<BronzeDrummerVelocity>(
            get: { binding.wrappedValue.mappings?.first { $0.id == id }?.velocity ?? BronzeDrummerVelocity() },
            set: { value in
                guard let index = binding.wrappedValue.mappings?.firstIndex(where: { $0.id == id }) else { return }
                binding.wrappedValue.mappings?[index].velocity = value
            })
        return ZStack {
            Color.black.opacity(0.6).ignoresSafeArea().onTapGesture { velocityMapping = nil }
            VStack(spacing: 10) {
                HStack {
                    Text("Velocity · \(binding.wrappedValue.name) · \(title)").font(.bronzeUI(16)).foregroundStyle(Color.bronzeLight).lineLimit(1)
                    Spacer()
                    Button("Fechar") { velocityMapping = nil }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 100, height: 34)
                }
                BronzeDrummerVelocityEditor(velocity: velocity, invertible: selected == BronzeDrummerKit.hihatPedalIndex).frame(height: 320)
            }
            .padding(14).frame(maxWidth: 820)
            .background(RoundedRectangle(cornerRadius: 12).fill(BronzeTheme.surface))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.bronze.opacity(0.6)))
            .padding(30)
        }
    }

    // MARK: Kit (foto da bateria)

    /// Onde cada canal fica na foto do kit (kit.png, 1942 × 809), em fração da imagem.
    private static let kitSpots: [BronzeDrummerCategory: CGRect] = {
        func spot(_ x: Double, _ y: Double, _ rx: Double, _ ry: Double) -> CGRect {
            CGRect(x: (x - rx) / 1942, y: (y - ry) / 809, width: rx * 2 / 1942, height: ry * 2 / 809)
        }
        return [
            .kick: spot(967, 495, 158, 155), .snare1: spot(719, 405, 123, 75), .fx2: spot(335, 405, 103, 53),
            .hihat: spot(482, 257, 124, 28), .tom1: spot(785, 265, 88, 79), .tom2: spot(961, 259, 77, 71),
            .tom3: spot(1134, 260, 87, 80), .surdo1: spot(1256, 459, 128, 141), .surdo2: spot(1511, 473, 128, 139),
            .extra1: spot(609, 90, 163, 37), .extra2: spot(945, 68, 115, 22), .fx3: spot(1434, 115, 186, 58)
        ]
    }()
    /// Os de trás primeiro: bumbo e surdos embaixo, pratos por cima.
    private static let kitOrder: [BronzeDrummerCategory] = [.kick, .surdo1, .surdo2, .tom1, .tom2, .tom3, .fx2, .snare1, .hihat, .extra1, .extra2, .fx3]

    // A foto preenche a área toda: em cada tela só as laterais (ou o topo) do estúdio são cortados.
    private var kitView: some View {
        GeometryReader { area in
            let image = BronzeDrummerImages.image(named: kit.wrappedValue.photo) ?? BronzeDrummerImages.kit
            let size = image?.size ?? CGSize(width: 1942, height: 809)
            let scale = max(area.size.width / max(1, size.width), area.size.height / max(1, size.height))
            let width = size.width * scale, height = size.height * scale
            let origin = CGPoint(x: (area.size.width - width) / 2, y: (area.size.height - height) / 2)
            ZStack(alignment: .topLeading) {
                if let image {
                    Image(uiImage: image).resizable().interpolation(.high)
                        .frame(width: width, height: height).offset(x: origin.x, y: origin.y)
                }
                ForEach(Self.kitOrder) { category in
                    if let index = kit.wrappedValue.channels.firstIndex(where: { $0.category == category }), let spot = Self.kitSpots[category] {
                        kitSpot(index, rect: CGRect(x: origin.x + spot.minX * width, y: origin.y + spot.minY * height,
                                                    width: spot.width * width, height: spot.height * height))
                    }
                }
            }
            .frame(width: area.size.width, height: area.size.height, alignment: .topLeading)
            .clipShape(RoundedRectangle(cornerRadius: 10))
        }
        .background(RoundedRectangle(cornerRadius: 10).fill(Color.black))
    }

    private func kitSpot(_ index: Int, rect: CGRect) -> some View {
        let value = kit.wrappedValue.channels[index]
        // Na aba Kit a peça só toca e acende: não seleciona o canal.
        return BronzeKitSpot(hits: model.drummerHits, moduleIndex: moduleIndex, channel: index, name: value.name, enabled: value.enabled) {
            model.playDrummerPiece(moduleIndex: moduleIndex, channel: index, velocity: 100)
        }
        .frame(width: rect.width, height: rect.height)
        .position(x: rect.midX, y: rect.midY)
    }

    /// Menu flutuante com todas as peças da categoria, 6 por linha; a escolhida fica acesa.
    private var pieceMenu: some View {
        let binding = channel(pieceIndex)
        let current = binding.wrappedValue
        let pieces = current.catalogPieces
        return ZStack {
            Color.black.opacity(0.6).ignoresSafeArea().onTapGesture { showPieceMenu = false }
            VStack(spacing: 10) {
                HStack {
                    Text("\(current.pieceType?.title ?? current.name) · \(current.name)").font(.bronzeUI(16)).foregroundStyle(Color.bronzeLight)
                    Spacer()
                    Button("Fechar") { showPieceMenu = false }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 100, height: 34)
                }
                ScrollView {
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 6), spacing: 8) {
                        ForEach(pieces.indices, id: \.self) { index in
                            let chosen = index == current.piece
                            Button {
                                binding.wrappedValue.piece = index
                                showPieceMenu = false
                            } label: {
                                VStack(spacing: 4) {
                                    BronzeDrumPieceArt(family: current.family, piece: index, image: current.pieceImage(index)).frame(height: 78)
                                    Text(current.pieceTitle(index)).font(.bronzeUI(10)).lineLimit(2).multilineTextAlignment(.center)
                                        .minimumScaleFactor(0.7).frame(height: 28)
                                }
                                .foregroundStyle(chosen ? Color.bronzeLight : .white)
                                .padding(6).frame(maxWidth: .infinity)
                                .background(RoundedRectangle(cornerRadius: 8).fill(Color.black))
                                .overlay(RoundedRectangle(cornerRadius: 8).stroke(chosen ? Color.bronzeLight : Color.white.opacity(0.1), lineWidth: chosen ? 2.5 : 1))
                            }.buttonStyle(.plain)
                                .accessibilityLabel(current.pieceTitle(index)).accessibilityAddTraits(chosen ? .isSelected : [])
                        }
                    }
                }
            }
            .padding(14).frame(maxWidth: 900).fixedSize(horizontal: false, vertical: true)
            .background(RoundedRectangle(cornerRadius: 12).fill(BronzeTheme.surface))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.bronze.opacity(0.6)))
            .padding(30)
        }
    }

    private func step(_ direction: Int) {
        let binding = channel(pieceIndex)
        let count = binding.wrappedValue.catalogPieces.count
        guard count > 0 else { return }
        binding.wrappedValue.piece = (binding.wrappedValue.piece + direction + count) % count
    }

    // MARK: Efeitos (direita)

    private var effectsPanel: some View {
        let current = channel(selected)
        return VStack(spacing: 6) {
            HStack(spacing: 2) {
                Text(current.wrappedValue.name.uppercased()).font(.bronzeUI(12)).foregroundStyle(Color.bronzeLight)
                    .lineLimit(1).minimumScaleFactor(0.6).frame(width: 74)
                ForEach(effects) { value in
                    Button(value.rawValue) { effect = value }
                        .buttonStyle(BronzeConfigTabStyle(palette: value.palette, selected: effect == value))
                }
                let enabled = effectEnabled(current.wrappedValue)
                Button(enabled ? "ON" : "OFF") { setEffectEnabled(!enabled) }
                    .buttonStyle(BronzeConfigActionStyle(kind: enabled ? .on : .off)).frame(width: 76)
            }.frame(height: 36)
            if let kind = effect.presetKind { presetStrip(kind, channel: current.wrappedValue) }
            GeometryReader { area in
                Group {
                    switch effect {
                    case .envelope: BronzeDrummerEnvelopeEditor(envelope: current.envelope)
                    case .eq: BronzeNativeEqualizerEditor(model: model, moduleIndex: moduleIndex, channel: current.equalizer, drummerChannel: selected)
                    case .compressor: BronzeNativeProcessorEditor(model: model, moduleIndex: moduleIndex, kind: .compressor, channel: current.compressor, drummerChannel: selected)
                    case .reverb: BronzeNativeReverbEditor(model: model, moduleIndex: moduleIndex, channel: current.reverb)
                    case .delay: BronzeNativeDelayEditor(model: model, moduleIndex: moduleIndex, channel: current.delay)
                    }
                }
                .frame(width: area.size.width, height: area.size.height)
                .environment(\.bronzeContentSize, area.size)
                .id("\(selected)-\(effect.rawValue)")
            }
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color.black.opacity(0.25)))
    }

    /// Faixa embaixo das abas: o seletor abre a lista de presets do efeito e o Save guarda o canal.
    private func presetStrip(_ kind: BronzeDrummerParameterPreset.Kind, channel value: BronzeDrummerChannel) -> some View {
        let name = value.presetNames?[kind.rawValue]
        return HStack(spacing: 6) {
            Button { presetListKind = kind } label: {
                HStack(spacing: 8) {
                    Image(systemName: "folder").font(.system(size: 13, weight: .semibold))
                    Text(name ?? "Presets de \(kind.title)").font(.bronzeUI(13)).lineLimit(1).minimumScaleFactor(0.7)
                        .foregroundStyle(name == nil ? Color.secondary : Color.bronzeLight)
                    Spacer(minLength: 4)
                    Image(systemName: "chevron.down").font(.system(size: 11, weight: .bold))
                }
                .foregroundStyle(.white).padding(.horizontal, 10).frame(maxWidth: .infinity, maxHeight: .infinity)
                .background(RoundedRectangle(cornerRadius: 7).fill(Color(bronzeHex: 0x060d11)))
                .overlay(RoundedRectangle(cornerRadius: 7).stroke(Color.white.opacity(0.14)))
            }.buttonStyle(.plain).accessibilityIdentifier("bronze.drummer.presetSelector")
            Button("Save") {
                newPresetName = BronzeDrummerPresetStore.defaultName(kind)
                saveKind = kind
            }
            .buttonStyle(BronzeDeckButtonStyle(palette: .green, size: 12)).frame(width: 90)
            .accessibilityIdentifier("bronze.drummer.presetSave")
        }.frame(height: 32)
    }

    /// Lista flutuante dos presets (kit inteiro ou efeito do canal): toque aplica, segurar apaga.
    private func parameterPresetMenu(_ kind: BronzeDrummerParameterPreset.Kind) -> some View {
        let binding = channel(selected)
        let categorized = kind == .kit || kind == .map
        let category = kind == .map ? mapCategory : kitCategory
        let factory = categorized && category == "Bronze"
        // Edit Map: o GM vem primeiro na categoria Bronze; o Empty, na User (os dois fixos).
        let list = factory ? (kind == .map ? BronzeDrummerPresetStore.bronzeMaps : BronzeDrummerPresetStore.factoryKits)
            : BronzeDrummerPresetStore.builtIns(kind) + parameterPresets.presets(kind)
        let currentName = kind == .kit ? kit.wrappedValue.presetName : kind == .map ? kit.wrappedValue.mapPresetName
            : binding.wrappedValue.presetNames?[kind.rawValue]
        return ZStack {
            Color.black.opacity(0.6).ignoresSafeArea().onTapGesture { presetHeld = nil; presetListKind = nil }
            VStack(spacing: 10) {
                HStack {
                    Text(kind == .kit ? "Presets do Bronze Drummer" : kind == .map ? "Presets do Edit Map" : "Presets de \(kind.title) · \(binding.wrappedValue.name)")
                        .font(.bronzeUI(16)).foregroundStyle(Color.bronzeLight)
                    Spacer()
                    Button("Fechar") { presetHeld = nil; presetListKind = nil }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 100, height: 34)
                }
                if categorized {
                    HStack(spacing: 6) {
                        ForEach(["User", "Bronze"], id: \.self) { value in
                            Button(value) { if kind == .map { mapCategory = value } else { kitCategory = value } }
                                .buttonStyle(BronzeConfigTabStyle(palette: value == "User" ? .blue : .bronze, selected: category == value))
                                .frame(width: 140, height: 34)
                                .accessibilityIdentifier("bronze.drummer.\(kind.rawValue)Category.\(value)")
                        }
                        Spacer()
                    }
                }
                if list.isEmpty {
                    Text(factory ? "Ainda não há presets Bronze."
                         : kind == .kit ? "Nenhum kit salvo. Use o Save do topo para guardar o kit inteiro."
                         : kind == .map ? "Nenhum mapa salvo. Use o Save para guardar o Edit Map inteiro."
                                        : "Nenhum preset salvo. Use o Save para guardar os ajustes deste canal.")
                        .font(.bronzeUI(12)).foregroundStyle(.secondary).multilineTextAlignment(.center).padding(.vertical, 18)
                } else {
                    ScrollView {
                        LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 4), spacing: 8) {
                            ForEach(list) { preset in
                                let chosen = preset.name == currentName
                                Text(preset.name).font(.bronzeUI(12)).lineLimit(2).multilineTextAlignment(.center)
                                    .foregroundStyle(chosen ? Color.bronzeLight : .white).frame(maxWidth: .infinity).frame(height: 46)
                                    .background(RoundedRectangle(cornerRadius: 8).fill(chosen ? Color.bronze.opacity(0.3) : Color(bronzeHex: 0x1c1915)))
                                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(chosen ? Color.bronzeLight : Color.bronze.opacity(0.5), lineWidth: chosen ? 2 : 1))
                                    .contentShape(Rectangle())
                                    .bronzeTapHold(tap: {
                                        if presetHeld != nil { presetHeld = nil; return }
                                        if kind == .kit { applyKit(preset) } else if kind == .map { applyMap(preset) } else { parameterPresets.apply(preset, to: binding) }
                                        presetListKind = nil
                                    }, hold: { if !factory, !BronzeDrummerPresetStore.isBuiltIn(preset) { presetHeld = preset.id } })
                                    // Segurou: o Deletar aparece ali mesmo, em cima do preset; confirma numa janela.
                                    .overlay {
                                        if presetHeld == preset.id {
                                            Button { presetHeld = nil; presetToDelete = preset } label: {
                                                Label("Deletar", systemImage: "trash").font(.bronzeUI(12)).foregroundStyle(.white)
                                                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                                                    .background(RoundedRectangle(cornerRadius: 8).fill(Color.red.opacity(0.9)))
                                            }.buttonStyle(.plain).accessibilityLabel("Deletar \(preset.name)")
                                        }
                                    }
                                    .accessibilityAddTraits(.isButton).accessibilityHint(factory || BronzeDrummerPresetStore.isBuiltIn(preset) ? "Toque para aplicar" : "Toque para aplicar, segure para apagar")
                            }
                        }
                    }.frame(maxHeight: 260)
                }
            }
            .padding(14).frame(maxWidth: 760).fixedSize(horizontal: false, vertical: true)
            .background(RoundedRectangle(cornerRadius: 12).fill(BronzeTheme.surface))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.bronze.opacity(0.6)))
            .padding(30)
        }
    }

    /// Campo flutuante do Save, já com o nome sugerido (Preset - EQ 001).
    private func savePresetDialog(_ kind: BronzeDrummerParameterPreset.Kind) -> some View {
        let name = newPresetName.trimmingCharacters(in: .whitespacesAndNewlines)
        let reserved = BronzeDrummerPresetStore.isReservedName(name, kind: kind)
        return ZStack {
            Color.black.opacity(0.6).ignoresSafeArea().onTapGesture { saveKind = nil }
            VStack(spacing: 12) {
                Text(kind == .kit ? "Salvar preset do kit" : kind == .map ? "Salvar preset do Edit Map" : "Salvar preset de \(kind.title)").font(.bronzeUI(16)).foregroundStyle(Color.bronzeLight)
                    .frame(maxWidth: .infinity, alignment: .leading)
                TextField("Nome do preset", text: $newPresetName).textFieldStyle(BronzeNativeFieldStyle())
                    .submitLabel(.done).onSubmit { if !reserved { confirmSave(kind, name: name) } }
                if reserved {
                    Text(kind == .map ? "GM e Empty são presets fixos: escolha outro nome." : "Default é um preset de fábrica: escolha outro nome.").font(.bronzeUI(11)).foregroundStyle(.orange)
                        .frame(maxWidth: .infinity, alignment: .leading)
                }
                HStack(spacing: 8) {
                    Button("Cancelar") { saveKind = nil }.buttonStyle(BronzeConfigActionStyle(kind: .back))
                    Button("Salvar") { confirmSave(kind, name: name) }
                        .buttonStyle(BronzeConfigActionStyle(kind: .on)).disabled(name.isEmpty || reserved)
                }.frame(height: 44)
            }
            .padding(16).frame(maxWidth: 460)
            .background(RoundedRectangle(cornerRadius: 12).fill(BronzeTheme.surface))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.bronze.opacity(0.6)))
            .padding(30)
        }
    }

    private func confirmSave(_ kind: BronzeDrummerParameterPreset.Kind, name: String) {
        guard !name.isEmpty else { return }
        saveKind = nil
        if parameterPresets.exists(name, kind: kind) { presetConflict = PresetConflict(name: name, kind: kind) } else { storePreset(kind, name: name) }
    }

    private func storePreset(_ kind: BronzeDrummerParameterPreset.Kind, name: String) {
        if kind == .kit {
            // O kit inteiro: vira o preset atual do módulo e fica salvo (verde).
            var value = kit.wrappedValue
            value.presetName = name
            // Preset novo sorteia a foto da bateria; salvar por cima mantém a foto que ele já tinha.
            let previous = parameterPresets.presets(.kit).first { $0.name.caseInsensitiveCompare(name) == .orderedSame }
            value.image = previous?.kit?.image ?? BronzeDrummerKit.randomPhoto(excluding: value.image)
            parameterPresets.saveKit(value, name: name)
            model.drummerKits[moduleIndex] = value
            model.saveDrummer(moduleIndex)
            return
        }
        if kind == .map {
            parameterPresets.saveMap(kit.wrappedValue.mappings, name: name)
            kit.wrappedValue.mapPresetName = name
            return
        }
        let binding = channel(selected)
        parameterPresets.save(binding.wrappedValue, kind: kind, name: name)
        var names = binding.wrappedValue.presetNames ?? [:]
        names[kind.rawValue] = name
        binding.wrappedValue.presetNames = names
    }

    private func applyKit(_ preset: BronzeDrummerParameterPreset) {
        guard var value = preset.kit?.migrated(), value.channels.count == BronzeDrummerKit.channelCount else { return }
        value.presetName = preset.name
        // O mapa (Edit Map) é do controlador de quem toca: trocar de kit não apaga.
        let current = kit.wrappedValue
        value.mappings = current.mappings
        value.mapPresetName = current.mapPresetName
        model.drummerKits[moduleIndex] = value
        model.saveDrummer(moduleIndex)
    }

    private func effectEnabled(_ value: BronzeDrummerChannel) -> Bool {
        switch effect {
        case .envelope: return value.envelope.enabled
        case .eq: return value.equalizer.enabled
        case .compressor: return value.compressor.enabled
        case .reverb: return value.reverb.enabled
        case .delay: return value.delay.enabled
        }
    }
    private func setEffectEnabled(_ enabled: Bool) {
        let binding = channel(selected)
        switch effect {
        case .envelope: binding.wrappedValue.envelope.enabled = enabled
        case .eq: binding.wrappedValue.equalizer.enabled = enabled
        case .compressor: binding.wrappedValue.compressor.enabled = enabled
        case .reverb: binding.wrappedValue.reverb.enabled = enabled
        case .delay: binding.wrappedValue.delay.enabled = enabled
        }
    }

    // MARK: Mixer (embaixo)

    private var mixer: some View {
        GeometryReader { area in
            let spacing: CGFloat = 4
            if tab == .editMap {
                // Edit Map: os 13 canais + HiHat Pedal; o Master não aparece.
                let indices = BronzeDrummerKit.mappableIndices
                let unit = max(28, (area.size.width - spacing * CGFloat(indices.count - 1)) / CGFloat(indices.count))
                HStack(spacing: spacing) {
                    ForEach(indices, id: \.self) { index in strip(index).frame(width: unit) }
                }.frame(height: area.size.height)
            } else {
                // 13 canais + Master 1,6× mais largo, à direita.
                let count = CGFloat(BronzeDrummerKit.channelCount)
                let unit = max(28, (area.size.width - 12 - spacing * count) / (count + 1.6))
                HStack(spacing: spacing) {
                    ForEach(0..<BronzeDrummerKit.channelCount, id: \.self) { index in strip(index).frame(width: unit) }
                    Spacer(minLength: 8)
                    strip(BronzeDrummerKit.masterIndex).frame(width: unit * 1.6)
                }.frame(height: area.size.height)
            }
        }
        .padding(6)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color.black.opacity(0.3)))
        .background(panPresenter)
    }

    /// Texto do Pan: L50 ... C ... R50.
    static func panText(_ pan: Double) -> String {
        let value = Int((min(1, max(-1, pan)) * 50).rounded())
        return value == 0 ? "C" : value < 0 ? "L\(-value)" : "R\(value)"
    }

    // Mesmo modal flutuante dos knobs dos instrumentos, controlando o Pan do canal.
    private var panPresenter: some View {
        let index = panChannel ?? 0
        let binding = channel(index)
        let pan = binding.wrappedValue.pan ?? 0
        return BronzeKnobFocusPresenter(
            isPresented: Binding(get: { panChannel != nil }, set: { if !$0 { panChannel = nil } }),
            value: Binding(get: { ((binding.wrappedValue.pan ?? 0) + 1) / 2 },
                           set: { value in
                               let next = (min(1, max(0, value)) * 2 - 1)
                               binding.wrappedValue.pan = abs(next) < 0.01 ? 0 : next
                           }),
            label: "Pan \(binding.wrappedValue.name)", displayValue: Self.panText(pan), step: 0.01, tint: .bronzeLight)
    }

    private func strip(_ index: Int) -> some View {
        let binding = channel(index)
        let value = binding.wrappedValue
        // Na aba Kit os canais não ficam selecionados.
        let active = tab != .kit && selected == index
        let isMaster = index == BronzeDrummerKit.masterIndex
        return VStack(spacing: 4) {
            VStack(spacing: 4) {
            Text(value.name.uppercased()).font(.bronzeUI(isMaster ? 11 : 9))
                .foregroundStyle(active ? .black : .white).lineLimit(1).minimumScaleFactor(0.5)
                .frame(maxWidth: .infinity).frame(height: 20)
                .background(RoundedRectangle(cornerRadius: 4).fill(active ? Color.bronzeLight : Color.white.opacity(0.1)))
                .contentShape(Rectangle())
                // Tocar e segurar no nome do canal abre o modal do Pan (no fader não, para não abrir sem querer).
                // O HiHat Pedal não tem som, então não tem Pan.
                .simultaneousGesture(LongPressGesture(minimumDuration: 0.5, maximumDistance: 10).onEnded { _ in
                    guard index != BronzeDrummerKit.hihatPedalIndex else { return }
                    panChannel = index
                })
            if index == BronzeDrummerKit.hihatPedalIndex {
                // O pedal não tem volume: só diz se o próximo toque do hihat é aberto ou fechado.
                BronzeHihatPedalLamp(pedal: model.drummerPedal, moduleIndex: moduleIndex, mapped: !(value.mappings ?? []).isEmpty)
                    .frame(maxHeight: .infinity)
                    .opacity(value.enabled ? 1 : 0.45)
            } else {
                BronzeModuleFader(value: binding.volume, level: model.drummerLevels.indices.contains(index) ? model.drummerLevels[index] : Self.silentLevel,
                                  label: "Volume \(value.name)", dragOnly: true, lite: model.liteMode)
                    .frame(maxHeight: .infinity)
                    .opacity(value.enabled ? 1 : 0.45)
            }
            }
            .contentShape(Rectangle())
            .accessibilityAction(named: "Pan") { if index != BronzeDrummerKit.hihatPedalIndex { panChannel = index } }
            Button("On") { binding.wrappedValue.enabled.toggle() }
                .buttonStyle(BronzeDeckButtonStyle(palette: value.enabled ? .green : .grey, selected: value.enabled, size: 10))
                .frame(height: 26)
                .accessibilityLabel("Habilitar \(value.name)").accessibilityValue(value.enabled ? "Ligado" : "Desligado")
        }
        .padding(4)
        .background(RoundedRectangle(cornerRadius: 8).fill(active ? Color.bronze.opacity(0.38) : Color(bronzeHex: isMaster ? 0x1b1712 : 0x121115)))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(active ? Color.bronzeLight : Color.white.opacity(0.08), lineWidth: active ? 2 : 1))
        .contentShape(Rectangle())
        // Tocar em qualquer parte do canal (fader e On incluídos) acende o canal para editar. É ao soltar:
        // trocar o canal refaz os efeitos ao lado, e isso segurava o começo do arraste do fader.
        .simultaneousGesture(DragGesture(minimumDistance: 0).onEnded { _ in if tab != .kit, selected != index { selected = index } })
        .accessibilityIdentifier("bronze.drummer.channel.\(index)")
    }
}

/// Desenho provisório da peça, até chegarem as fotos.
/// Imagens das peças (fundo preto) e a foto do kit. Procura primeiro na pasta baixada
/// (Application Support/BronzeDrummer) e depois na pasta BronzeDrummer do app.
enum BronzeDrummerImages {
    private static let cache = NSCache<NSString, UIImage>()
    private static var missing = Set<String>()

    static var folder: URL? {
        FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first?
            .appendingPathComponent("BronzeDrummer", isDirectory: true)
    }

    @MainActor static func image(named name: String) -> UIImage? {
        if let image = cache.object(forKey: name as NSString) { return image }
        if missing.contains(name) { return nil }
        // PNG (peças) ou JPG (fotos da bateria), primeiro na pasta baixada e depois no app.
        let downloaded = ["png", "jpg"].lazy.compactMap { ext in self.folder?.appendingPathComponent("\(name).\(ext)") }
            .first { FileManager.default.fileExists(atPath: $0.path) }
        let url = downloaded
            ?? Bundle.main.url(forResource: name, withExtension: "png", subdirectory: "BronzeDrummer")
            ?? Bundle.main.url(forResource: name, withExtension: "jpg", subdirectory: "BronzeDrummer")
        guard let url, let image = UIImage(contentsOfFile: url.path) else { missing.insert(name); return nil }
        cache.setObject(image, forKey: name as NSString)
        return image
    }
    @MainActor static var kit: UIImage? { image(named: "kit") }
}

struct BronzeDrumPieceArt: View {
    let family: BronzeDrummerFamily?
    let piece: Int
    /// Foto da peça (BronzeDrummer/<nome>.png); sem foto, o desenho provisório.
    var image: String? = nil
    private static let finishes: [UInt32] = [0x8b1e1e, 0x1f3a6b, 0xb07a3e, 0x26242a, 0xbfc3c9]
    private static let metals: [UInt32] = [0xc99a3c, 0xe0b44e, 0xa8792c, 0xd6a845, 0xb88a33]

    var body: some View {
        if family != nil, let name = image, let image = BronzeDrummerImages.image(named: name) {
            Image(uiImage: image).resizable().interpolation(.high).scaledToFit().accessibilityHidden(true)
        } else {
            drawing
        }
    }

    // Desenho provisório, enquanto a peça não tem PNG.
    private var drawing: some View {
        Canvas { context, size in
            let finish = Color(bronzeHex: Self.finishes[piece % Self.finishes.count])
            let metal = Color(bronzeHex: Self.metals[piece % Self.metals.count])
            let center = CGPoint(x: size.width / 2, y: size.height / 2)
            switch family {
            case .none:
                let rect = CGRect(x: center.x - 40, y: center.y - 50, width: 80, height: 100)
                context.draw(Text(Image(systemName: "slider.vertical.3")).font(.system(size: 70)).foregroundColor(Color.bronzeLight), in: rect)
            case .kick:
                let radius = min(size.width, size.height) * 0.42
                let outer = CGRect(x: center.x - radius, y: center.y - radius, width: radius * 2, height: radius * 2)
                context.fill(Path(ellipseIn: outer), with: .color(finish))
                context.stroke(Path(ellipseIn: outer), with: .color(.white.opacity(0.75)), lineWidth: 5)
                let head = outer.insetBy(dx: radius * 0.1, dy: radius * 0.1)
                context.fill(Path(ellipseIn: head), with: .color(Color(bronzeHex: 0xe9e4da)))
                context.stroke(Path(ellipseIn: head), with: .color(.black.opacity(0.4)), lineWidth: 2)
                for lug in 0..<10 {
                    let angle = Double(lug) / 10 * 2 * .pi
                    let point = CGPoint(x: center.x + cos(angle) * radius * 0.95, y: center.y + sin(angle) * radius * 0.95)
                    context.fill(Path(ellipseIn: CGRect(x: point.x - 4, y: point.y - 4, width: 8, height: 8)), with: .color(.white.opacity(0.85)))
                }
                context.draw(Text("BRONZE").font(.custom("JetBrainsMono-ExtraBold", fixedSize: max(12, radius * 0.22))).foregroundColor(finish), at: center)
            case .hihat, .cymbal:
                let width = min(size.width * 0.86, size.height * 1.6)
                let height = width * 0.2
                let stand = Path(CGRect(x: center.x - 2, y: center.y, width: 4, height: size.height * 0.42))
                context.fill(stand, with: .color(.gray))
                let tops: [CGFloat] = family == .hihat ? [-height * 0.7, -height * 0.25] : [-height * 0.4]
                for (layer, offset) in tops.enumerated() {
                    let rect = CGRect(x: center.x - width / 2, y: center.y + offset - height / 2, width: width, height: height)
                    context.fill(Path(ellipseIn: rect), with: .linearGradient(Gradient(colors: [metal.opacity(0.95), Color(bronzeHex: 0x6a4a18), metal]),
                        startPoint: CGPoint(x: rect.minX, y: rect.minY), endPoint: CGPoint(x: rect.maxX, y: rect.maxY)))
                    context.stroke(Path(ellipseIn: rect), with: .color(.black.opacity(0.45)), lineWidth: 1)
                    for ring in 1...4 {
                        let inset = rect.insetBy(dx: rect.width * CGFloat(ring) * 0.09, dy: rect.height * CGFloat(ring) * 0.09)
                        context.stroke(Path(ellipseIn: inset), with: .color(.black.opacity(0.12)), lineWidth: 1)
                    }
                    let bell = CGRect(x: center.x - width * 0.08, y: rect.midY - height * 0.32, width: width * 0.16, height: height * 0.5)
                    context.fill(Path(ellipseIn: bell), with: .color(layer == 0 && family == .hihat ? metal : metal.opacity(0.85)))
                }
            default:
                // Caixa e tons: casco com aro e pele vistos de lado.
                let snare = family == .snare
                let scale = snare ? 0.82 : family == .floortom ? 0.9 : 0.7
                let width = min(size.width * 0.86, size.height * 1.3) * scale
                let depth = width * (snare ? 0.36 : 0.62)
                let ellipse = width * 0.26
                let top = center.y - (depth + ellipse) / 2
                let body = CGRect(x: center.x - width / 2, y: top + ellipse / 2, width: width, height: depth)
                context.fill(Path(body), with: .linearGradient(Gradient(colors: [finish.opacity(0.75), finish, .black.opacity(0.7)]),
                    startPoint: CGPoint(x: body.minX, y: body.midY), endPoint: CGPoint(x: body.maxX, y: body.midY)))
                let bottom = CGRect(x: body.minX, y: body.maxY - ellipse / 2, width: width, height: ellipse)
                context.fill(Path(ellipseIn: bottom), with: .color(finish.opacity(0.9)))
                for lug in 0..<6 {
                    let x = body.minX + width * (0.12 + 0.152 * CGFloat(lug))
                    context.fill(Path(roundedRect: CGRect(x: x - 3, y: body.minY + depth * 0.25, width: 6, height: depth * 0.5), cornerRadius: 3),
                                 with: .color(Color(white: 0.85)))
                }
                let head = CGRect(x: body.minX, y: top, width: width, height: ellipse)
                context.fill(Path(ellipseIn: head), with: .color(Color(bronzeHex: 0xeae6dd)))
                context.stroke(Path(ellipseIn: head), with: .color(Color(white: 0.7)), lineWidth: 4)
            }
        }.accessibilityHidden(true)
    }
}

/// Logo do Bronze Drummer: bumbo com baquetas cruzadas e o nome em bronze.
struct BronzeDrummerLogo: View {
    var body: some View {
        HStack(spacing: 8) {
            Canvas { context, size in
                let side = min(size.width, size.height)
                let center = CGPoint(x: size.width / 2, y: size.height / 2)
                let drum = CGRect(x: center.x - side * 0.36, y: center.y - side * 0.36, width: side * 0.72, height: side * 0.72)
                context.fill(Path(ellipseIn: drum), with: .linearGradient(
                    Gradient(colors: [Color(bronzeHex: 0xf4c98a), Color(bronzeHex: 0xcd7f32), Color(bronzeHex: 0x6f3518)]),
                    startPoint: CGPoint(x: drum.minX, y: drum.minY), endPoint: CGPoint(x: drum.maxX, y: drum.maxY)))
                context.fill(Path(ellipseIn: drum.insetBy(dx: side * 0.08, dy: side * 0.08)), with: .color(Color(bronzeHex: 0x17120d)))
                context.stroke(Path(ellipseIn: drum.insetBy(dx: side * 0.15, dy: side * 0.15)), with: .color(Color(bronzeHex: 0xcd7f32).opacity(0.6)), lineWidth: 1)
                for direction in [-1.0, 1.0] {
                    var stick = Path()
                    stick.move(to: CGPoint(x: center.x - direction * side * 0.5, y: center.y + side * 0.42))
                    stick.addLine(to: CGPoint(x: center.x + direction * side * 0.42, y: center.y - side * 0.5))
                    context.stroke(stick, with: .color(Color(bronzeHex: 0xf6e3c6)), style: StrokeStyle(lineWidth: side * 0.07, lineCap: .round))
                    let tip = CGPoint(x: center.x + direction * side * 0.42, y: center.y - side * 0.5)
                    context.fill(Path(ellipseIn: CGRect(x: tip.x - side * 0.06, y: tip.y - side * 0.06, width: side * 0.12, height: side * 0.12)),
                                 with: .color(Color(bronzeHex: 0xf6e3c6)))
                }
            }.frame(width: 38, height: 38)
            VStack(alignment: .leading, spacing: 0) {
                Text("BRONZE").font(.bronzeUI(20)).tracking(1.5)
                    .foregroundStyle(LinearGradient(colors: [Color(bronzeHex: 0xf8d49c), Color(bronzeHex: 0xcd7f32), Color(bronzeHex: 0x8a4a1c)],
                                                    startPoint: .top, endPoint: .bottom))
                Text("DRUMMER").font(.bronzeUI(10)).tracking(5.2).foregroundStyle(.white.opacity(0.85))
            }
        }
        .accessibilityElement(children: .ignore).accessibilityLabel(BronzeNativeAppModel.drummerName)
    }
}

/// Peça da foto do kit: toca quando o dedo encosta (não quando solta) e acende em amarelo.
/// Só ela observa as batidas, então acender não redesenha o resto da tela.
private struct BronzeKitSpot: View {
    @ObservedObject var hits: BronzeDrummerHitCenter
    let moduleIndex: Int
    let channel: Int
    let name: String
    let enabled: Bool
    let press: () -> Void
    @State private var lit: UInt64?
    @State private var down = false
    private static let yellow = Color(bronzeHex: 0xffd400)

    var body: some View {
        ZStack {
            // Base transparente: sem ela a peça apagada não tinha tamanho e não recebia o toque.
            Color.clear
            if !enabled { Ellipse().fill(Color.black.opacity(0.62)) }
            if lit != nil {
                Ellipse().fill(Self.yellow.opacity(0.42)).blendMode(.screen)
                Ellipse().stroke(Self.yellow, lineWidth: 3).shadow(color: Self.yellow, radius: 12)
            }
        }
        .contentShape(Ellipse())
        .gesture(DragGesture(minimumDistance: 0)
            .onChanged { _ in if !down { down = true; press() } }
            .onEnded { _ in down = false })
        .onReceive(hits.$last) { hit in
            guard let hit, hit.moduleIndex == moduleIndex, hit.channel == channel else { return }
            lit = hit.serial
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.18) {
                guard lit == hit.serial else { return }
                withAnimation(.easeOut(duration: 0.3)) { lit = nil }
            }
        }
        .accessibilityElement().accessibilityAddTraits(.isButton)
        .accessibilityLabel("Tocar \(name)").accessibilityValue(enabled ? "" : "Desligado")
        .accessibilityAction { press() }
    }
}

/// Peça da área da esquerda do Mixer: toca quando o dedo encosta, com a batida só nela.
private struct BronzeDrumPad<Content: View>: View {
    let label: String
    /// Recebe o velocity do toque: embaixo fraco, subindo vai aumentando até 127 no topo.
    let press: (Int) -> Void
    @ViewBuilder let content: () -> Content
    @State private var hit = false
    @State private var down = false
    @State private var velocity = 100
    @State private var height: CGFloat = 1

    static func velocity(y: CGFloat, height: CGFloat) -> Int {
        let fraction = 1 - min(1, max(0, y / max(1, height)))
        return min(127, max(1, Int((1 + fraction * 126).rounded())))
    }

    var body: some View {
        content()
            .scaleEffect(hit ? 0.95 : 1)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .padding(6)
            .background(RoundedRectangle(cornerRadius: 8).fill(Color.black))
            // Régua da sensibilidade na direita: mais clara em cima (toque forte).
            .overlay(alignment: .trailing) {
                LinearGradient(colors: [Color.bronzeLight.opacity(0.85), Color.bronzeLight.opacity(0.08)], startPoint: .top, endPoint: .bottom)
                    .frame(width: 4).clipShape(Capsule()).padding(.vertical, 10).padding(.trailing, 5)
                    .allowsHitTesting(false)
            }
            .overlay(alignment: .topLeading) {
                if hit {
                    Text("Vel \(velocity)").font(.bronzeUI(11)).foregroundStyle(Color.bronzeLight)
                        .padding(.horizontal, 6).padding(.vertical, 3)
                        .background(Capsule().fill(Color.black.opacity(0.7))).padding(8)
                        .allowsHitTesting(false)
                }
            }
            .overlay(RoundedRectangle(cornerRadius: 8).stroke(hit ? Color.bronzeLight : Color.white.opacity(0.08), lineWidth: hit ? 2 : 1))
            .background(GeometryReader { geometry in
                Color.clear.onAppear { height = geometry.size.height }
                    .onChange(of: geometry.size.height) { value in height = value }
            })
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { gesture in
                    guard !down else { return }
                    down = true
                    velocity = Self.velocity(y: gesture.startLocation.y, height: height)
                    press(velocity); hit = true
                }
                .onEnded { _ in
                    down = false
                    withAnimation(.easeOut(duration: 0.16)) { hit = false }
                })
            .accessibilityElement().accessibilityAddTraits(.isButton).accessibilityLabel("Tocar \(label)")
            .accessibilityAction { press(100) }
    }
}

/// Envelope com as linhas: cada ponto arrasta (Attack, Decay/Sus.Lev, Sus.Time, Release)
/// e os valores ficam embaixo. O tempo é logarítmico para os ms curtos caberem.
struct BronzeDrummerEnvelopeEditor: View {
    @Binding var envelope: BronzeDrummerEnvelope
    @State private var dragging: Int?
    @State private var pitchFocus = false
    @State private var startValue: (Double, Double) = (0, 0)
    private static let accent = Color(bronzeHex: 0xf0ad66)

    private static func fraction(_ value: Double, _ range: ClosedRange<Double>) -> Double {
        log(1 + value - range.lowerBound) / log(1 + range.upperBound - range.lowerBound)
    }
    private static func value(_ fraction: Double, _ range: ClosedRange<Double>) -> Double {
        let f = min(1, max(0, fraction))
        return range.lowerBound + exp(f * log(1 + range.upperBound - range.lowerBound)) - 1
    }

    var body: some View {
        VStack(spacing: 6) {
            graph.frame(maxHeight: .infinity).opacity(envelope.enabled ? 1 : 0.4)
            HStack(spacing: 4) {
                ForEach(BronzeDrummerEnvelope.Parameter.allCases) { parameter in
                    VStack(spacing: 2) {
                        Text(envelope.text(parameter)).font(.bronzeUI(12)).foregroundStyle(Color.bronzeLight).lineLimit(1).minimumScaleFactor(0.6)
                        Text(parameter.rawValue).font(.bronzeUI(9)).foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity).padding(.vertical, 5)
                    .background(RoundedRectangle(cornerRadius: 6).fill(Color(bronzeHex: 0x060d11)))
                    .overlay(RoundedRectangle(cornerRadius: 6).stroke(highlight(parameter) ? Self.accent : Color.white.opacity(0.1)))
                    .opacity(envelope.enabled ? 1 : 0.4)
                }
                // Tuner (afinação, -12 a +12 semitons), à direita do Release: tocar abre o knob flutuante (igual aos parâmetros dos instrumentos).
                Button { pitchFocus = true } label: {
                    VStack(spacing: 2) {
                        Text(BronzeDrummerEnvelope.pitchText(envelope.pitch ?? 0)).font(.bronzeUI(12)).foregroundStyle(Color.bronzeLight)
                            .lineLimit(1).minimumScaleFactor(0.6).monospacedDigit()
                        Text("Tuner").font(.bronzeUI(9)).foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity).padding(.vertical, 5)
                    .background(RoundedRectangle(cornerRadius: 6).fill(Color(bronzeHex: 0x060d11)))
                    .overlay(RoundedRectangle(cornerRadius: 6).stroke(pitchFocus ? Self.accent : Self.accent.opacity(0.45)))
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain)
                .background(BronzeKnobFocusPresenter(isPresented: $pitchFocus, value: pitchValue, label: "Tuner",
                    displayValue: BronzeDrummerEnvelope.pitchText(envelope.pitch ?? 0), step: 1.0 / 240, tint: Self.accent))
                .accessibilityLabel("Tuner").accessibilityValue(BronzeDrummerEnvelope.pitchText(envelope.pitch ?? 0))
                .onDisappear { pitchFocus = false }
            }.frame(height: 44)
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color(bronzeHex: 0x1a1612)))
    }

    /// Pitch de -12 a +12 semitons no knob (0 a 1), em passos de 0,1 semitom; perto do zero encaixa no zero.
    private var pitchValue: Binding<Double> {
        let range = BronzeDrummerEnvelope.pitchRange
        return Binding(
            get: { ((envelope.pitch ?? 0) - range.lowerBound) / (range.upperBound - range.lowerBound) },
            set: { value in
                let next = range.lowerBound + min(1, max(0, value)) * (range.upperBound - range.lowerBound)
                let rounded = (next * 10).rounded() / 10
                envelope.pitch = abs(rounded) < 0.05 ? 0 : rounded
            })
    }

    private func highlight(_ parameter: BronzeDrummerEnvelope.Parameter) -> Bool {
        switch dragging {
        case 1: return parameter == .attack
        case 2: return parameter == .decay || parameter == .sustainLevel
        case 3: return parameter == .sustainTime || parameter == .sustainLevel
        case 4: return parameter == .release
        default: return false
        }
    }

    /// Cada trecho ocupa até 1/4 da largura; a altura é o volume em dB (0 dB em cima).
    private func points(_ size: CGSize) -> [CGPoint] {
        let inset: CGFloat = 14
        let w = size.width - inset * 2, h = size.height - inset * 2, segment = w / 4
        let x1 = inset + segment * Self.fraction(envelope.attackMs, BronzeDrummerEnvelope.attackRange)
        let x2 = x1 + segment * Self.fraction(envelope.decayMs, BronzeDrummerEnvelope.decayRange)
        let x3 = x2 + segment * Self.fraction(envelope.sustainTimeMs, BronzeDrummerEnvelope.sustainTimeRange)
        let x4 = x3 + segment * Self.fraction(envelope.releaseMs, BronzeDrummerEnvelope.releaseRange)
        let sustainY = inset + h * (-envelope.sustainDb / 60)
        return [CGPoint(x: inset, y: inset + h), CGPoint(x: x1, y: inset), CGPoint(x: x2, y: sustainY),
                CGPoint(x: x3, y: sustainY), CGPoint(x: x4, y: inset + h)]
    }

    private var graph: some View {
        GeometryReader { area in
            let size = area.size
            let p = points(size)
            let segment = (size.width - 28) / 4, height = size.height - 28
            ZStack(alignment: .topLeading) {
                RoundedRectangle(cornerRadius: 8).fill(Color(bronzeHex: 0x0d0b09))
                Canvas { context, _ in
                    var grid = Path()
                    for i in 0...4 { let x = 14 + segment * CGFloat(i); grid.move(to: CGPoint(x: x, y: 14)); grid.addLine(to: CGPoint(x: x, y: 14 + height)) }
                    for db in stride(from: 0.0, through: 60, by: 12) {
                        let y = 14 + height * db / 60
                        grid.move(to: CGPoint(x: 14, y: y)); grid.addLine(to: CGPoint(x: 14 + segment * 4, y: y))
                    }
                    context.stroke(grid, with: .color(.white.opacity(0.07)), lineWidth: 1)
                    var line = Path(); line.addLines(p)
                    var fill = line
                    fill.addLine(to: CGPoint(x: p[4].x, y: 14 + height)); fill.addLine(to: p[0]); fill.closeSubpath()
                    context.fill(fill, with: .linearGradient(Gradient(colors: [Self.accent.opacity(0.35), Self.accent.opacity(0.04)]),
                                                             startPoint: CGPoint(x: 0, y: 14), endPoint: CGPoint(x: 0, y: 14 + height)))
                    context.stroke(line, with: .color(Self.accent), style: StrokeStyle(lineWidth: 2.5, lineJoin: .round))
                }.allowsHitTesting(false)
                ForEach(1..<5, id: \.self) { index in
                    Circle().fill(dragging == index ? Color.white : Self.accent)
                        .overlay(Circle().stroke(Color.black.opacity(0.6), lineWidth: 1))
                        .frame(width: dragging == index ? 18 : 14, height: dragging == index ? 18 : 14)
                        .position(p[index]).allowsHitTesting(false)
                }
            }
            .contentShape(Rectangle())
            .gesture(DragGesture(minimumDistance: 0)
                .onChanged { gesture in
                    if dragging == nil {
                        // Pega o ponto mais perto do dedo.
                        let start = gesture.startLocation
                        dragging = (1..<5).min { hypot(p[$0].x - start.x, p[$0].y - start.y) < hypot(p[$1].x - start.x, p[$1].y - start.y) }
                        startValue = current(dragging ?? 1)
                    }
                    guard let index = dragging else { return }
                    move(index, dx: gesture.translation.width / max(1, segment), dy: gesture.translation.height / max(1, height))
                }
                .onEnded { _ in dragging = nil })
        }
    }

    private func current(_ index: Int) -> (Double, Double) {
        switch index {
        case 1: return (Self.fraction(envelope.attackMs, BronzeDrummerEnvelope.attackRange), 0)
        case 2: return (Self.fraction(envelope.decayMs, BronzeDrummerEnvelope.decayRange), envelope.sustainDb)
        case 3: return (Self.fraction(envelope.sustainTimeMs, BronzeDrummerEnvelope.sustainTimeRange), envelope.sustainDb)
        default: return (Self.fraction(envelope.releaseMs, BronzeDrummerEnvelope.releaseRange), 0)
        }
    }

    private func move(_ index: Int, dx: Double, dy: Double) {
        var next = envelope
        let x = startValue.0 + dx
        let sustain = min(0, max(-60, startValue.1 - dy * 60))
        switch index {
        case 1: next.attackMs = Self.value(x, BronzeDrummerEnvelope.attackRange)
        case 2: next.decayMs = Self.value(x, BronzeDrummerEnvelope.decayRange); next.sustainDb = sustain
        case 3: next.sustainTimeMs = Self.value(x, BronzeDrummerEnvelope.sustainTimeRange); next.sustainDb = sustain
        default: next.releaseMs = Self.value(x, BronzeDrummerEnvelope.releaseRange)
        }
        if next != envelope { envelope = next }
    }
}

/// Preset dos parâmetros de um efeito do Bronze Drummer (Envelope, EQ ou Compressor).
/// Vale para qualquer canal e qualquer módulo; aplicar mantém o ON/OFF do canal.
struct BronzeDrummerParameterPreset: Codable, Identifiable, Equatable, Sendable {
    enum Kind: String, Codable, Sendable {
        case envelope, equalizer, compressor, reverb, delay, kit, map
        var title: String {
            switch self {
            case .kit: return "Kit"
            case .map: return "Map"
            case .envelope: return "Envelope"; case .equalizer: return "EQ"; case .compressor: return "Compressor"
            case .reverb: return "Reverb"; case .delay: return "Delay"
            }
        }
    }
    var id = UUID()
    var kind: Kind
    var name: String
    var envelope: BronzeDrummerEnvelope?
    var equalizer: BronzeEqualizer?
    var compressor: BronzeProcessor?
    var reverb: BronzeReverb?
    var delay: BronzeDelay?
    /// Preset geral: o kit inteiro (peças, mixer e efeitos de todos os canais).
    var kit: BronzeDrummerKit?
    /// Preset do Edit Map: as notas/CC de cada canal (chave = nome do canal, como "Kick" ou "HiHat Pedal").
    var map: [String: [BronzeDrummerMapping]]?
}

final class BronzeDrummerPresetStore: ObservableObject {
    static let shared = BronzeDrummerPresetStore()
    private static let storageKey = "bronze.drummerParameterPresets"
    @Published private(set) var all: [BronzeDrummerParameterPreset]

    init() {
        let data = UserDefaults.standard.data(forKey: Self.storageKey)
        all = data.flatMap { try? JSONDecoder().decode([BronzeDrummerParameterPreset].self, from: $0) } ?? []
        // Kits que viraram de fábrica (categoria Bronze) saem da User: não ficam em dobro.
        let factoryNames = Self.factoryKits.map(\.name)
        let user = all.filter { preset in
            !(preset.kind == .kit && factoryNames.contains { $0.caseInsensitiveCompare(preset.name) == .orderedSame })
        }
        if user.count != all.count { all = user; persist() }
    }

    func presets(_ kind: BronzeDrummerParameterPreset.Kind) -> [BronzeDrummerParameterPreset] {
        all.filter { $0.kind == kind }.sorted { $0.name.localizedCaseInsensitiveCompare($1.name) == .orderedAscending }
    }

    /// Kit da primeira vez que o Bronze Drummer abre: o Bronze Kit de fábrica.
    static let firstOpenKitName = "Bronze Kit"
    static var firstOpenKit: BronzeDrummerKit {
        (factoryKits.first { $0.name == firstOpenKitName } ?? factoryKits.first)?.kit ?? BronzeDrummerKit()
    }

    /// Presets Bronze (de fábrica): BronzeDrummer/presets.json no app, uma lista de { "name", "kit" }.
    /// Ficam na categoria Bronze da lista de kits e não podem ser apagados.
    static let factoryKits: [BronzeDrummerParameterPreset] = {
        struct Entry: Decodable { let name: String; let kit: BronzeDrummerKit }
        guard let url = Bundle.main.url(forResource: "presets", withExtension: "json", subdirectory: "BronzeDrummer"),
              let data = try? Data(contentsOf: url),
              let entries = try? JSONDecoder().decode([Entry].self, from: data) else { return [] }
        return entries.filter { $0.kit.migrated().channels.count == BronzeDrummerKit.channelCount }.map { entry in
            var preset = BronzeDrummerParameterPreset(kind: .kit, name: entry.name)
            var kit = entry.kit.migrated()
            if kit.image == nil { kit.image = BronzeDrummerKit.photo(forName: entry.name) }
            preset.kit = kit
            return preset
        }
    }()

    /// Mapas fixos: o GM (categoria Bronze, travado, não dá para mexer) e o Empty (categoria User, vazio, de onde o usuário monta o dele).
    /// Não podem ser apagados e os nomes ficam reservados.
    static let gmMapName = "GM"
    static let emptyMapName = "Empty"
    static func isReservedMapName(_ name: String) -> Bool {
        [gmMapName, emptyMapName].contains { $0.caseInsensitiveCompare(name.trimmingCharacters(in: .whitespacesAndNewlines)) == .orderedSame }
    }
    /// Padrão GM (60 = C3), em qualquer canal MIDI: B0 e C1 Kick; E1 Snare e D1 Snare com velocity até 40;
    /// F1 também Snare 1; F#1/G#1/A#1 Hihat Close/Semi-open/Open; C#1 Extra 3; D#1 FX 1 (salvo como "FX 2");
    /// D2/C2/B1 Tom 1-3; A1/G1 Surdo 1-2; C#2/D#2 Extra 1-2.
    static let gmMap: [String: [BronzeDrummerMapping]] = {
        func note(_ number: Int, ceiling: Int = 127, _ articulation: BronzeDrummerArticulation? = nil) -> BronzeDrummerMapping {
            var map = BronzeDrummerMapping(kind: .note, number: number, channel: 0)
            map.velocity.ceiling = ceiling
            map.articulation = articulation
            return map
        }
        return [
            "Kick": [note(36), note(35)],
            "Snare 1": [note(40), note(38, ceiling: 40), note(41)],
            "Hihat": [note(42, .hihatClosed), note(44, .hihatSemiOpen), note(46, .hihatOpen)],
            "Extra 3": [note(37)], "FX 2": [note(39)],
            "Tom 1": [note(50)], "Tom 2": [note(48)], "Tom 3": [note(47)],
            "Surdo 1": [note(45)], "Surdo 2": [note(43)],
            "Extra 1": [note(49)], "Extra 2": [note(51)]
        ]
    }()
    static let builtInMaps: [BronzeDrummerParameterPreset] = {
        var gm = BronzeDrummerParameterPreset(kind: .map, name: gmMapName)
        gm.map = gmMap
        var empty = BronzeDrummerParameterPreset(kind: .map, name: emptyMapName)
        empty.map = [:]
        return [gm, empty]
    }()
    static func isBuiltInMap(_ preset: BronzeDrummerParameterPreset) -> Bool { builtInMaps.contains { $0.id == preset.id } }
    /// Categoria Bronze do Edit Map: o GM fixo primeiro, depois os mapas de fábrica (maps.json).
    static var bronzeMaps: [BronzeDrummerParameterPreset] {
        builtInMaps.filter { $0.name == gmMapName } + factoryMaps.filter { !isReservedMapName($0.name) }
    }

    /// Envelope de fábrica "Default": sempre primeiro na lista, não pode ser apagado nem sobrescrito.
    static let defaultEnvelopeName = "Default"
    static let builtInEnvelopes: [BronzeDrummerParameterPreset] = {
        var preset = BronzeDrummerParameterPreset(kind: .envelope, name: defaultEnvelopeName)
        preset.envelope = .factoryDefault
        return [preset]
    }()
    /// Presets fixos (GM/Empty do Edit Map, Default do Envelope): não apagam.
    static func isBuiltIn(_ preset: BronzeDrummerParameterPreset) -> Bool {
        isBuiltInMap(preset) || builtInEnvelopes.contains { $0.id == preset.id }
    }
    static func builtIns(_ kind: BronzeDrummerParameterPreset.Kind) -> [BronzeDrummerParameterPreset] {
        kind == .map ? builtInMaps.filter { $0.name == emptyMapName } : kind == .envelope ? builtInEnvelopes : []
    }
    /// Nome reservado de um preset fixo: o Save não aceita (não dá para sobrescrever).
    static func isReservedName(_ name: String, kind: BronzeDrummerParameterPreset.Kind) -> Bool {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let fixed = kind == .map ? builtInMaps : kind == .kit ? factoryKits : builtIns(kind)
        return fixed.contains { $0.name.caseInsensitiveCompare(trimmed) == .orderedSame }
    }

    /// Mapas Bronze (de fábrica): BronzeDrummer/maps.json no app, lista de { "name", "map" }. É onde entra o padrão GM.
    static let factoryMaps: [BronzeDrummerParameterPreset] = {
        struct Entry: Decodable { let name: String; let map: [String: [BronzeDrummerMapping]] }
        guard let url = Bundle.main.url(forResource: "maps", withExtension: "json", subdirectory: "BronzeDrummer"),
              let data = try? Data(contentsOf: url),
              let entries = try? JSONDecoder().decode([Entry].self, from: data) else { return [] }
        return entries.map { entry in
            var preset = BronzeDrummerParameterPreset(kind: .map, name: entry.name)
            preset.map = entry.map
            return preset
        }
    }()

    func saveMap(_ map: [String: [BronzeDrummerMapping]], name: String) {
        var preset = BronzeDrummerParameterPreset(kind: .map, name: name)
        preset.map = map
        all.removeAll { $0.kind == .map && $0.name.caseInsensitiveCompare(name) == .orderedSame }
        all.append(preset)
        persist()
    }

    static func defaultName(_ kind: BronzeDrummerParameterPreset.Kind) -> String { "Preset - \(kind.title) 001" }

    func exists(_ name: String, kind: BronzeDrummerParameterPreset.Kind) -> Bool {
        all.contains { $0.kind == kind && $0.name.caseInsensitiveCompare(name) == .orderedSame }
    }

    /// "Criar outro": o mesmo nome com o próximo sufixo livre (Preset - EQ 001 → 002 → 003…).
    func nextName(after name: String, kind: BronzeDrummerParameterPreset.Kind) -> String {
        var base = name, number = 1
        if let range = name.range(of: #"\s\d{3,}$"#, options: .regularExpression), let value = Int(name[range].trimmingCharacters(in: .whitespaces)) {
            base = String(name[..<range.lowerBound]); number = value
        }
        repeat { number += 1 } while exists("\(base) " + String(format: "%03d", number), kind: kind)
        return "\(base) " + String(format: "%03d", number)
    }

    /// Salvar com um nome que já existe substitui o preset antigo.
    func save(_ channel: BronzeDrummerChannel, kind: BronzeDrummerParameterPreset.Kind, name: String) {
        var preset = BronzeDrummerParameterPreset(kind: kind, name: name)
        switch kind {
        case .envelope: preset.envelope = channel.envelope
        case .equalizer: preset.equalizer = channel.equalizer
        case .compressor: preset.compressor = channel.compressor
        case .reverb: preset.reverb = channel.reverb
        case .delay: preset.delay = channel.delay
        case .kit, .map: return
        }
        all.removeAll { $0.kind == kind && $0.name.caseInsensitiveCompare(name) == .orderedSame }
        all.append(preset)
        persist()
    }

    func apply(_ preset: BronzeDrummerParameterPreset, to channel: Binding<BronzeDrummerChannel>) {
        var value = channel.wrappedValue
        switch preset.kind {
        case .envelope:
            guard var envelope = preset.envelope else { return }
            envelope.enabled = value.envelope.enabled; value.envelope = envelope
        case .equalizer:
            guard var equalizer = preset.equalizer, (try? equalizer.validate()) != nil else { return }
            equalizer.enabled = value.equalizer.enabled; value.equalizer = equalizer
        case .compressor:
            guard var compressor = preset.compressor, (try? compressor.validate(.compressor)) != nil else { return }
            compressor.enabled = value.compressor.enabled; value.compressor = compressor
        case .reverb:
            guard var reverb = preset.reverb else { return }
            reverb.enabled = value.reverb.enabled; value.reverb = reverb
        case .delay:
            guard var delay = preset.delay else { return }
            delay.enabled = value.delay.enabled; value.delay = delay
        case .kit, .map: return
        }
        var names = value.presetNames ?? [:]
        names[preset.kind.rawValue] = preset.name
        value.presetNames = names
        channel.wrappedValue = value
    }

    func saveKit(_ kit: BronzeDrummerKit, name: String) {
        var preset = BronzeDrummerParameterPreset(kind: .kit, name: name)
        preset.kit = kit
        all.removeAll { $0.kind == .kit && $0.name.caseInsensitiveCompare(name) == .orderedSame }
        all.append(preset)
        persist()
    }

    func remove(_ preset: BronzeDrummerParameterPreset) {
        all.removeAll { $0.id == preset.id }
        persist()
    }

    private func persist() {
        if let data = try? JSONEncoder().encode(all) { UserDefaults.standard.set(data, forKey: Self.storageKey) }
    }

    /// Lê de novo o que está salvo (depois de importar um backup).
    func reload() {
        let data = UserDefaults.standard.data(forKey: Self.storageKey)
        all = data.flatMap { try? JSONDecoder().decode([BronzeDrummerParameterPreset].self, from: $0) } ?? []
    }
}

/// Amp do Bronze Drummer (global, vale para todas as peças): o mesmo amplificador dos timbres,
/// só com o ajuste de 0 a 100%.
/// A curva fica em Middle por dentro; o gráfico mostra o volume de cada velocity.
struct BronzeDrummerAmpEditor: View {
    @Binding var depth: Int
    private static let accent = Color(bronzeHex: 0xff5f45)

    /// Volume relativo (0…1) de um velocity com a curva Middle e o % do Amp.
    static func gain(velocity: Double, depth: Int) -> Double {
        let middle = pow(min(1, max(0, velocity / 127)), 1.6)
        let amount = Double(depth) / 100
        return 1 - amount * (1 - middle)
    }

    var body: some View {
        HStack(spacing: 12) {
            GeometryReader { area in
                Canvas { context, size in
                    let inset: CGFloat = 16
                    let w = size.width - inset * 2, h = size.height - inset * 2
                    var grid = Path()
                    for i in 0...4 {
                        let x = inset + w * CGFloat(i) / 4, y = inset + h * CGFloat(i) / 4
                        grid.move(to: CGPoint(x: x, y: inset)); grid.addLine(to: CGPoint(x: x, y: inset + h))
                        grid.move(to: CGPoint(x: inset, y: y)); grid.addLine(to: CGPoint(x: inset + w, y: y))
                    }
                    context.stroke(grid, with: .color(.white.opacity(0.07)), lineWidth: 1)
                    var line = Path()
                    for step in 0...64 {
                        let velocity = 127 * Double(step) / 64
                        let point = CGPoint(x: inset + w * CGFloat(step) / 64, y: inset + h * (1 - Self.gain(velocity: velocity, depth: depth)))
                        if step == 0 { line.move(to: point) } else { line.addLine(to: point) }
                    }
                    var fill = line
                    fill.addLine(to: CGPoint(x: inset + w, y: inset + h)); fill.addLine(to: CGPoint(x: inset, y: inset + h)); fill.closeSubpath()
                    context.fill(fill, with: .color(Self.accent.opacity(0.14)))
                    context.stroke(line, with: .color(Self.accent), style: StrokeStyle(lineWidth: 2.5, lineCap: .round))
                    context.draw(Text("Velocity").font(.system(size: 9)).foregroundColor(.white.opacity(0.6)),
                                 at: CGPoint(x: inset + w, y: size.height - 5), anchor: .trailing)
                    context.draw(Text("Volume").font(.system(size: 9)).foregroundColor(.white.opacity(0.6)),
                                 at: CGPoint(x: inset + 2, y: 8), anchor: .leading)
                }
                .background(RoundedRectangle(cornerRadius: 8).fill(Color(bronzeHex: 0x0d0b09)))
                .frame(width: area.size.width, height: area.size.height)
            }.accessibilityHidden(true)
            VStack(spacing: 8) {
                Text("Amplificador").font(.bronzeUI(13))
                Slider(value: Binding(get: { Double(depth) }, set: { depth = Int($0.rounded()) }), in: 0...100, step: 1)
                    .tint(Self.accent).accessibilityLabel("Amplificador")
                Text("\(depth)%").font(.bronzeUI(26)).foregroundStyle(Color.bronzeLight)
                Text(depth == 0 ? "Volume igual em qualquer toque" : "Volume segue o velocity")
                    .font(.bronzeUI(10)).foregroundStyle(.secondary).multilineTextAlignment(.center)
            }
            .padding(12).frame(width: 220).frame(maxHeight: .infinity)
            .background(RoundedRectangle(cornerRadius: 8).fill(Color(bronzeHex: 0x060d11)))
        }
        .padding(8)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color(bronzeHex: 0x2a1512)))
    }
}

/// Edit Map de uma peça: até 3 notas/CC em slots (3 colunas) e o + no meio para capturar outra.
private struct BronzeDrummerEditMap: View {
    @Binding var channel: BronzeDrummerChannel
    @ObservedObject var capture: BronzeDrummerMIDICapture
    /// HiHat Pedal: o mapa só diz pressionado/solto, sem curva de velocity.
    var pedal = false
    /// Preset GM: só mostra os mapeamentos; sem +, sem lixeira e sem curva de velocity.
    var locked = false
    let editVelocity: (UUID) -> Void
    @State private var capturing = false
    @State private var toDelete: BronzeDrummerMapping?
    private static let yellow = Color(bronzeHex: 0xffd400)

    private var maps: [BronzeDrummerMapping] { channel.mappings ?? [] }
    private var limit: Int { BronzeDrummerMapping.limit }

    var body: some View {
        VStack(spacing: 10) {
            HStack {
                Text("Edit Map · \(channel.name)").font(.bronzeUI(15)).foregroundStyle(Color.bronzeLight)
                Spacer()
                Text("\(maps.count) de \(limit)").font(.bronzeUI(12)).foregroundStyle(.secondary)
            }
            if !maps.isEmpty {
                LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 8), count: 3), spacing: 8) {
                    ForEach(maps) { slot($0) }
                }
            }
            Spacer(minLength: 0)
            center
            Spacer(minLength: 0)
            if locked {
                Text("Preset GM: as notas são fixas. Segure no mapeamento (clique direito no Mac) para ajustar a sensibilidade. Para montar o seu mapa, escolha o Empty.")
                    .font(.bronzeUI(10)).foregroundStyle(.secondary).multilineTextAlignment(.center)
            } else if pedal {
                Text("Pressionado: o hihat sai fechado; solto, aberto. Pedal de expressão (CC) tem também o semi-open. Segure no slot para a curva.")
                    .font(.bronzeUI(10)).foregroundStyle(.secondary).multilineTextAlignment(.center)
            } else if !maps.isEmpty {
                Text("Toque e segure no mapeamento para ajustar a curva de velocity.").font(.bronzeUI(10)).foregroundStyle(.secondary)
            }
        }
        .padding(12)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(RoundedRectangle(cornerRadius: 10).fill(Color.black.opacity(0.25)))
        .onDisappear { capture.stop() }
        .confirmationDialog("Remover mapeamento?", isPresented: Binding(get: { toDelete != nil }, set: { if !$0 { toDelete = nil } }),
                            titleVisibility: .visible, presenting: toDelete) { map in
            Button("Remover", role: .destructive) { channel.mappings = maps.filter { $0.id != map.id }; toDelete = nil }
            Button("Cancelar", role: .cancel) { toDelete = nil }
        } message: { map in Text("\(map.title) · \(map.channelText) deixa de tocar \(channel.name).") }
        .accessibilityIdentifier("bronze.drummer.editmap")
    }

    @ViewBuilder private var center: some View {
        if locked {
            Label(maps.isEmpty ? "GM · sem mapeamento nesta peça" : "GM · travado", systemImage: "lock.fill")
                .font(.bronzeUI(13)).foregroundStyle(.secondary)
        } else {
            editableCenter
        }
    }

    @ViewBuilder private var editableCenter: some View {
        if capturing {
            let last = capture.last
            let repeated = last.map { candidate in maps.contains { $0.sameSource(candidate) } } ?? false
            VStack(spacing: 12) {
                // Esperando: o nome pisca em amarelo. Depois mostra a última nota/CC tocada.
                TimelineView(.periodic(from: .now, by: 0.5)) { context in
                    let on = Int(context.date.timeIntervalSinceReferenceDate * 2) % 2 == 0
                    Text(last.map { "\($0.title) · \($0.channelText)" } ?? "Aguardando nota ou CC…")
                        .font(.bronzeUI(22)).foregroundStyle(Self.yellow)
                        .opacity(last == nil && !on ? 0.2 : 1)
                        .lineLimit(1).minimumScaleFactor(0.6)
                }
                Text(repeated ? "Essa nota já está mapeada nesta peça." : last == nil ? "Toque a peça no controlador (qualquer canal MIDI)." : "Toque de novo para trocar; vale sempre a última.")
                    .font(.bronzeUI(11)).foregroundStyle(repeated ? Color.red : .secondary)
                HStack(spacing: 10) {
                    if let last, !repeated {
                        Button("Aplicar") { apply(last) }
                            .buttonStyle(BronzeDeckButtonStyle(palette: .green, selected: true, size: 15))
                    }
                    Button("Cancelar") { capture.stop(); capturing = false }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .red, size: 15))
                }
                .frame(width: 340, height: 44)
            }
            .padding(18)
            .background(RoundedRectangle(cornerRadius: 12).fill(Color.black.opacity(0.45)))
            .overlay(RoundedRectangle(cornerRadius: 12).stroke(Self.yellow.opacity(last == nil ? 0.35 : 0.8), lineWidth: 1.5))
        } else if maps.count < limit {
            Button { capture.start(); capturing = true } label: {
                Image(systemName: "plus").font(.system(size: 42, weight: .bold)).foregroundStyle(.black)
                    .frame(width: 96, height: 96)
                    .background(Circle().fill(LinearGradient(colors: [Color(bronzeHex: 0xe8ad70), Color(bronzeHex: 0xc8874a)], startPoint: .top, endPoint: .bottom)))
                    .overlay(Circle().stroke(Color.white.opacity(0.25), lineWidth: 1))
                    .shadow(color: .black.opacity(0.5), radius: 8, y: 3)
            }
            .buttonStyle(.plain)
            .accessibilityLabel("Mapear nota ou CC")
        } else {
            Text("Esta peça já tem \(limit) mapeamentos.").font(.bronzeUI(12)).foregroundStyle(.secondary)
        }
    }

    private func slot(_ map: BronzeDrummerMapping) -> some View {
        HStack(spacing: 6) {
            VStack(alignment: .leading, spacing: 3) {
                Text(map.title).font(.bronzeUI(13)).foregroundStyle(.white).lineLimit(1).minimumScaleFactor(0.6)
                Text("\(map.channelText) · \(BronzeDrummerVelocity.modes[map.velocity.mode])\(map.velocity.ceiling < 127 ? " · Lim \(map.velocity.ceiling)" : "")\(pedal && map.velocity.inverted == true ? " · Invertido" : "")")
                    .font(.bronzeUI(10)).foregroundStyle(.secondary).lineLimit(1).minimumScaleFactor(0.6)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .leading)
            .contentShape(Rectangle())
            // Até no GM travado: segurar (ou clique direito no Mac) abre a sensibilidade desse mapeamento.
            .onLongPressGesture(minimumDuration: 0.45) { editVelocity(map.id) }
            .accessibilityAction(named: "Curva de velocity") { editVelocity(map.id) }
            #if targetEnvironment(macCatalyst)
            .overlay(BronzeSecondaryClickSurface { editVelocity(map.id) })
            #endif
            if !locked {
                Button { toDelete = map } label: { Image(systemName: "trash").font(.system(size: 15, weight: .bold)) }
                    .buttonStyle(BronzeDeckButtonStyle(palette: .red))
                    .frame(width: 42)
                    .accessibilityLabel("Remover \(map.title)")
            }
        }
        .padding(8)
        .frame(height: 60)
        .background(RoundedRectangle(cornerRadius: 8).fill(Color(bronzeHex: 0x121115)))
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(Color.bronze.opacity(0.55), lineWidth: 1))
    }

    private func apply(_ candidate: BronzeDrummerMapping) {
        guard maps.count < limit, !maps.contains(where: { $0.sameSource(candidate) }) else { return }
        var map = candidate
        map.id = UUID()
        channel.mappings = maps + [map]
        capture.stop()
        capturing = false
    }
}

/// A curva de velocity dos timbres (Soft, Middle, Hard, Fixed e User) e o limitador, para um mapeamento do Edit Map.
struct BronzeDrummerVelocityEditor: View {
    @Binding var velocity: BronzeDrummerVelocity
    /// Só o HiHat Pedal mostra o Inverter.
    var invertible = false

    var body: some View {
        VStack(spacing: 8) {
            HStack(spacing: 5) {
                ForEach(0..<5, id: \.self) { index in
                    Button(BronzeDrummerVelocity.modes[index]) { velocity.mode = index }
                        .buttonStyle(BronzeDeckButtonStyle(palette: .purple, selected: velocity.mode == index))
                }
                if invertible {
                    let inverted = velocity.inverted == true
                    Button("Inverter") { velocity.inverted = inverted ? nil : true }
                        .buttonStyle(BronzeDeckButtonStyle(palette: inverted ? .green : .grey, selected: inverted))
                        .padding(.leading, 8)
                        .accessibilityValue(inverted ? "Ligado" : "Desligado")
                }
            }.frame(height: 32)
            HStack(spacing: 12) {
                BronzeVelocityCurveGraph(points: velocity.points, inputs: velocity.inputs, label: "Velocity") { index, input, value in
                    // Fixed: arrastar move a linha inteira. Nos outros, o ponto muda e a curva vira User.
                    if velocity.mode == 3 { velocity.fixed = max(1, value); return }
                    if velocity.mode != 4 { velocity.userCurve = velocity.points; velocity.userInputs = velocity.inputs; velocity.mode = 4 }
                    velocity.userCurve[index] = value
                    if let input { velocity.userInputs = BronzeVelocityInputs.moving(velocity.userInputs, point: index, to: input) }
                }
                .overlay {
                    // Linha do limitador, como na curva dos timbres.
                    GeometryReader { geometry in
                        let y = 14 + (geometry.size.height - 28) * (1 - Double(velocity.ceiling) / 127)
                        Path { path in path.move(to: CGPoint(x: 14, y: y)); path.addLine(to: CGPoint(x: geometry.size.width - 14, y: y)) }
                            .stroke(Color.orange, style: StrokeStyle(lineWidth: 1, dash: [5, 4]))
                    }.allowsHitTesting(false)
                }
                VStack(spacing: 6) {
                    Text("Limitador").font(.bronzeUI(12))
                    Slider(value: Binding(get: { Double(velocity.ceiling) }, set: { velocity.ceiling = Int($0) }), in: 1...127, step: 1).tint(.orange)
                    Text("\(velocity.ceiling)").font(.bronzeUI(16))
                }.frame(width: 160)
            }
            if velocity.mode == 3 {
                HStack {
                    Text("Fixed: \(velocity.fixed)").font(.bronzeUI(12)).frame(width: 90, alignment: .leading)
                    Slider(value: Binding(get: { Double(velocity.fixed) }, set: { velocity.fixed = Int($0) }), in: 1...127, step: 1)
                }.frame(height: 30)
            }
        }
    }
}

/// No lugar do fader do HiHat Pedal: mostra se o próximo toque do hihat sai aberto ou fechado.
private struct BronzeHihatPedalLamp: View {
    @ObservedObject var pedal: BronzeDrummerPedalState
    let moduleIndex: Int
    let mapped: Bool

    var body: some View {
        let stage = mapped ? pedal.stage(moduleIndex) : .closed
        let yellow = Color(bronzeHex: 0xffd400)
        let text = stage == .closed ? "FECHADO" : stage == .semiOpen ? "SEMI" : "ABERTO"
        VStack(spacing: 6) {
            Spacer(minLength: 0)
            Image(systemName: stage == .closed ? "arrowtriangle.down.fill" : stage == .semiOpen ? "minus" : "arrowtriangle.up")
                .font(.system(size: 16, weight: .bold))
            Text(text).font(.bronzeUI(8)).lineLimit(1).minimumScaleFactor(0.5)
            Spacer(minLength: 0)
        }
        .foregroundStyle(stage == .closed ? Color.black : yellow)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(RoundedRectangle(cornerRadius: 6).fill(stage == .closed ? yellow : stage == .semiOpen ? yellow.opacity(0.25) : Color.black.opacity(0.4)))
        .overlay(RoundedRectangle(cornerRadius: 6).stroke(yellow.opacity(0.6)))
        .accessibilityElement().accessibilityLabel("Pedal do hihat")
        .accessibilityValue(stage == .closed ? "Fechado" : stage == .semiOpen ? "Semi-open" : "Aberto")
    }
}

// MARK: Pacote adicional (SF2 e WAV do R2)

/// Pacote adicional do Bronze Drummer: os SF2 e WAV da pasta "22-Bronze Drummer/" do R2 (bucket dos timbres).
/// A lista vem do BronzeDrummer/pack.json do app ({ "version", "files": [{ "key", "size" }] }).
/// Fica em Application Support/BronzeDrummer/Pack/, com o caminho de dentro da pasta do R2.
@MainActor final class BronzeDrummerPack: ObservableObject {
    typealias File = BronzeDrummerCatalog.File
    static let host = "pub-1b271ca25cc347ce82f835a8125d6d93.r2.dev"
    static let prefix = "22-Bronze Drummer/"
    private static let versionKey = "bronze.drummerPackVersion"

    @Published private(set) var downloading = false
    @Published private(set) var done: Int64 = 0
    @Published private(set) var message: String?
    private var task: Task<Void, Never>?

    nonisolated static var manifest: BronzeDrummerCatalog.Manifest? { BronzeDrummerCatalog.manifest }
    static var totalBytes: Int64 { manifest?.files.reduce(0) { $0 + $1.size } ?? 0 }
    static var folder: URL? { BronzeDrummerImages.folder?.appendingPathComponent("Pack", isDirectory: true) }

    /// Arquivo local de uma chave do R2 (nil se a chave não for da pasta do Bronze Drummer).
    static func localURL(_ key: String) -> URL? {
        guard key.hasPrefix(prefix), !key.contains("..") else { return nil }
        return folder?.appendingPathComponent(String(key.dropFirst(prefix.count)))
    }

    /// Instalado = a versão baixada é a do app e todos os arquivos estão no aparelho com o tamanho certo.
    var installed: Bool {
        guard let manifest = Self.manifest, !manifest.files.isEmpty,
              UserDefaults.standard.integer(forKey: Self.versionKey) == manifest.version else { return false }
        return manifest.files.allSatisfy { file in
            guard let url = Self.localURL(file.key),
                  let size = try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize else { return false }
            return Int64(size) == file.size
        }
    }

    /// Bytes que faltam no aparelho (arquivos novos ou renomeados numa versão nova do pacote).
    var missingBytes: Int64 {
        guard let manifest = Self.manifest else { return 0 }
        return manifest.files.reduce(0) { total, file in
            guard let url = Self.localURL(file.key),
                  let size = try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize, Int64(size) == file.size else { return total + file.size }
            return total
        }
    }

    func start(onFinish: @escaping @MainActor () -> Void) {
        guard !downloading, let manifest = Self.manifest else {
            if Self.manifest == nil { message = "O pacote do Bronze Drummer ainda não está disponível." }
            return
        }
        downloading = true; done = 0; message = nil
        task = Task { [weak self] in
            do {
                for file in manifest.files {
                    try Task.checkCancellation()
                    guard let destination = Self.localURL(file.key) else { continue }
                    // Já baixado com o tamanho certo (download interrompido antes): pula.
                    if let size = try? destination.resourceValues(forKeys: [.fileSizeKey]).fileSize, Int64(size) == file.size {
                        self?.done += file.size; continue
                    }
                    try await Self.fetch(file, to: destination)
                    self?.done += file.size
                }
                UserDefaults.standard.set(manifest.version, forKey: Self.versionKey)
                self?.downloading = false
                onFinish()
            } catch is CancellationError {
                self?.downloading = false
            } catch {
                self?.downloading = false
                self?.message = "Não foi possível baixar o pacote. \(error.localizedDescription)"
            }
        }
    }

    func cancel() { task?.cancel(); task = nil; downloading = false }

    private static func fetch(_ file: File, to destination: URL) async throws {
        let path = file.key.split(separator: "/").map { $0.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed) ?? String($0) }.joined(separator: "/")
        guard let url = URL(string: "https://\(host)/\(path)") else { throw URLError(.badURL) }
        let (temporary, response) = try await URLSession.shared.download(from: url)
        defer { try? FileManager.default.removeItem(at: temporary) }
        guard let http = response as? HTTPURLResponse, http.statusCode == 200 else {
            throw NSError(domain: "BronzeDrummerPack", code: (response as? HTTPURLResponse)?.statusCode ?? 0,
                          userInfo: [NSLocalizedDescriptionKey: "O servidor respondeu \((response as? HTTPURLResponse)?.statusCode ?? 0) em \(file.key)."])
        }
        let size = try temporary.resourceValues(forKeys: [.fileSizeKey]).fileSize ?? 0
        guard Int64(size) == file.size else {
            throw NSError(domain: "BronzeDrummerPack", code: 0, userInfo: [NSLocalizedDescriptionKey: "\(file.key) veio incompleto."])
        }
        // SF2 = RIFF…sfbk, WAV = RIFF…WAVE.
        let handle = try FileHandle(forReadingFrom: temporary)
        let header = try handle.read(upToCount: 12) ?? Data(); try? handle.close()
        let kind = header.count == 12 ? String(data: header.suffix(4), encoding: .ascii) : nil
        guard header.prefix(4) == Data("RIFF".utf8), kind == "sfbk" || kind == "WAVE" else {
            throw NSError(domain: "BronzeDrummerPack", code: 0, userInfo: [NSLocalizedDescriptionKey: "\(file.key) não é um SF2 ou WAV válido."])
        }
        try FileManager.default.createDirectory(at: destination.deletingLastPathComponent(), withIntermediateDirectories: true)
        try? FileManager.default.removeItem(at: destination)
        try FileManager.default.moveItem(at: temporary, to: destination)
    }
}

/// Tela do download do pacote adicional: barra de progresso e Cancelar.
struct BronzeDrummerPackDownloadView: View {
    @ObservedObject var pack: BronzeDrummerPack
    let close: () -> Void
    private static func megabytes(_ bytes: Int64) -> String { String(format: "%.0f MB", Double(bytes) / 1_048_576) }

    var body: some View {
        let total = max(1, BronzeDrummerPack.totalBytes)
        VStack(spacing: 16) {
            Text("Bronze Drummer").font(.bronzeUI(20)).foregroundStyle(Color.bronzeLight)
            if let message = pack.message {
                Text(message).font(.bronzeUI(13)).foregroundStyle(.orange).multilineTextAlignment(.center)
                Button("Fechar") { close() }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 160, height: 42)
            } else {
                Text("Baixando o pacote adicional…").font(.bronzeUI(14)).foregroundStyle(.white)
                ProgressView(value: Double(pack.done), total: Double(total)).tint(Color.bronzeLight).frame(maxWidth: 420)
                Text("\(Self.megabytes(pack.done)) de \(Self.megabytes(total))").font(.bronzeUI(12)).foregroundStyle(.secondary).monospacedDigit()
                Button("Cancelar") { pack.cancel(); close() }.buttonStyle(BronzeConfigActionStyle(kind: .back)).frame(width: 160, height: 42)
            }
        }
        .padding(30)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background(BronzeDrummerPhotoSlideshow().ignoresSafeArea())
        .preferredColorScheme(.dark)
        .interactiveDismissDisabled()
    }
}

/// Fotos da aba Kit passando ao fundo, trocando a cada 2 s com fade, sob uma sombra escura.
private struct BronzeDrummerPhotoSlideshow: View {
    @State private var index = Int.random(in: 0..<BronzeDrummerKit.photos.count)

    var body: some View {
        let photos = BronzeDrummerKit.photos
        ZStack {
            BronzeTheme.surface
            GeometryReader { proxy in
                ZStack {
                    if let image = BronzeDrummerImages.image(named: photos[index % photos.count]) {
                        Image(uiImage: image)
                            .resizable()
                            .scaledToFill()
                            .frame(width: proxy.size.width, height: proxy.size.height)
                            .clipped()
                            .id(index)
                            .transition(.opacity)
                    }
                }
            }
            Color.black.opacity(0.62)
        }
        // Laço preso à tela (não ao struct): o progresso do download redesenha a view várias vezes
        // por segundo, e um Timer criado no struct recomeçava a cada redesenho sem nunca disparar.
        .task {
            while !Task.isCancelled {
                try? await Task.sleep(nanoseconds: 2_000_000_000)
                guard !Task.isCancelled else { break }
                withAnimation(.easeInOut(duration: 0.9)) { index = (index + 1) % photos.count }
            }
        }
        .accessibilityHidden(true)
    }
}

/// O que já foi mandado ao motor de cada Bronze Drummer. Chave dos canais: módulo × 100 + canal (13 = Master).
@MainActor final class BronzeDrummerEngineCache {
    struct Effects: Equatable {
        let equalizer: BronzeEqualizer
        let compressor: BronzeProcessor
        let reverb: BronzeReverb
        let delay: BronzeDelay
    }
    /// Últimos efeitos de cada canal esperando a fila do motor (só o mais novo é enviado).
    final class EffectsMailbox: @unchecked Sendable {
        private let lock = NSLock()
        private var pending: [Int: Effects] = [:]
        /// true = não havia nada esperando: é preciso agendar o envio.
        func post(_ id: Int, _ effects: Effects) -> Bool {
            lock.lock(); defer { lock.unlock() }
            let wasEmpty = pending.isEmpty
            pending[id] = effects
            return wasEmpty
        }
        func take() -> [Int: Effects] {
            lock.lock(); defer { lock.unlock() }
            let items = pending
            pending = [:]
            return items
        }
    }
    let effectsMailbox = EffectsMailbox()
    var saveWork: DispatchWorkItem?
    var enabled = Set<Int>()
    var velocityDepth: [Int: Float] = [:]
    var pieceKeys: [Int: String?] = [:]
    var sources: [Int: String?] = [:]
    var envelopes: [Int: BronzeDrummerEnvelope] = [:]
    var monos: [Int: Int] = [:]
    var mixes: [Int: [Float]] = [:]
    var effects: [Int: Effects] = [:]

    /// O pacote chegou ou a tela abriu: confere de novo se os arquivos das peças estão no aparelho.
    func forgetSources() { sources = [:]; pieceKeys = [:] }

    func reset() {
        enabled = []; velocityDepth = [:]; pieceKeys = [:]; sources = [:]; envelopes = [:]; monos = [:]; mixes = [:]; effects = [:]
        _ = effectsMailbox.take()
    }

    func forget(_ module: Int) {
        enabled.remove(module)
        velocityDepth[module] = nil
        let ids = Set((0...BronzeDrummerKit.masterIndex).map { module * 100 + $0 })
        sources = sources.filter { !ids.contains($0.key) }
        pieceKeys = pieceKeys.filter { !ids.contains($0.key) }
        envelopes = envelopes.filter { !ids.contains($0.key) }
        monos = monos.filter { !ids.contains($0.key) }
        mixes = mixes.filter { !ids.contains($0.key) }
        effects = effects.filter { !ids.contains($0.key) }
    }
}
